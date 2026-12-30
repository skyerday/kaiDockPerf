// DockPerf's backend: a resident Kaihen plugin. It reads power, focus, temperature and clocks
// each sample, holds the profile's clocks in plugged handheld play, tells the in-game module what
// mode to report, keeps dockperf.ini and the log, and serves the frontend and the module over IPC.
//
// Every alternative the tests may need is chosen from dockperf.ini, and a failed service call is
// logged and retried, never fatal. kaiHEN can stop or restart the plugin while the console runs (a
// user's action, or a HEN reload): the plugin accepts HEN's request to exit, gives the clocks back,
// sets the game's module to report the real mode and returns from main (exit_plugin).
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <switch.h>
#include <kaihen.h>
#include <kaihen/plugin.h>

#include "config.h"
#include "hold.h"
#include "logsink.h"
#include "policy.h"
#include "seen.h"

#define BACKEND_VERSION 1
#define CONFIG_PATH "sdmc:/kaihen/config/dockperf.ini"
#define SEEN_PATH "sdmc:/kaihen/config/dockperf-seen.ini"
#define LEGACY_CONFIG_PATH "sdmc:/kaihen/config/sb-clockdiag.ini"
#define LEGACY_PLUGIN_PATH "sdmc:/kaihen/plugins/sb-clockdiag.nso"
// kaiHEN 94ad64a5+ moves a plugin's .nso into a folder of its name at boot.
#define LEGACY_PLUGIN_FOLDER_PATH "sdmc:/kaihen/plugins/sb-clockdiag/sb-clockdiag.nso"
#define LOG_PATH "sdmc:/kaihen/logs/dockperf.log"
#define NO_APPLICATION_RESULT 0x20f
#define HEARTBEAT_MS 60000u
#define MAX_MODULES 16

enum { FocusWindow = 64 };

u32 __nx_applet_type = AppletType_None;
// svcSetHeapSize takes only multiples of 2 MiB; any other size aborts the plugin before main, so it
// never registers mig:usr and Kaihen's bootstrap waits for it until the launch times out.
#define HEAP_SIZE 0x200000
_Static_assert(HEAP_SIZE % 0x200000 == 0, "the heap size must be a multiple of 2 MiB");
size_t __nx_heap_size = HEAP_SIZE;

void __appInit(void) {}
void __appExit(void) {}

static const Result ResultBadInput = MAKERESULT(Module_Libnx, LibnxError_BadInput);
static const Result ResultNotFound = MAKERESULT(Module_Libnx, LibnxError_NotFound);
static const Result ResultIo = MAKERESULT(Module_Libnx, LibnxError_IoError);

typedef struct {
    Result result;
    bool open;
} Connection;

typedef struct {
    Connection firmware, pmdmnt, pdm, psm, apm, clocks, ts, soc_sensor, ldr, ro;
    TsSession soc_session;
    Service ro_service;
    ClkrstSession clock_session[ClockCount];
    Connection clock[ClockCount];
} Services;

// One launch of a game, as the main loop and the IPC handler both see it.
typedef struct {
    u64 pid;
    u64 program_id;
    u8 build_id[DOCKPERF_BUILD_ID_SIZE]; // from ldr:dmnt
    u8 module_build_id[DOCKPERF_BUILD_ID_SIZE];
    Result ldr_rc;
    bool identified;   // ldr:dmnt answered
    bool registered;   // the module registered
    u64 mailbox;
    u32 module_version;
    ReportState report;
    DockPerfMailboxCommand command; // what the module should report now
    bool report_pending;            // the module sent a report the log has not shown
    DockPerfModuleReport module_report;
    bool registration_logged;
} Launch;

// State shared by the main loop and the IPC worker thread.
typedef struct {
    Mutex lock;
    Config config;
    DockPerfStatus status;
    RateTable rates[ClockCount];
    Launch launch;
    // The last sample's inputs, for the module's decision at launch.
    bool plugged, real_known, real_docked, hot;
    LogSink *sink;
    Services *services;
} Shared;

static Shared shared;

//----------------------------------------------------------------------------- services

static void connect_service(Connection *connection, Result (*initialize)(void), const char *name, FILE *log,
                            u64 elapsed_ms)
{
    if (connection->open)
        return;
    const Result rc = initialize();
    if (!elapsed_ms || rc != connection->result)
        fprintf(log, "t_ms=%" PRIu64 " service=%s rc=0x%08" PRIx32 "\n", (uint64_t)elapsed_ms, name,
                (uint32_t)rc);
    connection->result = rc;
    connection->open = R_SUCCEEDED(rc);
}

static Result initialize_firmware(void)
{
    Result rc = setsysInitialize();
    if (R_SUCCEEDED(rc)) {
        SetSysFirmwareVersion firmware;
        rc = setsysGetFirmwareVersion(&firmware);
        setsysExit();
        if (R_SUCCEEDED(rc))
            hosversionSet(MAKEHOSVERSION(firmware.major, firmware.minor, firmware.micro));
    }
    return rc;
}

static Result initialize_ro(void)
{
    return kaihenOpenProcessMemoryService(&shared.services->ro_service);
}

static void disconnect_services(Services *services)
{
    for (int i = 0; i < ClockCount; i++) {
        if (services->clock[i].open)
            clkrstCloseSession(&services->clock_session[i]);
        services->clock[i].open = false;
    }
    if (services->soc_sensor.open)
        tsSessionClose(&services->soc_session);
    if (services->ts.open)
        tsExit();
    if (services->clocks.open)
        clkrstExit();
    if (services->ro.open)
        serviceClose(&services->ro_service);
    if (services->ldr.open)
        ldrDmntExit();
    if (services->apm.open)
        apmExit();
    if (services->psm.open)
        psmExit();
    if (services->pdm.open)
        pdmqryExit();
    if (services->pmdmnt.open)
        pmdmntExit();
    services->soc_sensor.open = services->ts.open = services->clocks.open = services->ro.open = false;
    services->ldr.open = services->apm.open = services->psm.open = services->pdm.open = false;
    services->pmdmnt.open = false;
}

static const PcvModuleId clock_modules[ClockCount] = { PcvModuleId_CpuBus, PcvModuleId_GPU, PcvModuleId_EMC };

static void connect_clocks(Services *services)
{
    for (int i = 0; i < ClockCount; i++) {
        if (!services->clocks.open) {
            services->clock[i].result = services->clocks.result;
            continue;
        }
        if (!services->clock[i].open) {
            const Result rc = clkrstOpenSession(&services->clock_session[i], clock_modules[i], 3);
            services->clock[i] = (Connection){ .result = rc, .open = R_SUCCEEDED(rc) };
        }
    }
}

static uint32_t clock_get(void *context, int clock, uint32_t *hz)
{
    Services *services = context;
    if (!services->clock[clock].open)
        return services->clock[clock].result ? services->clock[clock].result : ResultNotFound;
    return clkrstGetClockRate(&services->clock_session[clock], hz);
}

static uint32_t clock_set(void *context, int clock, uint32_t hz)
{
    Services *services = context;
    if (!services->clock[clock].open)
        return services->clock[clock].result ? services->clock[clock].result : ResultNotFound;
    return clkrstSetClockRate(&services->clock_session[clock], hz);
}

static void log_rates(FILE *log, Services *services, int clock, RateTable *last, u64 elapsed_ms)
{
    if (!services->clock[clock].open)
        return;
    RateTable rates = { 0 };
    PcvClockRatesListType type = 0;
    s32 count = 0;
    rates.result = clkrstGetPossibleClockRates(&services->clock_session[clock], rates.hz, MaxRates, &type,
                                               &count);
    rates.type = (int)type;
    rates.count = R_FAILED(rates.result) || count < 0 ? 0 : count;
    const s32 shown = rates.count > MaxRates ? MaxRates : rates.count;
    if (!last->valid || rates.result != last->result || rates.type != last->type || rates.count != last->count ||
        memcmp(rates.hz, last->hz, (size_t)shown * sizeof(rates.hz[0]))) {
        fprintf(log, "t_ms=%" PRIu64 " rates=%s rc=0x%08" PRIx32 " list_type=%d count=%" PRId32 " hz=",
                (uint64_t)elapsed_ms, clock_names[clock], rates.result, rates.type, rates.count);
        for (s32 i = 0; i < shown; i++)
            fprintf(log, "%s%" PRIu32, i ? "," : "", rates.hz[i]);
        fputc('\n', log);
        rates.valid = true;
        *last = rates;
    }
}

//----------------------------------------------------------------------------- sampling

static const char *focus_hint(int event_type)
{
    switch (event_type) {
        case PdmAppletEventType_InFocus: return "in_focus";
        case PdmAppletEventType_OutOfFocus:
        case PdmAppletEventType_OutOfFocus4: return "out_of_focus";
        case PdmAppletEventType_Launch: return "launch";
        case PdmAppletEventType_Exit:
        case PdmAppletEventType_Exit5:
        case PdmAppletEventType_Exit6: return "exit";
        default: return "unknown";
    }
}

// The application's last focus event says whether it is in front. Another application or applet
// coming into focus after it (HOME Menu, an applet) means it is not.
static bool read_focus(FILE *log, const Services *services, u64 program_id)
{
    static PdmPlayEvent events[FocusWindow];
    s32 total = 0, first = 0, last = 0, count = 0;
    Result rc = services->pdm.result;
    if (services->pdm.open)
        rc = pdmqryGetAvailablePlayEventRange(&total, &first, &last);
    if (R_SUCCEEDED(rc) && total > 0 && first >= 0 && last >= first) {
        s32 from = last - (FocusWindow - 1);
        if (from < first)
            from = first;
        rc = pdmqryQueryPlayEvent(from, events, FocusWindow, &count);
        if (R_FAILED(rc) || count < 0 || count > FocusWindow)
            count = 0;
    }
    if (R_FAILED(rc))
        fprintf(log, " pdm_rc=0x%08" PRIx32, (uint32_t)rc);
    int applet_event = -1;
    bool focus = false;
    for (s32 i = 0; i < count; i++) {
        const PdmPlayEvent *event = &events[i];
        if (event->play_event_type != PdmPlayEventType_Applet)
            continue;
        const u32 *id = event->event_data.applet.program_id;
        const u64 program = ((u64)id[0] << 32) | id[1];
        const u8 applet = event->event_data.applet.applet_id;
        const u8 kind = event->event_data.applet.event_type;
        if (program_id && program == program_id && applet == AppletId_application) {
            applet_event = kind;
            focus = kind == PdmAppletEventType_InFocus;
        } else if (applet != AppletId_OverlayApplet && kind == PdmAppletEventType_InFocus) {
            focus = false;
        }
    }
    fprintf(log, " focus=%s", program_id ? focus_hint(applet_event) : "none");
    return focus;
}

static bool read_power(FILE *log, const Connection *psm)
{
    PsmChargerType charger;
    bool enough;
    if (!psm->open) {
        fputs(" supply=unknown", log);
        return false;
    }
    const Result charger_rc = psmGetChargerType(&charger);
    const Result enough_rc = psmIsEnoughPowerSupplied(&enough);
    if (R_FAILED(charger_rc) || R_FAILED(enough_rc)) {
        fprintf(log, " charger_rc=0x%08" PRIx32 " enough_rc=0x%08" PRIx32, (uint32_t)charger_rc,
                (uint32_t)enough_rc);
        return false;
    }
    fprintf(log, " charger=%u enough=%d", (unsigned)charger, enough);
    return charger == PsmChargerType_EnoughPower && enough;
}

static s32 read_temperature(FILE *log, Services *services, u64 elapsed_ms)
{
    connect_service(&services->ts, tsInitialize, "ts", log, elapsed_ms);
    if (services->ts.open && !services->soc_sensor.open) {
        const Result rc = tsOpenSession(&services->soc_session, TsDeviceCode_LocationExternal);
        services->soc_sensor = (Connection){ .result = rc, .open = R_SUCCEEDED(rc) };
    }
    float celsius = 0.0f;
    Result rc = services->ts.open ? services->soc_sensor.result : services->ts.result;
    if (services->soc_sensor.open)
        rc = tsSessionGetTemperature(&services->soc_session, &celsius);
    if (R_FAILED(rc)) {
        fprintf(log, " soc_temp_rc=0x%08" PRIx32, (uint32_t)rc);
        return INT32_MIN;
    }
    const double milli = (double)celsius * 1000;
    if (!(milli > INT32_MIN && milli <= INT32_MAX))
        return INT32_MIN;
    fprintf(log, " soc_temp_mc=%" PRId32, (int32_t)milli);
    return (s32)milli;
}

static void format_id(char *out, const u8 *id, size_t bytes)
{
    for (size_t i = 0; i < bytes; i++)
        sprintf(out + i * 2, "%02X", id[i]);
}

// Main's build ID from Loader: rtld is the first module and main the second, as dmnt:cht finds it.
static void identify(FILE *log, Services *services, Launch *launch, u64 elapsed_ms)
{
    LoaderModuleInfo modules[MAX_MODULES];
    s32 count = 0;
    Result rc = services->ldr.open ? ldrDmntGetProcessModuleInfo(launch->pid, modules, MAX_MODULES, &count)
                                   : services->ldr.result;
    launch->ldr_rc = rc;
    fprintf(log, "t_ms=%" PRIu64 " launch pid=%" PRIu64 " program=%016" PRIX64 " ldr_rc=0x%08" PRIx32,
            (uint64_t)elapsed_ms, (uint64_t)launch->pid, (uint64_t)launch->program_id, (uint32_t)rc);
    if (R_SUCCEEDED(rc) && count > 0) {
        if (count > MAX_MODULES)
            count = MAX_MODULES;
        fprintf(log, " modules=%" PRId32, (int32_t)count);
        for (s32 i = 0; i < count; i++) {
            char id[DOCKPERF_BUILD_ID_SIZE * 2 + 1];
            format_id(id, modules[i].build_id, DOCKPERF_BUILD_ID_SIZE);
            fprintf(log, " m%" PRId32 "=%s@%010" PRIx64 "+%" PRIx64, (int32_t)i, id,
                    (uint64_t)modules[i].base_address, (uint64_t)modules[i].size);
        }
        memcpy(launch->build_id, modules[count >= 2 ? 1 : 0].build_id, DOCKPERF_BUILD_ID_SIZE);
        launch->identified = true;
        char id[DOCKPERF_BUILD_ID_SIZE * 2 + 1];
        format_id(id, launch->build_id, DOCKPERF_BUILD_ID_SIZE);
        fprintf(log, " build_id=%s", id);
    }
    fputc('\n', log);
}

// The build ID the profile is looked up by: Loader's, or the module's with [test] identify = module.
static const u8 *launch_build_id(const Launch *launch, const TestConfig *test)
{
    static const u8 zero[DOCKPERF_BUILD_ID_SIZE];
    const bool module_known = memcmp(launch->module_build_id, zero, sizeof(zero)) != 0;
    if (test->identify_module)
        return module_known ? launch->module_build_id : NULL;
    if (launch->identified)
        return launch->build_id;
    return module_known ? launch->module_build_id : NULL;
}

static bool command_equal(const DockPerfMailboxCommand *a, const DockPerfMailboxCommand *b)
{
    return a->report_op == b->report_op && a->report_perf == b->report_perf && a->notify == b->notify;
}

// Called with the lock held: sets the command the module should apply, raising seq on a change.
static bool set_command(Launch *launch, u8 op, u8 perf, u8 notify)
{
    const DockPerfMailboxCommand next = { .seq = launch->command.seq, .report_op = op, .report_perf = perf,
                                          .notify = notify };
    if (command_equal(&next, &launch->command) && launch->command.seq)
        return false;
    launch->command = next;
    launch->command.seq++;
    return true;
}

//----------------------------------------------------------------------------- IPC

static u32 module_flags(const TestConfig *test, const DockPerfProfile *profile)
{
    u32 flags = 0;
    if (test->hook != HookNone)
        flags |= DockPerfModuleFlag_Hook;
    if (test->hook == HookSpoof)
        flags |= DockPerfModuleFlag_Spoof;
    if (test->spoof_op)
        flags |= DockPerfModuleFlag_SpoofOp;
    if (test->spoof_perf)
        flags |= DockPerfModuleFlag_SpoofPerf;
    if (test->inject && profile->notify)
        flags |= DockPerfModuleFlag_Inject;
    if (test->poll)
        flags |= DockPerfModuleFlag_Poll;
    if (test->identify_module)
        flags |= DockPerfModuleFlag_SendBuildId;
    return flags;
}

// The lock is held. A new launch seen first by the handler or the loop starts clean.
static void begin_launch(Launch *launch, u64 pid)
{
    if (launch->pid == pid)
        return;
    *launch = (Launch){ .pid = pid };
}

static Result handle_register(const void *input, size_t input_size, void *output, size_t *output_size)
{
    DockPerfModuleRegistration request;
    if (input_size < sizeof(request))
        return ResultBadInput;
    memcpy(&request, input, sizeof(request));
    if (request.protocol != DOCKPERF_PROTOCOL_VERSION || !request.process_id)
        return ResultBadInput;

    // Loader's view of the game, before taking the lock: it is another IPC call.
    LoaderModuleInfo modules[MAX_MODULES];
    s32 count = 0;
    Result ldr_rc = ResultNotFound;
    if (shared.services->ldr.open)
        ldr_rc = ldrDmntGetProcessModuleInfo(request.process_id, modules, MAX_MODULES, &count);
    u64 program_id = 0;
    if (shared.services->pmdmnt.open && R_FAILED(pmdmntGetProgramId(&program_id, request.process_id)))
        program_id = 0;

    mutexLock(&shared.lock);
    Launch *launch = &shared.launch;
    begin_launch(launch, request.process_id);
    launch->registered = true;
    launch->mailbox = request.mailbox_address;
    launch->module_version = request.module_version;
    memcpy(launch->module_build_id, request.build_id, DOCKPERF_BUILD_ID_SIZE);
    if (R_SUCCEEDED(ldr_rc) && count > 0 && !launch->identified) {
        memcpy(launch->build_id, modules[count >= 2 ? 1 : 0].build_id, DOCKPERF_BUILD_ID_SIZE);
        launch->identified = true;
        launch->ldr_rc = ldr_rc;
    }
    launch->program_id = program_id;

    const Config *config = &shared.config;
    DockPerfProfile profile;
    u8 source;
    config_resolve(config, launch_build_id(launch, &config->test), program_id, &profile, &source);
    const ReportInput report = {
        .enabled = config->global.enabled, .profile = &profile, .test = &config->test,
        .plugged = shared.plugged, .real_known = shared.real_known, .real_docked = shared.real_docked,
        .hot = shared.hot, .registering = true,
    };
    u8 op, perf;
    policy_report(&launch->report, &report, &op, &perf);
    set_command(launch, op, perf, profile.notify && config->test.inject);

    DockPerfModuleReply reply = {
        .protocol = DOCKPERF_PROTOCOL_VERSION,
        .flags = config->global.enabled ? module_flags(&config->test, &profile) : 0,
        .hook_method = config->test.hook_method,
        .mode = config->global.enabled ? profile.mode : DockPerfMode_System,
        .report_op = op, .report_perf = perf,
        .notify = launch->command.notify,
        .seq = launch->command.seq,
    };
    // A forced report needs hooks even for a system profile.
    if (config->global.enabled && config->test.force != ForceNone && reply.mode == DockPerfMode_System)
        reply.mode = config->test.force == ForceDocked ? DockPerfMode_Docked : DockPerfMode_Handheld;
    mutexUnlock(&shared.lock);
    memcpy(output, &reply, sizeof(reply));
    *output_size = sizeof(reply);
    return 0;
}

static Result handle_command(u32 command, const void *input, size_t input_size, void *output,
                             size_t *output_size, void *context)
{
    (void)context;
    Result rc = 0;
    switch (command) {
        case DockPerfCommand_GetVersion: {
            const u32 reply[2] = { DOCKPERF_PROTOCOL_VERSION, BACKEND_VERSION };
            memcpy(output, reply, sizeof(reply));
            *output_size = sizeof(reply);
            return 0;
        }
        case DockPerfCommand_GetStatus:
            mutexLock(&shared.lock);
            memcpy(output, &shared.status, sizeof(shared.status));
            mutexUnlock(&shared.lock);
            *output_size = sizeof(shared.status);
            return 0;
        case DockPerfCommand_GetProfile: {
            DockPerfKey key;
            if (input_size < sizeof(key))
                return ResultBadInput;
            memcpy(&key, input, sizeof(key));
            mutexLock(&shared.lock);
            const int index = key.kind == DockPerfKey_Default ? -2 : config_find(&shared.config, &key);
            if (index == -1)
                rc = ResultNotFound;
            else {
                const DockPerfProfile *profile = index == -2 ? &shared.config.defaults
                                                             : &shared.config.exceptions[index];
                memcpy(output, profile, sizeof(*profile));
                *output_size = sizeof(*profile);
            }
            mutexUnlock(&shared.lock);
            return rc;
        }
        case DockPerfCommand_GetProfileAt: {
            u32 index;
            if (input_size < sizeof(index))
                return ResultBadInput;
            memcpy(&index, input, sizeof(index));
            mutexLock(&shared.lock);
            if (index >= shared.config.exception_count)
                rc = ResultNotFound;
            else {
                memcpy(output, &shared.config.exceptions[index].key, sizeof(DockPerfKey));
                *output_size = sizeof(DockPerfKey);
            }
            mutexUnlock(&shared.lock);
            return rc;
        }
        case DockPerfCommand_SetProfile:
        case DockPerfCommand_DeleteProfile:
        case DockPerfCommand_SetGlobal: {
            mutexLock(&shared.lock);
            Config next = shared.config;
            bool ok;
            if (command == DockPerfCommand_SetProfile) {
                DockPerfProfile profile;
                ok = input_size >= sizeof(profile);
                if (ok) {
                    memcpy(&profile, input, sizeof(profile));
                    ok = config_set_profile(&next, &profile);
                }
            } else if (command == DockPerfCommand_DeleteProfile) {
                DockPerfKey key;
                ok = input_size >= sizeof(key);
                if (ok) {
                    memcpy(&key, input, sizeof(key));
                    ok = config_delete_profile(&next, &key);
                }
            } else {
                ok = input_size >= sizeof(DockPerfGlobal);
                if (ok) {
                    memcpy(&next.global, input, sizeof(DockPerfGlobal));
                    ok = config_global_valid(&next.global);
                }
            }
            if (!ok)
                rc = command == DockPerfCommand_DeleteProfile ? ResultNotFound : ResultBadInput;
            else if (!config_save(CONFIG_PATH, &next))
                rc = ResultIo;
            else
                shared.config = next;
            mutexUnlock(&shared.lock);
            *output_size = 0;
            return rc;
        }
        case DockPerfCommand_GetGlobal:
            mutexLock(&shared.lock);
            memcpy(output, &shared.config.global, sizeof(DockPerfGlobal));
            mutexUnlock(&shared.lock);
            *output_size = sizeof(DockPerfGlobal);
            return 0;
        case DockPerfCommand_GetClockRange: {
            u32 clock;
            if (input_size < sizeof(clock))
                return ResultBadInput;
            memcpy(&clock, input, sizeof(clock));
            if (clock >= ClockCount)
                return ResultBadInput;
            static const u32 caps[ClockCount] = { CPU_MAX_HZ, GPU_MAX_HZ, MEM_MAX_HZ };
            DockPerfClockRange range = { .cap_hz = caps[clock] };
            mutexLock(&shared.lock);
            const RateTable *rates = &shared.rates[clock];
            if (rates->valid && !rates->result && rates->count > 0) {
                range.list_type = (u32)rates->type;
                const s32 shown = rates->count > MaxRates ? MaxRates : rates->count;
                range.min_hz = rates->hz[0];
                range.max_hz = rates->type == RatesRange && shown >= 2 ? rates->hz[1] : rates->hz[shown - 1];
            }
            mutexUnlock(&shared.lock);
            memcpy(output, &range, sizeof(range));
            *output_size = sizeof(range);
            return 0;
        }
        case DockPerfCommand_GetLogInfo: {
            mutexLock(&shared.lock);
            const DockPerfLogInfo info = {
                .sd_size = (u64)shared.sink->sd_size, .enabled = shared.config.global.log,
                .lost = shared.sink->lost,
            };
            mutexUnlock(&shared.lock);
            memcpy(output, &info, sizeof(info));
            *output_size = sizeof(info);
            return 0;
        }
        case DockPerfCommand_ModuleRegister:
            return handle_register(input, input_size, output, output_size);
        case DockPerfCommand_ModuleReport: {
            DockPerfModuleReport report;
            if (input_size < sizeof(report))
                return ResultBadInput;
            memcpy(&report, input, sizeof(report));
            mutexLock(&shared.lock);
            if (report.process_id == shared.launch.pid) {
                shared.launch.module_report = report;
                shared.launch.report_pending = true;
            } else
                rc = ResultNotFound;
            mutexUnlock(&shared.lock);
            *output_size = 0;
            return rc;
        }
        case DockPerfCommand_ModulePoll: {
            u64 pid;
            if (input_size < sizeof(pid))
                return ResultBadInput;
            memcpy(&pid, input, sizeof(pid));
            mutexLock(&shared.lock);
            if (pid != shared.launch.pid)
                rc = ResultNotFound;
            else {
                memcpy(output, &shared.launch.command, sizeof(DockPerfMailboxCommand));
                *output_size = sizeof(DockPerfMailboxCommand);
            }
            mutexUnlock(&shared.lock);
            return rc;
        }
        default:
            return ResultBadInput;
    }
}

//----------------------------------------------------------------------------- the module's mailbox

typedef struct {
    Handle process;
    u64 pid;
    Result process_rc;
    u32 written_seq;
    Result write_rc;
    DockPerfMailbox last; // the telemetry last logged
    bool last_valid;
    Result read_rc;
} MailboxLink;

static void mailbox_close(MailboxLink *link)
{
    if (link->process != INVALID_HANDLE)
        svcCloseHandle(link->process);
    *link = (MailboxLink){ .process = INVALID_HANDLE };
}

// Writes the command when it changed and reads the telemetry. Returns true when something belongs
// in the log, which it writes to line.
static bool mailbox_sync(FILE *line, Services *services, MailboxLink *link, const Launch *launch, bool poll)
{
    bool event = false;
    if (link->pid != launch->pid) {
        mailbox_close(link);
        link->pid = launch->pid;
    }
    if (!launch->registered || !launch->mailbox || !services->ro.open)
        return false;
    if (link->process == INVALID_HANDLE) {
        const Result rc = kaihenGetApplicationProcess(&services->ro_service, launch->pid, &link->process);
        const bool news = rc != link->process_rc;
        link->process_rc = rc;
        if (R_FAILED(rc)) {
            link->process = INVALID_HANDLE;
            if (news)
                fprintf(line, " mailbox_process_rc=0x%08" PRIx32, (uint32_t)rc);
            return news;
        }
    }
    if (!poll && link->written_seq != launch->command.seq) {
        const Result rc = kaihenWriteApplicationMemory(&services->ro_service, link->process,
                                                       launch->mailbox + DOCKPERF_MAILBOX_COMMAND_OFFSET,
                                                       &launch->command, sizeof(launch->command));
        if (rc != link->write_rc || R_SUCCEEDED(rc)) {
            fprintf(line, " mailbox_write_rc=0x%08" PRIx32 " mailbox_seq=%" PRIu32 " report_op=%u report_perf=%u",
                    (uint32_t)rc, launch->command.seq, launch->command.report_op, launch->command.report_perf);
            event = true;
        }
        link->write_rc = rc;
        if (R_SUCCEEDED(rc))
            link->written_seq = launch->command.seq;
    }
    DockPerfMailbox box;
    const Result rc = kaihenReadApplicationMemory(&services->ro_service, link->process, launch->mailbox, &box,
                                                  sizeof(box));
    if (rc != link->read_rc) {
        fprintf(line, " mailbox_read_rc=0x%08" PRIx32, (uint32_t)rc);
        event = true;
    }
    link->read_rc = rc;
    if (R_FAILED(rc) || box.magic != DOCKPERF_MAILBOX_MAGIC)
        return event;
    const bool changed = !link->last_valid || box.real_op != link->last.real_op ||
                         box.real_perf != link->last.real_perf ||
                         box.delivered_seq != link->last.delivered_seq || box.injected != link->last.injected ||
                         box.op_notify != link->last.op_notify || box.perf_notify != link->last.perf_notify;
    // Call counts are logged when the first call of a hook arrives, and with any other change.
    bool first_call = false;
    for (int i = 0; i < DockPerfHook_Count; i++)
        first_call |= link->last_valid && !link->last.calls[i] && box.calls[i];
    if (changed || first_call || !link->last_valid) {
        fprintf(line, " game_real_op=%" PRId32 " game_real_perf=%" PRId32 " game_seq=%" PRIu32
                " game_injected=%" PRIu32 " game_op_notify=%" PRIu32 " game_perf_notify=%" PRIu32 " game_calls=",
                box.real_op, box.real_perf, box.delivered_seq, box.injected, box.op_notify, box.perf_notify);
        for (int i = 0; i < DockPerfHook_Count; i++)
            fprintf(line, "%s%" PRIu32, i ? "," : "", box.calls[i]);
        event = true;
    }
    link->last = box;
    link->last_valid = true;
    return event;
}

//----------------------------------------------------------------------------- the main loop

static void log_config(FILE *log, const Config *config, const ConfigReport *report, u64 elapsed_ms)
{
    const DockPerfGlobal *g = &config->global;
    const DockPerfProfile *d = &config->defaults;
    const TestConfig *t = &config->test;
    fprintf(log,
            "t_ms=%" PRIu64 " config=%s bad_sections=%u first_bad_line=%u unknown_keys=%u from_temp=%d"
            " enabled=%u log=%u diag=%u interval_ms=%" PRIu32 " soc_limit_c=%" PRIu32 " soc_resume_c=%" PRIu32
            " default_mode=%s cpu_hz=%" PRIu32 " gpu_hz=%" PRIu32 " mem_hz=%" PRIu32 " notify=%u exceptions=%u"
            " test_hook=%u test_method=%u test_spoof_op=%u test_spoof_perf=%u test_inject=%u test_poll=%u"
            " test_identify_module=%u test_force=%u\n",
            (uint64_t)elapsed_ms,
            report->status > 0 ? "loaded" : report->status == 0 ? "defaults" : "unreadable_defaults",
            report->bad_sections, report->first_bad_line, report->unknown_keys, report->from_temp, g->enabled,
            g->log, g->diag, g->interval_ms, g->soc_limit_c, g->soc_resume_c, config_mode_name(d->mode),
            d->cpu_hz, d->gpu_hz, d->mem_hz, d->notify, config->exception_count, t->hook, t->hook_method,
            t->spoof_op, t->spoof_perf, t->inject, t->poll, t->identify_module, t->force);
    for (unsigned i = 0; i < config->exception_count; i++) {
        const DockPerfProfile *p = &config->exceptions[i];
        char name[64];
        config_format_key(&p->key, name, sizeof(name));
        fprintf(log, "t_ms=%" PRIu64 " exception=%s set=0x%02" PRIx32 " mode=%s cpu_hz=%" PRIu32 " gpu_hz=%" PRIu32
                " mem_hz=%" PRIu32 " notify=%u\n",
                (uint64_t)elapsed_ms, name, p->set_mask, config_mode_name(p->mode), p->cpu_hz, p->gpu_hz,
                p->mem_hz, p->notify);
    }
}

static bool config_changed(const Config *a, const ConfigReport *ra, const Config *b, const ConfigReport *rb)
{
    return memcmp(a, b, sizeof(*a)) || ra->status != rb->status || ra->bad_sections != rb->bad_sections ||
           ra->unknown_keys != rb->unknown_keys || ra->first_bad_line != rb->first_bad_line;
}

static void save_seen(const SeenList *seen)
{
    char temp[] = SEEN_PATH ".tmp";
    FILE *file = fopen(temp, "w");
    if (!file)
        return;
    bool ok = seen_write(file, seen);
    ok = fclose(file) == 0 && ok;
    if (ok && (unlink(SEEN_PATH) == 0 || errno == ENOENT))
        rename(temp, SEEN_PATH);
}

static char discard_buffer[16384];

// The plugin is asked to exit: the clocks go back, and the game's module reports the real mode
// again (it keeps the last command it was given, and would otherwise go on reporting docked).
static void exit_plugin(FILE *log, Services *services, const ClockIo *io, HoldState *hold, MailboxLink *link,
                        bool real_docked, u64 elapsed_ms)
{
    fprintf(log, "t_ms=%" PRIu64 " plugin_event=exit", (uint64_t)elapsed_ms);
    if (hold_active(hold))
        hold_release(log, io, hold, real_docked, "plugin_exit");
    mutexLock(&shared.lock);
    set_command(&shared.launch, DOCKPERF_REPORT_PASSTHROUGH, DOCKPERF_REPORT_PASSTHROUGH, 0);
    const Launch launch = shared.launch;
    mutexUnlock(&shared.lock);
    if (launch.pid)
        mailbox_sync(log, services, link, &launch, false);
    mailbox_close(link);
    fputc('\n', log);
}

// Runs until HEN asks the plugin to exit (exit_event signaled; INVALID_HANDLE: never).
static void run(LogSink *sink, Services *services, Handle exit_event)
{
    FILE *discard = fmemopen(discard_buffer, sizeof(discard_buffer), "w");
    FILE *log = sink->stage;
    fprintf(log, "schema=dockperf1 backend_version=%d protocol=%d\n", BACKEND_VERSION, DOCKPERF_PROTOCOL_VERSION);
    if (access(LEGACY_PLUGIN_PATH, F_OK) == 0 || access(LEGACY_PLUGIN_FOLDER_PATH, F_OK) == 0)
        fputs("warning=sb_clockdiag_plugin_present: remove it, both plugins set the clocks\n", log);

    static SeenList seen;
    {
        FILE *file = fopen(SEEN_PATH, "r");
        if (file) {
            seen_parse(file, &seen);
            fclose(file);
        }
    }
    static Config config, previous;
    ConfigReport report = { 0 }, previous_report = { .status = 99 };
    config_defaults(&previous);
    bool logging = true;
    static HoldState hold;
    static MailboxLink link = { .process = INVALID_HANDLE };
    static char line_buffer[8192];
    const ClockIo io = { .get = clock_get, .set = clock_set, .context = services };
    u64 last_line_ms = 0, elapsed_ms = 0, previous_ms = 0;
    u64 last_pid = 0;
    int last_state = -1;
    bool last_real_docked = false;
    bool relog = true;
    const u64 start_tick = armGetSystemTick();

    for (;;) {
        config_load(CONFIG_PATH, &config, &report);
        const bool changed = config_changed(&config, &report, &previous, &previous_report);
        if (changed || relog) {
            // The line that turns logging off is still logged, as is the one that turns it on.
            log_config(config.global.log || previous.global.log ? sink->stage : discard, &config, &report,
                       elapsed_ms);
        }
        if (config.global.log && !logging) {
            mutexLock(&shared.lock);
            for (int i = 0; i < ClockCount; i++)
                shared.rates[i].valid = false;
            mutexUnlock(&shared.lock);
        }
        logging = config.global.log;
        log = logging ? sink->stage : discard;
        if (log == discard)
            fseek(discard, 0, SEEK_SET);
        previous = config;
        previous_report = report;
        relog = false;
        mutexLock(&shared.lock);
        shared.config = config;
        mutexUnlock(&shared.lock);

        if (!services->firmware.open) {
            connect_service(&services->firmware, initialize_firmware, "set_sys", log, elapsed_ms);
            if (services->firmware.open)
                fprintf(log, "t_ms=%" PRIu64 " firmware_packed=0x%08" PRIx32 "\n", (uint64_t)elapsed_ms,
                        (uint32_t)hosversionGet());
        }
        connect_service(&services->pmdmnt, pmdmntInitialize, "pm_dmnt", log, elapsed_ms);
        connect_service(&services->pdm, pdmqryInitialize, "pdm_qry", log, elapsed_ms);
        connect_service(&services->psm, psmInitialize, "psm", log, elapsed_ms);
        connect_service(&services->apm, apmInitialize, "apm", log, elapsed_ms);
        connect_service(&services->clocks, clkrstInitialize, "clkrst", log, elapsed_ms);
        connect_service(&services->ldr, ldrDmntInitialize, "ldr_dmnt", log, elapsed_ms);
        connect_service(&services->ro, initialize_ro, "ro_dmnt", log, elapsed_ms);
        connect_clocks(services);
        mutexLock(&shared.lock);
        for (int i = 0; i < ClockCount; i++)
            log_rates(log, services, i, &shared.rates[i], elapsed_ms);
        mutexUnlock(&shared.lock);

        // The application, and a new launch.
        u64 pid = 0, program_id = 0;
        Result pid_rc = services->pmdmnt.open ? pmdmntGetApplicationProcessId(&pid) : services->pmdmnt.result;
        if (pid_rc == NO_APPLICATION_RESULT || R_FAILED(pid_rc))
            pid = 0;
        if (pid && R_FAILED(pmdmntGetProgramId(&program_id, pid)))
            program_id = 0;
        if (pid != last_pid) {
            if (last_pid)
                fprintf(log, "t_ms=%" PRIu64 " exit pid=%" PRIu64 "\n", (uint64_t)elapsed_ms, (uint64_t)last_pid);
            mutexLock(&shared.lock);
            begin_launch(&shared.launch, pid);
            shared.launch.program_id = program_id;
            Launch snapshot = shared.launch;
            mutexUnlock(&shared.lock);
            if (pid) {
                identify(log, services, &snapshot, elapsed_ms);
                mutexLock(&shared.lock);
                if (shared.launch.pid == pid) {
                    shared.launch.ldr_rc = snapshot.ldr_rc;
                    if (snapshot.identified && !shared.launch.identified) {
                        memcpy(shared.launch.build_id, snapshot.build_id, DOCKPERF_BUILD_ID_SIZE);
                        shared.launch.identified = true;
                    }
                }
                mutexUnlock(&shared.lock);
                if (snapshot.identified) {
                    seen_add(&seen, snapshot.build_id, program_id);
                    save_seen(&seen);
                }
            }
            last_pid = pid;
        }

        memset(line_buffer, 0, sizeof(line_buffer));
        FILE *line = fmemopen(line_buffer, sizeof(line_buffer) - 1, "w");
        FILE *out = line ? line : log;
        fprintf(out, "t_ms=%" PRIu64 " gap_ms=%" PRIu64, (uint64_t)elapsed_ms, (uint64_t)(elapsed_ms - previous_ms));
        if (pid)
            fprintf(out, " pid=%" PRIu64, (uint64_t)pid);
        else if (R_FAILED(pid_rc) && pid_rc != NO_APPLICATION_RESULT)
            fprintf(out, " pid_rc=0x%08" PRIx32, (uint32_t)pid_rc);
        const bool focus = pid && read_focus(out, services, program_id);
        const bool plugged = read_power(out, &services->psm);
        ApmPerformanceMode apm_mode = ApmPerformanceMode_Invalid;
        const Result apm_rc = services->apm.open ? apmGetPerformanceMode(&apm_mode) : services->apm.result;
        const bool real_known = R_SUCCEEDED(apm_rc) &&
                                (apm_mode == ApmPerformanceMode_Normal || apm_mode == ApmPerformanceMode_Boost);
        const bool real_docked = real_known && apm_mode == ApmPerformanceMode_Boost;
        last_real_docked = real_docked;
        if (real_known)
            fprintf(out, " apm=%d", (int)apm_mode);
        else
            fprintf(out, " apm_rc=0x%08" PRIx32, (uint32_t)apm_rc);
        const s32 soc_mc = read_temperature(out, services, elapsed_ms);
        u32 now[ClockCount] = { 0 };
        for (int i = 0; i < ClockCount; i++) {
            const Result rc = clock_get(services, i, &now[i]);
            if (R_FAILED(rc)) {
                now[i] = 0;
                fprintf(out, " %s_rc=0x%08" PRIx32, clock_names[i], (uint32_t)rc);
            } else
                fprintf(out, " %s_hz=%" PRIu32, clock_names[i], now[i]);
        }

        // The profile, the hold and what the game is told.
        mutexLock(&shared.lock);
        Launch launch = shared.launch;
        mutexUnlock(&shared.lock);
        DockPerfProfile profile;
        u8 source;
        config_resolve(&config, pid ? launch_build_id(&launch, &config.test) : NULL, program_id, &profile, &source);
        if (pid)
            fprintf(out, " profile=%s source=%u", config_mode_name(profile.mode), source);
        const bool enabled = config.global.enabled;
        const bool eligible = pid && policy_hold_eligible(enabled, &profile, focus, plugged, real_known, real_docked);
        const u32 target[ClockCount] = { profile.cpu_hz, profile.gpu_hz, profile.mem_hz };
        bool event = false;
        RateTable rates[ClockCount];
        mutexLock(&shared.lock);
        memcpy(rates, shared.rates, sizeof(rates));
        mutexUnlock(&shared.lock);
        if (!enabled || !pid) {
            if (hold_active(&hold)) {
                hold_release(out, &io, &hold, real_docked, !enabled ? "disabled" : "exit");
                event = true;
            }
            if (!pid)
                hold = (HoldState){ .hot = hold.hot };
        } else {
            const HoldInput input = {
                .target = target, .eligible = eligible, .docked = real_docked, .now = now, .soc_mc = soc_mc,
                .limit_mc = (s32)config.global.soc_limit_c * 1000, .resume_mc = (s32)config.global.soc_resume_c * 1000,
                .pid = pid, .elapsed_ms = elapsed_ms,
            };
            event |= hold_run(out, &io, rates, &hold, &input);
        }

        mutexLock(&shared.lock);
        shared.plugged = plugged;
        shared.real_known = real_known;
        shared.real_docked = real_docked;
        shared.hot = hold.hot;
        u8 op = DOCKPERF_REPORT_PASSTHROUGH, perf = DOCKPERF_REPORT_PASSTHROUGH;
        if (pid && shared.launch.pid == pid) {
            const ReportInput report_input = {
                .enabled = enabled, .profile = &profile, .test = &config.test, .plugged = plugged,
                .real_known = real_known, .real_docked = real_docked, .hot = hold.hot, .failed = hold.failed,
                .holding = hold.holding,
            };
            policy_report(&shared.launch.report, &report_input, &op, &perf);
            if (set_command(&shared.launch, op, perf, profile.notify && config.test.inject))
                event = true;
        }
        launch = shared.launch;
        const bool report_pending = shared.launch.report_pending;
        shared.launch.report_pending = false;
        const bool registration_new = launch.registered && !launch.registration_logged;
        shared.launch.registration_logged |= launch.registered;
        shared.status = (DockPerfStatus){
            .program_id = program_id, .cpu_hz = now[ClockCpu], .gpu_hz = now[ClockGpu], .mem_hz = now[ClockMem],
            .soc_mc = soc_mc,
            .flags = (pid ? DockPerfStatus_Running : 0) | (focus ? DockPerfStatus_Focus : 0) |
                     (plugged ? DockPerfStatus_Plugged : 0) | (real_docked ? DockPerfStatus_RealDocked : 0) |
                     (hold.holding ? DockPerfStatus_Holding : 0) | (hold.hot ? DockPerfStatus_Hot : 0) |
                     (hold.failed ? DockPerfStatus_Failed : 0) | (launch.registered ? DockPerfStatus_Module : 0),
            .report_op = op, .report_perf = perf, .mode = profile.mode, .source = source,
        };
        const u8 *status_id = pid ? launch_build_id(&launch, &config.test) : NULL;
        if (status_id)
            memcpy(shared.status.build_id, status_id, DOCKPERF_BUILD_ID_SIZE);
        mutexUnlock(&shared.lock);

        if (pid)
            fprintf(out, " report_op=%u report_perf=%u seq=%" PRIu32 " module=%d", op, perf, launch.command.seq,
                    launch.registered);
        if (registration_new) {
            char id[DOCKPERF_BUILD_ID_SIZE * 2 + 1];
            format_id(id, launch.module_build_id, DOCKPERF_BUILD_ID_SIZE);
            fprintf(out, " module_event=registered module_version=%" PRIu32 " mailbox=0x%010" PRIx64
                    " module_build_id=%s", launch.module_version, (uint64_t)launch.mailbox, id);
            if (launch.identified && memcmp(launch.build_id, launch.module_build_id, DOCKPERF_BUILD_ID_SIZE))
                fputs(" build_id_match=0", out);
            else if (launch.identified)
                fputs(" build_id_match=1", out);
            event = true;
        }
        if (report_pending) {
            const DockPerfModuleReport *r = &launch.module_report;
            fprintf(out, " module_event=hooks modules=%" PRIu32 " found=0x%02" PRIx32 " done=0x%02" PRIx32
                    " failed=0x%02" PRIx32 " via_code=0x%02" PRIx32 " slots=%" PRIu32 " last_rc=0x%08" PRIx32,
                    r->modules, r->found_mask, r->done_mask, r->failed_mask, r->method_mask, r->slots, r->last_rc);
            event = true;
        }
        if (pid)
            event |= mailbox_sync(out, services, &link, &launch, config.test.poll);
        else if (link.pid)
            mailbox_close(&link);
        fputc('\n', out);
        if (line) {
            fclose(line);
            const int state = (pid != 0) | focus << 1 | plugged << 2 | real_docked << 3 | real_known << 4 |
                              hold.holding << 5 | (op != DOCKPERF_REPORT_PASSTHROUGH) << 6 | launch.registered << 7;
            if (config.global.diag || event || state != last_state || elapsed_ms - last_line_ms >= HEARTBEAT_MS ||
                !elapsed_ms) {
                fputs(line_buffer, log);
                last_line_ms = elapsed_ms;
            }
            last_state = state;
        }

        mutexLock(&shared.lock);
        const bool restarted = log_commit(sink, elapsed_ms);
        if (restarted) {
            for (int i = 0; i < ClockCount; i++)
                shared.rates[i].valid = false;
        }
        mutexUnlock(&shared.lock);
        if (restarted)
            relog = true;
        previous_ms = elapsed_ms;
        const s64 wait_ns = (s64)config.global.interval_ms * 1000000;
        const bool exiting = exit_event != INVALID_HANDLE
                                 ? R_SUCCEEDED(svcWaitSynchronizationSingle(exit_event, wait_ns))
                                 : (svcSleepThread(wait_ns), false);
        elapsed_ms = armTicksToNs(armGetSystemTick() - start_tick) / 1000000;
        if (exiting) {
            // Logged even with logging off: it is the plugin's last line.
            exit_plugin(sink->stage, services, &io, &hold, &link, last_real_docked, elapsed_ms);
            mutexLock(&shared.lock);
            log_commit(sink, elapsed_ms);
            mutexUnlock(&shared.lock);
            return;
        }
    }
}

//----------------------------------------------------------------------------- startup

// The first start after sb-clockdiag: its mode 3 game becomes a docked exception, and [default]
// stays system so that nothing else changes.
static void migrate(FILE *log)
{
    if (access(CONFIG_PATH, F_OK) == 0 || access(CONFIG_PATH ".tmp", F_OK) == 0)
        return;
    Config config;
    config_defaults(&config);
    FILE *legacy = fopen(LEGACY_CONFIG_PATH, "r");
    if (legacy) {
        char line[256];
        unsigned long long program = 0;
        unsigned mode = 0;
        unsigned long gpu = 0, mem = 0;
        while (fgets(line, sizeof(line), legacy)) {
            char *p = line;
            while (isspace((unsigned char)*p))
                p++;
            if (sscanf(p, "program_id = %llx", &program) == 1 || sscanf(p, "mode = %u", &mode) == 1 ||
                sscanf(p, "gpu_test_hz = %lu", &gpu) == 1 || sscanf(p, "mem_test_hz = %lu", &mem) == 1)
                continue;
        }
        fclose(legacy);
        if (mode == 3 && program) {
            DockPerfProfile profile = {
                .key = { .kind = DockPerfKey_Program }, .mode = DockPerfMode_Docked,
                .set_mask = DockPerfField_Mode,
            };
            memcpy(profile.key.key, &program, sizeof(program));
            if (gpu) {
                profile.gpu_hz = (u32)gpu;
                profile.set_mask |= DockPerfField_Gpu;
            }
            if (mem) {
                profile.mem_hz = (u32)mem;
                profile.set_mask |= DockPerfField_Mem;
            }
            if (config_set_profile(&config, &profile))
                fprintf(log, "config_migrated_from=sb-clockdiag program=%016llX\n", program);
        }
    }
    if (!config_save(CONFIG_PATH, &config))
        fputs("warning=config_create_failed\n", log);
}

static char stage_buffer[LOG_STAGE_SIZE];

// kaiHEN 1.0.0+ starts plugins on all cores under a program whose main thread has an 8 KiB stack:
// config_parse alone needs 6 KiB, so the plugin runs on a stack of its own.
#define PLUGIN_STACK_SIZE 0x10000

static int plugin_main(void *context)
{
    (void)context;
    Handle ready = INVALID_HANDLE, control = INVALID_HANDLE;
    Result rc = pluginRuntimeInitializeWithService(&ready, &control);
    if (R_FAILED(rc))
        return EXIT_FAILURE;
    static Services services;
    static LogSink sink;
    mutexInit(&shared.lock);
    shared.services = &services;
    shared.sink = &sink;
    config_defaults(&shared.config);

    rc = fsInitialize();
    if (R_SUCCEEDED(rc))
        rc = fsdevMountSdmc();
    if (R_SUCCEEDED(rc)) {
        mkdir("sdmc:/kaihen/logs", 0777);
        mkdir("sdmc:/kaihen/config", 0777);
        // Each start begins an empty log; the loop then opens it only to append.
        FILE *created = fopen(LOG_PATH, "w");
        if (created)
            fclose(created);
    }
    FILE *stage = fmemopen(stage_buffer, sizeof(stage_buffer), "w");
    sink = (LogSink){ .path = LOG_PATH, .stage = stage, .buffer = stage_buffer, .buffer_size = sizeof(stage_buffer) };
    if (stage && R_SUCCEEDED(rc))
        migrate(stage);

    static PluginService service;
    const Result service_rc = pluginServiceStart(&service, control, handle_command, NULL);
    // With HEN's request to exit accepted, a stop or restart (or a HEN reload) lets the plugin give
    // the clocks back first; without it HEN ends the plugin at once and the hold would outlast it.
    Handle exit_event = INVALID_HANDLE;
    const Result exit_rc = R_SUCCEEDED(service_rc) ? pluginServiceAcceptExit(&service, &exit_event) : service_rc;
    if (R_FAILED(exit_rc))
        exit_event = INVALID_HANDLE;
    svcSignalEvent(ready);
    if (!stage || R_FAILED(rc)) {
        // Without SD or memory there is nothing to log to; keep serving without clocks.
        if (exit_event != INVALID_HANDLE)
            svcWaitSynchronizationSingle(exit_event, UINT64_MAX);
        else
            for (;;)
                svcSleepThread(UINT64_C(3600000000000));
    } else {
        if (R_FAILED(service_rc))
            fprintf(stage, "warning=service_start_rc=0x%08" PRIx32 "\n", (uint32_t)service_rc);
        else if (R_FAILED(exit_rc))
            fprintf(stage, "warning=accept_exit_rc=0x%08" PRIx32 "\n", (uint32_t)exit_rc);
        run(&sink, &services, exit_event);
    }
    if (R_SUCCEEDED(service_rc))
        pluginServiceStop(&service);    // closes exit_event
    disconnect_services(&services);
    if (stage)
        fclose(stage);
    fsdevUnmountAll();
    fsExit();
    pluginRuntimeExit();
    return EXIT_SUCCESS;
}

int main(void)
{
    return pluginRunWithStack(plugin_main, NULL, PLUGIN_STACK_SIZE);
}
