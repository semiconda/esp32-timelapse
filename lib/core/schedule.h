// Frame schedule (SPEC §4.4): frame slot k is due at t0 + k * interval on the monotonic clock.
// Pure logic, no Arduino dependencies; unit-tested on the board.
#pragma once
#include <stdint.h>

namespace tl {

enum class EndType : uint8_t { None, Frames, Duration };

struct Schedule {
    int64_t t0_us = 0;         // session start, esp_timer_get_time()
    uint32_t interval_ms = 1000;
    EndType end = EndType::None;
    uint32_t end_value = 0;    // frames to save, or duration in seconds
};

// Due time of slot k.
int64_t dueUs(const Schedule& s, uint32_t k);

// A slot is missed when its frame cannot start within interval / 2 of its due time.
int64_t lateLimitUs(const Schedule& s);

enum class SlotAction : uint8_t { Wait, Capture, Missed };

// What to do with slot k at time now: wait (not due yet), capture, or log it as missed.
SlotAction classify(const Schedule& s, uint32_t k, int64_t now_us);

// True when slot k must not be taken: frame count reached, or slot k due at or after the end of the duration.
// Duration counts from the start, including missed slots; the frame count counts saved frames.
bool endReached(const Schedule& s, uint32_t k, uint32_t frames_saved);

}  // namespace tl
