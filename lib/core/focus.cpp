#include "focus.h"

namespace tl {

double focusScore(const uint8_t* y, int w, int h) {
    if (w < 3 || h < 3) return 0;
    double sum = 0, sum2 = 0, mean_y = 0;
    long n = 0;
    for (int r = 0; r < h; r++)
        for (int c = 0; c < w; c++) mean_y += y[r * w + c];
    mean_y /= (double)w * h;
    if (mean_y < 1) return 0;
    for (int r = 1; r < h - 1; r++) {
        for (int c = 1; c < w - 1; c++) {
            const uint8_t* p = y + r * w + c;
            double lap = (double)p[-1] + p[1] + p[-w] + p[w] - 4.0 * p[0];
            sum += lap;
            sum2 += lap * lap;
            n++;
        }
    }
    double mean = sum / n;
    double var = sum2 / n - mean * mean;
    return var / (mean_y * mean_y);
}

}  // namespace tl
