// The in-game module in kaiHEN's attach folder (sdmc:/kaihen/bin/attach): subsdk. Installing DockPerf's
// keeps kaiHEN's as subsdk.kaihen. The frontend carries the module it installs.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <dockperf/protocol.h>

#define MODULE_DIR "sdmc:/kaihen/bin/attach"

typedef enum {
    ModuleMissing,  // no subsdk
    ModuleCurrent,  // this frontend's module
    ModuleDockPerf, // another DockPerf build
    ModuleKaihen,   // any other file: kaiHEN's module
} ModuleState;

typedef struct {
    ModuleState state;
    bool backup;        // subsdk.kaihen exists
    bool old_build;     // subsdk_fps exists, kaiHEN's default build from 94ad64a5 until 1.0.0
    uint8_t build_id[DOCKPERF_BUILD_ID_SIZE];
} ModuleInfo;

void module_inspect(const char *dir, const uint8_t *carried_build_id, ModuleInfo *out);
// Installs data as subsdk. A subsdk that is not a DockPerf build is kaiHEN's: it is kept as
// subsdk.kaihen, in place of one kept from an earlier kaiHEN. On failure *error says why.
bool module_install(const char *dir, const void *data, size_t size, const char **error);
// Puts kaiHEN's module back as subsdk: subsdk.kaihen, or without it a copy of subsdk_fps. Nothing
// changes when subsdk is kaiHEN's already. Refused with neither file.
bool module_restore(const char *dir, const char **error);
