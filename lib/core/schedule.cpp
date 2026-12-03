#include "schedule.h"

namespace tl {

int64_t dueUs(const Schedule& s, uint32_t k) {
    return s.t0_us + (int64_t)k * (int64_t)s.interval_ms * 1000;
}

int64_t lateLimitUs(const Schedule& s) {
    return (int64_t)s.interval_ms * 1000 / 2;
}

SlotAction classify(const Schedule& s, uint32_t k, int64_t now_us) {
    int64_t due = dueUs(s, k);
    if (now_us < due) return SlotAction::Wait;
    if (now_us - due <= lateLimitUs(s)) return SlotAction::Capture;
    return SlotAction::Missed;
}

bool endReached(const Schedule& s, uint32_t k, uint32_t frames_saved) {
    switch (s.end) {
        case EndType::Frames:
            return frames_saved >= s.end_value;
        case EndType::Duration:
            return dueUs(s, k) - s.t0_us >= (int64_t)s.end_value * 1000000;
        default:
            return false;
    }
}

}  // namespace tl
