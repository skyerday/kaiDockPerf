// The log is open on SD only while a write lasts. Horizon does not let another program open a
// file that this process holds open for writing, so OunceShell can read it between writes.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define LOG_SIZE_LIMIT (16L * 1024 * 1024)
// Lines wait here while another program has the log open.
#define LOG_STAGE_SIZE (256 * 1024)

typedef struct {
    const char *path;
    FILE *stage;      // lines not yet on SD, in buffer
    char *buffer;
    long buffer_size;
    long sd_size;     // bytes in the file on SD
    bool overflowed;  // the stage filled while SD was busy, and lines were lost
    unsigned lost;    // times that happened
} LogSink;

// Appends the staged lines to the log. Past LOG_SIZE_LIMIT the log is emptied and started again
// first. Returns true for a restart, after which the caller logs its configuration again.
bool log_commit(LogSink *sink, uint64_t elapsed_ms);
