// Holds the profile's clocks while a game plays in plugged handheld, the logic that held GPU
// 1007.25 MHz and memory 3200 MHz for 19 minutes on hardware, extended to the CPU. Clock access
// goes through ClockIo so that the host tests can run it.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

enum { ClockCpu, ClockGpu, ClockMem, ClockCount };
enum { MaxRates = 32 };
// PcvClockRatesListType.
enum { RatesInvalid = 0, RatesDiscrete = 1, RatesRange = 2 };

// Plugged handheld reads GPU 561 MHz once the launch boost (306 MHz) is over.
#define HANDHELD_GPU_HZ 561000000u
// The first hold of a launch waits this long at 561 MHz, so that the launch boost is over. Later
// ones (back from HOME or sleep, plugged in again) start at once: the game is already told docked.
#define HOLD_STABLE_MS 3000u

typedef struct {
    bool valid;
    uint32_t result;
    int type;
    int32_t count;
    uint32_t hz[MaxRates];
} RateTable;

typedef struct {
    uint32_t (*get)(void *context, int clock, uint32_t *hz);
    uint32_t (*set)(void *context, int clock, uint32_t hz);
    void *context;
} ClockIo;

typedef struct {
    uint32_t target_hz;  // the profile's rate when the hold started
    uint32_t want_hz;    // the rate held, 0 when this clock is left to the system
    uint32_t base_hz;    // the rate read before the hold
    uint32_t applied_hz; // the rate read back after our write; 0 when nothing is ours
} ClockOverride;

typedef struct {
    uint64_t pid;
    bool holding;
    bool failed; // a write failed or the request was invalid: no more tries this launch
    bool hot;    // set at the limit, cleared below the resume temperature
    bool stable;
    bool held; // a hold started during this launch
    uint64_t stable_since_ms;
    ClockOverride clock[ClockCount];
    uint32_t reapplied;
} HoldState;

typedef struct {
    const uint32_t *target; // per clock; 0 = the system's rate
    bool eligible;          // in focus, plugged, real handheld, profile docked
    bool docked;            // the console is in the dock: the system owns the clocks
    const uint32_t *now;    // per clock; 0 when the read failed
    int32_t soc_mc;         // INT32_MIN when unknown
    int32_t limit_mc, resume_mc;
    uint64_t pid;
    uint64_t elapsed_ms;
} HoldInput;

extern const char *const clock_names[ClockCount];

bool supported_rate(const RateTable *rates, uint32_t hz);
bool hold_active(const HoldState *hold);
// One sample. Returns true when something happened that belongs in the log.
bool hold_run(FILE *log, const ClockIo *io, const RateTable rates[ClockCount], HoldState *hold,
              const HoldInput *input);
// Gives every clock back now (DockPerf turned off, shutdown). False when a restore must be retried.
bool hold_release(FILE *log, const ClockIo *io, HoldState *hold, bool docked, const char *reason);
