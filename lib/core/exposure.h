// Exposure loop (SPEC §4.6): metering in linear light, a rate-limited controller in stops (EV),
// and a quantiser from EV to sensor settings (whole lines, gain steps, mains anti-banding).
// EV here = log2(exposure in µs × linear gain). Pure logic; unit-tested on the board.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace tl {

// sRGB-encoded 8-bit value to linear light 0..1 (exact sRGB curve).
float srgbToLinear(uint8_t v);

// Luma from 8-bit R, G, B (BT.601 weights, integer).
inline uint8_t luma(uint8_t r, uint8_t g, uint8_t b) {
    return (uint8_t)((77u * r + 150u * g + 29u * b) >> 8);
}

// Mean linear light over an image, the centre half (in each direction) counted twice.
class Meter {
public:
    void reset();
    void add(uint8_t y, bool centre);
    double meanLinear() const;   // 0..1
    double meanY() const;        // 0..255, plain mean of the encoded values
    double clippedPct() const;   // share of pixels with Y >= 250
    uint32_t count() const { return n_; }
private:
    double sum_lin_ = 0, weight_ = 0, sum_y_ = 0;
    uint32_t n_ = 0, clipped_ = 0;
};

// True when pixel (x, y) is in the centre half of a w × h image.
inline bool inCentre(int x, int y, int w, int h) {
    return x >= w / 4 && x < w - w / 4 && y >= h / 4 && y < h - h / 4;
}

struct ExposureParams {
    double k = 0.5;           // fraction of the error corrected per frame
    double s = 1.0 / 3.0;     // largest step per frame, stops (intervals up to 60 s)
    double target = 0.18;     // mid grey, linear
};

// Step limit for an interval: s up to 60 s, s × interval / 60 s above, at most 2 stops.
double stepLimit(const ExposureParams& p, double interval_s);

// Change of EV for the next frame from the measured mean linear light L.
double exposureStep(const ExposureParams& p, double L, double interval_s);

struct SensorModel {
    double line_us = 30.0;    // duration of one sensor line (frame period / lines per frame)
    uint32_t max_lines = 1600; // longest exposure at this frame size (one frame period)
    double gain_step = 1.0 / 16.0;  // gain is set in steps of 1/16 (nominal, calibrated in B6)
    double gain_max = 64.0;
};

struct ExposureLimits {
    double max_exposure_us = 1e6;  // setting "max exposure"
    double max_gain = 16.0;        // setting "max gain" (linear)
    int mains_hz = 60;             // 60, 50, or 0 for off
    double interval_us = 1e6;      // exposure must fit in the interval...
    double capture_us = 500e3;     // ...minus the capture and processing time
};

struct ExposureSetting {
    uint32_t lines = 1;
    double gain = 1.0;
    double exposure_us = 0;
    double ev = 0;            // achieved EV
};

double evOf(double exposure_us, double gain);

// Longest exposure allowed, in lines (at least 1).
uint32_t maxLines(const SensorModel& m, const ExposureLimits& lim);

// Nearest setting to the wanted EV: exposure first (whole lines, rounded down to whole multiples of the
// mains half-period when longer than it), then gain fills the remainder, within the limits.
ExposureSetting quantise(double ev_wanted, const SensorModel& m, const ExposureLimits& lim);

}  // namespace tl
