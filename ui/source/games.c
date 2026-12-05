#include "games.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../../backend/source/seen.h"

#define PATH_SIZE 512

bool nso_build_id(const char *path, uint8_t *out)
{
    FILE *file = fopen(path, "rb");
    if (!file)
        return false;
    uint8_t header[0x40 + DOCKPERF_BUILD_ID_SIZE];
    const bool ok = fread(header, 1, sizeof(header), file) == sizeof(header) && !memcmp(header, "NSO0", 4);
    fclose(file);
    if (ok)
        memcpy(out, header + 0x40, DOCKPERF_BUILD_ID_SIZE);
    return ok;
}

// title= from a vesper.info, printable ASCII only (the console font has nothing else).
static bool read_title(const char *path, char *out, unsigned size)
{
    FILE *file = fopen(path, "r");
    if (!file)
        return false;
    char line[256];
    bool found = false;
    while (!found && fgets(line, sizeof(line), file)) {
        if (strncmp(line, "title=", 6))
            continue;
        unsigned used = 0;
        for (const char *c = line + 6; *c && *c != '\n' && *c != '\r' && used + 1 < size; c++) {
            if (*c >= 0x20 && *c < 0x7f)
                out[used++] = *c;
        }
        while (used && out[used - 1] == ' ')
            used--;
        out[used] = '\0';
        found = used > 0;
    }
    fclose(file);
    return found;
}

// dir/name into out; false when it does not fit, and the entry is skipped.
static bool join(char *out, const char *dir, const char *name)
{
    const int length = snprintf(out, PATH_SIZE, "%s/%s", dir, name);
    return length > 0 && length < PATH_SIZE;
}

static bool is_directory(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

// Names every game whose build ID matches the folder's exefs/main.
static void name_from_folder(const char *folder, const char *fallback, Game *games, unsigned count)
{
    char path[PATH_SIZE];
    uint8_t build_id[DOCKPERF_BUILD_ID_SIZE];
    if (!join(path, folder, "exefs/main") || !nso_build_id(path, build_id))
        return;
    for (unsigned i = 0; i < count; i++) {
        Game *game = &games[i];
        if (game->name[0] || memcmp(game->build_id, build_id, sizeof(build_id)))
            continue;
        if (!join(path, folder, "vesper.info") || !read_title(path, game->name, sizeof(game->name)))
            snprintf(game->name, sizeof(game->name), "%s", fallback);
    }
}

static void name_from_vesper(const char *root, Game *games, unsigned count)
{
    char contents[PATH_SIZE];
    snprintf(contents, sizeof(contents), "%s/contents", root);
    DIR *hosts = opendir(contents);
    if (!hosts)
        return;
    struct dirent *host;
    while ((host = readdir(hosts))) {
        if (host->d_name[0] == '.')
            continue;
        char host_path[PATH_SIZE], games_path[PATH_SIZE];
        if (!join(host_path, contents, host->d_name) || !is_directory(host_path))
            continue;
        name_from_folder(host_path, host->d_name, games, count);
        if (!join(games_path, host_path, "games"))
            continue;
        DIR *folders = opendir(games_path);
        if (!folders)
            continue;
        struct dirent *folder;
        while ((folder = readdir(folders))) {
            if (folder->d_name[0] == '.')
                continue;
            char folder_path[PATH_SIZE];
            if (join(folder_path, games_path, folder->d_name) && is_directory(folder_path))
                name_from_folder(folder_path, folder->d_name, games, count);
        }
        closedir(folders);
    }
    closedir(hosts);
}

// KaiVesper's cfg for a staged game: src_dir= the game's folder, name= its folder name.
static bool read_staged_cfg(const char *path, char *source, char *name, unsigned size)
{
    FILE *file = fopen(path, "r");
    if (!file)
        return false;
    char line[PATH_SIZE];
    source[0] = name[0] = '\0';
    while (fgets(line, sizeof(line), file)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (!strncmp(line, "src_dir=", 8))
            snprintf(source, PATH_SIZE, "%s", line + 8);
        else if (!strncmp(line, "name=", 5))
            snprintf(name, size, "%.*s", (int)size - 1, line + 5);
    }
    fclose(file);
    return source[0] != '\0';
}

static void name_from_staged(const char *config_dir, const char *contents, Game *games, unsigned count)
{
    DIR *dir = opendir(config_dir);
    if (!dir)
        return;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        // kaihen_lfs_<16 hex>.cfg
        const char *n = entry->d_name;
        if (strlen(n) != 11 + 16 + 4 || strncmp(n, "kaihen_lfs_", 11) || strcmp(n + 27, ".cfg"))
            continue;
        char host[17], cfg[PATH_SIZE], staged_dir[PATH_SIZE], staged[PATH_SIZE], source[PATH_SIZE],
            name[GAME_NAME_SIZE];
        for (int i = 0; i < 16; i++)
            host[i] = (char)(n[11 + i] >= 'A' && n[11 + i] <= 'F' ? n[11 + i] + 32 : n[11 + i]);
        host[16] = '\0';
        if (!join(cfg, config_dir, n) || !read_staged_cfg(cfg, source, name, sizeof(name)))
            continue;
        uint8_t build_id[DOCKPERF_BUILD_ID_SIZE];
        if (!join(staged_dir, contents, host) || !join(staged, staged_dir, "exefs/main") ||
            !nso_build_id(staged, build_id))
            continue;
        if (!name[0]) {
            const char *slash = strrchr(source, '/');
            snprintf(name, sizeof(name), "%.*s", (int)sizeof(name) - 1, slash ? slash + 1 : source);
        }
        for (unsigned i = 0; i < count; i++) {
            Game *game = &games[i];
            if (game->name[0] || memcmp(game->build_id, build_id, sizeof(build_id)))
                continue;
            char info[PATH_SIZE];
            if (!join(info, source, "vesper.info") || !read_title(info, game->name, sizeof(game->name)))
                snprintf(game->name, sizeof(game->name), "%s", name);
        }
    }
    closedir(dir);
}

static int newest_first(const void *a, const void *b)
{
    const SeenGame *x = a, *y = b;
    return x->order < y->order ? 1 : x->order > y->order ? -1 : 0;
}

unsigned games_load(const GamesPaths *paths, Game *out, unsigned max)
{
    static SeenList list;
    FILE *file = paths->seen ? fopen(paths->seen, "r") : NULL;
    if (!file)
        return 0;
    seen_parse(file, &list);
    fclose(file);
    qsort(list.games, list.count, sizeof(list.games[0]), newest_first);
    unsigned count = 0;
    for (unsigned i = 0; i < list.count && count < max; i++) {
        Game *game = &out[count++];
        memset(game, 0, sizeof(*game));
        memcpy(game->build_id, list.games[i].build_id, DOCKPERF_BUILD_ID_SIZE);
        game->program_id = list.games[i].program_id;
        game->launches = list.games[i].launches;
    }
    if (paths->vesper_config && paths->kaihen_contents)
        name_from_staged(paths->vesper_config, paths->kaihen_contents, out, count);
    if (paths->vesper_root)
        name_from_vesper(paths->vesper_root, out, count);
    return count;
}

void games_label(const Game *game, char *out, unsigned size)
{
    if (game->name[0])
        snprintf(out, size, "%s", game->name);
    else
        snprintf(out, size, "Program %016llX", (unsigned long long)game->program_id);
}
