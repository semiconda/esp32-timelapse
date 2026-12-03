#include "presets.h"

#include <string.h>

namespace tl {

static const PresetInfo PRESETS[PRESET_COUNT] = {
    // photo + preview: measured indoors on the board 2026-12-03 (28, 92, 150 KB), times 1.5 for busier scenes
    {"standard", 800, 600, 2, 10, 42000},
    {"high", 1600, 1200, 4, 12, 140000},
    {"full", 2048, 1536, 4, 12, 225000},
};

const PresetInfo& presetInfo(Preset p) { return PRESETS[(int)p]; }

const char* presetName(Preset p) { return PRESETS[(int)p].name; }

bool presetFromName(const char* name, Preset* out) {
    for (int i = 0; i < PRESET_COUNT; i++) {
        if (name && strcmp(name, PRESETS[i].name) == 0) {
            *out = (Preset)i;
            return true;
        }
    }
    return false;
}

}  // namespace tl
