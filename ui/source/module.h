// The in-game module in kaiHEN's attach folder (sdmc:/kaihen/bin/attach): subsdk, and kaiHEN's own
// module kept as subsdk.kaihen. The frontend carries the module it installs.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <dockperf/protocol.h>

#define MODULE_DIR "sdmc:/kaihen/bin/attach"

typedef enum {
    ModuleMissing,  // no subsdk
    ModuleCurrent,  // this frontend's module
    ModuleOther,    // another file: kaiHEN's module, or another DockPerf build
} ModuleState;

typedef struct {
    ModuleState state;
    bool backup; // subsdk.kaihen exists
    uint8_t build_id[DOCKPERF_BUILD_ID_SIZE];
} ModuleInfo;

void module_inspect(const char *dir, const uint8_t *carried_build_id, ModuleInfo *out);
// Installs data as subsdk. kaiHEN's file is renamed to subsdk.kaihen first, unless a backup is
// already there (then the current subsdk, a DockPerf build, is replaced). On failure *error says why.
bool module_install(const char *dir, const void *data, size_t size, const char **error);
// Puts subsdk.kaihen back as subsdk. Refused without a backup.
bool module_restore(const char *dir, const char **error);
