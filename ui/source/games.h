// The games the frontend lists: the backend's dockperf-seen.ini, newest first, each with a name
// found in KaiVesper's game folders by main's build ID (docs/DESIGN.md, "Identifying games").
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <dockperf/protocol.h>

#define GAMES_MAX 128
#define GAME_NAME_SIZE 64

typedef struct {
    uint8_t build_id[DOCKPERF_BUILD_ID_SIZE];
    uint64_t program_id; // the program it ran under: a KaiVesper host's ID for a dumped game
    unsigned launches;
    char name[GAME_NAME_SIZE]; // empty when no folder has its build ID
} Game;

// Reads the build ID in an NSO's header (offset 0x40) into out. False when the file is not an NSO.
bool nso_build_id(const char *path, uint8_t *out);
// Where games_load looks. Any path may be NULL to skip it.
typedef struct {
    const char *seen;            // sdmc:/kaihen/config/dockperf-seen.ini
    const char *vesper_root;     // sdmc:/ns2jb-modloader
    const char *vesper_config;   // sdmc:/vesper, with KaiVesper's kaihen_lfs_<host ID>.cfg
    const char *kaihen_contents; // sdmc:/kaihen/contents
} GamesPaths;

// Loads the seen list and names its games by main's build ID from KaiVesper's folders:
// - a game KaiVesper staged for kaiHEN: its exefs moved to kaihen_contents/<host ID>/, and
//   vesper_config/kaihen_lfs_<host ID>.cfg names the folder it came from (src_dir=, name=);
// - contents/<host ID>/games/<folder>/ and contents/<host ID>/ under vesper_root, with exefs/main.
// The folder's vesper.info title= names the game, else the cfg's name=, else the folder's name.
// Returns the count.
unsigned games_load(const GamesPaths *paths, Game *out, unsigned max);
// The game's name, or "Program <ID>" when none was found.
void games_label(const Game *game, char *out, unsigned size);
