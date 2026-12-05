// What DockPerf tells a game about its mode, and when it holds clocks.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <dockperf/protocol.h>
#include "config.h"

typedef struct {
    bool docked_report; // this launch is being told it is docked
} ReportState;

typedef struct {
    bool enabled;
    const DockPerfProfile *profile;
    const TestConfig *test;
    bool plugged;     // a charger with enough power
    bool real_known;  // APM answered
    bool real_docked; // APM reads Boost: the console is in the dock
    bool hot;
    bool failed;      // the hold failed this launch
    bool holding;
    bool registering; // the module is asking at launch, before the game reads its mode
} ReportInput;

// Docked profile, real handheld: report docked from launch when plugged in (games often read the
// mode once at startup), or once the hold has raised the clocks; stop on unplug, heat or failure.
void policy_report(ReportState *state, const ReportInput *input, uint8_t *op, uint8_t *perf);
bool policy_hold_eligible(bool enabled, const DockPerfProfile *profile, bool focus, bool plugged,
                          bool real_known, bool real_docked);
