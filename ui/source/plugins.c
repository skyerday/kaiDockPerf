#include "plugins.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define PATH_SIZE 512

static bool is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool is_file(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

int plugins_priority(const char *json)
{
    const char *key = json ? strstr(json, "\"load_priority\"") : NULL;
    if (!key)
        return PLUGIN_DEFAULT_PRIORITY;
    const char *p = key + strlen("\"load_priority\"");
    while (isspace((unsigned char)*p))
        p++;
    if (*p++ != ':')
        return PLUGIN_DEFAULT_PRIORITY;
    while (isspace((unsigned char)*p))
        p++;
    char *end;
    const long value = strtol(p, &end, 10);
    // A fraction or another type keeps the default, as kaiHEN does with a key of the wrong type.
    if (end == p || *end == '.' || value < -1000000 || value > 1000000)
        return PLUGIN_DEFAULT_PRIORITY;
    return (int)value;
}

static int read_priority(const char *dir, const char *name)
{
    char path[PATH_SIZE];
    snprintf(path, sizeof(path), "%s/%s/toolbox.json", dir, name);
    FILE *file = fopen(path, "rb");
    if (!file)
        return PLUGIN_DEFAULT_PRIORITY;
    char text[1025]; // kaiHEN ignores a file larger than 1 KiB
    const size_t size = fread(text, 1, sizeof(text), file);
    fclose(file);
    if (size >= sizeof(text))
        return PLUGIN_DEFAULT_PRIORITY;
    text[size] = '\0';
    return plugins_priority(text);
}

// The text after "<name>: " on plugin-status.txt's line for name.
static void find_status(const char *text, const char *name, char *out, size_t size)
{
    out[0] = '\0';
    const size_t length = strlen(name);
    for (const char *line = text; line && *line;) {
        const char *next = strchr(line, '\n');
        if (!strncmp(line, name, length) && line[length] == ':') {
            const char *value = line + length + 1;
            while (*value == ' ')
                value++;
            size_t n = next ? (size_t)(next - value) : strlen(value);
            while (n && (value[n - 1] == '\r' || value[n - 1] == ' '))
                n--;
            snprintf(out, size, "%.*s", (int)n, value);
            return;
        }
        line = next ? next + 1 : NULL;
    }
}

static bool skipped(const char *name)
{
    return name[0] == '.' || !strcmp(name, "__MACOSX") || !strcmp(name, "layeredfs") ||
           strlen(name) >= PLUGIN_NAME_SIZE;
}

static PluginEntry *find_or_add(PluginEntry *out, unsigned *count, unsigned max, const char *name)
{
    for (unsigned i = 0; i < *count; i++) {
        if (!strcmp(out[i].name, name))
            return &out[i];
    }
    if (*count >= max)
        return NULL;
    PluginEntry *entry = &out[(*count)++];
    memset(entry, 0, sizeof(*entry));
    snprintf(entry->name, sizeof(entry->name), "%s", name);
    entry->priority = PLUGIN_DEFAULT_PRIORITY;
    return entry;
}

static int compare(const void *a, const void *b)
{
    const PluginEntry *x = a, *y = b;
    if (x->priority != y->priority)
        return x->priority < y->priority ? -1 : 1;
    return strcasecmp(x->name, y->name);
}

unsigned plugins_scan(const char *dir, const char *status_text, PluginEntry *out, unsigned max)
{
    unsigned count = 0;
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    struct dirent *e;
    char path[PATH_SIZE];
    while ((e = readdir(d))) {
        if (skipped(e->d_name))
            continue;
        char name[PLUGIN_NAME_SIZE]; // skipped() left out longer names
        memcpy(name, e->d_name, strlen(e->d_name) + 1);
        snprintf(path, sizeof(path), "%s/%s", dir, name);
        if (is_dir(path)) {
            PluginEntry *entry = find_or_add(out, &count, max, name);
            if (!entry)
                continue;
            snprintf(path, sizeof(path), "%s/%s/%s.nso", dir, name, name);
            entry->has_nso = is_file(path);
            snprintf(path, sizeof(path), "%s/%s/flags/manual.flag", dir, name);
            entry->manual = access(path, F_OK) == 0;
            entry->priority = read_priority(dir, name);
            continue;
        }
        const size_t length = strlen(name);
        if (length > 4 && !strcasecmp(name + length - 4, ".nso") && is_file(path)) {
            name[length - 4] = '\0';
            PluginEntry *entry = find_or_add(out, &count, max, name);
            if (entry)
                entry->pending = true;
        }
    }
    closedir(d);
    for (unsigned i = 0; i < count; i++) {
        if (status_text)
            find_status(status_text, out[i].name, out[i].status, sizeof(out[i].status));
    }
    qsort(out, count, sizeof(*out), compare);
    return count;
}

bool plugins_set_manual(const char *dir, const char *name, bool manual, const char **error)
{
    char path[PATH_SIZE];
    if (!manual) {
        snprintf(path, sizeof(path), "%s/%s/flags/manual.flag", dir, name);
        if (unlink(path) != 0 && errno != ENOENT) {
            *error = "cannot remove flags/manual.flag";
            return false;
        }
        return true;
    }
    snprintf(path, sizeof(path), "%s/%s/flags", dir, name);
    if (mkdir(path, 0777) != 0 && errno != EEXIST) {
        *error = "cannot create the flags folder";
        return false;
    }
    snprintf(path, sizeof(path), "%s/%s/flags/manual.flag", dir, name);
    FILE *file = fopen(path, "wb");
    if (!file || fclose(file) != 0) {
        *error = "cannot create flags/manual.flag";
        return false;
    }
    return true;
}
