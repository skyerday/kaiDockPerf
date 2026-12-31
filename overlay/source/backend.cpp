#include "backend.hpp"

#include <cstring>
#include <kaihen.h>

namespace {

constexpr Result NotFound = MAKERESULT(Module_Libnx, LibnxError_NotFound);

HenPluginName plugin_name()
{
    HenPluginName name = {};
    std::memcpy(name.name, DOCKPERF_PLUGIN_NAME, sizeof(DOCKPERF_PLUGIN_NAME));
    return name;
}

Result open_hen(Service &out)
{
    Service ro = {};
    const Result rc = kaihenGetRoSession(&ro); // nx-ovlloader's: not closed
    return R_FAILED(rc) ? rc : kaihenOpenHomebrewSession(&ro, &out);
}

} // namespace

void Backend::open()
{
    close();
    Service hen = {};
    m_link = Link::NoHen;
    if (R_FAILED(m_rc = open_hen(hen)))
        return;
    m_link = Link::Stopped;
    const HenPluginName name = plugin_name();
    m_rc = henOpenPlugin(&hen, &name, &m_service);
    serviceClose(&hen);
    if (R_FAILED(m_rc)) {
        m_service = {};
        return;
    }
    u32 reply[2] = {};
    if (!check(serviceDispatchOut(&m_service, DockPerfCommand_GetVersion, reply)))
        return;
    if (reply[0] == DOCKPERF_PROTOCOL_VERSION && reply[1] >= DOCKPERF_MODE_BACKEND) {
        m_link = Link::Online;
        return;
    }
    close();
    m_link = Link::Outdated;
}

void Backend::close()
{
    if (serviceIsActive(&m_service))
        serviceClose(&m_service);
    m_service = {};
    m_link = Link::Stopped;
}

// For the commands that cannot fail while the backend runs.
bool Backend::check(Result rc)
{
    m_rc = rc;
    if (R_SUCCEEDED(rc))
        return true;
    close();
    return false;
}

bool Backend::status(DockPerfStatus &out)
{
    out = {};
    return m_link == Link::Online && check(serviceDispatchOut(&m_service, DockPerfCommand_GetStatus, out));
}

bool Backend::global(DockPerfGlobal &out)
{
    out = {};
    return m_link == Link::Online && check(serviceDispatchOut(&m_service, DockPerfCommand_GetGlobal, out));
}

Result Backend::set_mode(const DockPerfStatus &game, DockPerfMode mode)
{
    if (m_link != Link::Online)
        return m_rc;
    // As the frontend saves it: by build ID, or by program ID when that is not known.
    static constexpr u8 zero[DOCKPERF_BUILD_ID_SIZE] = {};
    DockPerfKey key = {};
    if (std::memcmp(game.build_id, zero, sizeof(zero))) {
        key.kind = DockPerfKey_Build;
        std::memcpy(key.key, game.build_id, sizeof(game.build_id));
    } else {
        key.kind = DockPerfKey_Program;
        std::memcpy(key.key, &game.program_id, sizeof(game.program_id));
    }
    DockPerfProfile profile = {};
    const Result rc = serviceDispatchInOut(&m_service, DockPerfCommand_GetProfile, key, profile);
    if (rc == NotFound) {
        profile = {};
        profile.key = key;
    } else if (R_FAILED(rc))
        return rc; // saving over settings that were not read would lose them
    profile.set_mask |= DockPerfField_Mode;
    profile.mode = static_cast<u8>(mode);
    return serviceDispatchIn(&m_service, DockPerfCommand_SetProfile, profile);
}

Result Backend::set_enabled(bool enabled)
{
    DockPerfGlobal settings;
    if (!global(settings))
        return m_rc;
    settings.enabled = enabled;
    return serviceDispatchIn(&m_service, DockPerfCommand_SetGlobal, settings);
}

Result plugin_start()
{
    Service hen = {};
    Result rc = open_hen(hen);
    if (R_FAILED(rc))
        return rc;
    const HenPluginName name = plugin_name();
    rc = henRunPluginAction(&hen, &name, HenPluginAction_Start);
    serviceClose(&hen);
    return rc;
}

bool plugin_start_result(Result &out)
{
    Service hen = {};
    HenPluginActionStatus status = {};
    out = open_hen(hen);
    if (R_FAILED(out))
        return true;
    out = henGetPluginActionStatus(&hen, &status);
    serviceClose(&hen);
    if (R_FAILED(out))
        return true;
    out = status.result;
    return status.phase == HenPluginActionPhase_Finished;
}
