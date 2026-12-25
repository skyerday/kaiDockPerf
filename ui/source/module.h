// The in-game module in kaiHEN's attach folder (sdmc:/kaihen/bin/attach): subsdk. kaiHEN 94ad64a5+
// keeps its own two builds beside it, subsdk_fps (its default) and subsdk_cpu; with an earlier
// kaiHEN, DockPerf's first install keeps kaiHEN's module as subsdk.kaihen. The frontend carries the
// module it installs.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <dockperf/protocol.h>

#define MODULE_DIR "sdmc:/kaihen/bin/attach"

typedef enum {
    ModuleMissing,  // no subsdk
    ModuleCurrent,  // this frontend's module
    ModuleKaihen,   // kaiHEN's own module: the same build as subsdk_fps or subsdk_cpu
    ModuleOther,    // another file: kaiHEN's module (without its builds beside it), or another DockPerf build
} ModuleState;

typedef struct {
    ModuleState state;
    bool backup;        // subsdk.kaihen exists
    bool kaihen_builds; // subsdk_fps exists (kaiHEN 94ad64a5+)
    uint8_t build_id[DOCKPERF_BUILD_ID_SIZE];
} ModuleInfo;

void module_inspect(const char *dir, const uint8_t *carried_build_id, ModuleInfo *out);
// Installs data as subsdk. With kaiHEN's builds beside it the current subsdk is replaced, and an old
// subsdk.kaihen (an earlier kaiHEN's module) is removed. Without them kaiHEN's file is renamed to
// subsdk.kaihen first, unless a backup is already there (then the current subsdk, a DockPerf build,
// is replaced). On failure *error says why.
bool module_install(const char *dir, const void *data, size_t size, const char **error);
// Puts kaiHEN's module back as subsdk: a copy of subsdk_fps when it exists (and subsdk.kaihen is
// removed), else subsdk.kaihen. Refused with neither.
bool module_restore(const char *dir, const char **error);
