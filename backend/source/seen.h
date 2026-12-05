// dockperf-seen.ini: the games DockPerf has seen, by build ID, with the program ID they ran under
// (a KaiVesper host's ID for a dumped game). The frontend lists them; the newest come first.
#pragma once

#include <stdbool.h>
#include <stdio.h>
#include <dockperf/protocol.h>

#define SEEN_MAX 128

typedef struct {
    unsigned char build_id[DOCKPERF_BUILD_ID_SIZE];
    unsigned long long program_id;
    unsigned launches;
    unsigned order; // higher is more recent
} SeenGame;

typedef struct {
    SeenGame games[SEEN_MAX];
    unsigned count;
    unsigned next_order;
} SeenList;

void seen_parse(FILE *file, SeenList *list);
bool seen_write(FILE *file, const SeenList *list);
// Records a launch. When full, the least recent game makes room.
void seen_add(SeenList *list, const unsigned char *build_id, unsigned long long program_id);
