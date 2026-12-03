#include "presets.h"

#include <string.h>

namespace tl {

static const PresetInfo PRESETS[PRESET_COUNT] = {
    {"standard", 800, 600, 2, 10, 60000 + 20000},
    {"high", 1600, 1200, 4, 12, 220000 + 20000},
    {"full", 2048, 1536, 4, 12, 380000 + 25000},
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
