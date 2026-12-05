#include "client.h"

#include <string.h>
#include <kaihen.h>

#define ResultFailed MAKERESULT(Module_Libnx, LibnxError_IoError)
#define ResultReadOnly MAKERESULT(Module_Libnx, LibnxError_NotInitialized)
#define ResultNoProfile MAKERESULT(Module_Libnx, LibnxError_NotFound)

static Result open_backend(Service *out)
{
    Service ro, hen;
    Result rc = kaihenGetRoSession(&ro); // borrowed from hbloader: not closed
    if (R_FAILED(rc))
        return rc;
    rc = kaihenOpenHomebrewSession(&ro, &hen);
    if (R_FAILED(rc))
        return rc;
    HenPluginName name = { 0 };
    memcpy(name.name, DOCKPERF_PLUGIN_NAME, sizeof(DOCKPERF_PLUGIN_NAME));
    rc = henOpenPlugin(&hen, &name, out);
    serviceClose(&hen);
    return rc;
}

void client_open(Client *client)
{
    memset(client, 0, sizeof(*client));
    client->open_rc = open_backend(&client->backend);
    if (R_SUCCEEDED(client->open_rc)) {
        u32 reply[2] = { 0 };
        client->open_rc = serviceDispatchOut(&client->backend, DockPerfCommand_GetVersion, reply);
        client->protocol = reply[0];
        client->backend_version = reply[1];
    }
    if (R_SUCCEEDED(client->open_rc)) {
        client->state = client->protocol == DOCKPERF_PROTOCOL_VERSION ? ClientOnline : ClientMismatch;
        return;
    }
    if (serviceIsActive(&client->backend))
        serviceClose(&client->backend);
    client->state = ClientOffline;
    config_load(DOCKPERF_CONFIG_PATH, &client->file, &client->report);
}

void client_close(Client *client)
{
    if (serviceIsActive(&client->backend))
        serviceClose(&client->backend);
}

bool client_writable(const Client *client)
{
    return client->state != ClientMismatch;
}

bool client_status(Client *client, DockPerfStatus *out)
{
    memset(out, 0, sizeof(*out));
    return client->state == ClientOnline &&
           R_SUCCEEDED(serviceDispatchOut(&client->backend, DockPerfCommand_GetStatus, *out));
}

bool client_log_info(Client *client, DockPerfLogInfo *out)
{
    memset(out, 0, sizeof(*out));
    return client->state == ClientOnline &&
           R_SUCCEEDED(serviceDispatchOut(&client->backend, DockPerfCommand_GetLogInfo, *out));
}

void client_clock_range(Client *client, int clock, DockPerfClockRange *out)
{
    static const u32 caps[3] = { CPU_MAX_HZ, GPU_MAX_HZ, MEM_MAX_HZ };
    memset(out, 0, sizeof(*out));
    const u32 index = (u32)clock;
    if (client->state == ClientOnline &&
        R_SUCCEEDED(serviceDispatchInOut(&client->backend, DockPerfCommand_GetClockRange, index, *out)))
        return;
    out->cap_hz = caps[clock];
}

bool client_get_profile(Client *client, const DockPerfKey *key, DockPerfProfile *out)
{
    if (client->state != ClientOffline)
        return R_SUCCEEDED(serviceDispatchInOut(&client->backend, DockPerfCommand_GetProfile, *key, *out));
    if (key->kind == DockPerfKey_Default) {
        *out = client->file.defaults;
        return true;
    }
    const int index = config_find(&client->file, key);
    if (index < 0)
        return false;
    *out = client->file.exceptions[index];
    return true;
}

// Offline: applies the change to a copy of the file and saves it; the copy is kept on success.
static Result save_offline(Client *client, const Config *next)
{
    if (!config_save(DOCKPERF_CONFIG_PATH, next))
        return ResultFailed;
    client->file = *next;
    return 0;
}

Result client_set_profile(Client *client, const DockPerfProfile *profile)
{
    if (client->state == ClientMismatch)
        return ResultReadOnly;
    if (client->state == ClientOnline)
        return serviceDispatchIn(&client->backend, DockPerfCommand_SetProfile, *profile);
    static Config next;
    next = client->file;
    if (!config_set_profile(&next, profile))
        return ResultFailed;
    return save_offline(client, &next);
}

Result client_delete_profile(Client *client, const DockPerfKey *key)
{
    if (client->state == ClientMismatch)
        return ResultReadOnly;
    if (client->state == ClientOnline)
        return serviceDispatchIn(&client->backend, DockPerfCommand_DeleteProfile, *key);
    static Config next;
    next = client->file;
    if (!config_delete_profile(&next, key))
        return ResultNoProfile;
    return save_offline(client, &next);
}
