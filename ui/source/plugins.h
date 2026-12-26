// kaiHEN's plugins as the SD card holds them (sdmc:/kaihen/plugins, libkaihen/PLUGINS.md): one
// folder per plugin with <name>.nso, an optional toolbox.json and flags/manual.flag, which keeps it
// from starting at boot and on a HEN reload. A <name>.nso left directly in the plugins folder is
// moved into its folder (replacing the one there) at the next boot, HEN reload or start.
// Starting and stopping them goes through HEN (main.c); this file only reads and writes files.
#pragma once

#include <stdbool.h>

#define PLUGINS_MAX 16          // HEN_MAX_PLUGINS
#define PLUGIN_NAME_SIZE 64     // HEN_PLUGIN_NAME_SIZE, terminator included
#define PLUGIN_STATUS_SIZE 96
#define PLUGIN_DEFAULT_PRIORITY 50

typedef struct {
    char name[PLUGIN_NAME_SIZE];
    bool has_nso;   // <name>/<name>.nso exists
    bool pending;   // <name>.nso waits directly in the plugins folder
    bool manual;    // <name>/flags/manual.flag exists: not started at boot
    int priority;   // toolbox.json's load_priority
    char status[PLUGIN_STATUS_SIZE]; // the line plugin-status.txt has for it, "" when none
} PluginEntry;

// Lists the plugins in dir, in the order kaiHEN starts them: load_priority, then name ignoring
// case. status_text is plugin-status.txt's text, or NULL. Entries kaiHEN never opens (names
// starting with '.', __MACOSX, layeredfs, names too long) are left out.
unsigned plugins_scan(const char *dir, const char *status_text, PluginEntry *out, unsigned max);

// Creates or removes <dir>/<name>/flags/manual.flag. On failure *error says why.
bool plugins_set_manual(const char *dir, const char *name, bool manual, const char **error);

// toolbox.json's load_priority in text, or PLUGIN_DEFAULT_PRIORITY when missing or not a number.
int plugins_priority(const char *json);
