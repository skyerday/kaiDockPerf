// kaiHEN's kaihen.ini, read the way HEN reads it (third_party/kaihen/hen/source/config.cpp): a
// ';' at the start of a line or after a space starts a comment, sections are [modules] and
// [game.<16 hex digits>], and attach takes 1, true, 0 or false. HEN reads the file when it starts,
// so a change takes effect at the next reboot and Kaihen run.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define KAIHEN_INI_MAX_GAMES 64

// [modules] attach: 1 or 0, 0 when absent or invalid (HEN's default).
int kaihen_ini_global_attach(const char *text);
// The game's own attach: 1 or 0, -1 when no [game.<ID>] section sets it.
int kaihen_ini_game_attach(const char *text, uint64_t program_id);
// Whether LayeredFS adds the module to this game: its own setting, else the global one. Only
// programs whose ID starts with 04 (Switch 2 games) ever get it.
bool kaihen_ini_attaches(const char *text, uint64_t program_id);
// The program IDs whose own section sets attach = 1, in file order. Returns how many.
unsigned kaihen_ini_attached_games(const char *text, uint64_t *out, unsigned max);
// A copy of text (malloc'd) with the game's attach set. It changes the attach line in the game's
// section, adds the line after the section's header when the section has none, or appends the
// section at the end. Everything else stays as it was. NULL when out of memory.
char *kaihen_ini_set_game_attach(const char *text, uint64_t program_id, bool attach);
