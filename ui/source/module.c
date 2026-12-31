#include "module.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "games.h"

#define PATH_SIZE 256

static void paths(const char *dir, char *module, char *backup)
{
    snprintf(module, PATH_SIZE, "%s/subsdk", dir);
    snprintf(backup, PATH_SIZE, "%s/subsdk.kaihen", dir);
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

// Whether a module is a DockPerf build: the plugin's name, which the module opens the backend by,
// stands uncompressed in the NSO of every DockPerf before 0.5.0. kaiHEN's modules do not have it.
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

void module_inspect(const char *core_path, const char *attach_dir, ModuleInfo *out)
{
    char module[PATH_SIZE], backup[PATH_SIZE];
    paths(attach_dir, module, backup);
    memset(out, 0, sizeof(*out));
    out->core = nso_build_id(core_path, out->core_build_id);
    out->backup = exists(backup);
    out->attach = !exists(module) ? AttachMissing : is_dockperf(module) ? AttachDockPerf : AttachKaihen;
}

bool module_restore(const char *attach_dir, const char **error)
{
    char module[PATH_SIZE], backup[PATH_SIZE];
    paths(attach_dir, module, backup);
    if (exists(module) && !is_dockperf(module))
        return true;    // kaiHEN's already: a kaiHEN update put it back, and a backup may be older
    if (!exists(backup)) {
        *error = "no subsdk.kaihen: copy bin/attach/subsdk from kaiHEN's release";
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
