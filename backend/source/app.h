// Which process is the running application, from what kaiHEN already tells its plugins.
//
// The backend keeps no pm:dmnt session: the service has few, and Ultrahand's overlay keeps one for as
// long as it runs. Without it the overlay finds neither the game nor HOME, and shows black behind its menu.
#pragma once
#include <stdint.h>

// How many samples may ask pm:dmnt about one program that kaiHEN gave no process for.
#define APP_QUERIES_MAX 5

typedef struct {
    uint64_t program_id, pid;
    uint32_t queries;
} AppTracker;

typedef struct {
    uint64_t program_id;                 // what HEN says is running; 0: nothing
    uint64_t launch_pid, launch_program; // the last launch HEN saw; it stays after the game exits
    uint64_t module_pid, module_program; // the game whose module registered
} AppSources;

// Asks for the process of the program that runs. 0: not known.
typedef uint64_t (*AppQuery)(void *context, uint64_t program_id);

// The running application's process ID, or 0 when nothing runs or no source knows it.
uint64_t app_pid(AppTracker *tracker, const AppSources *sources, AppQuery query, void *context);
