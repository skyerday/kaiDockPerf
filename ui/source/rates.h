// The clock rates the editor offers. Only rates read on the console are offered, so that the clock
// hold's verify step finds the rate it wrote: CPU 1523.2 MHz (the launch boost) and 1702.4 MHz (the
// highest reported), GPU 1007.25 MHz and memory 3200 MHz (docked). 0 leaves the clock to the system.
#pragma once

#include <stdint.h>
#include <dockperf/protocol.h>

enum { RateCpu, RateGpu, RateMem, RateClockCount };
#define RATES_MAX 4

// The rates offered for a clock, low to high, starting with 0. A rate above the range's cap or
// maximum is left out; a range of zeros (unknown) leaves only the cap to check.
unsigned rates_offered(int clock, const DockPerfClockRange *range, uint32_t *out);
// "system", "1007.25 MHz" and the like.
void rates_format(uint32_t hz, char *out, unsigned size);
