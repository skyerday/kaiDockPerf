// dockperf-ui: DockPerf's frontend, a text console NRO started from hbmenu. Screens: status, the
// games DockPerf has seen and their exceptions, [default], the in-game module and the
// games it loads in, kaiHEN's plugins, and the log. NRO and game never run together, so a change
// applies at the game's next launch.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <switch.h>
#include <kaihen.h>

#include "../../backend/source/exceptions.h"
#include "client.h"
#include "games.h"
#include "installed.h"
#include "kaihen_ini.h"
#include "module.h"
#include "plugins.h"
#include "rates.h"

// UI_VERSION: the release's version, from ui/Makefile.
#define SEEN_PATH "sdmc:/kaihen/config/dockperf-seen.ini"
#define KAIHEN_INI_PATH "sdmc:/kaihen/config/kaihen.ini"
#define EXCEPTIONS_PATH "sdmc:" DOCKPERF_MODULE_FOLDER "/exceptions.txt"
#define LOG_PATH "sdmc:/kaihen/logs/dockperf.log"
#define VESPER_ROOT "sdmc:/ns2jb-modloader"
#define PLUGINS_DIR "sdmc:/kaihen/plugins"
#define PLUGIN_STATUS_PATH "sdmc:/kaihen/plugin-status.txt"
// The console's size in characters, read at start; ROWS is the last row a page fills before the
// message and key lines at the bottom.
static int screen_columns = 80, screen_rows = 45;
#define COLUMNS screen_columns
#define ROWS (screen_rows - 1)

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
    char *exceptions; // exceptions.txt's text, "" when missing, NULL when unreadable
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
    free(app.exceptions);
    app.exceptions = exceptions_load(EXCEPTIONS_PATH);
    module_inspect(CORE_PATH, ATTACH_DIR, &app.module);
}

typedef enum { ModuleLoads, ModuleExcluded, ModuleLauncher, ModuleIniOff, ModuleNever, ModuleUnknown } ModuleState;

// Whether DockPerf's module loads in a program while the backend runs, and if not, why.
static ModuleState module_state(uint64_t program_id)
{
    if (!kaihen_is_game(program_id))
        return ModuleNever;
    if ((program_id & ~UINT64_C(0xfff)) == DOCKPERF_LAUNCHER_ID)
        return ModuleLauncher;
    if (!kaihen_ini_attaches(app.kaihen_ini, program_id))
        return ModuleIniOff;
    if (!app.exceptions)
        return ModuleUnknown;
    return exceptions_excludes(app.exceptions, program_id) ? ModuleExcluded : ModuleLoads;
}

static const char *module_state_text(ModuleState state)
{
    switch (state) {
        case ModuleLoads: return "loads";
        case ModuleExcluded: return "excluded";
        case ModuleLauncher: return "starts Kaihen: off";
        case ModuleIniOff: return "off in kaihen.ini";
        case ModuleNever: return "not a game";
        default: return "unknown";
    }
}

static const char *modules_rc_text(u32 rc)
{
    return rc == MAKERESULT(Module_Libnx, LibnxError_IoError) ? "exceptions.txt cannot be read or written"
                                                              : "kaiHEN does not add it to games";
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
    static const char *const items[MENU_ITEMS] = { "Status", "Games", "Default settings", "Module",
                                                   "Plugins", "Log" };
    for (int i = 0; i < MENU_ITEMS; i++) {
        row_marker(app.menu_row == i);
        printf("%s\x1b[0m\n", items[i]);
    }
    printf("\nChanges apply when a game starts. The game must be closed while this app runs.\n");
    if (app.client.state == ClientOffline)
        printf("\nThe backend did not answer (0x%08X). Edits go to dockperf.ini directly.\n",
               (unsigned)app.client.open_rc);
    if (!app.module.core)
        printf("\n\x1b[31mcore.nso, the in-game module, is missing from kaihen/plugins/dockperf.\x1b[0m\n");
    if (app.module.attach == AttachDockPerf)
        printf("\n\x1b[33mAn older DockPerf's module is in the place of kaiHEN's:\n"
               "choose Restore on the Module page.\x1b[0m\n");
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
    if (s.modules_rc)
        printf("            \x1b[31m%s (0x%08X)\x1b[0m\n", modules_rc_text(s.modules_rc), (unsigned)s.modules_rc);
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
               module_state(game->program_id) == ModuleLoads ? "  +module" : "");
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
        printf("  %-10s   %s\n", "Module", module_state_text(module_state(app.games[e->game].program_id)));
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
    if (!e->is_default)
        printf("\x1b[37mThe game follows Mode only when the module loads in it: see the Module page.\x1b[0m\n");
    footer(e->dirty ? "Left/Right change   A select   B back (unsaved changes are dropped)"
                    : "Left/Right change   A select   B back");
}

#define EXCEPTIONS_MAX 64
#define LISTED_MAX (GAMES_MAX + INSTALLED_MAX + KAIHEN_INI_MAX_GAMES + EXCEPTIONS_MAX)

static void add_listed(uint64_t *out, unsigned *count, unsigned max, uint64_t id)
{
    if (!kaihen_is_game(id) || *count >= max)
        return;
    for (unsigned i = 0; i < *count; i++) {
        if (out[i] == id)
            return;
    }
    out[(*count)++] = id;
}

// The games the Module page lists, each once: those seen, newest first, those exceptions.txt and
// kaihen.ini name, then the installed games and KaiVesper hosts not played yet.
static unsigned listed_games(uint64_t *out, unsigned max)
{
    unsigned count = 0;
    for (unsigned g = 0; g < app.game_count; g++)
        add_listed(out, &count, max, app.games[g].program_id);
    uint64_t ids[EXCEPTIONS_MAX > KAIHEN_INI_MAX_GAMES ? EXCEPTIONS_MAX : KAIHEN_INI_MAX_GAMES];
    unsigned named = app.exceptions ? exceptions_list(app.exceptions, ids, EXCEPTIONS_MAX) : 0;
    for (unsigned i = 0; i < named; i++)
        add_listed(out, &count, max, ids[i]);
    named = kaihen_ini_games(app.kaihen_ini, ids, KAIHEN_INI_MAX_GAMES);
    for (unsigned i = 0; i < named; i++)
        add_listed(out, &count, max, ids[i]);
    for (unsigned i = 0; i < app.installed_count; i++)
        add_listed(out, &count, max, app.installed[i].program_id);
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

#define GAME_ROWS 20

// Restore is a row only while an older DockPerf's module is in the place of kaiHEN's.
static int module_actions(void)
{
    return app.module.attach == AttachDockPerf ? 1 : 0;
}

static void draw_module(void)
{
    header("Module");
    char id[33];
    hex(app.module.core_build_id, DOCKPERF_BUILD_ID_SIZE, id);
    if (app.module.core)
        printf("Module      core.nso, build ID %s\n", id);
    else
        printf("Module      \x1b[31mcore.nso is missing from kaihen/plugins/dockperf\x1b[0m\n");
    DockPerfStatus status;
    if (!client_status(&app.client, &status))
        printf("            games get it only while the backend runs\n");
    else if (status.modules_rc)
        printf("            \x1b[31m%s (0x%08X)\x1b[0m\n", modules_rc_text(status.modules_rc),
               (unsigned)status.modules_rc);
    else
        printf("            kaiHEN adds it to the games marked x\n");
    printf("kaiHEN's    %s\n",
           app.module.attach == AttachKaihen ? "bin/attach/subsdk in place"
           : app.module.attach == AttachMissing ? "\x1b[31mbin/attach/subsdk is missing\x1b[0m"
           : app.module.backup ? "\x1b[33mreplaced by an older DockPerf: Restore puts it back\x1b[0m"
                               : "\x1b[33mreplaced by an older DockPerf, none kept: copy kaiHEN's subsdk\x1b[0m");
    const int actions = module_actions();
    if (actions) {
        row_marker(app.module_row == 0);
        printf("[ Restore kaiHEN's module ]\x1b[0m\n");
    }
    const int global = kaihen_ini_global_attach(app.kaihen_ini);
    printf("kaihen.ini  [modules] attach = %d%s%s\n", global,
           kaihen_ini_global_attach_setting(app.kaihen_ini) < 0 ? " (kaiHEN's default)" : "",
           global ? "" : ": only games with attach = 1 of their own load modules");
    // DockPerf before 0.5.0 needed attach = 0. It must stay while the old module is in place: without it
    // that module loads in the game that starts Kaihen.
    if (!global && app.module.attach == AttachDockPerf)
        printf("            \x1b[33mLeave it so until kaiHEN's module is back in place.\x1b[0m\n");
    else if (!global && app.module.attach == AttachKaihen)
        printf("            \x1b[33mDockPerf no longer needs attach = 0. To let every game load the module,\n"
               "            take that line out of the file, then reload HEN on the Plugins page.\x1b[0m\n");
    printf("\n");
    if (!app.exceptions)
        printf("\x1b[31mexceptions.txt cannot be read: save it as plain text (UTF-8).\x1b[0m\n");

    static uint64_t ids[LISTED_MAX];
    const unsigned count = listed_games(ids, LISTED_MAX);
    printf("      %-16s  %-24s %-10s %s\n", "Program ID", "Game", "kaihen.ini", "Module");
    if (!count)
        printf("  No games found.\n");
    // Keep the selected row on screen.
    const int selected = app.module_row - actions;
    if (selected >= 0 && selected < app.module_top)
        app.module_top = selected;
    if (selected >= app.module_top + GAME_ROWS)
        app.module_top = selected - GAME_ROWS + 1;
    if (app.module_top > 0)
        printf("  ... %d more above\n", app.module_top);
    for (unsigned i = (unsigned)app.module_top; i < count && i < (unsigned)app.module_top + GAME_ROWS; i++) {
        const int own = kaihen_ini_game_attach(app.kaihen_ini, ids[i]);
        const ModuleState state = module_state(ids[i]);
        char label[80];
        program_label(ids[i], label, sizeof(label));
        row_marker(selected == (int)i);
        printf("%s %016llX  %-24.24s %-10s %s\x1b[0m\n",
               state == ModuleLauncher ? " - " : state == ModuleLoads ? "[x]" : "[ ]", (unsigned long long)ids[i],
               label, own < 0 ? "default" : own ? "attach = 1" : "attach = 0", module_state_text(state));
    }
    if (count > (unsigned)app.module_top + GAME_ROWS)
        printf("  ... %u more below\n", count - (unsigned)app.module_top - GAME_ROWS);
    printf("\n\x1b[37mA keeps the module out of a game, or lets it in again (exceptions.txt), from its\n"
           "next launch. It does nothing in a game whose Mode is system.\n"
           "Under KaiVesper the ID is the host's: it stands for every game on it.\x1b[0m\n");
    footer(actions ? "A select / toggle   B back" : "A toggle   B back");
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
           "A HEN reload loads /kaihen/bin again, reads kaihen.ini and\n"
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
    }
    app.screen = ScreenEditor;
}

static int editor_rows(const Editor *e)
{
    return FieldCount + 1 + (!e->is_default && e->exists ? 1 : 0);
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
    if (e->is_default)
        client_get_profile(&app.client, &e->key, &app.defaults);
    else
        e->exists = profile.set_mask != 0;
    e->dirty = false;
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
    const int save_row = FieldCount;
    if (down & HidNpadButton_AnyUp)
        e->row = (e->row + rows - 1) % rows;
    if (down & HidNpadButton_AnyDown)
        e->row = (e->row + 1) % rows;
    const int step = down & HidNpadButton_AnyRight ? 1 : down & HidNpadButton_AnyLeft ? -1 : 0;
    if (step && e->row < FieldCount)
        change_field(e, e->row, step);
    if (down & HidNpadButton_A) {
        if (e->row == save_row)
            save_editor();
        else if (e->row == save_row + 1)
            remove_exception();
        else if (e->row < FieldCount)
            change_field(e, e->row, 1);
    }
    if (down & HidNpadButton_B)
        app.screen = e->is_default ? ScreenMenu : ScreenGames;
}

//----------------------------------------------------------------------------- input

static void toggle_game(uint64_t id)
{
    const ModuleState state = module_state(id);
    if (state == ModuleLauncher) {
        say("This game starts Kaihen: the module stays out of it.");
        return;
    }
    if (state == ModuleIniOff) {
        say("kaihen.ini keeps modules out of this game. DockPerf does not change that file.");
        return;
    }
    if (state != ModuleLoads && state != ModuleExcluded) {
        say("exceptions.txt cannot be read.");
        return;
    }
    char label[80];
    program_label(id, label, sizeof(label));
    const bool exclude = state == ModuleLoads;
    char *next = exceptions_set(app.exceptions, id, exclude, label);
    if (next && exceptions_save(EXCEPTIONS_PATH, next)) {
        free(app.exceptions);
        app.exceptions = next;
        say("%016llX: the module %s from the next launch.", (unsigned long long)id,
            exclude ? "stays out" : "loads");
    } else {
        free(next);
        say("Could not write exceptions.txt.");
    }
}

static void module_input(u64 down)
{
    static uint64_t ids[LISTED_MAX];
    const unsigned count = listed_games(ids, LISTED_MAX);
    const int actions = module_actions();
    const int rows = actions + (int)count;
    if (down & HidNpadButton_B)
        app.screen = ScreenMenu;
    if (!rows)
        return;
    if (app.module_row >= rows)
        app.module_row = rows - 1;
    if (down & HidNpadButton_AnyUp)
        app.module_row = (app.module_row + rows - 1) % rows;
    if (down & HidNpadButton_AnyDown)
        app.module_row = (app.module_row + 1) % rows;
    if (!(down & HidNpadButton_A))
        return;
    if (app.module_row >= actions) {
        toggle_game(ids[app.module_row - actions]);
        return;
    }
    const char *error = "";
    if (module_restore(ATTACH_DIR, &error))
        say("Restored kaiHEN's module. Games started from now on load it.");
    else
        say("Failed: %s", error);
    module_inspect(CORE_PATH, ATTACH_DIR, &app.module);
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
    free(app.exceptions);
    consoleExit(NULL);
    return 0;
}
