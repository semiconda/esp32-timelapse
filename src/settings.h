// Settings kept in NVS (SPEC §5 /api/settings). Stored as one JSON string.
#pragma once
#include <ArduinoJson.h>

#include "config.h"
#include "presets.h"

struct Settings {
    // Wi-Fi
    String wifi_mode = "sta_ap";  // "sta_ap", "sta", "ap"
    String ssid;
    String password;
    String ap_password = AP_DEFAULT_PASSWORD;
    uint32_t fallback_s = 30;
    // capture
    tl::Preset preset = tl::Preset::Standard;
    uint32_t interval_s = 5;
    bool rotate180 = false;
    bool mirror = false;
    // exposure
    bool lock = false;
    double k = 0.5;
    double s = 1.0 / 3.0;
    uint32_t max_exposure_ms = 1000;
    double max_gain_db = 24;
    uint8_t mains_hz = 60;
    // time zone of the last session started
    String tz_name = "Asia/Taipei";
    int16_t tz_offset_min = 480;
};

extern Settings g_settings;

void settingsLoad();
void settingsSave();

// hide_secrets: Wi-Fi passwords returned as "".
void settingsToJson(const Settings& s, JsonObject out, bool hide_secrets);
void exposureToJson(const Settings& s, JsonObject out);

// Applies the fields present in `in`; on a bad value returns false with `err` and leaves `s` unchanged.
bool settingsFromJson(JsonObjectConst in, Settings& s, String& err);
bool exposureFromJson(JsonObjectConst in, Settings& s, String& err);
