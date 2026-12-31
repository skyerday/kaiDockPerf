// kaiHEN's kaihen.ini, read the way HEN reads it (third_party/kaihen/hen/source/config.cpp): a
// ';' at the start of a line or after a space starts a comment, sections are [modules] and
// [game.<16 hex digits>], and attach takes 1, true, 0 or false. HEN reads the file when it starts
// or reloads. DockPerf only shows what it says.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define KAIHEN_INI_MAX_GAMES 64

// HEN's [modules] attach when the file does not set it: 1 since kaiHEN 94ad64a5 (0 before).
#define KAIHEN_INI_DEFAULT_ATTACH 1

// [modules] attach as the file sets it: 1 or 0, -1 when absent or invalid.
int kaihen_ini_global_attach_setting(const char *text);
// [modules] attach as HEN applies it: the file's setting, else KAIHEN_INI_DEFAULT_ATTACH.
int kaihen_ini_global_attach(const char *text);
// The game's own attach: 1 or 0, -1 when no [game.<ID>] section sets it.
int kaihen_ini_game_attach(const char *text, uint64_t program_id);
// Whether a program can have modules: isApplicationProgramId in kaiHEN's layeredfs/program_id.hpp.
bool kaihen_is_game(uint64_t program_id);
// Whether LayeredFS adds modules to this game: its own setting, else the global one. Games
// of both consoles get it since kaiHEN 1.0.0 (program IDs 04 and 01), system programs never.
bool kaihen_ini_attaches(const char *text, uint64_t program_id);
// The program IDs whose own section sets attach, each once, in file order. Returns how many.
unsigned kaihen_ini_games(const char *text, uint64_t *out, unsigned max);
