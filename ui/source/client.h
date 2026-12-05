// The frontend's view of the settings. With the backend running it goes through the backend's IPC
// (the backend is the only writer of dockperf.ini); without it, it edits dockperf.ini itself.
#pragma once

#include <stdbool.h>
#include <switch.h>
#include <dockperf/protocol.h>

#include "../../backend/source/config.h"

#define DOCKPERF_CONFIG_PATH "sdmc:/kaihen/config/dockperf.ini"

typedef enum {
    ClientOnline,   // the backend answered with our protocol
    ClientOffline,  // no backend: dockperf.ini is edited directly
    ClientMismatch, // the backend speaks another protocol: read only
} ClientState;

typedef struct {
    ClientState state;
    Result open_rc;            // why the backend could not be reached
    u32 protocol, backend_version;
    Service backend;
    Config file;               // offline: dockperf.ini as loaded
    ConfigReport report;
} Client;

void client_open(Client *client);
void client_close(Client *client);
bool client_writable(const Client *client);

bool client_status(Client *client, DockPerfStatus *out);
bool client_log_info(Client *client, DockPerfLogInfo *out);
// The clock's range from the backend, or the file's caps when offline.
void client_clock_range(Client *client, int clock, DockPerfClockRange *out);
// [default] for DockPerfKey_Default; an exception, false when there is none.
bool client_get_profile(Client *client, const DockPerfKey *key, DockPerfProfile *out);
Result client_set_profile(Client *client, const DockPerfProfile *profile);
Result client_delete_profile(Client *client, const DockPerfKey *key);
