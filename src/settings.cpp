#include "settings.h"

#include <Preferences.h>

Settings g_settings;

static const char* NVS_NAMESPACE = "timelapse";

void exposureToJson(const Settings& s, JsonObject e) {
    e["mode"] = s.lock ? "lock" : "auto";
    e["k"] = s.k;
    e["s"] = s.s;
    e["max_exposure_ms"] = s.max_exposure_ms;
    e["max_gain_db"] = s.max_gain_db;
    e["mains_hz"] = s.mains_hz;
}

void settingsToJson(const Settings& s, JsonObject out, bool hide_secrets) {
    JsonObject w = out["wifi"].to<JsonObject>();
    w["mode"] = s.wifi_mode;
    w["ssid"] = s.ssid;
    w["password"] = hide_secrets ? "" : s.password;
    w["ap_password"] = hide_secrets ? "" : s.ap_password;
    w["fallback_s"] = s.fallback_s;
    JsonObject c = out["capture"].to<JsonObject>();
    c["preset"] = tl::presetName(s.preset);
    c["interval_s"] = s.interval_s;
    c["rotate180"] = s.rotate180;
    c["mirror"] = s.mirror;
    exposureToJson(s, out["exposure"].to<JsonObject>());
    JsonObject t = out["tz"].to<JsonObject>();
    t["name"] = s.tz_name;
    t["offset_min"] = s.tz_offset_min;
}

bool exposureFromJson(JsonObjectConst e, Settings& s, String& err) {
    if (e["mode"].is<const char*>()) {
        String m = e["mode"].as<const char*>();
        if (m != "auto" && m != "lock") return err = "exposure.mode must be auto or lock", false;
        s.lock = m == "lock";
    }
    if (e["k"].is<double>()) {
        double k = e["k"];
        if (k <= 0 || k > 1) return err = "exposure.k must be in (0, 1]", false;
        s.k = k;
    }
    if (e["s"].is<double>()) {
        double v = e["s"];
        if (v <= 0 || v > 2) return err = "exposure.s must be in (0, 2] stops", false;
        s.s = v;
    }
    if (e["max_exposure_ms"].is<uint32_t>()) {
        uint32_t v = e["max_exposure_ms"];
        if (v < 1 || v > 10000) return err = "exposure.max_exposure_ms must be 1-10000", false;
        s.max_exposure_ms = v;
    }
    if (e["max_gain_db"].is<double>()) {
        double v = e["max_gain_db"];
        if (v < 0 || v > 36) return err = "exposure.max_gain_db must be 0-36", false;
        s.max_gain_db = v;
    }
    if (e["mains_hz"].is<int>()) {
        int v = e["mains_hz"];
        if (v != 0 && v != 50 && v != 60) return err = "exposure.mains_hz must be 0, 50 or 60", false;
        s.mains_hz = (uint8_t)v;
    }
    return true;
}

bool settingsFromJson(JsonObjectConst in, Settings& out, String& err) {
    Settings s = out;
    JsonObjectConst w = in["wifi"];
    if (!w.isNull()) {
        if (w["mode"].is<const char*>()) {
            String m = w["mode"].as<const char*>();
            if (m != "sta_ap" && m != "sta" && m != "ap") return err = "wifi.mode must be sta_ap, sta or ap", false;
            s.wifi_mode = m;
        }
        if (w["ssid"].is<const char*>()) s.ssid = w["ssid"].as<const char*>();
        // an empty password from the app means "unchanged", since passwords are never sent back
        if (w["password"].is<const char*>() && strlen(w["password"].as<const char*>()))
            s.password = w["password"].as<const char*>();
        if (w["ap_password"].is<const char*>() && strlen(w["ap_password"].as<const char*>())) {
            String p = w["ap_password"].as<const char*>();
            if (p.length() < 8) return err = "the AP password needs at least 8 characters", false;
            s.ap_password = p;
        }
        if (w["fallback_s"].is<uint32_t>()) s.fallback_s = w["fallback_s"];
    }
    JsonObjectConst c = in["capture"];
    if (!c.isNull()) {
        if (c["preset"].is<const char*>() && !tl::presetFromName(c["preset"], &s.preset))
            return err = "capture.preset must be standard, high or full", false;
        if (c["interval_s"].is<uint32_t>()) {
            uint32_t v = c["interval_s"];
            if (v < 1 || v > 86400) return err = "capture.interval_s must be 1-86400", false;
            s.interval_s = v;
        }
        if (c["rotate180"].is<bool>()) s.rotate180 = c["rotate180"];
        if (c["mirror"].is<bool>()) s.mirror = c["mirror"];
    }
    if (!in["exposure"].isNull() && !exposureFromJson(in["exposure"], s, err)) return false;
    JsonObjectConst t = in["tz"];
    if (!t.isNull()) {
        if (t["name"].is<const char*>()) s.tz_name = t["name"].as<const char*>();
        if (t["offset_min"].is<int>()) {
            int v = t["offset_min"];
            if (v < -720 || v > 840) return err = "tz.offset_min must be -720..840", false;
            s.tz_offset_min = (int16_t)v;
        }
    }
    out = s;
    return true;
}

void settingsLoad() {
    Preferences p;
    p.begin(NVS_NAMESPACE, true);
    String text = p.getString("settings", "");
    p.end();
    if (text.isEmpty()) return;
    JsonDocument doc;
    String err;
    if (deserializeJson(doc, text) || !settingsFromJson(doc.as<JsonObjectConst>(), g_settings, err))
        Serial.printf("[settings] stored settings unreadable (%s), defaults used\n", err.c_str());
}

void settingsSave() {
    JsonDocument doc;
    settingsToJson(g_settings, doc.to<JsonObject>(), false);
    String text;
    serializeJson(doc, text);
    Preferences p;
    p.begin(NVS_NAMESPACE, false);
    p.putString("settings", text);
    p.end();
}
