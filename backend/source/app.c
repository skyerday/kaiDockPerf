#include "app.h"

uint64_t app_pid(AppTracker *tracker, const AppSources *sources, AppQuery query, void *context)
{
    if (tracker->program_id != sources->program_id)
        *tracker = (AppTracker){ .program_id = sources->program_id };
    if (!sources->program_id)
        return 0;
    if (sources->launch_pid && sources->launch_program == sources->program_id)
        tracker->pid = sources->launch_pid;
    else if (!tracker->pid && sources->module_pid && sources->module_program == sources->program_id)
        tracker->pid = sources->module_pid;
    else if (!tracker->pid && tracker->queries < APP_QUERIES_MAX) {
        // An application older than this HEN (a HEN reload), or LayeredFS is off.
        tracker->queries++;
        tracker->pid = query(context, sources->program_id);
    }
    return tracker->pid;
}
