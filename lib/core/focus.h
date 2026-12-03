// Focus score (SPEC §4.7): variance of the 4-neighbour Laplacian of a luma crop, divided by the squared
// mean luma so the score does not change with brightness. Higher is sharper.
#pragma once
#include <stdint.h>

namespace tl {

double focusScore(const uint8_t* y, int w, int h);

}  // namespace tl
