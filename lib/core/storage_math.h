// Storage estimate and file naming (SPEC §4.3, §6). Pure logic; unit-tested on the board.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace tl {

// Space kept free so the log and session.json stay writable: max(256 KB, 3 % of the partition).
uint64_t reserveBytes(uint64_t total);

// Frames that still fit: (free - reserve) / bytes per frame, 0 when below the reserve.
uint32_t framesLeft(uint64_t free_bytes, uint64_t total, uint32_t bytes_per_frame);

// Mean size of the last 10 frames (photo + preview); `fallback` before the first frame.
class SizeAverage {
public:
    void add(uint32_t bytes);
    uint32_t mean(uint32_t fallback) const;
    uint32_t count() const { return n_ < 10 ? n_ : 10; }
private:
    uint32_t v_[10] = {};
    uint32_t n_ = 0;
};

// "000042" (6 digits, growing to 7 beyond 999 999). Returns the number of characters written.
int frameName(char* out, size_t size, uint32_t n);

// Session ID "s0007" from the NVS counter.
int sessionId(char* out, size_t size, uint32_t counter);

// "/s/s0007/full/000042.jpg"; `kind` is "full" or "prev".
int framePath(char* out, size_t size, const char* id, const char* kind, uint32_t n);

}  // namespace tl
