// Host checks for the frontend's file handling: kaihen.ini's whitelist, the module install and
// restore, game names from KaiVesper folders, the clock rates offered, and the plugin folders. Run tests/run.sh.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../ui/source/games.h"
#include "../ui/source/kaihen_ini.h"
#include "../ui/source/module.h"
#include "../ui/source/plugins.h"
#include "../ui/source/rates.h"

static char dir[256];

static void test_kaihen_ini(void)
{
    const uint64_t sb = 0x0400ABCD12340000ull, other = 0x0400000000016000ull, sw1 = 0x0100ABCD56780000ull;
    const char *text = "; kaiHEN\n[layeredfs]\nenabled = 1\n\n[modules]\nattach = 0 ; off\n\n"
                       "[game.0400abcd12340000]\nattach = true\n";
    assert(kaihen_ini_global_attach(text) == 0);
    assert(kaihen_ini_game_attach(text, sb) == 1 && kaihen_ini_game_attach(text, other) == -1);
    assert(kaihen_ini_attaches(text, sb) && !kaihen_ini_attaches(text, other));
    uint64_t ids[4];
    assert(kaihen_ini_attached_games(text, ids, 4) == 1 && ids[0] == sb);
    // Global on: every game without its own setting, of both consoles, and never a system program.
    assert(kaihen_ini_attaches("[modules]\nattach = 1\n", other));
    assert(kaihen_ini_attaches("[modules]\nattach = 1\n", sw1));
    assert(!kaihen_ini_attaches("[modules]\nattach = 1\n", 0x010000000000100Dull));
    assert(!kaihen_ini_attaches("[modules]\nattach = 1\n", 0x0400000000000012ull));
    assert(!kaihen_ini_attaches("[modules]\nattach = 1\n", 0x0500ABCD56780000ull));
    // A ';' inside a word is not a comment; one after a space is. An invalid value is not a setting.
    assert(kaihen_ini_global_attach_setting("[modules]\nattach = 1;x\n") == -1);
    assert(kaihen_ini_global_attach("[modules]\nattach = 1 ;x\n") == 1);

    // Off: the line in the game's section changes, the rest stays.
    char *off = kaihen_ini_set_game_attach(text, sb, false);
    assert(!strcmp(off, "; kaiHEN\n[layeredfs]\nenabled = 1\n\n[modules]\nattach = 0 ; off\n\n"
                        "[game.0400abcd12340000]\nattach = 0\n"));
    assert(kaihen_ini_game_attach(off, sb) == 0 && kaihen_ini_attached_games(off, ids, 4) == 0);
    // A new game: appended as its own section.
    char *added = kaihen_ini_set_game_attach(off, other, true);
    assert(kaihen_ini_game_attach(added, other) == 1 && kaihen_ini_game_attach(added, sb) == 0);
    assert(strstr(added, "\n\n[game.0400000000016000]\nattach = 1\n"));
    // A section with other keys and no attach: the line goes right after its header.
    char *inserted = kaihen_ini_set_game_attach("[game.0400ABCD12340000]\nfoo = 1\n[x]\nattach = 1\n", sb, true);
    assert(!strcmp(inserted, "[game.0400ABCD12340000]\nattach = 1\nfoo = 1\n[x]\nattach = 1\n"));
    // An empty file, and one without a final newline.
    char *fresh = kaihen_ini_set_game_attach("", sb, true);
    assert(!strcmp(fresh, "[game.0400ABCD12340000]\nattach = 1\n"));
    char *unterminated = kaihen_ini_set_game_attach("[modules]\nattach = 0", sb, true);
    assert(!strcmp(unterminated, "[modules]\nattach = 0\n\n[game.0400ABCD12340000]\nattach = 1\n"));
    // The same game in two sections: one setting after the first header, none left in either.
    char *twice = kaihen_ini_set_game_attach("[game.0400ABCD12340000]\nattach = 0\n[game.0400ABCD12340000]\nattach = 0\n",
                                             sb, true);
    assert(!strcmp(twice, "[game.0400ABCD12340000]\nattach = 1\n[game.0400ABCD12340000]\n"));
    assert(kaihen_ini_game_attach(twice, sb) == 1);

    // No [modules] attach: HEN's default since 94ad64a5 is on, for every game.
    const char *unset = "[layeredfs]\nenabled = 1\n[game.0400ABCD12340000]\nattach = 1\n";
    assert(kaihen_ini_global_attach_setting(unset) == -1 && kaihen_ini_global_attach(unset) == 1);
    assert(kaihen_ini_attaches(unset, other) && kaihen_ini_attaches(unset, sw1));
    assert(kaihen_ini_global_attach("") == 1);
    // Global off: added as its own section when there is none, changed in place when there is.
    char *global_off = kaihen_ini_set_global_attach(unset, false);
    assert(!strcmp(global_off, "[layeredfs]\nenabled = 1\n[game.0400ABCD12340000]\nattach = 1\n\n[modules]\nattach = 0\n"));
    assert(kaihen_ini_global_attach_setting(global_off) == 0 && !kaihen_ini_attaches(global_off, other));
    assert(kaihen_ini_attaches(global_off, sb));
    char *global_on = kaihen_ini_set_global_attach(text, true);
    assert(!strcmp(global_on, "; kaiHEN\n[layeredfs]\nenabled = 1\n\n[modules]\nattach = 1\n\n"
                              "[game.0400abcd12340000]\nattach = true\n"));
    char *global_fresh = kaihen_ini_set_global_attach("", false);
    assert(!strcmp(global_fresh, "[modules]\nattach = 0\n"));
    free(global_off);
    free(global_on);
    free(global_fresh);
    free(off);
    free(added);
    free(inserted);
    free(fresh);
    free(unterminated);
    free(twice);
}

static void write_file(const char *path, const void *data, size_t size)
{
    FILE *file = fopen(path, "wb");
    assert(file);
    assert(fwrite(data, 1, size, file) == size);
    fclose(file);
}

// An NSO header with build ID bytes starting at value; a DockPerf build has the plugin's name in it.
static void make_nso(uint8_t *out, uint8_t value, bool dockperf)
{
    memset(out, 0, 0x100);
    memcpy(out, "NSO0", 4);
    for (int i = 0; i < 16; i++)
        out[0x40 + i] = (uint8_t)(value + i);
    if (dockperf)
        memcpy(out + 0x100 - 8, "dockperf", 8);     // at the very end of the file
}

static void assert_module(const char *path, const uint8_t *expected)
{
    uint8_t read_back[0x100];
    FILE *file = fopen(path, "rb");
    assert(file && fread(read_back, 1, sizeof(read_back), file) == sizeof(read_back));
    fclose(file);
    assert(!memcmp(read_back, expected, sizeof(read_back)));
}

static void test_module(void)
{
    char attach[300], module[400], backup[400], temp[400];
    snprintf(attach, sizeof(attach), "%s/attach", dir);
    mkdir(attach, 0777);
    snprintf(module, sizeof(module), "%s/subsdk", attach);
    snprintf(backup, sizeof(backup), "%s/subsdk.kaihen", attach);
    snprintf(temp, sizeof(temp), "%s/subsdk.tmp", attach);
    uint8_t kaihen[0x100], newer_kaihen[0x100], ours[0x100], older[0x100];
    make_nso(kaihen, 0x10, false);
    make_nso(newer_kaihen, 0x18, false);
    make_nso(ours, 0x20, true);
    make_nso(older, 0x30, true);
    ModuleInfo info;
    const char *error = NULL;

    module_inspect(attach, ours + 0x40, &info);
    assert(info.state == ModuleMissing && !info.backup);
    assert(!module_restore(attach, &error) && error);

    // First install: kaiHEN's module becomes the backup.
    write_file(module, kaihen, sizeof(kaihen));
    module_inspect(attach, ours + 0x40, &info);
    assert(info.state == ModuleKaihen && info.build_id[0] == 0x10);
    assert(module_install(attach, older, sizeof(older), &error));
    module_inspect(attach, ours + 0x40, &info);
    assert(info.state == ModuleDockPerf && info.build_id[0] == 0x30 && info.backup);

    // A later install replaces the DockPerf build and keeps kaiHEN's backup.
    assert(module_install(attach, ours, sizeof(ours), &error));
    module_inspect(attach, ours + 0x40, &info);
    assert(info.state == ModuleCurrent && info.backup);
    assert_module(backup, kaihen);

    // A kaiHEN update puts its module over DockPerf's: Restore leaves it alone, the older backup
    // does not come back, and the next install keeps the new one.
    write_file(module, newer_kaihen, sizeof(newer_kaihen));
    module_inspect(attach, ours + 0x40, &info);
    assert(info.state == ModuleKaihen && info.backup);
    assert(module_restore(attach, &error));
    assert_module(module, newer_kaihen);
    assert(module_install(attach, ours, sizeof(ours), &error));
    assert_module(module, ours);
    assert_module(backup, newer_kaihen);

    // Restore: kaiHEN's module is back, no backup left.
    assert(module_restore(attach, &error));
    assert_module(module, newer_kaihen);
    module_inspect(attach, ours + 0x40, &info);
    assert(info.state == ModuleKaihen && !info.backup);
    assert(access(temp, F_OK) != 0);
}

// An SD card that had kaiHEN 94ad64a5: its subsdk_fps is still there, and DockPerf's install of then
// kept no backup.
static void test_module_old_build(void)
{
    char attach[300], module[400], fps_path[400], backup[400];
    snprintf(attach, sizeof(attach), "%s/attach2", dir);
    mkdir(attach, 0777);
    snprintf(module, sizeof(module), "%s/subsdk", attach);
    snprintf(fps_path, sizeof(fps_path), "%s/subsdk_fps", attach);
    snprintf(backup, sizeof(backup), "%s/subsdk.kaihen", attach);
    uint8_t fps[0x100], kaihen[0x100], ours[0x100], older[0x100];
    make_nso(fps, 0x50, false);
    make_nso(kaihen, 0x10, false);
    make_nso(ours, 0x20, true);
    make_nso(older, 0x30, true);
    write_file(fps_path, fps, sizeof(fps));
    write_file(module, older, sizeof(older));
    ModuleInfo info;
    const char *error = NULL;

    // Without a kaiHEN update: subsdk_fps is what there is to restore, and it stays.
    assert(module_install(attach, ours, sizeof(ours), &error));
    module_inspect(attach, ours + 0x40, &info);
    assert(info.state == ModuleCurrent && !info.backup && info.old_build);
    assert(module_restore(attach, &error));
    assert_module(module, fps);
    assert_module(fps_path, fps);

    // Updated to 1.0.0: its module is the one kept and restored, not the stale subsdk_fps.
    write_file(module, kaihen, sizeof(kaihen));
    module_inspect(attach, ours + 0x40, &info);
    assert(info.state == ModuleKaihen);
    assert(module_install(attach, ours, sizeof(ours), &error));
    assert_module(backup, kaihen);
    assert(module_restore(attach, &error));
    assert_module(module, kaihen);
}

static void test_games(void)
{
    char root[300], path[512], seen[300];
    snprintf(root, sizeof(root), "%s/vesper", dir);
    mkdir(root, 0777);
    snprintf(path, sizeof(path), "%s/contents", root);
    mkdir(path, 0777);
    snprintf(path, sizeof(path), "%s/contents/0100ABCD9ABC0000", root);
    mkdir(path, 0777);
    snprintf(path, sizeof(path), "%s/contents/0100ABCD9ABC0000/games", root);
    mkdir(path, 0777);
    // A game folder with vesper.info, and one without (named by its folder).
    const char *folders[] = { "StellarBlade", "Other" };
    for (int i = 0; i < 2; i++) {
        snprintf(path, sizeof(path), "%s/contents/0100ABCD9ABC0000/games/%s", root, folders[i]);
        mkdir(path, 0777);
        snprintf(path, sizeof(path), "%s/contents/0100ABCD9ABC0000/games/%s/exefs", root, folders[i]);
        mkdir(path, 0777);
        uint8_t nso[0x100];
        make_nso(nso, (uint8_t)(0x40 + i * 0x10), false);
        snprintf(path, sizeof(path), "%s/contents/0100ABCD9ABC0000/games/%s/exefs/main", root, folders[i]);
        write_file(path, nso, sizeof(nso));
    }
    snprintf(path, sizeof(path), "%s/contents/0100ABCD9ABC0000/games/StellarBlade/vesper.info", root);
    const char info[] = "title=Stellar Blade Complete Edition\r\nversion=1.0.0\n";
    write_file(path, info, sizeof(info) - 1);

    snprintf(seen, sizeof(seen), "%s/seen.ini", dir);
    const char list[] = "[build.404142434445464748494A4B4C4D4E4F]\nprogram_id = 0400ABCD12340000\nlaunches = 3\norder = 5\n"
                        "[build.505152535455565758595A5B5C5D5E5F]\nprogram_id = 0400ABCD12340000\nlaunches = 1\norder = 9\n"
                        "[build.000102030405060708090A0B0C0D0E0F]\nprogram_id = 0100ABCD56780000\nlaunches = 2\norder = 1\n";
    write_file(seen, list, sizeof(list) - 1);
    Game games[8];
    GamesPaths paths = { .seen = seen, .vesper_root = root };
    assert(games_load(&paths, games, 8) == 3);
    // Newest first, named from the folders, the unknown one by program ID.
    assert(!strcmp(games[0].name, "Other") && games[0].launches == 1);
    assert(!strcmp(games[1].name, "Stellar Blade Complete Edition") && games[1].launches == 3);
    char label[GAME_NAME_SIZE];
    games_label(&games[2], label, sizeof(label));
    assert(!games[2].name[0] && !strcmp(label, "Program 0100ABCD56780000"));
    paths.seen = "/nonexistent/seen.ini";
    assert(games_load(&paths, games, 8) == 0);

    // Staged by KaiVesper for kaiHEN: exefs moved to kaihen/contents/<host>/, the folder keeps
    // vesper.info, and the cfg points back to it. A second staged game has only its cfg's name=.
    char config[300], contents[300], cfg[600];
    snprintf(config, sizeof(config), "%s/vesper-config", dir);
    snprintf(contents, sizeof(contents), "%s/kaihen-contents", dir);
    mkdir(config, 0777);
    mkdir(contents, 0777);
    const char *hosts[] = { "0400abcd12340000", "0400000000016000" };
    for (int i = 0; i < 2; i++) {
        snprintf(path, sizeof(path), "%s/%s", contents, hosts[i]);
        mkdir(path, 0777);
        snprintf(path, sizeof(path), "%s/%s/exefs", contents, hosts[i]);
        mkdir(path, 0777);
        uint8_t nso[0x100];
        make_nso(nso, (uint8_t)(0x60 + i * 0x10), false);
        snprintf(path, sizeof(path), "%s/%s/exefs/main", contents, hosts[i]);
        write_file(path, nso, sizeof(nso));
    }
    snprintf(path, sizeof(path), "%s/contents/0100ABCD9ABC0000/games/Staged", root);
    mkdir(path, 0777);
    snprintf(cfg, sizeof(cfg), "%s/vesper.info", path);
    write_file(cfg, "title=Staged Game\n", 17);
    char text[700];
    int length = snprintf(text, sizeof(text), "src_dir=%s\nname=Staged\n", path);
    snprintf(cfg, sizeof(cfg), "%s/kaihen_lfs_0400ABCD12340000.cfg", config);
    write_file(cfg, text, (size_t)length);
    length = snprintf(text, sizeof(text), "src_dir=%s/contents/x/games/Gone\nname=Only Name\n", root);
    snprintf(cfg, sizeof(cfg), "%s/kaihen_lfs_0400000000016000.cfg", config);
    write_file(cfg, text, (size_t)length);
    const char staged_list[] = "[build.606162636465666768696A6B6C6D6E6F]\nprogram_id = 0400ABCD12340000\nlaunches = 1\norder = 2\n"
                               "[build.707172737475767778797A7B7C7D7E7F]\nprogram_id = 0400000000016000\nlaunches = 1\norder = 1\n";
    write_file(seen, staged_list, sizeof(staged_list) - 1);
    paths = (GamesPaths){ .seen = seen, .vesper_root = root, .vesper_config = config, .kaihen_contents = contents };
    assert(games_load(&paths, games, 8) == 2);
    assert(!strcmp(games[0].name, "Staged Game"));
    assert(!strcmp(games[1].name, "Only Name"));
}

static void test_rates(void)
{
    uint32_t out[RATES_MAX];
    const DockPerfClockRange unknown = { .cap_hz = 2500000000u };
    assert(rates_offered(RateCpu, &unknown, out) == 3 && out[0] == 0 && out[2] == 1702400000u);
    // The console's range and DockPerf's cap leave out higher rates.
    const DockPerfClockRange cpu = { .list_type = 2, .min_hz = 115200000, .max_hz = 1600000000, .cap_hz = 2500000000u };
    assert(rates_offered(RateCpu, &cpu, out) == 2 && out[1] == 1523200000u);
    const DockPerfClockRange gpu = { .cap_hz = 1007250000u };
    assert(rates_offered(RateGpu, &gpu, out) == 2 && out[1] == 1007250000u);
    char text[24];
    rates_format(0, text, sizeof(text));
    assert(!strcmp(text, "system"));
    rates_format(1007250000u, text, sizeof(text));
    assert(!strcmp(text, "1007.25 MHz"));
    rates_format(1523200000u, text, sizeof(text));
    assert(!strcmp(text, "1523.2 MHz"));
    rates_format(3200000000u, text, sizeof(text));
    assert(!strcmp(text, "3200 MHz"));
}

static void touch(const char *path, const char *text)
{
    write_file(path, text, strlen(text));
}

static void test_plugins(void)
{
    char root[300], path[512];
    snprintf(root, sizeof(root), "%s/plugins", dir);
    mkdir(root, 0777);
    const char *folders[] = { "dockperf", "Alpha", "zeta", "nonso", ".hidden", "__MACOSX", "layeredfs" };
    for (unsigned i = 0; i < sizeof(folders) / sizeof(*folders); i++) {
        snprintf(path, sizeof(path), "%s/%s", root, folders[i]);
        mkdir(path, 0777);
        if (strcmp(folders[i], "nonso")) {
            snprintf(path, sizeof(path), "%s/%s/%s.nso", root, folders[i], folders[i]);
            touch(path, "NSO0");
        }
    }
    snprintf(path, sizeof(path), "%s/dockperf/toolbox.json", root);
    touch(path, "{\"requires_reboot\": false, \"load_priority\": 50}");
    snprintf(path, sizeof(path), "%s/zeta/toolbox.json", root);
    touch(path, "{ \"load_priority\" : 10 }");
    snprintf(path, sizeof(path), "%s/Alpha/toolbox.json", root);
    touch(path, "{\"load_priority\": \"5\"}");   // the wrong type: the default
    snprintf(path, sizeof(path), "%s/newone.nso", root);  // dropped in, not moved yet
    touch(path, "NSO0");
    snprintf(path, sizeof(path), "%s/dockperf.nso", root); // an update waiting for dockperf
    touch(path, "NSO0");
    snprintf(path, sizeof(path), "%s/readme.txt", root);
    touch(path, "x");
    const char status[] = "dockperf: running; HEN lists its service\r\n"
                          "nonso: not started: no <name>.nso in its folder\n"
                          "dockperfx: other\n";

    assert(plugins_priority("{\"load_priority\": -3}") == -3);
    assert(plugins_priority("{\"load_priority\": 1.5}") == PLUGIN_DEFAULT_PRIORITY);
    assert(plugins_priority("{}") == PLUGIN_DEFAULT_PRIORITY);

    PluginEntry list[PLUGINS_MAX];
    const unsigned count = plugins_scan(root, status, list, PLUGINS_MAX);
    // zeta (10), then priority 50 by name ignoring case: Alpha, dockperf, newone, nonso.
    assert(count == 5);
    assert(!strcmp(list[0].name, "zeta") && list[0].priority == 10 && list[0].has_nso);
    assert(!strcmp(list[1].name, "Alpha") && list[1].priority == PLUGIN_DEFAULT_PRIORITY);
    assert(!strcmp(list[2].name, "dockperf") && list[2].has_nso && list[2].pending && !list[2].manual);
    assert(!strcmp(list[2].status, "running; HEN lists its service"));
    assert(!strcmp(list[3].name, "newone") && list[3].pending && !list[3].has_nso);
    assert(!strcmp(list[4].name, "nonso") && !list[4].has_nso && !strcmp(list[4].status, "not started: no <name>.nso in its folder"));
    assert(!list[0].status[0]);

    // Start at boot off and on again: flags/ is created, the flag removed.
    const char *error = NULL;
    assert(plugins_set_manual(root, "zeta", true, &error));
    assert(plugins_set_manual(root, "zeta", true, &error)); // again: still there
    snprintf(path, sizeof(path), "%s/zeta/flags/manual.flag", root);
    assert(access(path, F_OK) == 0);
    assert(plugins_scan(root, NULL, list, PLUGINS_MAX) == 5 && list[0].manual);
    assert(plugins_set_manual(root, "zeta", false, &error));
    assert(plugins_set_manual(root, "zeta", false, &error)); // already gone: fine
    assert(access(path, F_OK) != 0);
    assert(!plugins_set_manual(root, "missing", true, &error) && error);

    // The list stops at max.
    assert(plugins_scan(root, NULL, list, 2) == 2);
}

int main(void)
{
    snprintf(dir, sizeof(dir), "%s/dockperf-ui-test-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    assert(mkdtemp(dir));
    test_kaihen_ini();
    test_module();
    test_module_old_build();
    test_games();
    test_rates();
    test_plugins();
    printf("dockperf ui host checks passed: kaihen.ini, module, games, rates, plugins.\n");
    return 0;
}
