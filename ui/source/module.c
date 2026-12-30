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

// kaiHEN 94ad64a5 to 1.0.0 (not included) kept its default build beside subsdk. Copying 1.0.0 over
// the SD card leaves the file there.
static void old_build_path(const char *dir, char *out)
{
    snprintf(out, PATH_SIZE, "%s/subsdk_fps", dir);
}

static bool exists(const char *path)
{
    return access(path, F_OK) == 0;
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

// Whether a module is a DockPerf build, of any version: the plugin's name, which the module opens the
// backend by, stands uncompressed in the NSO. kaiHEN's modules do not have it.
static bool is_dockperf(const char *path)
{
    static const char Mark[] = DOCKPERF_PLUGIN_NAME;
    const size_t length = sizeof(Mark) - 1;
    size_t size = 0;
    char *data = read_file(path, &size);
    bool found = false;
    for (size_t i = 0; data && !found && i + length <= size; i++)
        found = !memcmp(data + i, Mark, length);
    free(data);
    return found;
}

void module_inspect(const char *dir, const uint8_t *carried_build_id, ModuleInfo *out)
{
    char module[PATH_SIZE], backup[PATH_SIZE], temp[PATH_SIZE], old_build[PATH_SIZE];
    paths(dir, module, backup, temp);
    old_build_path(dir, old_build);
    memset(out, 0, sizeof(*out));
    out->backup = exists(backup);
    out->old_build = exists(old_build);
    if (!exists(module)) {
        out->state = ModuleMissing;
        return;
    }
    if (nso_build_id(module, out->build_id) && !memcmp(out->build_id, carried_build_id, DOCKPERF_BUILD_ID_SIZE))
        out->state = ModuleCurrent;
    else
        out->state = is_dockperf(module) ? ModuleDockPerf : ModuleKaihen;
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
    char module[PATH_SIZE], backup[PATH_SIZE], temp[PATH_SIZE];
    paths(dir, module, backup, temp);
    if (!write_temp(temp, data, size, error))
        return false;
    if (exists(module) && !is_dockperf(module)) {
        // The module of the kaiHEN installed now: it replaces one kept from an earlier kaiHEN.
        if ((exists(backup) && unlink(backup) != 0) || rename(module, backup) != 0) {
            unlink(temp);
            *error = "cannot rename subsdk to subsdk.kaihen";
            return false;
        }
    }
    return replace_module(module, temp, error);
}

bool module_restore(const char *dir, const char **error)
{
    char module[PATH_SIZE], backup[PATH_SIZE], temp[PATH_SIZE], old_build[PATH_SIZE];
    paths(dir, module, backup, temp);
    old_build_path(dir, old_build);
    if (exists(module) && !is_dockperf(module))
        return true;    // kaiHEN's already: a kaiHEN update put it back, and a backup may be older
    if (exists(backup)) {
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
    if (!exists(old_build)) {
        *error = "no subsdk.kaihen or subsdk_fps to restore";
        return false;
    }
    size_t size = 0;
    void *data = read_file(old_build, &size);
    if (!data) {
        *error = "cannot read subsdk_fps";
        return false;
    }
    const bool ok = write_temp(temp, data, size, error) && replace_module(module, temp, error);
    free(data);
    return ok;
}
