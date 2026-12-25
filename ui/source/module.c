#include "module.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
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

static void kaihen_build(const char *dir, const char *name, char *out)
{
    snprintf(out, PATH_SIZE, "%s/%s", dir, name);
}

static bool exists(const char *path)
{
    return access(path, F_OK) == 0;
}

void module_inspect(const char *dir, const uint8_t *carried_build_id, ModuleInfo *out)
{
    char module[PATH_SIZE], backup[PATH_SIZE], temp[PATH_SIZE], fps[PATH_SIZE], cpu[PATH_SIZE];
    paths(dir, module, backup, temp);
    kaihen_build(dir, "subsdk_fps", fps);
    kaihen_build(dir, "subsdk_cpu", cpu);
    memset(out, 0, sizeof(*out));
    out->backup = exists(backup);
    out->kaihen_builds = exists(fps);
    if (!exists(module)) {
        out->state = ModuleMissing;
        return;
    }
    const bool read = nso_build_id(module, out->build_id);
    uint8_t id[DOCKPERF_BUILD_ID_SIZE];
    if (read && !memcmp(out->build_id, carried_build_id, DOCKPERF_BUILD_ID_SIZE))
        out->state = ModuleCurrent;
    else if (read && ((nso_build_id(fps, id) && !memcmp(out->build_id, id, DOCKPERF_BUILD_ID_SIZE)) ||
                      (nso_build_id(cpu, id) && !memcmp(out->build_id, id, DOCKPERF_BUILD_ID_SIZE))))
        out->state = ModuleKaihen;
    else
        out->state = ModuleOther;
}

static bool write_temp(const char *temp, const void *data, size_t size, const char **error)
{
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
    return true;
}

// Moves the written temp over module, removing module first.
static bool replace_module(const char *module, const char *temp, const char **error)
{
    if (exists(module) && unlink(module) != 0) {
        unlink(temp);
        *error = "cannot remove the old subsdk";
        return false;
    }
    if (rename(temp, module) != 0) {
        *error = "cannot rename subsdk.tmp to subsdk";
        return false;
    }
    return true;
}

bool module_install(const char *dir, const void *data, size_t size, const char **error)
{
    char module[PATH_SIZE], backup[PATH_SIZE], temp[PATH_SIZE], fps[PATH_SIZE];
    paths(dir, module, backup, temp);
    kaihen_build(dir, "subsdk_fps", fps);
    if (exists(fps)) {
        // kaiHEN keeps its own module beside it: nothing to back up, and an earlier kaiHEN's
        // module kept by an earlier install would only be restored over the current one.
        if (!write_temp(temp, data, size, error) || !replace_module(module, temp, error))
            return false;
        if (exists(backup))
            unlink(backup);
        return true;
    }
    if (!write_temp(temp, data, size, error))
        return false;
    if (exists(module) && !exists(backup)) {
        // The first install keeps kaiHEN's module; later ones replace the DockPerf build.
        if (rename(module, backup) != 0) {
            unlink(temp);
            *error = "cannot rename subsdk to subsdk.kaihen";
            return false;
        }
    }
    return replace_module(module, temp, error);
}

static void *read_file(const char *path, size_t *size)
{
    FILE *file = fopen(path, "rb");
    if (!file)
        return NULL;
    void *data = NULL;
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0)
        length = ftell(file);
    if (length > 0 && length <= 4 * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0) {
        data = malloc((size_t)length);
        if (data && fread(data, 1, (size_t)length, file) != (size_t)length) {
            free(data);
            data = NULL;
        }
    }
    fclose(file);
    *size = data ? (size_t)length : 0;
    return data;
}

bool module_restore(const char *dir, const char **error)
{
    char module[PATH_SIZE], backup[PATH_SIZE], temp[PATH_SIZE], fps[PATH_SIZE];
    paths(dir, module, backup, temp);
    kaihen_build(dir, "subsdk_fps", fps);
    if (exists(fps)) {
        size_t size = 0;
        void *data = read_file(fps, &size);
        if (!data) {
            *error = "cannot read subsdk_fps";
            return false;
        }
        const bool ok = write_temp(temp, data, size, error) && replace_module(module, temp, error);
        free(data);
        if (ok && exists(backup))
            unlink(backup);
        return ok;
    }
    if (!exists(backup)) {
        *error = "no subsdk_fps or subsdk.kaihen to restore";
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
