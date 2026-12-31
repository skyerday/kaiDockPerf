// The overlay's connection to DockPerf's backend, and to HEN to start it.
#pragma once

#include <switch.h>
#include <dockperf/mode.h>

enum class Link {
    Online,
    NoHen,    // kaiHEN did not answer
    Stopped,  // kaiHEN answered, DockPerf's plugin does not run
    Outdated, // the plugin runs, but is another version than this overlay needs
};

class Backend {
public:
    // Connects. Not to be repeated every frame: it is three IPC calls.
    void open();
    void close();
    Link link() const { return m_link; }
    Result error() const { return m_rc; } // why the link is not Online

    // False when the backend is gone: the link is closed then.
    bool status(DockPerfStatus &out);
    bool global(DockPerfGlobal &out);

    // Sets the mode in the running game's own section, and leaves its other settings alone.
    Result set_mode(const DockPerfStatus &game, DockPerfMode mode);
    Result set_enabled(bool enabled);

private:
    bool check(Result rc);

    Service m_service = {};
    Link m_link = Link::Stopped;
    Result m_rc = 0;
};

// Starts the plugin; plugin_start_result follows it. KAIHEN_RESULT_PLUGIN_BUSY: try again.
Result plugin_start();
// True once the start has ended, with its result.
bool plugin_start_result(Result &out);
