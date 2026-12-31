#include "exceptions.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FILE_MAX 0x10000
#define ID_MASK (~UINT64_C(0xfff))

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

// The game a line keeps every module out of, or 0. Bytes of a byte order mark before the X are
// skipped, as kaiHEN does.
static uint64_t excluded_game(const char *line, size_t size)
{
    size_t i = 0;
    while (i < size && ((unsigned char)line[i] == 0xef || (unsigned char)line[i] == 0xbb ||
                        (unsigned char)line[i] == 0xbf))
        i++;
    if (i == size || (line[i] != 'X' && line[i] != 'x') || size - i < 17)
        return 0;
    uint64_t id = 0;
    for (int d = 1; d <= 16; d++) {
        const int digit = hex_digit(line[i + (size_t)d]);
        if (digit < 0)
            return 0;
        id = id << 4 | (unsigned)digit;
    }
    return id & ID_MASK;
}

// The length of the line at text, without its end. kaiHEN ends a line at '\r' as well as '\n'.
static size_t line_length(const char *text)
{
    return strcspn(text, "\r\n");
}

bool exceptions_excludes(const char *text, uint64_t program_id)
{
    while (*text) {
        const size_t size = line_length(text);
        const uint64_t id = excluded_game(text, size);
        if (id && id == (program_id & ID_MASK))
            return true;
        text += size + (text[size] != '\0');
    }
    return false;
}

unsigned exceptions_list(const char *text, uint64_t *out, unsigned max)
{
    unsigned count = 0;
    while (*text && count < max) {
        const size_t size = line_length(text);
        const uint64_t id = excluded_game(text, size);
        bool listed = !id;
        for (unsigned i = 0; i < count && !listed; i++)
            listed = out[i] == id;
        if (!listed)
            out[count++] = id;
        text += size + (text[size] != '\0');
    }
    return count;
}

char *exceptions_set(const char *text, uint64_t program_id, bool exclude, const char *note)
{
    const size_t length = strlen(text);
    char *out = malloc(length + strlen(note) + 32);
    if (!out)
        return NULL;
    if (exclude) {
        memcpy(out, text, length + 1);
        if (exceptions_excludes(text, program_id))
            return out;
        const char *const end = strstr(text, "\r\n") ? "\r\n" : "\n";
        const bool open_line = length && text[length - 1] != '\n' && text[length - 1] != '\r';
        sprintf(out + length, "%sX%016llX%s%s%s", open_line ? end : "",
                (unsigned long long)(program_id & ID_MASK), *note ? " " : "", note, end);
        return out;
    }
    char *to = out;
    while (*text) {
        const size_t size = line_length(text);
        size_t next = size;
        if (text[next] == '\r')
            next++;
        if (text[next] == '\n')
            next++;
        const uint64_t id = excluded_game(text, size);
        if (!id || id != (program_id & ID_MASK)) {
            memcpy(to, text, next);
            to += next;
        }
        text += next;
    }
    *to = '\0';
    return out;
}

char *exceptions_load(const char *path)
{
    char temp[256];
    snprintf(temp, sizeof(temp), "%s.tmp", path);
    errno = 0;
    FILE *file = fopen(path, "rb");
    if (!file) {
        if (errno != ENOENT)
            return NULL;
        // A save interrupted between removing the file and putting the new one in its place.
        file = fopen(temp, "rb");
        if (!file)
            return errno == ENOENT ? calloc(1, 1) : NULL;
    }
    char *text = malloc(FILE_MAX + 1);
    size_t size = 0;
    bool ok = text != NULL;
    if (ok) {
        size = fread(text, 1, FILE_MAX, file);
        ok = !ferror(file) && fgetc(file) == EOF && !memchr(text, '\0', size);
    }
    fclose(file);
    if (!ok) {
        free(text);
        return NULL;
    }
    text[size] = '\0';
    return text;
}

bool exceptions_save(const char *path, const char *text)
{
    char temp[256];
    snprintf(temp, sizeof(temp), "%s.tmp", path);
    FILE *file = fopen(temp, "wb");
    if (!file)
        return false;
    const size_t size = strlen(text);
    bool ok = fwrite(text, 1, size, file) == size;
    ok = fclose(file) == 0 && ok;
    if (!ok) {
        unlink(temp);
        return false;
    }
    // FS's rename does not replace a file.
    if (unlink(path) != 0 && errno != ENOENT)
        return false;
    return rename(temp, path) == 0;
}

bool exceptions_ensure(const char *path, uint64_t program_id, const char *note)
{
    char *text = exceptions_load(path);
    if (!text)
        return false;
    // The file itself must be there: the text may come from an interrupted save's .tmp.
    bool ok = access(path, F_OK) == 0 && exceptions_excludes(text, program_id);
    if (!ok) {
        char *next = exceptions_set(text, program_id, true, note);
        ok = next && exceptions_save(path, next);
        free(next);
    }
    free(text);
    return ok;
}
