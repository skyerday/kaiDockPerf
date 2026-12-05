// The installed games (ns, as KaiVesper lists hosts) and the KaiVesper host folders: names for the
// games page, and the programs the whitelist offers before DockPerf has seen them (04 only, the
// only ones LayeredFS gives the module).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define INSTALLED_MAX 128 // as KaiVesper lists
#define INSTALLED_NAME_SIZE 64

typedef struct {
    uint64_t program_id;
    char name[INSTALLED_NAME_SIZE]; // empty when ns has none
    bool vesper_host;               // has a folder under sdmc:/ns2jb-modloader/contents
} InstalledProgram;

// Fills out with the installed Switch and Switch 2 (01 and 04) games, then the host folders under
// sdmc:/ns2jb-modloader/contents not already listed. Returns the count.
unsigned installed_load(InstalledProgram *out, unsigned max);
