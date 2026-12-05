#include "installed.h"

#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>

#define VESPER_CONTENTS "sdmc:/ns2jb-modloader/contents"

// Printable ASCII only: the console font has nothing else.
static void ascii_name(const char *in, char *out, size_t size)
{
    size_t used = 0;
    for (const unsigned char *c = (const unsigned char *)in; *c && used + 1 < size; c++) {
        if (*c >= 0x20 && *c < 0x7f)
            out[used++] = (char)*c;
    }
    while (used && out[used - 1] == ' ')
        used--;
    out[used] = '\0';
}

// Names through nsListApplicationTitle2, which decompresses Switch 2's titles itself (KaiVesper's
// console_titles.c). Programs it cannot name keep an empty name.
static void name_programs(InstalledProgram *programs, unsigned count)
{
    if (!count)
        return;
    u64 ids[INSTALLED_MAX];
    for (unsigned i = 0; i < count; i++)
        ids[i] = programs[i].program_id;
    const size_t size = 0x100000; // transfer memory: 1 MiB, page aligned
    void *buffer = aligned_alloc(0x1000, size);
    if (!buffer)
        return;
    memset(buffer, 0, size);
    AsyncValue value;
    memset(&value, 0, sizeof(value));
    if (R_SUCCEEDED(nsListApplicationTitle2(&value, NsApplicationControlSource_Storage, ids, (s32)count, buffer,
                                            size))) {
        s32 offset = -1;
        const bool ok = R_SUCCEEDED(asyncValueWait(&value, 5000000000ULL)) &&
                        R_SUCCEEDED(asyncValueGet(&value, &offset, sizeof(offset)));
        asyncValueClose(&value);
        if (ok && offset >= 0 && (size_t)offset + count * sizeof(NacpLanguageEntry) <= size) {
            const NacpLanguageEntry *entries = (const NacpLanguageEntry *)((const u8 *)buffer + offset);
            for (unsigned i = 0; i < count; i++)
                ascii_name(entries[i].name, programs[i].name, sizeof(programs[i].name));
        }
    }
    free(buffer);
}

static bool is_game(uint64_t id)
{
    return id >> 56 == 0x01 || id >> 56 == 0x04;
}

static InstalledProgram *find(InstalledProgram *programs, unsigned count, uint64_t id)
{
    for (unsigned i = 0; i < count; i++) {
        if (programs[i].program_id == id)
            return &programs[i];
    }
    return NULL;
}

unsigned installed_load(InstalledProgram *out, unsigned max)
{
    unsigned count = 0;
    if (R_SUCCEEDED(nsInitialize())) {
        NsApplicationRecord records[32];
        for (s32 offset = 0; count < max;) {
            s32 got = 0;
            if (R_FAILED(nsListApplicationRecord(records, 32, offset, &got)) || got <= 0)
                break;
            for (s32 i = 0; i < got && count < max; i++) {
                const uint64_t id = records[i].application_id;
                if (is_game(id) && !find(out, count, id))
                    out[count++] = (InstalledProgram){ .program_id = id };
            }
            offset += got;
        }
        name_programs(out, count);
        nsExit();
    }
    // KaiVesper hosts with a folder on SD, marked, and added when ns does not list them.
    DIR *hosts = opendir(VESPER_CONTENTS);
    if (hosts) {
        struct dirent *entry;
        while ((entry = readdir(hosts)) && count < max) {
            char *end = NULL;
            if (strlen(entry->d_name) != 16)
                continue;
            const uint64_t id = strtoull(entry->d_name, &end, 16);
            if (!end || *end || !is_game(id))
                continue;
            InstalledProgram *program = find(out, count, id);
            if (!program) {
                program = &out[count++];
                *program = (InstalledProgram){ .program_id = id };
            }
            program->vesper_host = true;
        }
        closedir(hosts);
    }
    return count;
}
