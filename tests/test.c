// Host checks for the backend's logic: the settings file, the list of games seen, the clock hold,
// what a game is told, and the log. Run tests/run.sh from the dockperf folder.
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../backend/source/config.h"
#include "../backend/source/hold.h"
#include "../backend/source/logsink.h"
#include "../backend/source/policy.h"
#include "../backend/source/seen.h"

static char dir[256];

static FILE *text(const char *contents)
{
    FILE *file = tmpfile();
    fputs(contents, file);
    rewind(file);
    return file;
}

static void parse(const char *contents, Config *config, ConfigReport *report)
{
    config_defaults(config);
    *report = (ConfigReport){ 0 };
    FILE *file = text(contents);
    config_parse(file, config, report);
    fclose(file);
}

static const unsigned char game_build[16] = { 0xa1, 0xb2, 0xc3, 0xd4, 0xe5, 0xf6, 0x07, 0x18,
                                                  0x29, 0x3a, 0x4b, 0x5c, 0x6d, 0x7e, 0x8f, 0x90 };

static void test_config(void)
{
    Config config;
    ConfigReport report;
    config_defaults(&config);
    assert(config.defaults.mode == DockPerfMode_System && config.global.enabled && config.global.log);
    assert(config.defaults.gpu_hz == GPU_MAX_HZ && config.defaults.mem_hz == MEM_MAX_HZ && !config.defaults.cpu_hz);
    assert(config.test.hook == HookSpoof && config.test.spoof_op && config.test.inject && !config.test.poll);

    parse("[global]\nlog = 0\ninterval_ms = 2000\n\n[default]\nmode = docked\ncpu_hz = 1224000000\n"
          "[build.A1B2C3D4E5F60718293A4B5C6D7E8F90]\nnotify = 0\n"
          "[game.0400ABCD12340000]\nmode = handheld ; comment\n"
          "[test]\nhook = log\nhook_method = code\nmailbox = poll\nidentify = module\nforce_mode = docked\n",
          &config, &report);
    assert(!report.bad_sections && !report.unknown_keys);
    assert(!config.global.log && config.global.interval_ms == 2000);
    assert(config.defaults.mode == DockPerfMode_Docked && config.defaults.cpu_hz == 1224000000u);
    assert(config.exception_count == 2);
    assert(config.test.hook == HookLog && config.test.hook_method == DockPerfHookMethod_Code);
    assert(config.test.poll && config.test.identify_module && config.test.force == ForceDocked);

    // [default], then [game], then [build]; fields an exception leaves out come from [default].
    DockPerfProfile profile;
    unsigned char source;
    config_resolve(&config, game_build, 0x0400ABCD12340000ull, &profile, &source);
    assert(source == DockPerfKey_Build && profile.mode == DockPerfMode_Handheld && !profile.notify);
    assert(profile.cpu_hz == 1224000000u && profile.gpu_hz == GPU_MAX_HZ);
    config_resolve(&config, NULL, 0x0400ABCD12340000ull, &profile, &source);
    assert(source == DockPerfKey_Program && profile.mode == DockPerfMode_Handheld && profile.notify);
    const unsigned char other[16] = { 1 };
    config_resolve(&config, other, 0x0100000000001000ull, &profile, &source);
    assert(source == DockPerfKey_Default && profile.mode == DockPerfMode_Docked);
    const unsigned char zero[16] = { 0 };
    config_resolve(&config, zero, 0, &profile, &source);
    assert(source == DockPerfKey_Default);

    // Trailing zero bytes of a build ID may be left out, and case does not matter.
    parse("[build.ab12]\nmode = system\n", &config, &report);
    DockPerfKey key = { .kind = DockPerfKey_Build, .key = { 0xab, 0x12 } };
    assert(config.exception_count == 1 && config_find(&config, &key) == 0);

    // A bad line drops its section only; the rest still applies.
    parse("[default]\nmode = docked\n[build.zz]\nmode = docked\n[game.0400ABCD12340000]\ngpu_hz = 2000000000\n"
          "[global]\nsoc_limit_c = 70\nsoc_resume_c = 70\n[test]\nhook = maybe\n[unknown]\nx = 1\n[default]\nfoo = 1\n",
          &config, &report);
    assert(report.bad_sections == 4 && report.first_bad_line == 3 && report.unknown_keys == 2);
    assert(config.defaults.mode == DockPerfMode_Docked && !config.exception_count);
    assert(config.global.soc_limit_c == 75 && config.test.hook == HookSpoof);
    parse("[default]\nmode = docked\ngpu_hz = 50\n", &config, &report);
    assert(report.bad_sections == 1 && config.defaults.mode == DockPerfMode_System);
    parse("[default]\nmode = docked\nmem_hz = 3200000001\n", &config, &report);
    assert(report.bad_sections == 1);
    parse("[default]\nmode\n", &config, &report);
    assert(report.bad_sections == 1);

    // Writing and reading again gives the same settings.
    parse("[global]\ndiag = 1\n[default]\nmode = docked\n[build.A1B2C3D4E5F60718293A4B5C6D7E8F90]\nmode = system\n"
          "[game.0400ABCD12340000]\ngpu_hz = 768000000\nmem_hz = 0\n[test]\nhook = log\n",
          &config, &report);
    FILE *file = tmpfile();
    assert(config_write(file, &config));
    rewind(file);
    Config again;
    config_defaults(&again);
    ConfigReport again_report = { 0 };
    config_parse(file, &again, &again_report);
    fclose(file);
    assert(!again_report.bad_sections && !memcmp(&config, &again, sizeof(config)));

    // Edits as the frontend makes them.
    DockPerfProfile edit = { .key = { .kind = DockPerfKey_Program }, .set_mask = DockPerfField_Mode,
                             .mode = DockPerfMode_Docked };
    const unsigned long long host = 0x0100AAAA00000000ull;
    memcpy(edit.key.key, &host, sizeof(host));
    assert(config_set_profile(&config, &edit) && config.exception_count == 3);
    edit.mode = 7;
    assert(!config_set_profile(&config, &edit));
    edit.mode = DockPerfMode_Handheld;
    assert(config_set_profile(&config, &edit) && config.exception_count == 3);
    DockPerfProfile defaults = { .key = { .kind = DockPerfKey_Default }, .set_mask = DockPerfField_Gpu,
                                 .gpu_hz = 768000000 };
    assert(config_set_profile(&config, &defaults));
    assert(config.defaults.gpu_hz == 768000000 && config.defaults.mode == DockPerfMode_Docked);
    assert(config_delete_profile(&config, &edit.key) && config.exception_count == 2);
    assert(!config_delete_profile(&config, &edit.key));
    DockPerfProfile zero_program = { .key = { .kind = DockPerfKey_Program }, .set_mask = 0 };
    assert(!config_set_profile(&config, &zero_program));

    // Saving replaces the file; a save interrupted after removing it leaves .tmp, which loads.
    char path[300], temp[310];
    snprintf(path, sizeof(path), "%s/dockperf.ini", dir);
    snprintf(temp, sizeof(temp), "%s.tmp", path);
    assert(config_save(path, &config));
    assert(config_save(path, &config));
    config_load(path, &again, &again_report);
    assert(again_report.status == 1 && !again_report.from_temp && !memcmp(&config, &again, sizeof(config)));
    rename(path, temp);
    config_load(path, &again, &again_report);
    assert(again_report.status == 1 && again_report.from_temp && again.exception_count == 2);
    unlink(temp);
    config_load(path, &again, &again_report);
    assert(again_report.status == 0 && again.defaults.mode == DockPerfMode_System);
    char name[64];
    config_format_key(&key, name, sizeof(name));
    assert(!strcmp(name, "build.AB12"));
}

static void test_seen(void)
{
    static SeenList list;
    memset(&list, 0, sizeof(list));
    unsigned char id[16] = { 1, 2, 3 };
    seen_add(&list, id, 0x0400ABCD12340000ull);
    seen_add(&list, id, 0x0400ABCD12340000ull);
    assert(list.count == 1 && list.games[0].launches == 2 && list.games[0].order == 1);
    for (int i = 0; i < SEEN_MAX + 5; i++) {
        id[0] = (unsigned char)(i + 10);
        id[1] = (unsigned char)(i >> 8);
        seen_add(&list, id, 0x0100000000001000ull + (unsigned)i);
    }
    assert(list.count == SEEN_MAX);
    FILE *file = tmpfile();
    assert(seen_write(file, &list));
    rewind(file);
    static SeenList again;
    seen_parse(file, &again);
    fclose(file);
    assert(again.count == SEEN_MAX && again.next_order == list.next_order);
    assert(!memcmp(again.games, list.games, sizeof(list.games)));
}

static void test_policy(void)
{
    Config config;
    config_defaults(&config);
    DockPerfProfile profile = config.defaults;
    profile.mode = DockPerfMode_Docked;
    ReportState state = { 0 };
    ReportInput in = { .enabled = true, .profile = &profile, .test = &config.test, .plugged = true,
                       .real_known = true, .registering = true };
    uint8_t op, perf;
    // Plugged at launch: docked from the start, before the clocks are up.
    policy_report(&state, &in, &op, &perf);
    assert(op == DOCKPERF_OP_CONSOLE && perf == DOCKPERF_PERF_BOOST);
    in.registering = false;
    policy_report(&state, &in, &op, &perf);
    assert(op == DOCKPERF_OP_CONSOLE);
    // Unplugged: handheld at once; plugged again, only once the clocks are held.
    in.plugged = false;
    policy_report(&state, &in, &op, &perf);
    assert(op == DOCKPERF_REPORT_PASSTHROUGH && perf == DOCKPERF_REPORT_PASSTHROUGH);
    in.plugged = true;
    policy_report(&state, &in, &op, &perf);
    assert(op == DOCKPERF_REPORT_PASSTHROUGH);
    in.holding = true;
    policy_report(&state, &in, &op, &perf);
    assert(op == DOCKPERF_OP_CONSOLE);
    // Heat and a failed hold end it; so does the real dock, whose own mode the game then reads.
    in.hot = true;
    policy_report(&state, &in, &op, &perf);
    assert(op == DOCKPERF_REPORT_PASSTHROUGH);
    in.hot = false;
    in.holding = false;
    in.failed = true;
    in.registering = true;
    policy_report(&state, &in, &op, &perf);
    assert(op == DOCKPERF_REPORT_PASSTHROUGH);
    in.failed = false;
    in.real_docked = true;
    policy_report(&state, &in, &op, &perf);
    assert(op == DOCKPERF_REPORT_PASSTHROUGH && !state.docked_report);
    // Unplugged at launch: handheld.
    in.real_docked = false;
    in.plugged = false;
    policy_report(&state, &in, &op, &perf);
    assert(op == DOCKPERF_REPORT_PASSTHROUGH);
    // APM unknown: report nothing.
    in.plugged = true;
    in.real_known = false;
    policy_report(&state, &in, &op, &perf);
    assert(op == DOCKPERF_REPORT_PASSTHROUGH);
    in.real_known = true;
    // Handheld and system profiles.
    profile.mode = DockPerfMode_Handheld;
    in.real_docked = true;
    policy_report(&state, &in, &op, &perf);
    assert(op == DOCKPERF_OP_HANDHELD && perf == DOCKPERF_PERF_NORMAL);
    profile.mode = DockPerfMode_System;
    policy_report(&state, &in, &op, &perf);
    assert(op == DOCKPERF_REPORT_PASSTHROUGH);
    // [test] force_mode ignores the profile and power; spoof_op = 0 leaves the operation mode real.
    config.test.force = ForceDocked;
    in.plugged = false;
    policy_report(&state, &in, &op, &perf);
    assert(op == DOCKPERF_OP_CONSOLE && perf == DOCKPERF_PERF_BOOST);
    config.test.spoof_op = 0;
    policy_report(&state, &in, &op, &perf);
    assert(op == DOCKPERF_REPORT_PASSTHROUGH && perf == DOCKPERF_PERF_BOOST);
    in.enabled = false;
    policy_report(&state, &in, &op, &perf);
    assert(op == DOCKPERF_REPORT_PASSTHROUGH && perf == DOCKPERF_REPORT_PASSTHROUGH);

    profile.mode = DockPerfMode_Docked;
    assert(policy_hold_eligible(true, &profile, true, true, true, false));
    assert(!policy_hold_eligible(true, &profile, false, true, true, false));
    assert(!policy_hold_eligible(true, &profile, true, false, true, false));
    assert(!policy_hold_eligible(true, &profile, true, true, true, true));
    assert(!policy_hold_eligible(true, &profile, true, true, false, false));
    assert(!policy_hold_eligible(false, &profile, true, true, true, false));
    profile.mode = DockPerfMode_Handheld;
    assert(!policy_hold_eligible(true, &profile, true, true, true, false));
}

// A console whose clocks read what was last written, unless a test says otherwise.
typedef struct {
    uint32_t hz[ClockCount];
    uint32_t set_rc[ClockCount];
    uint32_t observed_after_set[ClockCount]; // nonzero: what a write reads back instead
    unsigned writes;
} Mock;

static uint32_t mock_get(void *context, int clock, uint32_t *hz)
{
    *hz = ((Mock *)context)->hz[clock];
    return 0;
}

static uint32_t mock_set(void *context, int clock, uint32_t hz)
{
    Mock *mock = context;
    mock->writes++;
    if (mock->set_rc[clock])
        return mock->set_rc[clock];
    mock->hz[clock] = mock->observed_after_set[clock] ? mock->observed_after_set[clock] : hz;
    return 0;
}

static RateTable range(uint32_t low, uint32_t high)
{
    return (RateTable){ .valid = true, .type = RatesRange, .count = 2, .hz = { low, high } };
}

static void test_hold(void)
{
    Mock mock = { .hz = { 1100800000, 561000000, 2133000000u } };
    const ClockIo io = { mock_get, mock_set, &mock };
    const RateTable rates[ClockCount] = { range(204000000, 1785600000), range(306000000, 1389750000),
                                          range(204000000, 3750000000u) };
    uint32_t target[ClockCount] = { 0, 1007250000, 3200000000u };
    HoldState hold = { 0 };
    FILE *log = fopen("/dev/null", "w");
    HoldInput in = { .target = target, .eligible = true, .now = mock.hz, .soc_mc = 45000, .limit_mc = 75000,
                     .resume_mc = 65000, .pid = 55 };
#define STEP(ms) (in.elapsed_ms = (ms), hold_run(log, &io, rates, &hold, &in))

    // Launch boost: GPU 306 MHz is not the handheld rate, so nothing starts.
    mock.hz[ClockGpu] = 306000000;
    STEP(0);
    STEP(5000);
    assert(!hold.holding && !mock.writes);
    // 3 s at 561 MHz, then GPU and memory go up; the CPU is left to the system.
    mock.hz[ClockGpu] = 561000000;
    STEP(6000);
    STEP(8000);
    assert(!hold.holding);
    assert(STEP(9000));
    assert(hold.holding && mock.writes == 2 && mock.hz[ClockGpu] == 1007250000 && mock.hz[ClockMem] == 3200000000u);
    assert(mock.hz[ClockCpu] == 1100800000);
    // The system puts its rate back (HOME, sleep): write ours again. A boost reading is left alone.
    mock.hz[ClockGpu] = 561000000;
    STEP(10000);
    assert(mock.writes == 3 && mock.hz[ClockGpu] == 1007250000 && hold.reapplied == 1);
    mock.hz[ClockGpu] = 306000000;
    STEP(11000);
    assert(mock.writes == 3);
    mock.hz[ClockGpu] = 1007250000;
    // Ineligible (unplugged, HOME): both rates go back.
    in.eligible = false;
    STEP(12000);
    assert(!hold.holding && mock.hz[ClockGpu] == 561000000 && mock.hz[ClockMem] == 2133000000u);
    // Eligible again (back from HOME): it held before this launch, so it holds at once.
    in.eligible = true;
    STEP(13000);
    assert(hold.holding && mock.hz[ClockGpu] == 1007250000);
    // Docked: the dock's rates equal ours, and the system owns them. Nothing is written.
    const unsigned writes = mock.writes;
    in.docked = true;
    in.eligible = false;
    STEP(17000);
    assert(!hold.holding && mock.writes == writes && mock.hz[ClockGpu] == 1007250000);
    in.docked = false;
    mock.hz[ClockGpu] = 561000000;
    mock.hz[ClockMem] = 2133000000u;

    // Heat: release, and start again only below the resume temperature.
    in.eligible = true;
    STEP(18000);
    STEP(21000);
    assert(hold.holding);
    in.soc_mc = 75000;
    STEP(22000);
    assert(hold.hot && !hold.holding && mock.hz[ClockGpu] == 561000000);
    in.soc_mc = 70000;
    STEP(26000);
    assert(!hold.holding);
    in.soc_mc = 60000;
    STEP(27000);
    STEP(30000);
    assert(!hold.hot && hold.holding);

    // A changed profile releases, then holds the new rates.
    target[ClockGpu] = 768000000;
    STEP(31000);
    assert(!hold.holding && mock.hz[ClockGpu] == 561000000);
    STEP(32000);
    STEP(35000);
    assert(hold.holding && mock.hz[ClockGpu] == 768000000);

    // A new launch starts over; a CPU target at or below the current rate is skipped, not failed.
    target[ClockCpu] = 998400000;
    in.pid = 56;
    STEP(36000);
    assert(!hold.holding && hold.pid == 56 && mock.hz[ClockGpu] == 561000000);
    STEP(39000);
    assert(hold.holding && !hold.failed && mock.hz[ClockCpu] == 1100800000 && !hold.clock[ClockCpu].want_hz);
    STEP(40000);
    assert(hold.holding);

    // A CPU target above the rate is written with the others.
    target[ClockCpu] = 1785600000;
    STEP(41000);
    STEP(42000);
    STEP(45000);
    assert(hold.holding && mock.hz[ClockCpu] == 1785600000);
    in.eligible = false;
    STEP(46000);
    assert(mock.hz[ClockCpu] == 1100800000);

    // An unsupported rate fails the launch without writing.
    in.eligible = true;
    in.pid = 57;
    target[ClockCpu] = 0;
    target[ClockGpu] = 1389750001;
    const unsigned before = mock.writes;
    STEP(47000);
    STEP(50000);
    assert(hold.failed && !hold.holding && mock.writes == before);
    STEP(60000);
    assert(mock.writes == before);

    // A refused write fails the launch and puts back what was written.
    in.pid = 58;
    target[ClockGpu] = 1007250000;
    mock.set_rc[ClockMem] = 0x234;
    STEP(61000);
    STEP(64000);
    assert(hold.failed && !hold.holding && mock.hz[ClockGpu] == 561000000 && mock.hz[ClockMem] == 2133000000u);
    mock.set_rc[ClockMem] = 0;

    // Released by the backend (DockPerf turned off).
    in.pid = 59;
    STEP(65000);
    STEP(68000);
    assert(hold.holding);
    assert(hold_release(log, &io, &hold, false, "disabled"));
    assert(!hold.holding && !hold_active(&hold) && mock.hz[ClockGpu] == 561000000);
#undef STEP
    fclose(log);
}

static void test_log(void)
{
    static char buffer[64];
    char path[300];
    snprintf(path, sizeof(path), "%s/dockperf.log", dir);
    FILE *stage = fmemopen(buffer, sizeof(buffer), "w");
    LogSink sink = { .path = path, .stage = stage, .buffer = buffer, .buffer_size = sizeof(buffer) };
    fputs("one\n", stage);
    assert(!log_commit(&sink, 1) && sink.sd_size == 4 && ftell(stage) == 0);
    assert(!log_commit(&sink, 2));
    // Refused (here: no folder): the lines wait.
    char missing[310];
    snprintf(missing, sizeof(missing), "%s/missing/dockperf.log", dir);
    sink.path = missing;
    fputs("two\n", stage);
    assert(!log_commit(&sink, 3) && ftell(stage) == 4);
    sink.path = path;
    assert(!log_commit(&sink, 4) && sink.sd_size == 8);
    // Past the limit the log starts again with a header.
    sink.sd_size = LOG_SIZE_LIMIT;
    fputs("three\n", stage);
    assert(log_commit(&sink, 5));
    FILE *file = fopen(path, "r");
    char contents[128] = { 0 };
    fread(contents, 1, sizeof(contents) - 1, file);
    fclose(file);
    assert(!strcmp(contents, "schema=dockperf1\nt_ms=5 log_rotated=1\nthree\n"));
    fclose(stage);
    unlink(path);
}

int main(void)
{
    snprintf(dir, sizeof(dir), "%s/dockperf-test-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    assert(mkdtemp(dir));
    test_config();
    test_seen();
    test_policy();
    test_hold();
    test_log();
    rmdir(dir);
    puts("dockperf host checks passed: config, seen, policy, hold, log.");
    return 0;
}
