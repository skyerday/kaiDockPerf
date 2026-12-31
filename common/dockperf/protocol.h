// DockPerf's shared definitions: the backend plugin's IPC commands, the in-game module's
// mailbox, and the structures both carry. Every structure is little-endian with explicit
// padding, and fits the plugin service's 64-byte request and reply.
#pragma once

#include <stdint.h>

#define DOCKPERF_PLUGIN_NAME "dockperf"
// 2: the module comes from the plugin's own folder (kaiHEN 1.0.0's henAddGameModules). The backend
// refuses a version 1 module, one that an older DockPerf left as kaiHEN's bin/attach/subsdk: it then
// only attaches the game, and does not hook it beside the current module.
#define DOCKPERF_PROTOCOL_VERSION 2
// The plugin's folder, as kaiHEN names it: games get its core.nso, the in-game module, while the
// backend runs (henAddGameModules).
#define DOCKPERF_MODULE_FOLDER "/kaihen/plugins/" DOCKPERF_PLUGIN_NAME
// The game that starts Kaihen (Civilization VII, for CivSwitchFS): DockPerf's module crashed it there
// once, so exceptions.txt always keeps the module out of it.
#define DOCKPERF_LAUNCHER_ID UINT64_C(0x0100C3601518C000)
#define DOCKPERF_LAUNCHER_NOTE "Civilization VII (starts Kaihen)"
#define DOCKPERF_MAILBOX_MAGIC 0x46504b44u // "DKPF"
#define DOCKPERF_BUILD_ID_SIZE 16

// The values nn::oe reports, and the one that means "report the real value".
#define DOCKPERF_REPORT_PASSTHROUGH 0xFF
#define DOCKPERF_OP_HANDHELD 0
#define DOCKPERF_OP_CONSOLE 1
#define DOCKPERF_PERF_NORMAL 0
#define DOCKPERF_PERF_BOOST 1

// nn::oe notification messages the module adds when the reported mode changes.
#define DOCKPERF_MESSAGE_OPERATION_MODE_CHANGED 30
#define DOCKPERF_MESSAGE_PERFORMANCE_MODE_CHANGED 31

typedef enum {
    DockPerfCommand_GetVersion = 0,
    DockPerfCommand_GetStatus = 1,
    DockPerfCommand_GetProfile = 2,
    DockPerfCommand_SetProfile = 3,
    DockPerfCommand_DeleteProfile = 4,
    DockPerfCommand_GetProfileAt = 5,
    DockPerfCommand_GetGlobal = 6,
    DockPerfCommand_SetGlobal = 7,
    DockPerfCommand_GetClockRange = 8,
    DockPerfCommand_GetLogInfo = 9,
    DockPerfCommand_ModuleRegister = 32,
    DockPerfCommand_ModuleReport = 33,
} DockPerfCommand;

typedef enum { DockPerfMode_System = 0, DockPerfMode_Docked = 1, DockPerfMode_Handheld = 2 } DockPerfMode;

typedef enum {
    DockPerfKey_Default = 0,
    DockPerfKey_Build = 1,   // key holds the first 16 bytes of main's build ID
    DockPerfKey_Program = 2, // key holds the program ID in its first 8 bytes
} DockPerfKeyKind;

// Which fields an exception section sets; the others come from [default].
enum {
    DockPerfField_Mode = 1u << 0,
    DockPerfField_Notify = 1u << 1,
    DockPerfField_Cpu = 1u << 2,
    DockPerfField_Gpu = 1u << 3,
    DockPerfField_Mem = 1u << 4,
    DockPerfField_All = 0x1f,
};

typedef struct {
    uint8_t kind; // DockPerfKeyKind
    uint8_t reserved[7];
    uint8_t key[DOCKPERF_BUILD_ID_SIZE];
} DockPerfKey;

typedef struct {
    DockPerfKey key;
    uint32_t set_mask; // DockPerfField_*; [default] always sets every field
    uint8_t mode;      // DockPerfMode
    uint8_t notify;
    uint8_t reserved[2];
    uint32_t cpu_hz, gpu_hz, mem_hz; // 0 = the system's rate
} DockPerfProfile;

typedef struct {
    uint8_t enabled, log, reserved[2];
    uint32_t interval_ms;
    uint32_t soc_limit_c, soc_resume_c;
} DockPerfGlobal;

enum {
    DockPerfStatus_Running = 1u << 0,
    DockPerfStatus_Focus = 1u << 1,
    DockPerfStatus_Plugged = 1u << 2,
    DockPerfStatus_RealDocked = 1u << 3,
    DockPerfStatus_Holding = 1u << 4,
    DockPerfStatus_Hot = 1u << 5,
    DockPerfStatus_Failed = 1u << 6,
    DockPerfStatus_Module = 1u << 7,
    // Since backend version 4 (DockPerf 0.6.0), with game_op and game_perf below.
    DockPerfStatus_RealKnown = 1u << 8,  // APM answered: RealDocked means something
    DockPerfStatus_Enabled = 1u << 9,    // [global] enabled
    DockPerfStatus_HooksTried = 1u << 10, // the module looked for the mode queries at launch
    DockPerfStatus_Hooked = 1u << 11,    // and answers at least one of them
};

typedef struct {
    uint64_t program_id;
    uint8_t build_id[DOCKPERF_BUILD_ID_SIZE];
    uint32_t cpu_hz, gpu_hz, mem_hz;
    int32_t soc_mc;   // INT32_MIN when unknown
    uint32_t flags;   // DockPerfStatus_*
    uint8_t report_op, report_perf;
    uint8_t mode;     // the profile's DockPerfMode
    uint8_t source;   // DockPerfKeyKind the profile came from
    uint32_t modules_rc; // adding DOCKPERF_MODULE_FOLDER to games: 0 when kaiHEN took it,
                         // LibnxError_IoError when exceptions.txt cannot be read or written
    // What the module tells the game now: report_op and report_perf are what the backend wants, and
    // reach the game later or not at all. PASSTHROUGH when it answers nothing.
    uint8_t game_op, game_perf;
    uint8_t reserved[2];
} DockPerfStatus;

typedef struct {
    uint32_t list_type; // PcvClockRatesListType, 0 when unknown
    uint32_t min_hz, max_hz;
    uint32_t cap_hz;    // the highest rate DockPerf accepts for this clock
} DockPerfClockRange;

typedef struct {
    uint64_t sd_size;
    uint32_t enabled;
    uint32_t lost;
} DockPerfLogInfo;

typedef struct {
    uint32_t protocol;
    uint32_t module_version;
    uint64_t process_id;
    uint64_t mailbox_address;
    uint8_t build_id[DOCKPERF_BUILD_ID_SIZE]; // zero when the module did not find one
} DockPerfModuleRegistration;

typedef struct {
    uint32_t protocol;
    uint32_t seq;         // the command's seq, so the module does not take its first write for a change
    uint8_t mode;         // the profile's DockPerfMode; System means install no hooks
    uint8_t report_op, report_perf;
    uint8_t notify;
} DockPerfModuleReply;

// What the module found while installing hooks.
typedef struct {
    uint64_t process_id;
    uint32_t modules;     // code modules found
    uint32_t found_mask;  // hooks whose import some module has
    uint32_t done_mask;   // hooks installed
    uint32_t failed_mask; // hooks whose write failed
    uint32_t method_mask; // bit per hook: 1 when written through kaihenWriteCode
    uint32_t last_rc;     // last failure
    uint32_t slots;       // import slots rewritten
    uint32_t reserved;
} DockPerfModuleReport;

// The hooks, as bits of the masks above.
enum {
    DockPerfHook_GetOperationMode = 0,
    DockPerfHook_GetPerformanceMode,
    DockPerfHook_TryPopNotificationMessage,
    DockPerfHook_PopNotificationMessage,
    DockPerfHook_ApmGetPerformanceMode,
    DockPerfHook_SetOperationModeNotify,
    DockPerfHook_SetPerformanceModeNotify,
    DockPerfHook_Count,
};

// The hooks that answer which mode the console is in.
#define DOCKPERF_MODE_HOOKS                                                                        \
    ((1u << DockPerfHook_GetOperationMode) | (1u << DockPerfHook_GetPerformanceMode) |             \
     (1u << DockPerfHook_ApmGetPerformanceMode))

// The mailbox in the module's data. The backend writes `command` through ro:dmnt; the module writes
// the telemetry, which the backend reads.
typedef struct {
    uint32_t seq;       // raised by the backend after each change
    uint8_t report_op;  // DOCKPERF_REPORT_PASSTHROUGH or the value to report
    uint8_t report_perf;
    uint8_t notify;     // add messages 30 and 31 when seq changes
    uint8_t reserved;
} DockPerfMailboxCommand;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t size;
    DockPerfMailboxCommand command; // offset 8, 8 bytes, written whole
    // Module to backend.
    uint32_t calls[DockPerfHook_Count];
    int32_t real_op, real_perf;    // the last values the system reported, -1 before any
    uint32_t delivered_seq;        // the last seq whose messages were handed to the game
    uint32_t injected;             // messages added
    uint32_t op_notify, perf_notify; // last Set*ChangedNotificationEnabled argument, 0xFF unset
} DockPerfMailbox;

#define DOCKPERF_MAILBOX_COMMAND_OFFSET 8

#ifdef __cplusplus
static_assert(sizeof(DockPerfProfile) == 44, "profile layout");
static_assert(sizeof(DockPerfStatus) == 56, "status layout");
static_assert(sizeof(DockPerfModuleRegistration) <= 64, "registration layout");
static_assert(sizeof(DockPerfModuleReport) <= 64, "report layout");
#else
_Static_assert(sizeof(DockPerfProfile) == 44, "profile layout");
_Static_assert(sizeof(DockPerfStatus) == 56, "status layout");
_Static_assert(sizeof(DockPerfModuleRegistration) <= 64, "registration layout");
_Static_assert(sizeof(DockPerfModuleReport) <= 64, "report layout");
_Static_assert(sizeof(DockPerfMailboxCommand) == 8, "mailbox command layout");
#endif
