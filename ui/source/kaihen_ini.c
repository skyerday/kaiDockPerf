#include "kaihen_ini.h"

#include <string.h>

// A piece of the text: not NUL-terminated.
typedef struct {
    const char *data;
    size_t size;
} Span;

static bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r';
}

static Span trim(Span s)
{
    while (s.size && is_space(s.data[0])) {
        s.data++;
        s.size--;
    }
    while (s.size && is_space(s.data[s.size - 1]))
        s.size--;
    return s;
}

static Span without_comment(Span line)
{
    for (size_t i = 0; i < line.size; i++) {
        if (line.data[i] == ';' && (i == 0 || is_space(line.data[i - 1]))) {
            line.size = i;
            break;
        }
    }
    return line;
}

static bool equals(Span s, const char *text)
{
    return strlen(text) == s.size && !memcmp(s.data, text, s.size);
}

static bool parse_bool(Span value, int *out)
{
    if (equals(value, "1") || equals(value, "true"))
        *out = 1;
    else if (equals(value, "0") || equals(value, "false"))
        *out = 0;
    else
        return false;
    return true;
}

static bool parse_program_id(Span s, uint64_t *out)
{
    if (s.size != 16)
        return false;
    uint64_t value = 0;
    for (size_t i = 0; i < 16; i++) {
        const char c = s.data[i];
        unsigned digit;
        if (c >= '0' && c <= '9')
            digit = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f')
            digit = (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            digit = (unsigned)(c - 'A' + 10);
        else
            return false;
        value = value << 4 | digit;
    }
    *out = value;
    return true;
}

typedef enum { LineOther, LineSection, LineKey } LineKind;

typedef struct {
    Span whole;   // the line, without its '\n'
    size_t next;  // offset of the next line
    LineKind kind;
    Span section; // LineSection: the name inside the brackets
    Span key, value;
} Line;

// The line starting at offset, or false at the end of the text.
static bool read_line(const char *text, size_t length, size_t offset, Line *line)
{
    if (offset >= length)
        return false;
    const char *end = memchr(text + offset, '\n', length - offset);
    const size_t size = end ? (size_t)(end - (text + offset)) : length - offset;
    *line = (Line){ .whole = { text + offset, size }, .next = offset + size + (end ? 1 : 0) };
    const Span content = trim(without_comment(line->whole));
    if (content.size >= 2 && content.data[0] == '[' && content.data[content.size - 1] == ']') {
        line->kind = LineSection;
        line->section = trim((Span){ content.data + 1, content.size - 2 });
        return true;
    }
    const char *equal = memchr(content.data, '=', content.size);
    if (equal) {
        line->kind = LineKey;
        line->key = trim((Span){ content.data, (size_t)(equal - content.data) });
        line->value = trim((Span){ equal + 1, content.size - (size_t)(equal - content.data) - 1 });
    }
    return true;
}

// Section kinds while walking the file.
typedef enum { SectionNone, SectionModules, SectionGame, SectionOther } SectionKind;

static SectionKind section_kind(Span name, uint64_t *program_id)
{
    if (equals(name, "modules"))
        return SectionModules;
    if (name.size > 5 && !memcmp(name.data, "game.", 5) &&
        parse_program_id((Span){ name.data + 5, name.size - 5 }, program_id))
        return SectionGame;
    return SectionOther;
}

int kaihen_ini_global_attach_setting(const char *text)
{
    const size_t length = strlen(text);
    SectionKind section = SectionNone;
    int attach = -1;
    Line line;
    uint64_t id;
    for (size_t offset = 0; read_line(text, length, offset, &line); offset = line.next) {
        if (line.kind == LineSection)
            section = section_kind(line.section, &id);
        else if (line.kind == LineKey && section == SectionModules && equals(line.key, "attach"))
            parse_bool(line.value, &attach);
    }
    return attach;
}

int kaihen_ini_global_attach(const char *text)
{
    const int setting = kaihen_ini_global_attach_setting(text);
    return setting >= 0 ? setting : KAIHEN_INI_DEFAULT_ATTACH;
}

int kaihen_ini_game_attach(const char *text, uint64_t program_id)
{
    const size_t length = strlen(text);
    bool in_game = false;
    int attach = -1;
    Line line;
    for (size_t offset = 0; read_line(text, length, offset, &line); offset = line.next) {
        uint64_t id = 0;
        if (line.kind == LineSection)
            in_game = section_kind(line.section, &id) == SectionGame && id == program_id;
        else if (line.kind == LineKey && in_game && equals(line.key, "attach"))
            parse_bool(line.value, &attach);
    }
    return attach;
}

bool kaihen_is_game(uint64_t program_id)
{
    const uint64_t space = program_id >> 56;
    return (space == 0x01 || space == 0x04) && (program_id & 0x00ffffffffffffffull) >= 0x10000;
}

bool kaihen_ini_attaches(const char *text, uint64_t program_id)
{
    if (!kaihen_is_game(program_id))
        return false;
    const int own = kaihen_ini_game_attach(text, program_id);
    return own >= 0 ? own == 1 : kaihen_ini_global_attach(text) == 1;
}

unsigned kaihen_ini_games(const char *text, uint64_t *out, unsigned max)
{
    unsigned count = 0;
    const size_t length = strlen(text);
    Line line;
    for (size_t offset = 0; count < max && read_line(text, length, offset, &line); offset = line.next) {
        uint64_t id = 0;
        if (line.kind != LineSection || section_kind(line.section, &id) != SectionGame)
            continue;
        bool listed = kaihen_ini_game_attach(text, id) < 0;
        for (unsigned i = 0; i < count && !listed; i++)
            listed = out[i] == id;
        if (!listed)
            out[count++] = id;
    }
    return count;
}
