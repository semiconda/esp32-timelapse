// Quality presets (SPEC §4.2): photo size, preview scale, JPEG quality, bytes per frame before a session has measured its own.
#pragma once
#include <stdint.h>

namespace tl {

enum class Preset : uint8_t { Standard, High, Full };

struct PresetInfo {
    const char* name;
    uint16_t width, height;
    uint8_t preview_div;        // JPEG decoder scale: 2 or 4
    uint8_t jpeg_quality;       // sensor JPEG quality (lower = better)
    uint32_t nominal_bytes;     // photo + preview, from the board measurements (B2)
};

const PresetInfo& presetInfo(Preset p);
const char* presetName(Preset p);
bool presetFromName(const char* name, Preset* out);
constexpr int PRESET_COUNT = 3;

}  // namespace tl
