// One line of a session's log.csv (SPEC §6).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace tl {

static const char LOG_HEADER[] =
    "n,k,t_ms,utc_ms,synced,exposure_us,gain,ev,mean_y,mean_linear,clipped_pct,rssi,bytes,capture_ms,status\n";

struct LogRow {
    uint32_t n = 0;           // frame number on disk, 0 for a missed slot (written empty)
    uint32_t k = 0;           // slot index
    int64_t t_ms = 0;         // monotonic, since the session start
    int64_t utc_ms = 0;       // 0 when the clock is not set
    bool synced = false;
    double exposure_us = 0, gain = 0, ev = 0;
    double mean_y = 0, mean_linear = 0, clipped_pct = 0;
    int rssi = 0;
    uint32_t bytes = 0, capture_ms = 0;
    const char* status = "ok"; // "ok", "missed" or "error:<text>"
};

// Writes the line with its trailing newline; returns its length, or -1 if `size` is too small.
int formatLogRow(char* out, size_t size, const LogRow& r);

}  // namespace tl
