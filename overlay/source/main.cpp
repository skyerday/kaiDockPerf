// DockPerf's Ultrahand overlay (Switch 2 only): the mode the running game gets, why, and the
// switches for it. It reads and sets everything through the backend's IPC.
#define TESLA_INIT_IMPL
#include <exception_wrap.hpp>
#include <ultra.hpp>
#include <tesla.hpp>

#include "backend.hpp"
#include "text.hpp"

namespace {

constexpr u64 PollNs = 500'000'000;
constexpr u64 ReconnectNs = 1'000'000'000;
constexpr u64 SettleNs = 5'000'000'000; // the backend reads its settings once per sample

Backend backend;
const Text *text = &text_en;

std::string mhz(u32 hz)
{
    return hz ? std::to_string((hz + 500'000) / 1'000'000) : "-";
}

std::string code(const char *what, Result rc)
{
    char out[96];
    std::snprintf(out, sizeof(out), "%s (0x%08X)", what, static_cast<unsigned>(rc));
    return out;
}

class MainGui : public tsl::Gui {
public:
    tsl::elm::Element *createUI() override
    {
        auto *frame = new tsl::elm::OverlayFrame("DockPerf", APP_VERSION);
        auto *list = new tsl::elm::List();

        list->addItem(new tsl::elm::CustomDrawer([this](tsl::gfx::Renderer *r, s32 x, s32 y, s32 w, s32) {
            r->drawString(m_title, false, x + 16, y + 62, m_big ? 46 : 26, r->a(m_title_color), w - 32);
            r->drawString(m_why, false, x + 16, y + 98, 19, r->a(m_why_color), w - 32);
            r->drawString(m_console, false, x + 16, y + 128, 17, r->a(tsl::infoTextColor), w - 32);
        }), 145);

        list->addItem(new tsl::elm::CategoryHeader(text->settings));
        m_mode = new tsl::elm::ListItem(text->game_mode);
        m_mode->setClickListener([this](u64 keys) { return (keys & HidNpadButton_A) && main_action(); });
        list->addItem(m_mode);
        m_enabled = new tsl::elm::ToggleListItem("DockPerf", true, text->on, text->off);
        m_enabled->setStateChangedListener([this](bool on) { switch_enabled(on); });
        list->addItem(m_enabled);

        list->addItem(new tsl::elm::CategoryHeader(text->state));
        m_hold = new tsl::elm::ListItem(text->hold);
        m_clocks = new tsl::elm::ListItem("CPU / GPU");
        m_memory = new tsl::elm::ListItem(text->memory);
        m_temperature = new tsl::elm::ListItem(text->temperature);
        m_module = new tsl::elm::ListItem(text->module);
        for (auto *item : { m_hold, m_clocks, m_memory, m_temperature, m_module })
            list->addItem(item);

        frame->setContent(list);
        refresh();
        return frame;
    }

    void update() override
    {
        if (armTicksToNs(armGetSystemTick()) >= m_next_ns)
            refresh();
    }

private:
    void refresh()
    {
        const u64 now = armTicksToNs(armGetSystemTick());
        if (backend.link() != Link::Online)
            backend.open();
        DockPerfStatus status;
        DockPerfGlobal global;
        if (backend.status(status) && backend.global(global)) {
            m_starting = false;
            m_start_error.clear();
            show_status(status, global, now);
        } else
            show_offline();
        m_next_ns = now + (backend.link() == Link::Online ? PollNs : ReconnectNs);
    }

    void show_status(const DockPerfStatus &s, const DockPerfGlobal &global, u64 now)
    {
        m_game = s;
        const bool running = s.flags & DockPerfStatus_Running;
        const DockPerfGameMode mode = dockperf_game_mode(&s);
        m_big = true;
        m_title = !mode.known ? "?" : mode.docked ? "DOCKED" : "HANDHELD";
        m_title_color = mode.known && mode.docked ? tsl::healthyRamTextColor : tsl::defaultTextColor;
        const bool waiting = mode.reason == DockPerfReason_Pending;
        m_why = !running ? text->no_game : mode.reason ? text->reasons[mode.reason]
                         : mode.by_dockperf ? text->by_dockperf : text->by_system;
        m_why_color = mode.reason && !waiting ? tsl::warningTextColor : tsl::defaultTextColor;
        m_console = !(s.flags & DockPerfStatus_RealKnown) ? text->console_unknown
                    : s.flags & DockPerfStatus_RealDocked ? text->console_docked : text->console_handheld;
        m_console += "  ·  ";
        m_console += s.flags & DockPerfStatus_Plugged ? text->plugged : text->battery;

        // The mode chosen here stays shown until the backend's next samples have it.
        if (m_chosen >= 0 && (s.mode == m_chosen || now >= m_chosen_until_ns || !running ||
                              s.program_id != m_chosen_program))
            m_chosen = -1;
        const int shown = shown_mode();
        m_mode->setText(text->game_mode);
        m_mode->isLocked = !running;
        if (now >= m_error_until_ns)
            m_mode->setValue(running ? text->modes[shown] : text->no_game_value, !running);
        m_enabled->isLocked = false;
        if (m_enabled->getState() != static_cast<bool>(global.enabled))
            m_enabled->setState(global.enabled);

        m_hold->setValue(s.flags & DockPerfStatus_Hot ? text->hot : s.flags & DockPerfStatus_Failed ? text->failed
                         : s.flags & DockPerfStatus_Holding ? text->holding : text->not_holding,
                         !(s.flags & (DockPerfStatus_Hot | DockPerfStatus_Failed | DockPerfStatus_Holding)));
        m_clocks->setValue(mhz(s.cpu_hz) + " / " + mhz(s.gpu_hz) + " MHz");
        m_memory->setValue(mhz(s.mem_hz) + " MHz");
        if (s.soc_mc == INT32_MIN)
            m_temperature->setValue("-", true);
        else {
            char value[24];
            std::snprintf(value, sizeof(value), "%.1f °C", s.soc_mc / 1000.0);
            m_temperature->setValue(value);
        }
        const bool hooked = s.flags & DockPerfStatus_Hooked;
        m_module->setValue(!running ? "-" : !(s.flags & DockPerfStatus_Module) ? text->module_off
                           : hooked ? text->module_on
                           : s.flags & DockPerfStatus_HooksTried ? text->module_no_hooks : text->module_system,
                           !hooked);
    }

    void show_offline()
    {
        m_game = {};
        m_chosen = -1;
        m_big = false;
        m_title_color = m_why_color = tsl::warningTextColor;
        m_console.clear();
        const Link link = backend.link();
        const bool stopped = link == Link::Stopped;
        if (stopped) {
            m_title = text->stopped;
            m_why = text->stopped_hint;
        } else if (link == Link::Outdated) {
            m_title = text->outdated;
            m_why = text->outdated_hint;
        } else {
            m_title = text->no_hen;
            m_why = code("kaiHEN", backend.error());
        }
        Result rc;
        if (m_starting && plugin_start_result(rc)) {
            // Started, but not answering yet: the next connection finds it.
            m_starting = false;
            if (R_FAILED(rc))
                m_start_error = code(text->start_failed, rc);
        }
        if (stopped && !m_start_error.empty())
            m_why = m_start_error;

        m_mode->setText(stopped ? text->start : text->game_mode);
        m_mode->setValue(m_starting ? text->starting : stopped ? "" : "-", true);
        m_mode->isLocked = !stopped || m_starting;
        m_enabled->isLocked = true;
        for (auto *item : { m_hold, m_clocks, m_memory, m_temperature, m_module })
            item->setValue("-", true);
    }

    int shown_mode() const
    {
        const int mode = m_chosen >= 0 ? m_chosen : m_game.mode;
        return mode <= DockPerfMode_Handheld ? mode : DockPerfMode_System;
    }

    // A on the first row: the next mode, or start DockPerf while it is stopped.
    bool main_action()
    {
        if (m_mode->isLocked)
            return true;
        const u64 now = armTicksToNs(armGetSystemTick());
        if (backend.link() == Link::Online) {
            const int next = (shown_mode() + 1) % 3;
            const Result rc = backend.set_mode(m_game, static_cast<DockPerfMode>(next));
            if (R_FAILED(rc)) {
                m_mode->setValue(text->save_failed, true);
                m_error_until_ns = now + 2 * ReconnectNs;
                return true;
            }
            m_chosen = next;
            m_chosen_program = m_game.program_id;
            m_chosen_until_ns = now + SettleNs;
            m_error_until_ns = 0;
            m_mode->setValue(text->modes[next]);
            return true;
        }
        m_start_error.clear();
        const Result rc = plugin_start();
        m_starting = R_SUCCEEDED(rc);
        if (R_FAILED(rc))
            m_start_error = code(text->start_failed, rc);
        show_offline();
        m_next_ns = now + PollNs;
        return true;
    }

    // The toggle has already moved; the next refresh shows what the backend has, saved or not.
    void switch_enabled(bool on)
    {
        backend.set_enabled(on);
        m_next_ns = armTicksToNs(armGetSystemTick()) + PollNs;
    }

    DockPerfStatus m_game = {};
    int m_chosen = -1; // the DockPerfMode just set here, -1 when none
    u64 m_chosen_program = 0, m_chosen_until_ns = 0;
    u64 m_next_ns = 0, m_error_until_ns = 0;
    bool m_starting = false, m_big = false;
    std::string m_title, m_why, m_console, m_start_error;
    tsl::Color m_title_color = tsl::defaultTextColor, m_why_color = tsl::defaultTextColor;
    tsl::elm::ListItem *m_mode = nullptr, *m_hold = nullptr, *m_clocks = nullptr, *m_memory = nullptr,
                       *m_temperature = nullptr, *m_module = nullptr;
    tsl::elm::ToggleListItem *m_enabled = nullptr;
};

class DockPerfOverlay : public tsl::Overlay {
public:
    void initServices() override
    {
        const std::string language = ult::parseValueFromIniSection(
            ult::ULTRAHAND_CONFIG_INI_PATH, ult::ULTRAHAND_PROJECT_NAME, ult::DEFAULT_LANG_STR);
        if (language == "zh-tw")
            text = &text_zh_tw;
    }

    // The process is nx-ovlloader's and goes on: a session left open would stay open.
    void exitServices() override { backend.close(); }

    std::unique_ptr<tsl::Gui> loadInitialGui() override { return initially<MainGui>(); }
};

} // namespace

int main(int argc, char **argv)
{
    return tsl::loop<DockPerfOverlay>(argc, argv);
}
