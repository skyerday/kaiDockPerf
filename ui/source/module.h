// DockPerf's in-game module (core.nso in the plugin's folder) and kaiHEN's attach module
// (sdmc:/kaihen/bin/attach/subsdk). DockPerf before 0.5.0 put its module in place of kaiHEN's and kept
// that one as subsdk.kaihen: Restore undoes it.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <dockperf/protocol.h>

#define ATTACH_DIR "sdmc:/kaihen/bin/attach"
#define CORE_PATH "sdmc:" DOCKPERF_MODULE_FOLDER "/core.nso"

typedef enum {
    AttachMissing,  // no subsdk: plugins cannot reach a game without a module of its own
    AttachKaihen,   // kaiHEN's module
    AttachDockPerf, // the module of a DockPerf before 0.5.0
} AttachState;

typedef struct {
    bool core;          // core.nso is there, and is an NSO
    uint8_t core_build_id[DOCKPERF_BUILD_ID_SIZE];
    AttachState attach;
    bool backup;        // subsdk.kaihen exists
} ModuleInfo;

void module_inspect(const char *core_path, const char *attach_dir, ModuleInfo *out);
// Puts kaiHEN's module, subsdk.kaihen, back as subsdk. Nothing changes when subsdk is kaiHEN's
// already. On failure *error says why.
bool module_restore(const char *attach_dir, const char **error);
