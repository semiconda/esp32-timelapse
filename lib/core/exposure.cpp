#include "exposure.h"

#include <math.h>

namespace tl {

float srgbToLinear(uint8_t v) {
    float c = v / 255.0f;
    return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

void Meter::reset() { *this = Meter(); }

void Meter::add(uint8_t y, bool centre) {
    static float table[256];
    static bool ready = false;
    if (!ready) {
        for (int i = 0; i < 256; i++) table[i] = srgbToLinear((uint8_t)i);
        ready = true;
    }
    double w = centre ? 2.0 : 1.0;
    sum_lin_ += w * table[y];
    weight_ += w;
    sum_y_ += y;
    n_++;
    if (y >= 250) clipped_++;
}

double Meter::meanLinear() const { return weight_ > 0 ? sum_lin_ / weight_ : 0; }
double Meter::meanY() const { return n_ ? sum_y_ / n_ : 0; }
double Meter::clippedPct() const { return n_ ? 100.0 * clipped_ / n_ : 0; }

static double clampd(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }

double stepLimit(const ExposureParams& p, double interval_s) {
    if (interval_s <= 60.0) return p.s;
    return clampd(p.s * interval_s / 60.0, p.s, 2.0);
}

double exposureStep(const ExposureParams& p, double L, double interval_s) {
    double lim = stepLimit(p, interval_s);
    if (L <= 1e-6) return lim;  // black frame: open up as fast as allowed
    return clampd(p.k * log2(p.target / L), -lim, lim);
}

double evOf(double exposure_us, double gain) { return log2(exposure_us * gain); }

uint32_t maxLines(const SensorModel& m, const ExposureLimits& lim) {
    double longest = lim.max_exposure_us;
    // v1 never exposes longer than one frame period, which is already part of the measured capture time:
    // the interval may limit the exposure, but never below one frame period (late slots are the scheduler's job)
    double fit = lim.interval_us - lim.capture_us;
    double frame_us = (double)m.max_lines * m.line_us;
    if (fit < frame_us) fit = frame_us;
    if (fit < longest) longest = fit;
    double lines = floor(longest / m.line_us);
    if (lines > m.max_lines) lines = m.max_lines;
    return lines < 1 ? 1 : (uint32_t)lines;
}

ExposureSetting quantise(double ev_wanted, const SensorModel& m, const ExposureLimits& lim) {
    double wanted = exp2(ev_wanted);  // exposure_us × gain
    uint32_t top = maxLines(m, lim);
    double lines = floor(wanted / m.line_us);
    if (lines < 1) lines = 1;
    if (lines > top) lines = top;
    double exposure = lines * m.line_us;
    if (lim.mains_hz > 0) {
        double half_period = 1e6 / (2.0 * lim.mains_hz);  // 8333 µs at 60 Hz
        if (exposure >= half_period) {
            double whole = floor(exposure / half_period) * half_period;
            lines = floor(whole / m.line_us);
            exposure = lines * m.line_us;
        }
    }
    double gain_max = lim.max_gain < m.gain_max ? lim.max_gain : m.gain_max;
    double gain = clampd(wanted / exposure, 1.0, gain_max);
    gain = floor(gain / m.gain_step + 0.5) * m.gain_step;
    gain = clampd(gain, 1.0, gain_max);
    ExposureSetting out;
    out.lines = (uint32_t)lines;
    out.gain = gain;
    out.exposure_us = exposure;
    out.ev = evOf(exposure, gain);
    return out;
}

}  // namespace tl
