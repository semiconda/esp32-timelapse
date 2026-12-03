// Unit tests of lib/core, run on the board (no PC compiler): pio test -e esp32s3.
// This reflashes the board, which replaces any other firmware on it: ask the user first.
#include <Arduino.h>
#include <math.h>
#include <string.h>
#include <unity.h>

#include "exposure.h"
#include "focus.h"
#include "log_csv.h"
#include "presets.h"
#include "schedule.h"
#include "storage_math.h"

using namespace tl;

// This Unity build has no 64-bit asserts: compare 64-bit values directly and print both on failure.
#define ASSERT_EQ64(expected, actual)                                      \
    do {                                                                \
        long long e_ = (long long)(expected), a_ = (long long)(actual); \
        char m_[64];                                                    \
        snprintf(m_, sizeof m_, "expected %lld, got %lld", e_, a_);     \
        TEST_ASSERT_TRUE_MESSAGE(e_ == a_, m_);                         \
    } while (0)

void setUp() {}
void tearDown() {}

// ---- schedule (SPEC §4.4, test 1 prediction) ----

static Schedule twoSecondsTenMinutes() {
    Schedule s;
    s.t0_us = 5000000;
    s.interval_ms = 2000;
    s.end = EndType::Duration;
    s.end_value = 600;
    return s;
}

void test_due_times_are_absolute() {
    Schedule s = twoSecondsTenMinutes();
    ASSERT_EQ64(5000000, dueUs(s, 0));
    ASSERT_EQ64(5000000 + 299LL * 2000000, dueUs(s, 299));
    // a week at 1 s: no overflow
    s.interval_ms = 1000;
    ASSERT_EQ64(5000000 + 604800LL * 1000000, dueUs(s, 604800));
}

void test_ten_minutes_at_two_seconds_gives_300_slots() {
    Schedule s = twoSecondsTenMinutes();
    uint32_t k = 0;
    while (!endReached(s, k, k)) k++;
    TEST_ASSERT_EQUAL_UINT32(300, k);
}

void test_frame_count_end_counts_saved_frames() {
    Schedule s;
    s.interval_ms = 1000;
    s.end = EndType::Frames;
    s.end_value = 10;
    TEST_ASSERT_FALSE(endReached(s, 15, 9));  // 15 slots, 6 missed, 9 saved
    TEST_ASSERT_TRUE(endReached(s, 16, 10));
}

void test_slot_classification() {
    Schedule s;
    s.t0_us = 0;
    s.interval_ms = 2000;
    TEST_ASSERT_EQUAL_INT((int)SlotAction::Wait, (int)classify(s, 1, 1999999));
    TEST_ASSERT_EQUAL_INT((int)SlotAction::Capture, (int)classify(s, 1, 2000000));
    TEST_ASSERT_EQUAL_INT((int)SlotAction::Capture, (int)classify(s, 1, 3000000));   // exactly interval / 2 late
    TEST_ASSERT_EQUAL_INT((int)SlotAction::Missed, (int)classify(s, 1, 3000001));
}

void test_no_end_never_ends() {
    Schedule s;
    TEST_ASSERT_FALSE(endReached(s, 1000000, 1000000));
}

// ---- exposure (SPEC §4.6, test 4) ----

void test_srgb_to_linear() {
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0f, srgbToLinear(0));
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 1.0f, srgbToLinear(255));
    TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.18f, srgbToLinear(118));  // mid grey
}

void test_meter_weights_centre_twice() {
    Meter m;
    // 4 × 4 image: centre 2 × 2 is white, the rest black. Weighted: 4·2 / (4·2 + 12) = 0.4
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) {
            bool c = inCentre(x, y, 4, 4);
            m.add(c ? 255 : 0, c);
        }
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.4, m.meanLinear());
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 25.0, m.clippedPct());
}

void test_step_never_exceeds_limit() {
    ExposureParams p;
    for (double L = 0.0005; L < 1.0; L *= 1.7) {
        double d = exposureStep(p, L, 2.0);
        TEST_ASSERT_TRUE(fabs(d) <= p.s + 1e-9);
    }
    TEST_ASSERT_FLOAT_WITHIN(1e-9, p.s, exposureStep(p, 0.0, 2.0));  // black frame
}

void test_step_limit_grows_with_long_intervals() {
    ExposureParams p;
    TEST_ASSERT_FLOAT_WITHIN(1e-9, 1.0 / 3.0, stepLimit(p, 60));
    TEST_ASSERT_FLOAT_WITHIN(1e-9, 2.0 / 3.0, stepLimit(p, 120));
    TEST_ASSERT_FLOAT_WITHIN(1e-9, 2.0, stepLimit(p, 900));  // 15 min: 5 stops, capped at 2
}

void test_loop_converges_to_target() {
    // Simulated scene: L = scene × exposure × gain (linear). Start 4 stops too dark.
    ExposureParams p;
    double ev = 10.0, scene = 0.18 / exp2(ev + 4.0);
    for (int i = 0; i < 40; i++) ev += exposureStep(p, scene * exp2(ev), 2.0);
    TEST_ASSERT_FLOAT_WITHIN(0.02, 0.18, scene * exp2(ev));
}

void test_quantiser_fills_short_exposures_with_gain() {
    SensorModel m;
    m.line_us = 30;
    ExposureLimits lim;
    lim.mains_hz = 0;
    // wanted 2.5 lines at gain 1: 2 lines and gain 1.25, not the 0.58-stop jump of 2 → 3 lines
    ExposureSetting s = quantise(log2(75.0), m, lim);
    TEST_ASSERT_EQUAL_UINT32(2, s.lines);
    TEST_ASSERT_FLOAT_WITHIN(1e-9, 1.25, s.gain);
    TEST_ASSERT_FLOAT_WITHIN(0.05, log2(75.0), s.ev);
}

void test_quantiser_one_third_stop_steps_stay_small() {
    SensorModel m;
    m.line_us = 30;
    ExposureLimits lim;
    lim.mains_hz = 0;
    double prev = quantise(6.0, m, lim).ev;
    for (double ev = 6.0 + 1.0 / 3.0; ev < 20.0; ev += 1.0 / 3.0) {
        double now = quantise(ev, m, lim).ev;
        TEST_ASSERT_TRUE(now - prev <= 1.0 / 3.0 + 0.1);
        prev = now;
    }
}

void test_quantiser_rounds_to_mains_half_period() {
    SensorModel m;
    m.line_us = 25;           // 1/120 s = 8333 µs = 333.3 lines
    ExposureLimits lim;       // 60 Hz
    ExposureSetting s = quantise(log2(20000.0), m, lim);  // 20 ms wanted
    TEST_ASSERT_FLOAT_WITHIN(25.0, 16666.7, s.exposure_us);  // two half-periods
    TEST_ASSERT_FLOAT_WITHIN(0.07, 20000.0 / 16666.7, s.gain);
}

void test_quantiser_respects_limits() {
    SensorModel m;
    m.line_us = 30;
    m.max_lines = 1000;
    ExposureLimits lim;
    lim.mains_hz = 0;
    lim.max_gain = 8;
    ExposureSetting s = quantise(40.0, m, lim);  // absurdly bright request
    TEST_ASSERT_EQUAL_UINT32(1000, s.lines);
    TEST_ASSERT_FLOAT_WITHIN(1e-9, 8.0, s.gain);
    // a capture slower than the interval must not cut the exposure below one frame period (seen on the board:
    // 2.8 s capture at a 2 s interval collapsed the exposure to 1 line)
    lim.interval_us = 2e6;
    lim.capture_us = 2.8e6;
    TEST_ASSERT_EQUAL_UINT32(1000, maxLines(m, lim));
    lim.max_exposure_us = 10000;  // the "max exposure" setting still limits: 10 ms = 333 lines
    TEST_ASSERT_EQUAL_UINT32(333, maxLines(m, lim));
}

// ---- focus (SPEC §4.7) ----

void test_focus_sharp_beats_blurred_and_ignores_brightness() {
    static uint8_t sharp[32 * 32], blur[32 * 32], bright[32 * 32];
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++) {
            sharp[y * 32 + x] = ((x / 2 + y / 2) % 2) ? 120 : 40;
            blur[y * 32 + x] = (uint8_t)(80 + 40 * sin(x * 0.3));
            bright[y * 32 + x] = sharp[y * 32 + x] * 2;
        }
    TEST_ASSERT_TRUE(focusScore(sharp, 32, 32) > 5 * focusScore(blur, 32, 32));
    TEST_ASSERT_FLOAT_WITHIN(1e-6, focusScore(sharp, 32, 32), focusScore(bright, 32, 32));
}

// ---- storage and names (SPEC §4.3, §6) ----

void test_reserve() {
    ASSERT_EQ64(256 * 1024, reserveBytes(1000000));
    ASSERT_EQ64(13565952ULL * 3 / 100, reserveBytes(13565952ULL));
}

void test_frames_left() {
    uint64_t total = 13565952ULL, reserve = reserveBytes(total);
    TEST_ASSERT_EQUAL_UINT32(100, framesLeft(reserve + 100 * 80000 + 79999, total, 80000));
    TEST_ASSERT_EQUAL_UINT32(0, framesLeft(reserve - 1, total, 80000));
    // empty partition at Standard: about 165 frames of 80 KB
    TEST_ASSERT_UINT32_WITHIN(5, 164, framesLeft(total, total, 80000));
}

void test_size_average_last_ten() {
    SizeAverage a;
    TEST_ASSERT_EQUAL_UINT32(777, a.mean(777));
    for (int i = 1; i <= 15; i++) a.add(i * 1000);  // last ten: 6000..15000
    TEST_ASSERT_EQUAL_UINT32(10500, a.mean(777));
}

void test_names() {
    char b[40];
    frameName(b, sizeof b, 42);
    TEST_ASSERT_EQUAL_STRING("000042", b);
    frameName(b, sizeof b, 1234567);
    TEST_ASSERT_EQUAL_STRING("1234567", b);
    sessionId(b, sizeof b, 7);
    TEST_ASSERT_EQUAL_STRING("s0007", b);
    framePath(b, sizeof b, "s0007", "prev", 3);
    TEST_ASSERT_EQUAL_STRING("/s/s0007/prev/000003.jpg", b);
}

void test_presets() {
    Preset p;
    TEST_ASSERT_TRUE(presetFromName("high", &p));
    TEST_ASSERT_EQUAL_INT((int)Preset::High, (int)p);
    TEST_ASSERT_FALSE(presetFromName("huge", &p));
    const PresetInfo& f = presetInfo(Preset::Full);
    TEST_ASSERT_EQUAL(512, f.width / f.preview_div);
}

void test_log_row() {
    char b[200];
    LogRow r;
    r.k = 3;
    r.t_ms = 6000;
    r.status = "missed";
    formatLogRow(b, sizeof b, r);
    TEST_ASSERT_EQUAL_STRING(",3,6000,0,0,0,0.000,0.000,0.0,0.0000,0.00,0,0,0,missed\n", b);
    TEST_ASSERT_EQUAL_INT(-1, formatLogRow(b, 10, r));
}

static void runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_due_times_are_absolute);
    RUN_TEST(test_ten_minutes_at_two_seconds_gives_300_slots);
    RUN_TEST(test_frame_count_end_counts_saved_frames);
    RUN_TEST(test_slot_classification);
    RUN_TEST(test_no_end_never_ends);
    RUN_TEST(test_srgb_to_linear);
    RUN_TEST(test_meter_weights_centre_twice);
    RUN_TEST(test_step_never_exceeds_limit);
    RUN_TEST(test_step_limit_grows_with_long_intervals);
    RUN_TEST(test_loop_converges_to_target);
    RUN_TEST(test_quantiser_fills_short_exposures_with_gain);
    RUN_TEST(test_quantiser_one_third_stop_steps_stay_small);
    RUN_TEST(test_quantiser_rounds_to_mains_half_period);
    RUN_TEST(test_quantiser_respects_limits);
    RUN_TEST(test_focus_sharp_beats_blurred_and_ignores_brightness);
    RUN_TEST(test_reserve);
    RUN_TEST(test_frames_left);
    RUN_TEST(test_size_average_last_ten);
    RUN_TEST(test_names);
    RUN_TEST(test_presets);
    RUN_TEST(test_log_row);
    UNITY_END();
}

// The USB serial drops output until the PC reads the port, so the tests run when the PC sends a line "go"
// (again on every "go"), not at boot.
static bool goReceived() {
    static String line;
    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c == '\n') {
            bool go = line.startsWith("go");
            line = "";
            if (go) return true;
        } else if (c != '\r') {
            line += c;
        }
    }
    return false;
}

void setup() { Serial.begin(115200); }

void loop() {
    if (goReceived()) runAll();
    delay(10);
}
