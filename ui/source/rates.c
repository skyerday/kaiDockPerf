#include "rates.h"

#include <stdio.h>

static const uint32_t presets[RateClockCount][RATES_MAX] = {
    [RateCpu] = { 0, 1523200000u, 1702400000u },
    [RateGpu] = { 0, 1007250000u },
    [RateMem] = { 0, 3200000000u },
};

unsigned rates_offered(int clock, const DockPerfClockRange *range, uint32_t *out)
{
    unsigned count = 0;
    for (unsigned i = 0; i < RATES_MAX; i++) {
        const uint32_t hz = presets[clock][i];
        if (i && !hz)
            break;
        if (hz && range->cap_hz && hz > range->cap_hz)
            continue;
        if (hz && range->max_hz && hz > range->max_hz)
            continue;
        out[count++] = hz;
    }
    return count;
}

void rates_format(uint32_t hz, char *out, unsigned size)
{
    if (!hz) {
        snprintf(out, size, "system");
        return;
    }
    const uint32_t khz = hz / 1000;
    if (khz % 1000 == 0)
        snprintf(out, size, "%u MHz", (unsigned)(khz / 1000));
    else if (khz % 100 == 0)
        snprintf(out, size, "%u.%u MHz", (unsigned)(khz / 1000), (unsigned)(khz % 1000 / 100));
    else
        snprintf(out, size, "%u.%02u MHz", (unsigned)(khz / 1000), (unsigned)(khz % 1000 / 10));
}
