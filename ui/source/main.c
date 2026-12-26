// dockperf-ui: DockPerf's frontend, a text console NRO started from hbmenu. Screens: status, the
// games DockPerf has seen and their exceptions, [default], the in-game module and kaihen.ini's
// whitelist, kaiHEN's plugins, and the log. NRO and game never run together, so a change applies
// at the game's next launch; a kaihen.ini change at the next HEN reload, or reboot and Kaihen run.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <switch.h>
#include <kaihen.h>

#include "client.h"
#include "games.h"
#include "installed.h"
#include "kaihen_ini.h"
#include "module.h"
#include "plugins.h"
#include "rates.h"

#define UI_VERSION "1"
#define SEEN_PATH "sdmc:/kaihen/config/dockperf-seen.ini"
#define KAIHEN_INI_PATH "sdmc:/kaihen/config/kaihen.ini"
#define LOG_PATH "sdmc:/kaihen/logs/dockperf.log"
#define VESPER_ROOT "sdmc:/ns2jb-modloader"
#define PLUGINS_DIR "sdmc:/kaihen/plugins"
#define PLUGIN_STATUS_PATH "sdmc:/kaihen/plugin-status.txt"
// The console's size in characters, read at start; ROWS is the last row a page fills before the
// message and key lines at the bottom.
static int screen_columns = 80, screen_rows = 45;
#define COLUMNS screen_columns
#define ROWS (screen_rows - 1)

// The module this frontend installs: hook/build/subsdk, bundled by source/module_blob.s.
extern const uint8_t dockperf_module_start[], dockperf_module_end[];

typedef enum { ScreenMenu, ScreenStatus, ScreenGames, ScreenEditor, ScreenModule, ScreenPlugins, ScreenLog } Screen;
#define MENU_ITEMS 6

// A plugin's state when HEN did not say (an older kaiHEN, or no answer).
#define PLUGIN_STATE_UNKNOWN 0xFFFFFFFFu

// One field of a profile in the editor. For an exception, -1 means "from [default]".
enum { FieldMode, FieldNotify, FieldCpu, FieldGpu, FieldMem, FieldCount };

typedef struct {
    bool is_default;
    int game; // index into games, -1 for [default]
    DockPerfKey key;
    bool exists;       // the exception is in the file
    int64_t value[FieldCount]; // -1: from [default] (exceptions only)
    int whitelist;     // kaihen.ini: 1 / 0, -1 when the program cannot have the module
    int whitelist_saved;
    bool dirty;
    int row;
} Editor;

static struct {
    Screen screen;
    int menu_row;
    Client client;
    DockPerfProfile defaults;
    Game games[GAMES_MAX];
    InstalledProgram installed[INSTALLED_MAX];
    unsigned installed_count;
    unsigned game_count;
    int game_row, game_top;
    Editor editor;
    char *kaihen_ini; // the file's text, "" when missing
    ModuleInfo module;
    int module_row, module_top;
    PluginEntry plugins[PLUGINS_MAX];
    u32 plugin_state[PLUGINS_MAX]; // HenPluginState, or PLUGIN_STATE_UNKNOWN
    unsigned plugin_count;
    Result hen_rc;                 // opening HEN's homebrew session
    int plugin_row;
    bool reload_armed;             // A pressed once on the reload row
    bool hen_reloaded;             // this app's sessions are gone: close it from HOME
    char reload_text[160];
    char log_lines[256][512];
    unsigned log_count;
    int log_top, log_left;
    char message[160];
    bool redraw;
} app;

//----------------------------------------------------------------------------- helpers

static void say(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(app.message, sizeof(app.message), format, args);
    va_end(args);
}

static void hex(const uint8_t *bytes, unsigned size, char *out)
{
    for (unsigned i = 0; i < size; i++)
        sprintf(out + i * 2, "%02X", bytes[i]);
}

static char *read_text(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file)
        return strdup("");
    fseek(file, 0, SEEK_END);
    const long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    char *text = malloc(size > 0 ? (size_t)size + 1 : 1);
    if (!text) {
        fclose(file);
        return strdup("");
    }
    const size_t read = size > 0 ? fread(text, 1, (size_t)size, file) : 0;
    text[read] = '\0';
    fclose(file);
    return text;
}

// Writes path.tmp, then replaces path with it (FS's rename does not replace a file).
static bool write_text(const char *path, const char *text)
{
    char temp[256];
    snprintf(temp, sizeof(temp), "%s.tmp", path);
    FILE *file = fopen(temp, "wb");
    if (!file)
        return false;
    const size_t size = strlen(text);
    bool ok = fwrite(text, 1, size, file) == size;
    ok = fclose(file) == 0 && ok;
    if (!ok || (unlink(path) != 0 && access(path, F_OK) == 0)) {
        unlink(temp);
        return false;
    }
    return rename(temp, path) == 0;
}

static const char *mode_name(int64_t mode)
{
    return mode == DockPerfMode_Docked ? "docked" : mode == DockPerfMode_Handheld ? "handheld" : "system";
}

static void field_text(int field, int64_t value, char *out, unsigned size)
{
    switch (field) {
        case FieldMode: snprintf(out, size, "%s", mode_name(value)); break;
        case FieldNotify: snprintf(out, size, "%s", value ? "on" : "off"); break;
        default: rates_format((uint32_t)value, out, size); break;
    }
}

static int64_t profile_field(const DockPerfProfile *profile, int field)
{
    switch (field) {
        case FieldMode: return profile->mode;
        case FieldNotify: return profile->notify;
        case FieldCpu: return profile->cpu_hz;
        case FieldGpu: return profile->gpu_hz;
        default: return profile->mem_hz;
    }
}

static const uint32_t field_bit[FieldCount] = {
    DockPerfField_Mode, DockPerfField_Notify, DockPerfField_Cpu, DockPerfField_Gpu, DockPerfField_Mem,
};

static int find_game(const uint8_t *build_id)
{
    for (unsigned i = 0; i < app.game_count; i++) {
        if (!memcmp(app.games[i].build_id, build_id, DOCKPERF_BUILD_ID_SIZE))
            return (int)i;
    }
    return -1;
}

static DockPerfKey build_key(const Game *game)
{
    DockPerfKey key = { .kind = DockPerfKey_Build };
    memcpy(key.key, game->build_id, DOCKPERF_BUILD_ID_SIZE);
    return key;
}

static DockPerfKey program_key(uint64_t program_id)
{
    DockPerfKey key = { .kind = DockPerfKey_Program };
    memcpy(key.key, &program_id, sizeof(program_id));
    return key;
}

// Names the games KaiVesper's folders did not from the system's titles. A KaiVesper host's title
// is the host's, not the game it ran, so a host's program ID keeps its "Program" label.
static void name_from_system(void)
{
    for (unsigned g = 0; g < app.game_count; g++) {
        Game *game = &app.games[g];
        for (unsigned i = 0; i < app.installed_count && !game->name[0]; i++) {
            const InstalledProgram *p = &app.installed[i];
            if (p->program_id == game->program_id && !p->vesper_host && p->name[0])
                snprintf(game->name, sizeof(game->name), "%s", p->name);
        }
    }
}

static void reload(void)
{
    if (!client_get_profile(&app.client, &(DockPerfKey){ .kind = DockPerfKey_Default }, &app.defaults))
        memset(&app.defaults, 0, sizeof(app.defaults));
    const GamesPaths paths = { .seen = SEEN_PATH, .vesper_root = VESPER_ROOT,
                               .vesper_config = "sdmc:/vesper", .kaihen_contents = "sdmc:/kaihen/contents" };
    app.game_count = games_load(&paths, app.games, GAMES_MAX);
    app.installed_count = installed_load(app.installed, INSTALLED_MAX);
    name_from_system();
    free(app.kaihen_ini);
    app.kaihen_ini = read_text(KAIHEN_INI_PATH);
    module_inspect(MODULE_DIR, dockperf_module_start + 0x40, &app.module);
}

//----------------------------------------------------------------------------- drawing

static void header(const char *title)
{
    consoleClear();
    const char *state = app.client.state == ClientOnline ? "backend running" :
                        app.client.state == ClientMismatch ? "backend protocol mismatch: read only" :
                        "backend not running: editing dockperf.ini";
    printf("\x1b[36mDockPerf\x1b[0m  %s    \x1b[33m%s\x1b[0m\n", title, state);
    printf("%.*s\n", COLUMNS - 1,
           "-------------------------------------------------------------------------------");
}

// The message and the keys, right under the page: a cursor move to the bottom row left them off
// the screen on the console.
static void footer(const char *keys)
{
    printf("\n");
    if (app.message[0])
        printf("\x1b[33m%.*s\x1b[0m\n", COLUMNS - 1, app.message);
    printf("\x1b[36m%s   + exit\x1b[0m\n", keys); // + quits from every page
}

static void row_marker(bool selected)
{
    printf(selected ? "\x1b[32m> " : "  ");
}

static void draw_menu(void)
{
    header("ui " UI_VERSION);
    static const char *const items[MENU_ITEMS] = { "Status", "Games", "Default settings", "Module and whitelist",
                                                   "Plugins", "Log" };
    for (int i = 0; i < MENU_ITEMS; i++) {
        row_marker(app.menu_row == i);
        printf("%s\x1b[0m\n", items[i]);
    }
    printf("\nChanges apply when a game starts. The game must be closed while this app runs.\n");
    if (app.client.state == ClientOffline)
        printf("\nThe backend did not answer (0x%08X). Edits go to dockperf.ini directly.\n",
               (unsigned)app.client.open_rc);
    footer("A open");
}

static void draw_status(void)
{
    header("Status");
    if (app.client.state != ClientOnline) {
        printf("No live status without the backend.\n");
        if (app.client.state == ClientMismatch)
            printf("Backend protocol %u, this app speaks %u: update both.\n", (unsigned)app.client.protocol,
                   DOCKPERF_PROTOCOL_VERSION);
        footer("B back");
        return;
    }
    DockPerfStatus s;
    DockPerfLogInfo log;
    const bool ok = client_status(&app.client, &s);
    client_log_info(&app.client, &log);
    printf("Backend version %u, protocol %u\n\n", (unsigned)app.client.backend_version,
           (unsigned)app.client.protocol);
    if (!ok) {
        printf("GetStatus failed.\n");
        footer("B back");
        return;
    }
    char id[33], cpu[24], gpu[24], mem[24];
    hex(s.build_id, DOCKPERF_BUILD_ID_SIZE, id);
    const int game = find_game(s.build_id);
    char label[GAME_NAME_SIZE] = "";
    if (game >= 0)
        games_label(&app.games[game], label, sizeof(label));
    printf("Program     %016llX  %s\n", (unsigned long long)s.program_id, label);
    printf("Build ID    %s\n", id);
    printf("Profile     %s (from %s)\n", mode_name(s.mode),
           s.source == DockPerfKey_Build ? "[build]" : s.source == DockPerfKey_Program ? "[game]" : "[default]");
    printf("Reported    operation %s, performance %s\n",
           s.report_op == DOCKPERF_REPORT_PASSTHROUGH ? "real" : s.report_op ? "console" : "handheld",
           s.report_perf == DOCKPERF_REPORT_PASSTHROUGH ? "real" : s.report_perf ? "boost" : "normal");
    printf("\nPower       %s%s\n", s.flags & DockPerfStatus_Plugged ? "plugged in" : "battery",
           s.flags & DockPerfStatus_RealDocked ? ", in the dock" : "");
    printf("Focus       %s\n", s.flags & DockPerfStatus_Focus ? "in focus" : "not in focus");
    rates_format(s.cpu_hz, cpu, sizeof(cpu));
    rates_format(s.gpu_hz, gpu, sizeof(gpu));
    rates_format(s.mem_hz, mem, sizeof(mem));
    printf("Clocks      CPU %s, GPU %s, memory %s\n", cpu, gpu, mem);
    if (s.soc_mc != INT32_MIN)
        printf("SoC         %d.%d C\n", (int)(s.soc_mc / 1000), (int)(s.soc_mc % 1000 / 100));
    printf("Hold        %s%s%s\n", s.flags & DockPerfStatus_Holding ? "holding" : "not holding",
           s.flags & DockPerfStatus_Hot ? ", too hot" : "", s.flags & DockPerfStatus_Failed ? ", failed" : "");
    printf("Module      %s\n", s.flags & DockPerfStatus_Module ? "registered" : "not registered");
    printf("\nLog         %s, %llu bytes on SD, %u lines lost\n", log.enabled ? "on" : "off",
           (unsigned long long)log.sd_size, (unsigned)log.lost);
    printf("\n\x1b[37mWhile this app runs, the program above is the one hbmenu runs in.\x1b[0m\n");
    footer("B back   (refreshes every second)");
}

static void draw_games(void)
{
    header("Games");
    if (!app.game_count) {
        printf("No games yet. DockPerf lists a game after its first launch.\n");
        footer("B back");
        return;
    }
    const int visible = ROWS - 6;
    if (app.game_row < app.game_top)
        app.game_top = app.game_row;
    if (app.game_row >= app.game_top + visible)
        app.game_top = app.game_row - visible + 1;
    printf("  %-44s %-16s %s\n", "Game", "Program ID", "Exception/Module");
    for (int i = app.game_top; i < (int)app.game_count && i < app.game_top + visible; i++) {
        const Game *game = &app.games[i];
        char label[GAME_NAME_SIZE];
        games_label(game, label, sizeof(label));
        DockPerfProfile profile;
        const DockPerfKey key = build_key(game);
        const bool exception = client_get_profile(&app.client, &key, &profile);
        row_marker(app.game_row == i);
        printf("%-44.44s %016llX %s%s\x1b[0m\n", label, (unsigned long long)game->program_id,
               exception ? (profile.set_mask & DockPerfField_Mode ? mode_name(profile.mode) : "custom") : "-",
               kaihen_ini_attaches(app.kaihen_ini, game->program_id) ? "  +module" : "");
    }
    footer("A edit   B back");
}

static void draw_editor(void)
{
    Editor *e = &app.editor;
    char title[96];
    if (e->is_default)
        snprintf(title, sizeof(title), "Default settings");
    else {
        char label[GAME_NAME_SIZE];
        games_label(&app.games[e->game], label, sizeof(label));
        snprintf(title, sizeof(title), "%.60s", label);
    }
    header(title);
    if (!e->is_default) {
        const Game *game = &app.games[e->game];
        char id[33];
        hex(game->build_id, DOCKPERF_BUILD_ID_SIZE, id);
        printf("Build ID %s   Program %016llX   %u launches\n", id, (unsigned long long)game->program_id,
               game->launches);
        DockPerfProfile program;
        const DockPerfKey key = program_key(game->program_id);
        if (client_get_profile(&app.client, &key, &program))
            printf("\x1b[33mA [game.%016llX] exception also exists; this build's settings win.\x1b[0m\n",
                   (unsigned long long)game->program_id);
        printf("%s\n\n", e->exists ? "This game has its own settings." : "This game uses the default settings.");
    } else {
        printf("Every game without its own settings uses these.\n\n");
    }
    static const char *const names[FieldCount] = { "Mode", "Notify", "CPU", "GPU", "Memory" };
    int row = 0;
    for (int f = 0; f < FieldCount; f++, row++) {
        char value[48];
        row_marker(e->row == row);
        if (e->value[f] < 0) {
            char inherited[24];
            field_text(f, profile_field(&app.defaults, f), inherited, sizeof(inherited));
            snprintf(value, sizeof(value), "default (%s)", inherited);
        } else {
            field_text(f, e->value[f], value, sizeof(value));
        }
        printf("%-10s < %-24s >\x1b[0m\n", names[f], value);
    }
    if (!e->is_default) {
        row_marker(e->row == row++);
        if (e->whitelist < 0)
            printf("%-10s   n/a: only 04... program IDs load it\x1b[0m\n", "Module");
        else
            printf("%-10s < %-24s >\x1b[0m\n", "Module", e->whitelist ? "load (kaihen.ini)" : "do not load");
    }
    printf("\n");
    row_marker(e->row == row++);
    printf("[ Save ]\x1b[0m\n");
    if (!e->is_default && e->exists) {
        row_marker(e->row == row++);
        printf("[ Remove this game's settings ]\x1b[0m\n");
    }
    printf("\n\x1b[37mMode docked: report docked and hold the clocks while plugged in handheld.\n"
           "Mode system: DockPerf changes nothing. Mode handheld: always report handheld.\n"
           "Clocks offered are the rates read on the console; system leaves a clock alone.\x1b[0m\n");
    if (!e->is_default && e->whitelist >= 0)
        printf("\x1b[37mModule: kaihen.ini [game.%016llX]; applies at a HEN reload (Plugins) or reboot.\n"
               "Under KaiVesper this is the host's ID: every game on the host loads the module.\n"
               "Never add the game that starts Kaihen.\x1b[0m\n",
               (unsigned long long)app.games[e->game].program_id);
    footer(e->dirty ? "Left/Right change   A select   B back (unsaved changes are dropped)"
                    : "Left/Right change   A select   B back");
}

// What the installed subsdk is. kaiHEN 94ad64a5+ keeps its builds beside it, so its module is
// known by build ID. Another build ID with those builds or a backup in place is an earlier DockPerf
// build (an install made the backup); with neither it is an earlier kaiHEN's own module.
static const char *module_state_text(const ModuleInfo *info)
{
    if (info->state == ModuleCurrent)
        return "this DockPerf build";
    if (info->state == ModuleMissing)
        return "missing";
    if (info->state == ModuleKaihen)
        return "kaiHEN's module (DockPerf not installed)";
    return info->backup || info->kaihen_builds ? "an older DockPerf build: Install updates it"
                                               : "kaiHEN's module (DockPerf not installed)";
}

#define CANDIDATES_MAX (KAIHEN_INI_MAX_GAMES + GAMES_MAX + INSTALLED_MAX)

static void add_candidate(uint64_t *out, unsigned *count, unsigned max, uint64_t id)
{
    if (id >> 56 != 0x04 || *count >= max)
        return;
    for (unsigned i = 0; i < *count; i++) {
        if (out[i] == id)
            return;
    }
    out[(*count)++] = id;
}

// The program IDs the whitelist rows offer, each once: those kaihen.ini lists, the Switch 2 games
// seen, then the installed Switch 2 games and KaiVesper hosts not played yet.
static unsigned whitelist_candidates(uint64_t *out, unsigned max)
{
    unsigned count = kaihen_ini_attached_games(app.kaihen_ini, out, max);
    for (unsigned g = 0; g < app.game_count; g++)
        add_candidate(out, &count, max, app.games[g].program_id);
    for (unsigned i = 0; i < app.installed_count; i++)
        add_candidate(out, &count, max, app.installed[i].program_id);
    return count;
}

// The games seen under a program ID: the first one's name, and how many more there are.
static void program_label(uint64_t id, char *out, unsigned size)
{
    unsigned found = 0;
    char first[GAME_NAME_SIZE] = "";
    for (unsigned g = 0; g < app.game_count; g++) {
        if (app.games[g].program_id != id)
            continue;
        if (!found++)
            games_label(&app.games[g], first, sizeof(first));
    }
    if (found > 1) {
        snprintf(out, size, "%.40s (+%u more on this host)", first, found - 1);
        return;
    }
    if (found) {
        snprintf(out, size, "%s", first);
        return;
    }
    for (unsigned i = 0; i < app.installed_count; i++) {
        if (app.installed[i].program_id == id) {
            snprintf(out, size, "%.44s (not played yet)", app.installed[i].name[0] ? app.installed[i].name : "?");
            return;
        }
    }
    snprintf(out, size, "(not played yet)");
}

#define MODULE_ACTIONS 3   // install, restore, [modules] attach
#define WHITELIST_ROWS 20

static void draw_module(void)
{
    header("Module and whitelist");
    char carried[33], installed[33];
    hex(dockperf_module_start + 0x40, DOCKPERF_BUILD_ID_SIZE, carried);
    hex(app.module.build_id, DOCKPERF_BUILD_ID_SIZE, installed);
    printf("Installed   %s\n", module_state_text(&app.module));
    if (app.module.state != ModuleMissing)
        printf("            build ID %s\n", installed);
    printf("This app    build ID %s\n", carried);
    printf("kaiHEN's   %s\n\n", app.module.kaihen_builds ? "subsdk_fps and subsdk_cpu beside it (kaiHEN keeps them)"
                             : app.module.backup        ? "subsdk.kaihen (kept by DockPerf's first install)"
                                                        : "none");
    row_marker(app.module_row == 0);
    printf("[ Install this DockPerf module ]\x1b[0m\n");
    row_marker(app.module_row == 1);
    printf("[ Restore kaiHEN's module%s ]\x1b[0m\n", app.module.kaihen_builds ? " (subsdk_fps)" : "");
    printf("\x1b[37mA module change applies when the game starts again.\x1b[0m\n\n");

    // kaiHEN 94ad64a5+ loads attach into every game when kaihen.ini does not say otherwise, and
    // DockPerf's module is attach: the whitelist below only holds with [modules] attach = 0.
    const int setting = kaihen_ini_global_attach_setting(app.kaihen_ini);
    const int global = kaihen_ini_global_attach(app.kaihen_ini);
    row_marker(app.module_row == 2);
    printf("[ [modules] attach = %d%s ]\x1b[0m%s\n", global, setting < 0 ? " (not set: kaiHEN's default)" : "",
           global ? "  \x1b[31mevery game loads the module, the one\n  that starts Kaihen too: A sets 0\x1b[0m"
                  : "  only the games below");
    printf("Whitelist (kaihen.ini): games that load the module.\n");
    static uint64_t ids[CANDIDATES_MAX];
    const unsigned count = whitelist_candidates(ids, CANDIDATES_MAX);
    if (!count)
        printf("  No Switch 2 games found.\n");
    // Keep the selected row on screen.
    const int selected = app.module_row - MODULE_ACTIONS;
    if (selected >= 0 && selected < app.module_top)
        app.module_top = selected;
    if (selected >= app.module_top + WHITELIST_ROWS)
        app.module_top = selected - WHITELIST_ROWS + 1;
    if (app.module_top > 0)
        printf("  ... %d more above\n", app.module_top);
    for (unsigned i = (unsigned)app.module_top; i < count && i < (unsigned)app.module_top + WHITELIST_ROWS; i++) {
        const int own = kaihen_ini_game_attach(app.kaihen_ini, ids[i]);
        char label[80];
        program_label(ids[i], label, sizeof(label));
        row_marker(app.module_row == (int)(MODULE_ACTIONS + i));
        printf("[%c] %016llX  %.52s\x1b[0m\n", own == 1 ? 'x' : ' ', (unsigned long long)ids[i], label);
    }
    if (count > (unsigned)app.module_top + WHITELIST_ROWS)
        printf("  ... %u more below\n", count - (unsigned)app.module_top - WHITELIST_ROWS);
    printf("\n\x1b[37mA whitelist change applies at a HEN reload (Plugins page) or a reboot.\n"
           "Under KaiVesper the ID is the host's: every game on it loads the module.\n"
           "Never add the game that starts Kaihen.\x1b[0m\n");
    footer("A select / toggle   B back");
}

static void load_log(void)
{
    app.log_count = 0;
    FILE *file = fopen(LOG_PATH, "rb");
    if (!file)
        return;
    // The tail: the last lines that fit the buffer.
    fseek(file, 0, SEEK_END);
    const long size = ftell(file);
    const long start = size > 64 * 1024 ? size - 64 * 1024 : 0;
    fseek(file, start, SEEK_SET);
    char line[512];
    bool skip_partial = start > 0;
    while (fgets(line, sizeof(line), file)) {
        const bool complete = strchr(line, '\n') != NULL;
        if (skip_partial) {
            skip_partial = !complete;
            continue;
        }
        line[strcspn(line, "\r\n")] = '\0';
        if (app.log_count == 256) {
            memmove(app.log_lines[0], app.log_lines[1], sizeof(app.log_lines[0]) * 255);
            app.log_count--;
        }
        snprintf(app.log_lines[app.log_count++], sizeof(app.log_lines[0]), "%s", line);
        // A line longer than the buffer: drop the rest of it.
        while (!complete && fgets(line, sizeof(line), file) && !strchr(line, '\n'))
            ;
    }
    fclose(file);
    const int visible = ROWS - 5;
    app.log_top = app.log_count > (unsigned)visible ? (int)app.log_count - visible : 0;
    app.log_left = 0;
}

static void draw_log(void)
{
    header("Log");
    const int visible = ROWS - 5;
    if (!app.log_count)
        printf("No log at " LOG_PATH ".\n");
    for (int i = app.log_top; i < (int)app.log_count && i < app.log_top + visible; i++) {
        const char *line = app.log_lines[i];
        const int length = (int)strlen(line);
        printf("%.*s\n", COLUMNS - 1, app.log_left < length ? line + app.log_left : "");
    }
    footer("Up/Down scroll   Left/Right shift   X reload   B back");
}


//----------------------------------------------------------------------------- plugins

// HEN's homebrew session, through the RO session hbloader gives the NRO (borrowed: not closed).
static Result open_hen(Service *out)
{
    Service ro;
    Result rc = kaihenGetRoSession(&ro);
    return R_SUCCEEDED(rc) ? kaihenOpenHomebrewSession(&ro, out) : rc;
}

static HenPluginName plugin_name(const char *name)
{
    HenPluginName out = { 0 };
    memcpy(out.name, name, strnlen(name, sizeof(out.name) - 1));
    return out;
}

// The plugin folders from the SD card, and each one's state from HEN.
static void load_plugins(void)
{
    char *status = read_text(PLUGIN_STATUS_PATH);
    app.plugin_count = plugins_scan(PLUGINS_DIR, status, app.plugins, PLUGINS_MAX);
    free(status);
    for (unsigned i = 0; i < PLUGINS_MAX; i++)
        app.plugin_state[i] = PLUGIN_STATE_UNKNOWN;
    Service hen;
    app.hen_rc = open_hen(&hen);
    if (R_FAILED(app.hen_rc))
        return;
    for (unsigned i = 0; i < app.plugin_count; i++) {
        const HenPluginName name = plugin_name(app.plugins[i].name);
        HenPluginProcess process;
        if (R_SUCCEEDED(henGetPluginProcess(&hen, &name, &process)))
            app.plugin_state[i] = process.state;
    }
    serviceClose(&hen);
}

static const char *plugin_state_text(u32 state)
{
    switch (state) {
        case HenPluginState_Stopped: return "stopped";
        case HenPluginState_Running: return "running";
        case HenPluginState_Unknown: return "unknown";
        case HenPluginState_Closing: return "closing";
        default: return "?";
    }
}

static void draw_plugins(void)
{
    header("Plugins");
    if (R_FAILED(app.hen_rc))
        printf("\x1b[31mHEN did not answer (0x%08X): states unknown, actions unavailable.\x1b[0m\n",
               (unsigned)app.hen_rc);
    printf(PLUGINS_DIR ", in start order:\n\n");
    printf("  %-28s %-9s %s\n", "Plugin", "State", "At boot");
    if (!app.plugin_count)
        printf("  No plugins.\n");
    for (unsigned i = 0; i < app.plugin_count; i++) {
        const PluginEntry *p = &app.plugins[i];
        row_marker(app.plugin_row == (int)i);
        printf("%-28.28s %-9s %-7s%s%s\x1b[0m\n", p->name, plugin_state_text(app.plugin_state[i]),
               p->manual ? "manual" : "start", p->pending ? "  new .nso waiting" : "",
               !p->has_nso && !p->pending ? "  no .nso" : "");
        if (app.plugin_row == (int)i && p->status[0])
            printf("\x1b[37m    at start: %.*s\x1b[0m\n", COLUMNS - 17, p->status);
    }
    printf("\n");
    row_marker(app.plugin_row == (int)app.plugin_count);
    printf("[ Reload HEN ]\x1b[0m%s\n", app.reload_armed ? "  \x1b[31mpress A again to reload\x1b[0m" : "");
    printf("\n\x1b[37mRestart reads the .nso on the SD card now: copy a new one into its folder\n"
           "(or into plugins/), then restart it. \"At boot\" is flags/manual.flag: a manual\n"
           "plugin starts only from here. It applies at the next boot or HEN reload.\n"
           "Stopping DockPerf gives the clocks back first.\n"
           "A HEN reload loads /kaihen/bin again, reads kaihen.ini (the whitelist too) and\n"
           "restarts every plugin not manual. Then close this software from HOME.\x1b[0m\n");
    footer("A start/restart   X stop   R end now   Y at boot   B back");
}

static void draw_reloaded(void)
{
    consoleClear();
    printf("\x1b[36mDockPerf\x1b[0m  HEN reloaded\n\n%s\n\n", app.reload_text);
    printf("\x1b[33mThis app's sessions belonged to the old HEN, hbmenu's too.\n"
           "Press HOME and close this software. Do not return to hbmenu.\x1b[0m\n");
}

static void draw(void)
{
    switch (app.screen) {
        case ScreenMenu: draw_menu(); break;
        case ScreenStatus: draw_status(); break;
        case ScreenGames: draw_games(); break;
        case ScreenEditor: draw_editor(); break;
        case ScreenModule: draw_module(); break;
        case ScreenPlugins: draw_plugins(); break;
        case ScreenLog: draw_log(); break;
    }
    if (app.hen_reloaded)
        draw_reloaded();
    // The key line ends without a newline: flush it, or it waits in stdout's buffer.
    fflush(stdout);
    consoleUpdate(NULL);
}

//----------------------------------------------------------------------------- the editor

static void open_editor(int game)
{
    Editor *e = &app.editor;
    memset(e, 0, sizeof(*e));
    e->game = game;
    e->is_default = game < 0;
    e->whitelist = -1;
    DockPerfProfile profile;
    if (e->is_default) {
        e->key = (DockPerfKey){ .kind = DockPerfKey_Default };
        profile = app.defaults;
        for (int f = 0; f < FieldCount; f++)
            e->value[f] = profile_field(&profile, f);
    } else {
        const Game *g = &app.games[game];
        e->key = build_key(g);
        e->exists = client_get_profile(&app.client, &e->key, &profile);
        for (int f = 0; f < FieldCount; f++)
            e->value[f] = e->exists && (profile.set_mask & field_bit[f]) ? profile_field(&profile, f) : -1;
        if (g->program_id >> 56 == 0x04)
            e->whitelist = kaihen_ini_game_attach(app.kaihen_ini, g->program_id) == 1;
    }
    e->whitelist_saved = e->whitelist;
    app.screen = ScreenEditor;
}

static int editor_rows(const Editor *e)
{
    return FieldCount + (e->is_default ? 1 : 2 + (e->exists ? 1 : 0));
}

// Cycles a field through its values: "from [default]" first for an exception, then the modes,
// off/on, or the offered rates. A value not on the list (set by hand in the file) moves to the
// first or the last.
static void change_field(Editor *e, int field, int step)
{
    int64_t options[RATES_MAX + 4];
    int count = 0;
    if (!e->is_default)
        options[count++] = -1;
    if (field == FieldMode) {
        options[count++] = DockPerfMode_System;
        options[count++] = DockPerfMode_Docked;
        options[count++] = DockPerfMode_Handheld;
    } else if (field == FieldNotify) {
        options[count++] = 0;
        options[count++] = 1;
    } else {
        DockPerfClockRange range;
        client_clock_range(&app.client, field - FieldCpu, &range);
        uint32_t offered[RATES_MAX];
        const unsigned rates = rates_offered(field - FieldCpu, &range, offered);
        for (unsigned i = 0; i < rates; i++)
            options[count++] = offered[i];
    }
    int index = -1;
    for (int i = 0; i < count; i++) {
        if (options[i] == e->value[field])
            index = i;
    }
    if (index < 0)
        index = step > 0 ? count - 1 : 0;
    e->value[field] = options[(index + step + count) % count];
    e->dirty = true;
}

static bool save_whitelist(const Editor *e)
{
    const Game *game = &app.games[e->game];
    char *next = kaihen_ini_set_game_attach(app.kaihen_ini, game->program_id, e->whitelist == 1);
    if (!next || !write_text(KAIHEN_INI_PATH, next)) {
        free(next);
        return false;
    }
    free(app.kaihen_ini);
    app.kaihen_ini = next;
    return true;
}

static void save_editor(void)
{
    Editor *e = &app.editor;
    if (!client_writable(&app.client)) {
        say("Read only: the backend speaks another protocol.");
        return;
    }
    DockPerfProfile profile = { .key = e->key };
    for (int f = 0; f < FieldCount; f++) {
        if (e->value[f] < 0)
            continue;
        profile.set_mask |= field_bit[f];
        switch (f) {
            case FieldMode: profile.mode = (uint8_t)e->value[f]; break;
            case FieldNotify: profile.notify = (uint8_t)e->value[f]; break;
            case FieldCpu: profile.cpu_hz = (uint32_t)e->value[f]; break;
            case FieldGpu: profile.gpu_hz = (uint32_t)e->value[f]; break;
            case FieldMem: profile.mem_hz = (uint32_t)e->value[f]; break;
        }
    }
    Result rc = 0;
    if (!e->is_default && !profile.set_mask)
        rc = e->exists ? client_delete_profile(&app.client, &e->key) : 0;
    else
        rc = client_set_profile(&app.client, &profile);
    if (R_FAILED(rc)) {
        say("Saving failed: 0x%08X", (unsigned)rc);
        return;
    }
    const bool whitelist_changed = !e->is_default && e->whitelist >= 0 && e->whitelist != e->whitelist_saved;
    const bool whitelist_ok = !whitelist_changed || save_whitelist(e);
    if (whitelist_changed && whitelist_ok)
        e->whitelist_saved = e->whitelist;
    if (e->is_default)
        client_get_profile(&app.client, &e->key, &app.defaults);
    else
        e->exists = profile.set_mask != 0;
    e->dirty = !whitelist_ok;
    if (!whitelist_ok)
        say("Settings saved, but kaihen.ini could not be written.");
    else if (whitelist_changed)
        say("Saved. Applies at the game's next launch; kaihen.ini at a HEN reload or reboot.");
    else
        say("Saved. Settings apply at the game's next launch.");
    if (e->row >= editor_rows(e))
        e->row = editor_rows(e) - 1;
}

static void remove_exception(void)
{
    Editor *e = &app.editor;
    const Result rc = client_delete_profile(&app.client, &e->key);
    if (R_FAILED(rc)) {
        say("Removing failed: 0x%08X", (unsigned)rc);
        return;
    }
    for (int f = 0; f < FieldCount; f++)
        e->value[f] = -1;
    e->exists = false;
    e->dirty = false;
    e->row = 0;
    say("Removed: the game uses the default settings from its next launch.");
}

static void editor_input(u64 down)
{
    Editor *e = &app.editor;
    const int rows = editor_rows(e);
    const int whitelist_row = e->is_default ? -1 : FieldCount;
    const int save_row = e->is_default ? FieldCount : FieldCount + 1;
    if (down & HidNpadButton_AnyUp)
        e->row = (e->row + rows - 1) % rows;
    if (down & HidNpadButton_AnyDown)
        e->row = (e->row + 1) % rows;
    const int step = down & HidNpadButton_AnyRight ? 1 : down & HidNpadButton_AnyLeft ? -1 : 0;
    if (step && e->row < FieldCount)
        change_field(e, e->row, step);
    if (step && e->row == whitelist_row && e->whitelist >= 0) {
        e->whitelist = !e->whitelist;
        e->dirty = true;
    }
    if (down & HidNpadButton_A) {
        if (e->row == save_row)
            save_editor();
        else if (e->row == save_row + 1)
            remove_exception();
        else if (e->row < FieldCount)
            change_field(e, e->row, 1);
        else if (e->row == whitelist_row && e->whitelist >= 0) {
            e->whitelist = !e->whitelist;
            e->dirty = true;
        }
    }
    if (down & HidNpadButton_B)
        app.screen = e->is_default ? ScreenMenu : ScreenGames;
}

//----------------------------------------------------------------------------- input

static void module_input(u64 down)
{
    static uint64_t ids[CANDIDATES_MAX];
    const unsigned count = whitelist_candidates(ids, CANDIDATES_MAX);
    const int rows = MODULE_ACTIONS + (int)count;
    if (app.module_row >= rows)
        app.module_row = rows - 1;
    if (down & HidNpadButton_AnyUp)
        app.module_row = (app.module_row + rows - 1) % rows;
    if (down & HidNpadButton_AnyDown)
        app.module_row = (app.module_row + 1) % rows;
    if ((down & HidNpadButton_A) && app.module_row >= MODULE_ACTIONS) {
        const uint64_t id = ids[app.module_row - MODULE_ACTIONS];
        const bool attach = kaihen_ini_game_attach(app.kaihen_ini, id) != 1;
        char *next = kaihen_ini_set_game_attach(app.kaihen_ini, id, attach);
        if (next && write_text(KAIHEN_INI_PATH, next)) {
            free(app.kaihen_ini);
            app.kaihen_ini = next;
            say("%s %016llX. Reload HEN (Plugins) or reboot to apply.", attach ? "Added" : "Removed",
                (unsigned long long)id);
        } else {
            free(next);
            say("Could not write kaihen.ini.");
        }
        return;
    }
    if ((down & HidNpadButton_A) && app.module_row == 2) {
        const bool attach = kaihen_ini_global_attach(app.kaihen_ini) != 1;
        char *next = kaihen_ini_set_global_attach(app.kaihen_ini, attach);
        if (next && write_text(KAIHEN_INI_PATH, next)) {
            free(app.kaihen_ini);
            app.kaihen_ini = next;
            say("[modules] attach = %d. Reload HEN (Plugins) or reboot to apply.", attach);
        } else {
            free(next);
            say("Could not write kaihen.ini.");
        }
        return;
    }
    if (down & HidNpadButton_A) {
        const char *error = "";
        bool ok;
        if (app.module_row == 0)
            ok = module_install(MODULE_DIR, dockperf_module_start,
                                (size_t)(dockperf_module_end - dockperf_module_start), &error);
        else
            ok = module_restore(MODULE_DIR, &error);
        if (ok)
            say(app.module_row == 0 ? "Installed. Start the game again to load it."
                                    : "Restored kaiHEN's module.");
        else
            say("Failed: %s", error);
        module_inspect(MODULE_DIR, dockperf_module_start + 0x40, &app.module);
    }
    if (down & HidNpadButton_B)
        app.screen = ScreenMenu;
}


// Waits for the plugin action HEN accepted, up to 30 s: a stop waits up to 5 s for the plugin to
// close, a start up to 5 s for it to be ready.
static Result follow_action(Service *hen, HenPluginActionStatus *status)
{
    for (int i = 0; i < 300; i++) {
        const Result rc = henGetPluginActionStatus(hen, status);
        if (R_FAILED(rc))
            return rc;
        if (status->phase == HenPluginActionPhase_Finished)
            return status->result;
        svcSleepThread(100000000LL);
    }
    return MAKERESULT(Module_Libnx, LibnxError_Timeout);
}

static void say_action(const char *name, Result rc, const HenPluginActionStatus *status)
{
    switch (rc) {
        case 0:
            switch (status->outcome) {
                case HenPluginOutcome_Stopped: say("%s stopped.", name); return;
                case HenPluginOutcome_Running: say("%s running.", name); return;
                case HenPluginOutcome_Published: say("%s running; HEN lists its service.", name); return;
                case HenPluginOutcome_NotReady: say("%s runs, but was not ready in 5 s.", name); return;
                case HenPluginOutcome_TooManyServices: say("%s runs, but HEN's service list is full.", name); return;
                default: say("%s: done.", name); return;
            }
        case KAIHEN_RESULT_PLUGIN_STILL_RUNNING:
            say("%s is still closing after 5 s: X again waits 5 s more, R ends it now.", name);
            return;
        case KAIHEN_RESULT_PLUGIN_BUSY:
            say("Another plugin action or a game launch is under way: try again.");
            return;
        case KAIHEN_RESULT_BAD_PLUGIN_FILE:
            say("%s.nso is incomplete or not an NSO: the running plugin was kept.", name);
            return;
        case KAIHEN_RESULT_PLUGIN_EXITED:
            say("%s exited at start, or never took its services.", name);
            return;
        case KAIHEN_RESULT_PLUGIN_UNKNOWN:
            say("HEN cannot tell which process %s is: restart the console.", name);
            return;
        case KAIHEN_RESULT_UNKNOWN_COMMAND:
            say("This kaiHEN cannot start or stop plugins: it needs 94ad64a5 or later.");
            return;
        default:
            say("%s: failed, 0x%08X (stage %u).", name, (unsigned)rc, (unsigned)status->stage);
            return;
    }
}

static void plugin_action(const PluginEntry *p, HenPluginAction action)
{
    static const char *const verbs[] = { "", "Starting", "Stopping", "Restarting", "Ending", "Restarting" };
    say("%s %s...", verbs[action], p->name);
    draw();
    // Our session with the backend ends with it: close it first, open it again after.
    const bool self = !strcmp(p->name, DOCKPERF_PLUGIN_NAME);
    if (self)
        client_close(&app.client);
    HenPluginActionStatus status = { 0 };
    Service hen;
    Result rc = open_hen(&hen);
    if (R_SUCCEEDED(rc)) {
        const HenPluginName name = plugin_name(p->name);
        rc = henRunPluginAction(&hen, &name, action);
        if (R_SUCCEEDED(rc))
            rc = follow_action(&hen, &status);
        serviceClose(&hen);
    }
    char name[PLUGIN_NAME_SIZE];
    snprintf(name, sizeof(name), "%s", p->name); // load_plugins rewrites p
    if (self) {
        client_open(&app.client);
        reload();
    }
    load_plugins();
    say_action(name, rc, &status);
}

// Replaces HEN and RO with the files in /kaihen/bin and restarts the plugins
// (henReloadFromApplication). On success every session this app has is gone.
static void reload_hen(void)
{
    say("Reloading HEN: the plugins stop and start again...");
    draw();
    // RO and its services must not be used during the reload.
    client_close(&app.client);
    Service hen, next;
    Result rc = open_hen(&hen);
    if (R_SUCCEEDED(rc)) {
        rc = henReloadFromApplication(&hen, &next);
        if (R_FAILED(rc))
            serviceClose(&hen);
    }
    if (R_FAILED(rc)) {
        client_open(&app.client);
        say(rc == KAIHEN_RESULT_UNKNOWN_COMMAND ? "This kaiHEN cannot reload: it needs 94ad64a5 or later."
                                                : "Could not reload HEN: 0x%08X.", (unsigned)rc);
        return;
    }
    // The new HEN answers on next once it has started; next closes when the reload fails.
    HenReloadStatus status = { 0 };
    Result wait = henGetReloadStatus(&next, &status);
    for (int i = 0; R_SUCCEEDED(wait) && status.phase == HenReloadPhase_Plugins && i < 300; i++) {
        svcSleepThread(100000000LL);
        wait = henGetReloadStatus(&next, &status);
    }
    if (R_FAILED(wait) || status.phase == HenReloadPhase_Failed) {
        // The new HEN says why when it failed itself (replacing RO); else the old one, which goes on.
        HenReloadStatus old = status;
        if (R_FAILED(wait))
            henGetReloadStatus(&hen, &old);
        serviceClose(&next);
        serviceClose(&hen);
        client_open(&app.client);
        if (old.stage == HenReloadStage_ReplaceRo)
            say("HEN reload failed replacing RO (0x%08X): restart the console.", (unsigned)old.result);
        else
            say("HEN reload failed at stage %u (0x%08X); the old HEN goes on.", (unsigned)old.stage,
                (unsigned)old.result);
        return;
    }
    serviceClose(&next);
    serviceClose(&hen);
    snprintf(app.reload_text, sizeof(app.reload_text),
             "Reload %u since the console started: %u plugins started, %u failed.%s",
             (unsigned)status.reload_count, (unsigned)status.plugins_started, (unsigned)status.plugins_failed,
             status.stage == HenReloadStage_ReplaceRo && status.result ? " The old RO still runs." : "");
    app.hen_reloaded = true;
}

static void plugins_input(u64 down)
{
    const int rows = (int)app.plugin_count + 1; // the plugins, then Reload HEN
    if (app.plugin_row >= rows)
        app.plugin_row = rows - 1;
    if (down & (HidNpadButton_AnyUp | HidNpadButton_AnyDown | HidNpadButton_B | HidNpadButton_X |
                HidNpadButton_Y | HidNpadButton_R))
        app.reload_armed = false;
    if (down & HidNpadButton_AnyUp)
        app.plugin_row = (app.plugin_row + rows - 1) % rows;
    if (down & HidNpadButton_AnyDown)
        app.plugin_row = (app.plugin_row + 1) % rows;
    if (down & HidNpadButton_B) {
        app.screen = ScreenMenu;
        return;
    }
    if (app.plugin_row == (int)app.plugin_count) {
        if (!(down & HidNpadButton_A))
            return;
        if (R_FAILED(app.hen_rc)) {
            say("HEN did not answer: cannot reload.");
            return;
        }
        if (!app.reload_armed) {
            app.reload_armed = true;
            return;
        }
        app.reload_armed = false;
        reload_hen();
        return;
    }
    if (!app.plugin_count)
        return;
    const PluginEntry *p = &app.plugins[app.plugin_row];
    if (down & HidNpadButton_Y) {
        const char *error = "";
        if (!p->has_nso && !p->pending)
            say("%s has no .nso.", p->name);
        else if (plugins_set_manual(PLUGINS_DIR, p->name, !p->manual, &error))
            say("%s: %s from the next boot or HEN reload.", p->name,
                p->manual ? "starts at boot" : "manual (started from here only)");
        else
            say("Failed: %s", error);
        load_plugins();
        return;
    }
    const bool running = app.plugin_state[app.plugin_row] == HenPluginState_Running ||
                         app.plugin_state[app.plugin_row] == HenPluginState_Unknown ||
                         app.plugin_state[app.plugin_row] == HenPluginState_Closing;
    if (!(down & (HidNpadButton_A | HidNpadButton_X | HidNpadButton_R)))
        return;
    if (R_FAILED(app.hen_rc)) {
        say("HEN did not answer: actions unavailable.");
        return;
    }
    if (down & HidNpadButton_A) {
        if (!p->has_nso && !p->pending)
            say("%s has no .nso to start.", p->name);
        else
            plugin_action(p, running ? HenPluginAction_Restart : HenPluginAction_Start);
    } else if (down & HidNpadButton_X) {
        plugin_action(p, HenPluginAction_Stop);
    } else {
        plugin_action(p, HenPluginAction_ForceStop);
    }
}

static void input(u64 down)
{
    if (app.hen_reloaded)
        return; // nothing works with the old HEN's sessions: only HOME
    if (down)
        app.message[0] = '\0';
    switch (app.screen) {
        case ScreenMenu:
            if (down & HidNpadButton_AnyUp)
                app.menu_row = (app.menu_row + MENU_ITEMS - 1) % MENU_ITEMS;
            if (down & HidNpadButton_AnyDown)
                app.menu_row = (app.menu_row + 1) % MENU_ITEMS;
            if (down & HidNpadButton_A) {
                static const Screen targets[MENU_ITEMS] = { ScreenStatus, ScreenGames, ScreenEditor, ScreenModule,
                                                            ScreenPlugins, ScreenLog };
                if (targets[app.menu_row] == ScreenEditor)
                    open_editor(-1);
                else
                    app.screen = targets[app.menu_row];
                if (app.screen == ScreenLog)
                    load_log();
                if (app.screen == ScreenPlugins) {
                    app.reload_armed = false;
                    load_plugins();
                }
            }
            break;
        case ScreenStatus:
            if (down & HidNpadButton_B)
                app.screen = ScreenMenu;
            break;
        case ScreenGames:
            if (app.game_count && (down & HidNpadButton_AnyUp))
                app.game_row = (app.game_row + (int)app.game_count - 1) % (int)app.game_count;
            if (app.game_count && (down & HidNpadButton_AnyDown))
                app.game_row = (app.game_row + 1) % (int)app.game_count;
            if (app.game_count && (down & HidNpadButton_A))
                open_editor(app.game_row);
            if (down & HidNpadButton_B)
                app.screen = ScreenMenu;
            break;
        case ScreenEditor: editor_input(down); break;
        case ScreenModule: module_input(down); break;
        case ScreenPlugins: plugins_input(down); break;
        case ScreenLog: {
            const int visible = ROWS - 5;
            const int bottom = app.log_count > (unsigned)visible ? (int)app.log_count - visible : 0;
            if ((down & HidNpadButton_AnyUp) && app.log_top > 0)
                app.log_top = app.log_top > 10 ? app.log_top - 10 : 0;
            if ((down & HidNpadButton_AnyDown) && app.log_top < bottom)
                app.log_top = app.log_top + 10 < bottom ? app.log_top + 10 : bottom;
            if (down & HidNpadButton_AnyRight)
                app.log_left += 40;
            if ((down & HidNpadButton_AnyLeft) && app.log_left > 0)
                app.log_left -= 40;
            if (down & HidNpadButton_X)
                load_log();
            if (down & HidNpadButton_B)
                app.screen = ScreenMenu;
            break;
        }
    }
}

int main(void)
{
    PrintConsole *console = consoleInit(NULL);
    if (console && console->windowWidth >= 40 && console->windowHeight >= 20) {
        screen_columns = console->windowWidth;
        screen_rows = console->windowHeight;
    }
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    client_open(&app.client);
    reload();
    draw();
    u64 last_refresh = armGetSystemTick();
    while (appletMainLoop()) {
        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad);
        // After a HEN reload the app must close from HOME, not back to hbmenu (whose sessions are gone).
        if ((down & HidNpadButton_Plus) && !app.hen_reloaded)
            break;
        input(down);
        const u64 now = armGetSystemTick();
        const bool refresh = app.screen == ScreenStatus && now - last_refresh >= armGetSystemTickFreq();
        if (down || refresh) {
            if (refresh)
                last_refresh = now;
            draw();
        }
        svcSleepThread(16 * 1000000LL);
    }
    if (!app.hen_reloaded)
        client_close(&app.client);
    free(app.kaihen_ini);
    consoleExit(NULL);
    return 0;
}
