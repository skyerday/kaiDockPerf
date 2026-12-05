#include "policy.h"

void policy_report(ReportState *state, const ReportInput *input, uint8_t *op, uint8_t *perf)
{
    *op = *perf = DOCKPERF_REPORT_PASSTHROUGH;
    if (!input->enabled) {
        state->docked_report = false;
        return;
    }
    switch (input->test->force) {
        case ForceDocked:
            *op = DOCKPERF_OP_CONSOLE;
            *perf = DOCKPERF_PERF_BOOST;
            break;
        case ForceHandheld:
            *op = DOCKPERF_OP_HANDHELD;
            *perf = DOCKPERF_PERF_NORMAL;
            break;
        default:
            switch (input->profile->mode) {
                case DockPerfMode_Handheld:
                    *op = DOCKPERF_OP_HANDHELD;
                    *perf = DOCKPERF_PERF_NORMAL;
                    break;
                case DockPerfMode_Docked:
                    if (!input->real_known || input->real_docked || !input->plugged || input->hot ||
                        input->failed)
                        state->docked_report = false;
                    else if (input->registering || input->holding)
                        state->docked_report = true;
                    if (state->docked_report) {
                        *op = DOCKPERF_OP_CONSOLE;
                        *perf = DOCKPERF_PERF_BOOST;
                    }
                    break;
                default:
                    state->docked_report = false;
                    break;
            }
            break;
    }
    if (!input->test->spoof_op)
        *op = DOCKPERF_REPORT_PASSTHROUGH;
    if (!input->test->spoof_perf)
        *perf = DOCKPERF_REPORT_PASSTHROUGH;
}

bool policy_hold_eligible(bool enabled, const DockPerfProfile *profile, bool focus, bool plugged,
                          bool real_known, bool real_docked)
{
    return enabled && profile->mode == DockPerfMode_Docked && focus && plugged && real_known &&
           !real_docked;
}
