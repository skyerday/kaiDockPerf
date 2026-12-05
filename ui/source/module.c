#include "module.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "games.h"

#define PATH_SIZE 256

static void paths(const char *dir, char *module, char *backup, char *temp)
{
    snprintf(module, PATH_SIZE, "%s/subsdk", dir);
    snprintf(backup, PATH_SIZE, "%s/subsdk.kaihen", dir);
    snprintf(temp, PATH_SIZE, "%s/subsdk.tmp", dir);
}

static bool exists(const char *path)
{
    return access(path, F_OK) == 0;
}

void module_inspect(const char *dir, const uint8_t *carried_build_id, ModuleInfo *out)
{
    char module[PATH_SIZE], backup[PATH_SIZE], temp[PATH_SIZE];
    paths(dir, module, backup, temp);
    memset(out, 0, sizeof(*out));
    out->backup = exists(backup);
    if (!exists(module)) {
        out->state = ModuleMissing;
        return;
    }
    const bool read = nso_build_id(module, out->build_id);
    out->state = read && !memcmp(out->build_id, carried_build_id, DOCKPERF_BUILD_ID_SIZE) ? ModuleCurrent
                                                                                          : ModuleOther;
}

bool module_install(const char *dir, const void *data, size_t size, const char **error)
{
    char module[PATH_SIZE], backup[PATH_SIZE], temp[PATH_SIZE];
    paths(dir, module, backup, temp);
    FILE *file = fopen(temp, "wb");
    if (!file) {
        *error = "cannot create subsdk.tmp";
        return false;
    }
    bool ok = fwrite(data, 1, size, file) == size;
    ok = fclose(file) == 0 && ok;
    if (!ok) {
        unlink(temp);
        *error = "cannot write subsdk.tmp (SD card full?)";
        return false;
    }
    if (exists(module)) {
        // The first install keeps kaiHEN's module; later ones replace the DockPerf build.
        const bool keep = !exists(backup);
        if (keep ? rename(module, backup) != 0 : unlink(module) != 0) {
            unlink(temp);
            *error = keep ? "cannot rename subsdk to subsdk.kaihen" : "cannot remove the old subsdk";
            return false;
        }
    }
    if (rename(temp, module) != 0) {
        *error = "cannot rename subsdk.tmp to subsdk";
        return false;
    }
    return true;
}

bool module_restore(const char *dir, const char **error)
{
    char module[PATH_SIZE], backup[PATH_SIZE], temp[PATH_SIZE];
    paths(dir, module, backup, temp);
    if (!exists(backup)) {
        *error = "no subsdk.kaihen to restore";
        return false;
    }
    if (unlink(module) != 0 && errno != ENOENT) {
        *error = "cannot remove subsdk";
        return false;
    }
    if (rename(backup, module) != 0) {
        *error = "cannot rename subsdk.kaihen to subsdk";
        return false;
    }
    return true;
}
