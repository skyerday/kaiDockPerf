// dockperf.ini: [global], [default], per-game exceptions ([build.<ID>] and [game.<ID>]) and the
// [test] switches that choose between the backend's and the module's alternatives.
#pragma once

#include <stdbool.h>
#include <stdio.h>
#include <dockperf/protocol.h>

#define CONFIG_MAX_EXCEPTIONS 64
// Docked rates read on firmware 23.0.1: the highest GPU and memory rates DockPerf accepts.
#define GPU_MAX_HZ 1007250000u
#define MEM_MAX_HZ 3200000000u
// The CPU's ceiling is checked against the rates the system reports; this only bounds the file.
#define CPU_MAX_HZ 2500000000u

typedef enum { HookNone = 0, HookLog = 1, HookSpoof = 2 } HookSetting;
typedef enum { ForceNone = 0, ForceDocked = 1, ForceHandheld = 2 } ForceMode;

typedef struct {
    unsigned char hook;        // HookSetting
    unsigned char hook_method; // DockPerfHookMethod
    unsigned char spoof_op, spoof_perf, inject;
    unsigned char poll;        // 1: the module fetches the mailbox over IPC
    unsigned char identify_module; // 1: use the build ID the module reports, not ldr:dmnt's
    unsigned char force;       // ForceMode
} TestConfig;

typedef struct {
    DockPerfGlobal global;
    DockPerfProfile defaults;
    DockPerfProfile exceptions[CONFIG_MAX_EXCEPTIONS];
    unsigned exception_count;
    TestConfig test;
} Config;

typedef struct {
    int status;            // 1 loaded, 0 no file (defaults), -1 unreadable (defaults)
    unsigned bad_sections; // sections ignored because a line in them was invalid
    unsigned first_bad_line;
    unsigned unknown_keys; // keys DockPerf does not know, ignored
    bool from_temp;        // read from the .tmp a save left behind
} ConfigReport;

void config_defaults(Config *config);
// Parses an INI stream over config's current values. A section with an invalid line is ignored
// whole; the rest of the file still applies.
void config_parse(FILE *file, Config *config, ConfigReport *report);
// Loads path (or path.tmp when a save was interrupted). Missing or unreadable files give defaults.
void config_load(const char *path, Config *config, ConfigReport *report);
bool config_write(FILE *file, const Config *config);
// Writes path.tmp, then replaces path with it.
bool config_save(const char *path, const Config *config);

// The profile for a game: [default], then its [game.<program ID>], then its [build.<build ID>].
// build_id may be NULL. *source is the DockPerfKeyKind of the last section that applied.
void config_resolve(const Config *config, const unsigned char *build_id, unsigned long long program_id,
                    DockPerfProfile *out, unsigned char *source);
// Finds an exception by key, or -1.
int config_find(const Config *config, const DockPerfKey *key);
// Adds or replaces the exception (or [default] for DockPerfKey_Default). False when full or invalid.
bool config_set_profile(Config *config, const DockPerfProfile *profile);
bool config_delete_profile(Config *config, const DockPerfKey *key);
bool config_profile_valid(const DockPerfProfile *profile);
bool config_global_valid(const DockPerfGlobal *global);

const char *config_mode_name(unsigned mode);
void config_format_key(const DockPerfKey *key, char *out, size_t size);
