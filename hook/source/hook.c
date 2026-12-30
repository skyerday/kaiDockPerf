// SPDX-License-Identifier: GPL-2.0-only
// DockPerf's in-game module. It replaces kaiHEN's attach module (sdmc:/kaihen/bin/attach/subsdk),
// which LayeredFS adds to games, and first does that module's work: it gives RO the game's process
// handle. It also starts the core sampler and the frame counter that kaiHEN's module had before
// 1.0.0, for the versions of Status Monitor that read them (sampler.c, fps.c). Then it asks the
// DockPerf backend what to do and points the game's imports of nn::oe's mode queries at functions here, which report the mode the backend sets in
// the mailbox below.
//
// rtld runs dockperfHookInit (DT_INIT) after relocating the game's modules, before the game's
// main, while only one thread runs. The module uses libounce's IPC helpers, which need only the
// thread's message buffer, and nothing of libounce's process runtime.
#include <stdbool.h>
#include <string.h>
#include <switch.h>
#include <kaihen.h>
#include <dockperf/protocol.h>
#include "fps.h"
#include "sampler.h"

#define MODULE_VERSION 2   // 2: carries attach's core sampler and frame counter
#define MAX_CODE_MODULES 32
#define ELF_JUMP_SLOT 1026
#define ELF_GLOB_DAT 1025

/// rtld keeps its record of this module here; MOD0 points at it.
__attribute__((visibility("hidden"), aligned(16))) u8 kaihenModuleObject[0x400];

// The game SDK's SM client. Weak: a game whose SDK lacks them starts without the module's work.
extern Result nnSmInitialize(void) __asm__("_ZN2nn2sm10InitializeEv") __attribute__((weak));
extern void nnSmFinalize(void) __asm__("_ZN2nn2sm8FinalizeEv") __attribute__((weak));
extern Result nnSmGetServiceHandle(Handle *out, const char *name, size_t length)
    __asm__("_ZN2nn2sm16GetServiceHandleEPNS_3svc6HandleEPKcm") __attribute__((weak));

// The functions hooked. The module calls the SDK's own through these imports, never through the
// game's slots, which rtld may still bind lazily.
extern int nnOeGetOperationMode(void) __asm__("_ZN2nn2oe16GetOperationModeEv") __attribute__((weak));
extern int nnOeGetPerformanceMode(void) __asm__("_ZN2nn2oe18GetPerformanceModeEv") __attribute__((weak));
extern bool nnOeTryPopNotificationMessage(u32 *message)
    __asm__("_ZN2nn2oe25TryPopNotificationMessageEPj") __attribute__((weak));
extern u32 nnOePopNotificationMessage(void) __asm__("_ZN2nn2oe22PopNotificationMessageEv") __attribute__((weak));
extern int nnApmGetPerformanceMode(void) __asm__("_ZN2nn3apm18GetPerformanceModeEv") __attribute__((weak));
extern void nnOeSetOperationModeChangedNotificationEnabled(bool enabled)
    __asm__("_ZN2nn2oe42SetOperationModeChangedNotificationEnabledEb") __attribute__((weak));
extern void nnOeSetPerformanceModeChangedNotificationEnabled(bool enabled)
    __asm__("_ZN2nn2oe44SetPerformanceModeChangedNotificationEnabledEb") __attribute__((weak));

// The backend writes the command through ro:dmnt and reads the rest. In .data, which RO reaches.
__attribute__((visibility("hidden"), aligned(64))) DockPerfMailbox dockperfMailbox = {
    .magic = DOCKPERF_MAILBOX_MAGIC,
    .version = DOCKPERF_PROTOCOL_VERSION,
    .size = sizeof(DockPerfMailbox),
    .command = { .report_op = DOCKPERF_REPORT_PASSTHROUGH, .report_perf = DOCKPERF_REPORT_PASSTHROUGH },
    .real_op = -1,
    .real_perf = -1,
    .op_notify = 0xFF,
    .perf_notify = 0xFF,
};

static u32 module_flags;
static Service backend;     // open while polling
static u64 process_id;
static u64 last_poll_tick;
static u32 pending_messages; // bit 0: operation mode, bit 1: performance mode

//----------------------------------------------------------------------------- the hooks

static DockPerfMailboxCommand read_command(void)
{
    // One 64-bit load: the backend writes the whole command.
    u64 raw = __atomic_load_n((u64 *)&dockperfMailbox.command, __ATOMIC_ACQUIRE);
    DockPerfMailboxCommand command;
    memcpy(&command, &raw, sizeof(command));
    return command;
}

static void count(int hook)
{
    __atomic_fetch_add(&dockperfMailbox.calls[hook], 1, __ATOMIC_RELAXED);
}

// With [test] mailbox = poll, fetch the command at most once a second, from whichever thread asks.
static void poll_backend(void)
{
    if (!(module_flags & DockPerfModuleFlag_Poll) || !serviceIsActive(&backend))
        return;
    const u64 now = armGetSystemTick();
    u64 last = __atomic_load_n(&last_poll_tick, __ATOMIC_RELAXED);
    if (now - last < armGetSystemTickFreq())
        return;
    if (!__atomic_compare_exchange_n(&last_poll_tick, &last, now, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
        return;
    DockPerfMailboxCommand command;
    if (R_SUCCEEDED(serviceDispatchInOut(&backend, DockPerfCommand_ModulePoll, process_id, command))) {
        u64 raw;
        memcpy(&raw, &command, sizeof(raw));
        __atomic_store_n((u64 *)&dockperfMailbox.command, raw, __ATOMIC_RELEASE);
    }
}

static int reported(u8 value, int real, u32 flag)
{
    if (!(module_flags & DockPerfModuleFlag_Spoof) || !(module_flags & flag) ||
        value == DOCKPERF_REPORT_PASSTHROUGH)
        return real;
    return value;
}

static int hookGetOperationMode(void)
{
    count(DockPerfHook_GetOperationMode);
    poll_backend();
    const int real = nnOeGetOperationMode();
    __atomic_store_n(&dockperfMailbox.real_op, real, __ATOMIC_RELAXED);
    return reported(read_command().report_op, real, DockPerfModuleFlag_SpoofOp);
}

static int hookGetPerformanceMode(void)
{
    count(DockPerfHook_GetPerformanceMode);
    poll_backend();
    const int real = nnOeGetPerformanceMode();
    __atomic_store_n(&dockperfMailbox.real_perf, real, __ATOMIC_RELAXED);
    return reported(read_command().report_perf, real, DockPerfModuleFlag_SpoofPerf);
}

static int hookApmGetPerformanceMode(void)
{
    count(DockPerfHook_ApmGetPerformanceMode);
    poll_backend();
    const int real = nnApmGetPerformanceMode();
    return reported(read_command().report_perf, real, DockPerfModuleFlag_SpoofPerf);
}

// A new command adds OperationModeChanged and PerformanceModeChanged, once each, so that a game
// that reads its mode on those messages reads it again. Not while the game turned them off.
static bool take_message(u32 *message)
{
    if ((module_flags & (DockPerfModuleFlag_Spoof | DockPerfModuleFlag_Inject)) !=
        (DockPerfModuleFlag_Spoof | DockPerfModuleFlag_Inject))
        return false;
    poll_backend();
    const DockPerfMailboxCommand command = read_command();
    u32 delivered = __atomic_load_n(&dockperfMailbox.delivered_seq, __ATOMIC_ACQUIRE);
    if (command.seq != delivered && command.notify &&
        __atomic_compare_exchange_n(&dockperfMailbox.delivered_seq, &delivered, command.seq, false,
                                    __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
        u32 bits = 0;
        if (__atomic_load_n(&dockperfMailbox.op_notify, __ATOMIC_RELAXED) != 0)
            bits |= 1;
        if (__atomic_load_n(&dockperfMailbox.perf_notify, __ATOMIC_RELAXED) != 0)
            bits |= 2;
        __atomic_fetch_or(&pending_messages, bits, __ATOMIC_ACQ_REL);
    }
    u32 pending = __atomic_load_n(&pending_messages, __ATOMIC_ACQUIRE);
    while (pending) {
        const u32 bit = pending & 1 ? 1 : 2;
        if (__atomic_compare_exchange_n(&pending_messages, &pending, pending & ~bit, false, __ATOMIC_ACQ_REL,
                                        __ATOMIC_ACQUIRE)) {
            *message = bit == 1 ? DOCKPERF_MESSAGE_OPERATION_MODE_CHANGED : DOCKPERF_MESSAGE_PERFORMANCE_MODE_CHANGED;
            __atomic_fetch_add(&dockperfMailbox.injected, 1, __ATOMIC_RELAXED);
            return true;
        }
    }
    return false;
}

static bool hookTryPopNotificationMessage(u32 *message)
{
    count(DockPerfHook_TryPopNotificationMessage);
    if (message && take_message(message))
        return true;
    return nnOeTryPopNotificationMessage(message);
}

// It blocks; an added message is seen only when the game calls it again.
static u32 hookPopNotificationMessage(void)
{
    count(DockPerfHook_PopNotificationMessage);
    u32 message;
    if (take_message(&message))
        return message;
    return nnOePopNotificationMessage();
}

static void hookSetOperationModeNotify(bool enabled)
{
    count(DockPerfHook_SetOperationModeNotify);
    __atomic_store_n(&dockperfMailbox.op_notify, enabled ? 1u : 0u, __ATOMIC_RELAXED);
    nnOeSetOperationModeChangedNotificationEnabled(enabled);
}

static void hookSetPerformanceModeNotify(bool enabled)
{
    count(DockPerfHook_SetPerformanceModeNotify);
    __atomic_store_n(&dockperfMailbox.perf_notify, enabled ? 1u : 0u, __ATOMIC_RELAXED);
    nnOeSetPerformanceModeChangedNotificationEnabled(enabled);
}

typedef struct {
    const char *symbol;
    void *original; // the SDK's function, through this module's import; NULL when absent
    void *hook;
} HookEntry;

// Filled at init: taking a weak import's address in a static initializer needs a relocation that
// a module without startup code cannot rely on.
static HookEntry hooks[DockPerfHook_Count];

static void fill_hooks(void)
{
    hooks[DockPerfHook_GetOperationMode] = (HookEntry){ "_ZN2nn2oe16GetOperationModeEv",
                                                        (void *)nnOeGetOperationMode, (void *)hookGetOperationMode };
    hooks[DockPerfHook_GetPerformanceMode] = (HookEntry){ "_ZN2nn2oe18GetPerformanceModeEv",
                                                          (void *)nnOeGetPerformanceMode,
                                                          (void *)hookGetPerformanceMode };
    hooks[DockPerfHook_TryPopNotificationMessage] = (HookEntry){ "_ZN2nn2oe25TryPopNotificationMessageEPj",
                                                                 (void *)nnOeTryPopNotificationMessage,
                                                                 (void *)hookTryPopNotificationMessage };
    hooks[DockPerfHook_PopNotificationMessage] = (HookEntry){ "_ZN2nn2oe22PopNotificationMessageEv",
                                                              (void *)nnOePopNotificationMessage,
                                                              (void *)hookPopNotificationMessage };
    hooks[DockPerfHook_ApmGetPerformanceMode] = (HookEntry){ "_ZN2nn3apm18GetPerformanceModeEv",
                                                             (void *)nnApmGetPerformanceMode,
                                                             (void *)hookApmGetPerformanceMode };
    hooks[DockPerfHook_SetOperationModeNotify] = (HookEntry){
        "_ZN2nn2oe42SetOperationModeChangedNotificationEnabledEb",
        (void *)nnOeSetOperationModeChangedNotificationEnabled, (void *)hookSetOperationModeNotify };
    hooks[DockPerfHook_SetPerformanceModeNotify] = (HookEntry){
        "_ZN2nn2oe44SetPerformanceModeChangedNotificationEnabledEb",
        (void *)nnOeSetPerformanceModeChangedNotificationEnabled, (void *)hookSetPerformanceModeNotify };
}

//----------------------------------------------------------------------------- the game's modules

typedef struct {
    u64 base;      // start of text
    u64 text_end;
    u64 mod0;
} CodeModule;

// The offsets are signed and relative to MOD0: a module may place MOD0 after what it locates.
typedef struct {
    u32 magic;
    s32 dynamic, bss_start, bss_end, eh_start, eh_end, object;
} Mod0;

typedef struct {
    s64 tag;
    u64 value;
} ElfDyn;

typedef struct {
    u64 offset, info;
    s64 addend;
} ElfRela;

typedef struct {
    u32 name;
    u8 info, other;
    u16 section;
    u64 value, size;
} ElfSym;

static bool query(u64 address, MemoryInfo *info)
{
    u32 page;
    return R_SUCCEEDED(svcQueryMemory(info, &page, address));
}

static bool readable(u64 address, u64 size)
{
    MemoryInfo info;
    return query(address, &info) && (info.perm & Perm_R) && address + size <= info.addr + info.size;
}

// The readable bytes from address to the end of its region, 0 when it is not readable.
static u64 readable_span(u64 address)
{
    MemoryInfo info;
    if (!query(address, &info) || !(info.perm & Perm_R))
        return 0;
    return info.addr + info.size - address;
}

// Every module rtld loaded: static code whose first page holds the offset of a MOD0 header.
static int find_modules(CodeModule *out, int max)
{
    int count = 0;
    u64 address = 0;
    MemoryInfo info;
    while (count < max && query(address, &info)) {
        if (info.type == MemType_CodeStatic && info.perm == Perm_Rx) {
            const u32 offset = *(const u32 *)(info.addr + 4);
            const u64 mod0 = info.addr + offset;
            if (offset >= 8 && readable(mod0, sizeof(Mod0)) && ((const Mod0 *)mod0)->magic == 0x30444f4d)
                out[count++] = (CodeModule){ .base = info.addr, .text_end = info.addr + info.size, .mod0 = mod0 };
        }
        const u64 next = info.addr + info.size;
        if (next <= address)
            break;
        address = next;
    }
    return count;
}

static u64 resolve(const CodeModule *module, u64 value)
{
    return value >= module->base ? value : module->base + value;
}

// Main's build ID from its GNU build-id note, in the read-only data after its text.
static void find_build_id(const CodeModule *module, u8 *out)
{
    MemoryInfo info;
    if (!query(module->text_end, &info) || !(info.perm & Perm_R))
        return;
    const u32 *word = (const u32 *)info.addr;
    const u64 words = info.size / 4;
    for (u64 i = 0; i + 4 < words; i++) {
        if (word[i] == 4 && word[i + 1] >= 8 && word[i + 1] <= 32 && word[i + 2] == 3 && word[i + 3] == 0x00554e47) {
            const u32 size = word[i + 1] < DOCKPERF_BUILD_ID_SIZE ? word[i + 1] : DOCKPERF_BUILD_ID_SIZE;
            if (readable((u64)&word[i + 4], size)) {
                memcpy(out, &word[i + 4], size);
                return;
            }
        }
    }
}

typedef struct {
    Service *ro;
    u8 method;
    DockPerfModuleReport report;
} HookContext;

static bool write_slot(HookContext *context, u64 slot, u64 value, int hook)
{
    MemoryInfo info;
    const bool writable = query(slot, &info) && (info.perm & Perm_W);
    const bool direct = context->method == DockPerfHookMethod_Slot ||
                        (context->method == DockPerfHookMethod_Auto && writable);
    if (direct) {
        if (!writable) {
            context->report.last_rc = MAKERESULT(Module_Libnx, LibnxError_BadInput);
            return false;
        }
        __atomic_store_n((u64 *)slot, value, __ATOMIC_RELEASE);
        return true;
    }
    const KaihenCodeWrite write = { .address = slot, .size = sizeof(value) };
    const Result rc = kaihenWriteCode(context->ro, &write, 1, &value, sizeof(value), NULL);
    if (R_FAILED(rc)) {
        context->report.last_rc = rc;
        return false;
    }
    context->report.method_mask |= 1u << hook;
    return true;
}

// A module's symbol and string tables, and how many entries and bytes of them can be read.
typedef struct {
    const ElfSym *symbols;
    u64 symbol_count;
    const char *strings;
    u64 strings_size;
} SymbolTables;

// Whether the string at offset in the string table is symbol, reading only inside the table.
static bool name_is(const SymbolTables *tables, u32 offset, const char *symbol)
{
    const u64 length = strlen(symbol) + 1;
    return offset < tables->strings_size && tables->strings_size - offset >= length &&
           !memcmp(tables->strings + offset, symbol, length);
}

static void hook_relocations(HookContext *context, const CodeModule *module, u64 table, u64 size,
                             const SymbolTables *tables, u32 wanted_mask)
{
    if (!table || !size || !readable(table, size))
        return;
    const ElfRela *rela = (const ElfRela *)table;
    for (u64 i = 0; i < size / sizeof(ElfRela); i++) {
        const u32 type = (u32)rela[i].info;
        const u32 index = (u32)(rela[i].info >> 32);
        if ((type != ELF_JUMP_SLOT && type != ELF_GLOB_DAT) || !index || index >= tables->symbol_count)
            continue;
        // Only imports: a module's references to a function it defines (the SDK's own) stay.
        const ElfSym *symbol = &tables->symbols[index];
        if (symbol->section)
            continue;
        for (int h = 0; h < DockPerfHook_Count; h++) {
            if (!(wanted_mask & (1u << h)) || !name_is(tables, symbol->name, hooks[h].symbol))
                continue;
            context->report.found_mask |= 1u << h;
            if (!hooks[h].original)
                break;
            if (write_slot(context, module->base + rela[i].offset, (u64)hooks[h].hook, h)) {
                context->report.done_mask |= 1u << h;
                context->report.slots++;
            } else
                context->report.failed_mask |= 1u << h;
            break;
        }
    }
}

static void hook_module(HookContext *context, const CodeModule *module, u32 wanted_mask)
{
    const Mod0 *mod0 = (const Mod0 *)module->mod0;
    const ElfDyn *dyn = (const ElfDyn *)(module->mod0 + (s64)mod0->dynamic);
    u64 jmprel = 0, pltrelsz = 0, rela = 0, relasz = 0, symtab = 0, strtab = 0, strsz = 0;
    for (int i = 0; i < 512 && readable((u64)&dyn[i], sizeof(ElfDyn)) && dyn[i].tag; i++) {
        switch (dyn[i].tag) {
            case 23: jmprel = resolve(module, dyn[i].value); break;
            case 2: pltrelsz = dyn[i].value; break;
            case 7: rela = resolve(module, dyn[i].value); break;
            case 8: relasz = dyn[i].value; break;
            case 6: symtab = resolve(module, dyn[i].value); break;
            case 5: strtab = resolve(module, dyn[i].value); break;
            case 10: strsz = dyn[i].value; break;
            default: break;
        }
    }
    if (!symtab || !strtab)
        return;
    // The tables are bounded by their memory regions, and the strings also by DT_STRSZ.
    const u64 strings_span = readable_span(strtab);
    const SymbolTables tables = {
        .symbols = (const ElfSym *)symtab,
        .symbol_count = readable_span(symtab) / sizeof(ElfSym),
        .strings = (const char *)strtab,
        .strings_size = strsz && strsz < strings_span ? strsz : strings_span,
    };
    if (!tables.symbol_count || !tables.strings_size)
        return;
    hook_relocations(context, module, jmprel, pltrelsz, &tables, wanted_mask);
    hook_relocations(context, module, rela, relasz, &tables, wanted_mask);
}

//----------------------------------------------------------------------------- startup

extern char __module_start[] __attribute__((visibility("hidden")));

static Result open_ro(Handle *out)
{
    if (!nnSmInitialize || !nnSmFinalize || !nnSmGetServiceHandle)
        return MAKERESULT(Module_Libnx, LibnxError_NotFound);
    Result rc = nnSmInitialize();
    if (R_FAILED(rc))
        return rc;
    static const char Name[] = "ldr:ro";
    rc = nnSmGetServiceHandle(out, Name, sizeof(Name) - 1);
    nnSmFinalize();
    return rc;
}

static void connect_backend(Service *ro);

__attribute__((visibility("hidden"))) void dockperfHookInit(void)
{
    // kaiHEN's attach: RO holds the game's handle while this session stays open, which is for the
    // rest of the game's life.
    static Service ro;
    Handle session = INVALID_HANDLE;
    bool attached = false;
    if (R_SUCCEEDED(open_ro(&session))) {
        serviceCreate(&ro, session);
        attached = R_SUCCEEDED(kaihenAttachProcess(&ro));
        if (!attached)
            serviceClose(&ro);
    }
    // The rest of attach's work, whether or not RO or the backend answer, as attach does it.
    kaihenStartCpuSampler();
    kaihenFpsInit();
    if (attached)
        connect_backend(&ro);
}

/// Registers with the DockPerf backend and hooks the game's mode queries as it says.
static void connect_backend(Service *ro)
{
    Service hen;
    if (R_FAILED(kaihenOpenHomebrewSession(ro, &hen)))
        return;
    HenPluginName name = { 0 };
    memcpy(name.name, DOCKPERF_PLUGIN_NAME, sizeof(DOCKPERF_PLUGIN_NAME));
    const Result open_rc = henOpenPlugin(&hen, &name, &backend);
    serviceClose(&hen);
    if (R_FAILED(open_rc))
        return;

    if (R_FAILED(svcGetProcessId(&process_id, CUR_PROCESS_HANDLE))) {
        serviceClose(&backend);
        return;
    }
    static CodeModule modules[MAX_CODE_MODULES];
    const int module_count = find_modules(modules, MAX_CODE_MODULES);
    DockPerfModuleRegistration registration = {
        .protocol = DOCKPERF_PROTOCOL_VERSION,
        .module_version = MODULE_VERSION,
        .process_id = process_id,
        .mailbox_address = (u64)&dockperfMailbox,
    };
    // rtld is the lowest module and main the next.
    if (module_count >= 2)
        find_build_id(&modules[1], registration.build_id);
    DockPerfModuleReply reply;
    if (R_FAILED(serviceDispatchInOut(&backend, DockPerfCommand_ModuleRegister, registration, reply)) ||
        reply.protocol != DOCKPERF_PROTOCOL_VERSION) {
        serviceClose(&backend);
        return;
    }
    const DockPerfMailboxCommand initial = {
        .seq = reply.seq, .report_op = reply.report_op, .report_perf = reply.report_perf, .notify = reply.notify,
    };
    memcpy(&dockperfMailbox.command, &initial, sizeof(initial));
    dockperfMailbox.delivered_seq = reply.seq;
    module_flags = reply.flags;

    HookContext context = { .ro = ro, .method = reply.hook_method, .report = { .process_id = process_id,
                                                                                  .kind = DockPerfReport_Hooks } };
    if (reply.mode != DockPerfMode_System && (module_flags & DockPerfModuleFlag_Hook)) {
        fill_hooks();
        const u64 self = (u64)__module_start;
        u32 wanted = (1u << DockPerfHook_Count) - 1;
        for (int i = 0; i < module_count; i++) {
            if (modules[i].base == self)
                continue;
            context.report.modules++;
            hook_module(&context, &modules[i], wanted);
        }
    }
    serviceDispatchIn(&backend, DockPerfCommand_ModuleReport, context.report);
    if (!(module_flags & DockPerfModuleFlag_Poll) || !(context.report.done_mask))
        serviceClose(&backend);
}
