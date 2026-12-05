#include "logsink.h"

#include <inttypes.h>

bool log_commit(LogSink *sink, uint64_t elapsed_ms)
{
    if (fflush(sink->stage) != 0)
        return false;
    const long staged = ftell(sink->stage);
    if (staged <= 0)
        return false;
    if (staged >= sink->buffer_size - 1 && !sink->overflowed) {
        sink->overflowed = true;
        sink->lost++;
    }
    const bool restart = sink->sd_size + staged > LOG_SIZE_LIMIT;
    FILE *file = fopen(sink->path, restart ? "w" : "a");
    // Another program has the log open: keep the lines and try again at the next sample.
    if (!file)
        return false;
    int header = 0, lost = 0;
    if (restart)
        header = fprintf(file, "schema=dockperf1\nt_ms=%" PRIu64 " log_rotated=1\n", elapsed_ms);
    if (sink->overflowed)
        lost = fprintf(file, "t_ms=%" PRIu64 " log_lines_lost=1\n", elapsed_ms);
    bool ok = header >= 0 && lost >= 0 &&
              fwrite(sink->buffer, 1, (size_t)staged, file) == (size_t)staged;
    // Closing commits the size, so the file reads whole even after a power-off.
    ok = fclose(file) == 0 && ok;
    // A failed write keeps the lines, which may then be written twice.
    if (!ok)
        return false;
    sink->sd_size = (restart ? 0 : sink->sd_size) + header + lost + staged;
    sink->overflowed = false;
    fseek(sink->stage, 0, SEEK_SET);
    return restart;
}
