// The mode the game gets now, out of the backend's status, and why it is not the profile's. For
// frontends; needs a backend of DOCKPERF_MODE_BACKEND or later.
#pragma once

#include <stdbool.h>
#include <dockperf/protocol.h>

#define DOCKPERF_MODE_BACKEND 4

typedef enum {
    DockPerfReason_None = 0,    // the game gets what the profile says
    DockPerfReason_Disabled,    // [global] enabled = 0
    DockPerfReason_NoModule,    // the module did not register in this launch
    DockPerfReason_Restart,     // the profile was system at launch: no hooks until the next one
    DockPerfReason_Unsupported, // the game imports none of the mode queries
    DockPerfReason_Hot,
    DockPerfReason_Failed,      // the clocks could not be raised
    DockPerfReason_Unplugged,
    DockPerfReason_Pending,     // on its way
} DockPerfReason;

typedef struct {
    bool known;       // docked means something
    bool docked;      // what the game reads; without a game, the console's own mode
    bool by_dockperf; // DockPerf's module says so, not the system
    DockPerfReason reason;
} DockPerfGameMode;

static inline DockPerfGameMode dockperf_game_mode(const DockPerfStatus *s)
{
    DockPerfGameMode mode = {
        (s->flags & DockPerfStatus_RealKnown) != 0,
        (s->flags & DockPerfStatus_RealDocked) != 0,
        false,
        DockPerfReason_None,
    };
    if (!(s->flags & DockPerfStatus_Running))
        return mode;
    if ((s->flags & DockPerfStatus_Hooked) && s->game_op != DOCKPERF_REPORT_PASSTHROUGH) {
        mode.known = mode.by_dockperf = true;
        mode.docked = s->game_op == DOCKPERF_OP_CONSOLE;
    }
    if (s->mode == DockPerfMode_System)
        return mode;
    const bool wanted = s->mode == DockPerfMode_Docked;
    if (mode.known && mode.docked == wanted)
        return mode;
    if (!(s->flags & DockPerfStatus_Enabled))
        mode.reason = DockPerfReason_Disabled;
    else if (!(s->flags & DockPerfStatus_Module))
        mode.reason = DockPerfReason_NoModule;
    else if (!(s->flags & DockPerfStatus_HooksTried))
        mode.reason = DockPerfReason_Restart;
    else if (!(s->flags & DockPerfStatus_Hooked))
        mode.reason = DockPerfReason_Unsupported;
    else if (wanted && (s->flags & DockPerfStatus_Hot))
        mode.reason = DockPerfReason_Hot;
    else if (wanted && (s->flags & DockPerfStatus_Failed))
        mode.reason = DockPerfReason_Failed;
    else if (wanted && !(s->flags & DockPerfStatus_Plugged))
        mode.reason = DockPerfReason_Unplugged;
    else
        mode.reason = DockPerfReason_Pending;
    return mode;
}
