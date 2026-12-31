// exceptions.txt in the plugin's folder: the games kaiHEN keeps DockPerf's module out of. kaiHEN reads
// it at each game's launch (ExceptionReader in third_party/kaihen/layeredfs/codefs_mount.cpp): a line
// that starts with X and a program ID, 16 hex digits, keeps every module of the folder out of that game,
// and the rest of the line is a note. A line without the X does not keep core.nso out. The last three
// digits of an ID do not count. The backend and the frontend both use this file.
#pragma once

#include <stdbool.h>
#include <stdint.h>

// Whether a line keeps the module out of the game.
bool exceptions_excludes(const char *text, uint64_t program_id);
// The games kept out, each once, in file order, their last three digits 0. Returns how many.
unsigned exceptions_list(const char *text, uint64_t *out, unsigned max);
// A copy of text (malloc'd) with the game kept out, by a line added at the end with the note, or not,
// by removing its lines. Every other line stays as it was. NULL when out of memory.
char *exceptions_set(const char *text, uint64_t program_id, bool exclude, const char *note);

// The file's text (malloc'd), "" when there is no file. NULL when it cannot be read or is not plain
// text (UTF-16, for example, which kaiHEN cannot read either).
char *exceptions_load(const char *path);
// Writes path.tmp, then replaces path with it.
bool exceptions_save(const char *path, const char *text);
// Makes sure the file keeps the module out of the game, adding its line when it does not.
bool exceptions_ensure(const char *path, uint64_t program_id, const char *note);
