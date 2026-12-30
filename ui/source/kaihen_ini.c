#include "kaihen_ini.h"

#include <stdio.h>
#include <stdlib.h>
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

bool kaihen_ini_attaches(const char *text, uint64_t program_id)
{
    // isApplicationProgramId in kaiHEN's layeredfs/program_id.hpp.
    const uint64_t space = program_id >> 56;
    if ((space != 0x01 && space != 0x04) || (program_id & 0x00ffffffffffffffull) < 0x10000)
        return false;
    const int own = kaihen_ini_game_attach(text, program_id);
    return own >= 0 ? own == 1 : kaihen_ini_global_attach(text) == 1;
}

unsigned kaihen_ini_attached_games(const char *text, uint64_t *out, unsigned max)
{
    // Collect each game's final value first: a later line overrides an earlier one, as in HEN.
    uint64_t ids[KAIHEN_INI_MAX_GAMES];
    int values[KAIHEN_INI_MAX_GAMES];
    unsigned count = 0;
    const size_t length = strlen(text);
    int current = -1;
    Line line;
    for (size_t offset = 0; read_line(text, length, offset, &line); offset = line.next) {
        if (line.kind == LineSection) {
            uint64_t id = 0;
            current = -1;
            if (section_kind(line.section, &id) != SectionGame)
                continue;
            for (unsigned i = 0; i < count; i++) {
                if (ids[i] == id)
                    current = (int)i;
            }
            if (current < 0 && count < KAIHEN_INI_MAX_GAMES) {
                ids[count] = id;
                values[count] = -1;
                current = (int)count++;
            }
        } else if (line.kind == LineKey && current >= 0 && equals(line.key, "attach")) {
            parse_bool(line.value, &values[current]);
        }
    }
    unsigned found = 0;
    for (unsigned i = 0; i < count && found < max; i++) {
        if (values[i] == 1)
            out[found++] = ids[i];
    }
    return found;
}

// A growing output buffer.
typedef struct {
    char *data;
    size_t size, capacity;
    bool failed;
} Buffer;

static void put(Buffer *b, const char *data, size_t size)
{
    if (b->failed)
        return;
    if (b->size + size + 1 > b->capacity) {
        size_t capacity = b->capacity ? b->capacity : 256;
        while (b->size + size + 1 > capacity)
            capacity *= 2;
        char *grown = realloc(b->data, capacity);
        if (!grown) {
            b->failed = true;
            return;
        }
        b->data = grown;
        b->capacity = capacity;
    }
    memcpy(b->data + b->size, data, size);
    b->size += size;
    b->data[b->size] = '\0';
}

static void put_text(Buffer *b, const char *text)
{
    put(b, text, strlen(text));
}

// The section whose attach a setter changes: the game's ([game.<ID>]) or the global one ([modules]).
typedef struct {
    SectionKind kind;
    uint64_t program_id;
} Target;

static bool is_target(Span section, const Target *target)
{
    uint64_t id = 0;
    const SectionKind kind = section_kind(section, &id);
    return kind == target->kind && (kind != SectionGame || id == target->program_id);
}

// A copy of text with the target section's attach set: the line goes right after the header of the
// section's first occurrence, the section's other attach lines are dropped, and the section is
// appended when the file has none. Everything else stays as it was.
static char *set_attach(const char *text, const Target *target, const char *header, bool attach)
{
    const char *const setting = attach ? "attach = 1\n" : "attach = 0\n";
    const size_t length = strlen(text);
    Buffer out = { 0 };
    put(&out, "", 0);
    bool in_target = false, written = false;
    Line line;
    for (size_t offset = 0; read_line(text, length, offset, &line); offset = line.next) {
        if (line.kind == LineSection) {
            const bool match = is_target(line.section, target);
            put(&out, line.whole.data, line.next - offset);
            if (line.next == length && text[length - 1] != '\n')
                put_text(&out, "\n");
            if (match && !written) {
                put_text(&out, setting);
                written = true;
            }
            in_target = match;
            continue;
        }
        // The section's own attach lines give way to the one written after its header.
        if (in_target && line.kind == LineKey && equals(line.key, "attach"))
            continue;
        put(&out, line.whole.data, line.next - offset);
    }
    if (!written) {
        if (out.size && out.data[out.size - 1] != '\n')
            put_text(&out, "\n");
        if (out.size)
            put_text(&out, "\n");
        put_text(&out, header);
        put_text(&out, setting);
    }
    if (out.failed) {
        free(out.data);
        return NULL;
    }
    return out.data;
}

char *kaihen_ini_set_game_attach(const char *text, uint64_t program_id, bool attach)
{
    const Target target = { SectionGame, program_id };
    char header[40];
    snprintf(header, sizeof(header), "[game.%016llX]\n", (unsigned long long)program_id);
    return set_attach(text, &target, header, attach);
}

char *kaihen_ini_set_global_attach(const char *text, bool attach)
{
    const Target target = { SectionModules, 0 };
    return set_attach(text, &target, "[modules]\n", attach);
}
