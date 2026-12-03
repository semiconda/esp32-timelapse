#include "storage_math.h"

#include <stdio.h>

namespace tl {

uint64_t reserveBytes(uint64_t total) {
    uint64_t pct = total * 3 / 100;
    return pct > 256 * 1024 ? pct : 256 * 1024;
}

uint32_t framesLeft(uint64_t free_bytes, uint64_t total, uint32_t bytes_per_frame) {
    uint64_t reserve = reserveBytes(total);
    if (free_bytes <= reserve || bytes_per_frame == 0) return 0;
    return (uint32_t)((free_bytes - reserve) / bytes_per_frame);
}

void SizeAverage::add(uint32_t bytes) { v_[n_++ % 10] = bytes; }

uint32_t SizeAverage::mean(uint32_t fallback) const {
    uint32_t c = count();
    if (c == 0) return fallback;
    uint64_t sum = 0;
    for (uint32_t i = 0; i < c; i++) sum += v_[i];
    return (uint32_t)(sum / c);
}

int frameName(char* out, size_t size, uint32_t n) { return snprintf(out, size, "%06lu", (unsigned long)n); }

int sessionId(char* out, size_t size, uint32_t counter) {
    return snprintf(out, size, "s%04lu", (unsigned long)counter);
}

int framePath(char* out, size_t size, const char* id, const char* kind, uint32_t n) {
    return snprintf(out, size, "/s/%s/%s/%06lu.jpg", id, kind, (unsigned long)n);
}

}  // namespace tl
