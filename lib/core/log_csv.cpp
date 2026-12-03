#include "log_csv.h"

#include <stdio.h>

namespace tl {

int formatLogRow(char* out, size_t size, const LogRow& r) {
    char n[12] = "";
    if (r.n) snprintf(n, sizeof n, "%lu", (unsigned long)r.n);
    int len = snprintf(out, size, "%s,%lu,%lld,%lld,%d,%.0f,%.3f,%.3f,%.1f,%.4f,%.2f,%d,%lu,%lu,%s\n", n,
                       (unsigned long)r.k, (long long)r.t_ms, (long long)r.utc_ms, r.synced ? 1 : 0, r.exposure_us,
                       r.gain, r.ev, r.mean_y, r.mean_linear, r.clipped_pct, r.rssi, (unsigned long)r.bytes,
                       (unsigned long)r.capture_ms, r.status);
    return (len < 0 || (size_t)len >= size) ? -1 : len;
}

}  // namespace tl
