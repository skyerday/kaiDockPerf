// SPDX-License-Identifier: GPL-2.0-only
// From kaiHEN's attach module at 94ad64a5 (attach/source/attach.c, GPL-2.0-only): its core sampler,
// unchanged but for kaihenStartCpuSampler being visible to hook.c and kaihenFpsPoll being called
// always (DockPerf's module is always built with the frame counter, fps.c). kaiHEN 1.0.0 removed
// both; versions of Status Monitor from before it read them. The blocks Status Monitor reads, kaihenBlocks, are
// defined here, first in the module's data (hook.ld).
#include <switch/types.h>
#include <switch/result.h>
#include <switch/kernel/svc.h>
#include "fps.h"
#include "sampler.h"

// Core load for Status Monitor. A plugin's threads run on the system's core
// only (its policy allows core 63, which the system places on core 7), and
// the kernel gives a core's idle time only to a thread on that core. The
// game's threads may run on the game's cores (0-5 on Switch 2), so one thread
// here visits each of them in turn and keeps what it read in the block below,
// at the start of the module's data: Status Monitor finds it by its magic
// through ro:dmnt and only reads it. The thread runs at the game's lowest
// priority, only reads idle times and sleeps, and writes nothing but the
// block. If the game can't give it a thread, nothing is sampled.
//-----------------------------------------------------------------------------

// (KaihenCpuLoad and the frame rate's block: fps.h)

/// First in the module's data (attach.ld): the start of its read-write region.
/// The core sampler's block at 0, the frame rate's at 0x100.
__attribute__((visibility("hidden"), section(".data.kaihen_cpu"), aligned(64)))
volatile KaihenBlocks kaihenBlocks = { 0 };

#define CPU_SAMPLE_NS   100000000LL   /* each core's window: 100 ms */
#define CPU_SETTLE_NS     1000000LL   /* waits for the move to a core: 1 ms */

static __attribute__((aligned(16))) u8 s_samplerStack[0x1000];

static inline u64 systemTick(void) {
    u64 tick;
    __asm__ __volatile__("mrs %0, cntpct_el0" : "=r"(tick));
    return tick;
}

/// The idle ticks of core, read on that core (the kernel answers only there).
/// Moves this thread there first; false if it couldn't.
static bool readIdleOn(s32 core, u64* out) {
    for (int attempt = 0; attempt < 20; attempt++) {
        if (R_SUCCEEDED(svcGetInfo(out, InfoType_IdleTickCount, INVALID_HANDLE, (u64)core)))
            return true;
        svcSleepThread(CPU_SETTLE_NS);
    }
    return false;
}

static void sampler(void* arg) {
    const u32 mask = (u32)(uintptr_t)arg;
    for (;;) {
        for (s32 core = 0; core < KAIHEN_CPU_CORES; core++) {
            if (!(mask & (1u << core)))
                continue;
            if (R_FAILED(svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, 1u << core)))
                continue;
            u64 before = 0, after = 0;
            if (!readIdleOn(core, &before))
                continue;
            const u64 t0 = systemTick();
            svcSleepThread(CPU_SAMPLE_NS);
            if (!readIdleOn(core, &after))
                continue;
            const u64 t1 = systemTick();

            __atomic_add_fetch(&kaihenCpuLoad.seq, 1, __ATOMIC_RELEASE);   /* odd: writing */
            kaihenCpuLoad.idle[core]    = after - before;
            kaihenCpuLoad.window[core]  = t1 - t0;
            kaihenCpuLoad.updated[core] = t1;
            __atomic_add_fetch(&kaihenCpuLoad.seq, 1, __ATOMIC_RELEASE);   /* even: done */
            kaihenFpsPoll();   // (every 100 ms: the SDK's present variables, once filled)
        }
    }
}

/// Starts the sampler on the game's cores (of 0-7), at the game's lowest
/// priority. The block is published either way: status says why there is no
/// sampler when the game's policy or thread limit says no.
void kaihenStartCpuSampler(void) {
    u64 cores = 0, priorities = 0;
    Result rc = svcGetInfo(&cores, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0);
    if (R_SUCCEEDED(rc))
        rc = svcGetInfo(&priorities, InfoType_PriorityMask, CUR_PROCESS_HANDLE, 0);
    const u32 mask = (u32)(cores & 0xFF);
    if (R_SUCCEEDED(rc) && (!mask || !priorities))
        rc = MAKERESULT(Module_Libnx, LibnxError_NotFound);

    kaihenCpuLoad.version   = KAIHEN_CPU_VERSION;
    kaihenCpuLoad.core_mask = mask;

    if (R_SUCCEEDED(rc)) {
        int lowest = 63;   /* the highest number is the lowest priority */
        while (lowest > 0 && !(priorities & (1ull << lowest)))
            lowest--;
        Handle thread = INVALID_HANDLE;
        rc = svcCreateThread(&thread, (void*)sampler, (void*)(uintptr_t)mask,
                             s_samplerStack + sizeof(s_samplerStack), lowest, -2);
        if (R_SUCCEEDED(rc)) {
            rc = svcStartThread(thread);
            svcCloseHandle(thread);   /* (a started thread runs on; only our handle goes) */
        }
    }
    kaihenCpuLoad.status = rc;
    __atomic_store_n(&kaihenCpuLoad.magic, KAIHEN_CPU_MAGIC, __ATOMIC_RELEASE);
}
