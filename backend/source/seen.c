#include "seen.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static int hex(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c = (char)tolower((unsigned char)c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

void seen_parse(FILE *file, SeenList *list)
{
    memset(list, 0, sizeof(*list));
    char line[160];
    SeenGame *game = NULL;
    while (fgets(line, sizeof(line), file)) {
        unsigned long long value;
        if (!strncmp(line, "[build.", 7)) {
            game = NULL;
            if (list->count >= SEEN_MAX)
                continue;
            SeenGame candidate = { 0 };
            size_t i = 0;
            for (; i < DOCKPERF_BUILD_ID_SIZE * 2; i += 2) {
                const int high = hex(line[7 + i]), low = high >= 0 ? hex(line[8 + i]) : -1;
                if (high < 0 || low < 0)
                    break;
                candidate.build_id[i / 2] = (unsigned char)(high << 4 | low);
            }
            if (line[7 + i] != ']')
                continue;
            game = &list->games[list->count++];
            *game = candidate;
        } else if (game && sscanf(line, "program_id = %llx", &value) == 1) {
            game->program_id = value;
        } else if (game && sscanf(line, "launches = %llu", &value) == 1) {
            game->launches = (unsigned)value;
        } else if (game && sscanf(line, "order = %llu", &value) == 1) {
            game->order = (unsigned)value;
            if (game->order >= list->next_order)
                list->next_order = game->order + 1;
        }
    }
}

bool seen_write(FILE *file, const SeenList *list)
{
    fputs("; Games DockPerf has seen. The backend rewrites this file.\n", file);
    for (unsigned i = 0; i < list->count; i++) {
        const SeenGame *game = &list->games[i];
        fputs("\n[build.", file);
        for (int b = 0; b < DOCKPERF_BUILD_ID_SIZE; b++)
            fprintf(file, "%02X", game->build_id[b]);
        fprintf(file, "]\nprogram_id = %016llX\nlaunches = %u\norder = %u\n", game->program_id,
                game->launches, game->order);
    }
    return !ferror(file);
}

void seen_add(SeenList *list, const unsigned char *build_id, unsigned long long program_id)
{
    SeenGame *game = NULL;
    for (unsigned i = 0; i < list->count && !game; i++) {
        if (!memcmp(list->games[i].build_id, build_id, DOCKPERF_BUILD_ID_SIZE))
            game = &list->games[i];
    }
    if (!game && list->count < SEEN_MAX) {
        game = &list->games[list->count++];
        memset(game, 0, sizeof(*game));
    }
    if (!game) {
        game = &list->games[0];
        for (unsigned i = 1; i < list->count; i++) {
            if (list->games[i].order < game->order)
                game = &list->games[i];
        }
        memset(game, 0, sizeof(*game));
    }
    memcpy(game->build_id, build_id, DOCKPERF_BUILD_ID_SIZE);
    game->program_id = program_id;
    game->launches++;
    game->order = list->next_order++;
}
