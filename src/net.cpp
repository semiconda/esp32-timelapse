#include "net.h"

#include <ESPmDNS.h>
#include <WiFi.h>

#include "settings.h"

static bool g_ap_on = false;
static bool g_mdns_on = false;
static uint32_t g_sta_lost_ms = 0;   // when the station was last seen disconnected (0 = connected)
static uint32_t g_sta_ok_ms = 0;     // when the station connected

static void startAp() {
    if (g_ap_on) return;
    WiFi.mode(g_settings.wifi_mode == "ap" ? WIFI_AP : WIFI_AP_STA);
    WiFi.softAP(PROJECT_NAME, g_settings.ap_password.c_str());
    g_ap_on = true;
    Serial.printf("[net] AP \"%s\" on, IP %s\n", PROJECT_NAME, WiFi.softAPIP().toString().c_str());
}

static void stopAp() {
    if (!g_ap_on) return;
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    g_ap_on = false;
    Serial.println("[net] AP off (station connected)");
}

static void startMdns() {
    if (g_mdns_on) return;
    if (MDNS.begin(PROJECT_NAME)) {
        MDNS.addService("http", "tcp", 80);
        g_mdns_on = true;
        Serial.printf("[net] mDNS http://%s.local\n", PROJECT_NAME);
    }
}

void netBegin() {
    WiFi.persistent(false);
    WiFi.setHostname(PROJECT_NAME);
    g_ap_on = false;
    g_sta_lost_ms = millis();
    g_sta_ok_ms = 0;
    if (g_settings.wifi_mode == "ap" || g_settings.ssid.isEmpty()) {
        startAp();  // AP only, or no home network known yet: first setup over the AP
        if (g_settings.wifi_mode != "ap" && !g_settings.ssid.isEmpty()) WiFi.begin();
    } else {
        WiFi.mode(WIFI_STA);
        WiFi.begin(g_settings.ssid.c_str(), g_settings.password.c_str());
        Serial.printf("[net] joining \"%s\"\n", g_settings.ssid.c_str());
    }
    WiFi.setSleep(false);
    startMdns();
}

void netRestart() {
    WiFi.disconnect(true);
    WiFi.softAPdisconnect(true);
    g_ap_on = false;
    delay(100);
    netBegin();
}

static volatile uint32_t g_restart_at = 0;  // millis() at which netLoop() restarts Wi-Fi, 0 = none

void netRestartLater(uint32_t ms) { g_restart_at = millis() + ms; }

void netLoop() {
    if (g_restart_at && (int32_t)(millis() - g_restart_at) >= 0) {
        g_restart_at = 0;
        netRestart();
    }
    if (g_settings.wifi_mode == "ap" || g_settings.ssid.isEmpty()) return;
    uint32_t now = millis();
    if (WiFi.status() == WL_CONNECTED) {
        if (g_sta_ok_ms == 0) {
            g_sta_ok_ms = now;
            g_sta_lost_ms = 0;
            Serial.printf("[net] station connected, IP %s, RSSI %d dBm\n", WiFi.localIP().toString().c_str(),
                          WiFi.RSSI());
        }
        if (g_ap_on && now - g_sta_ok_ms > 10000) stopAp();
        return;
    }
    if (g_sta_ok_ms) {
        Serial.println("[net] station lost");
        g_sta_ok_ms = 0;
        g_sta_lost_ms = now;
    }
    if (g_settings.wifi_mode == "sta_ap" && !g_ap_on && now - g_sta_lost_ms > g_settings.fallback_s * 1000) startAp();
    // keep retrying the station in the background, but not while a phone uses the AP: the station's
    // channel scan moves the AP and drops the phone
    static uint32_t last_retry = 0;
    if (g_ap_on && WiFi.softAPgetStationNum() > 0) return;
    if (now - last_retry > 15000) {
        last_retry = now;
        WiFi.begin(g_settings.ssid.c_str(), g_settings.password.c_str());
    }
}

const char* netMode() { return WiFi.status() == WL_CONNECTED ? "sta" : (g_ap_on ? "ap" : "none"); }

String netIp() {
    if (WiFi.status() == WL_CONNECTED) return WiFi.localIP().toString();
    return g_ap_on ? WiFi.softAPIP().toString() : String("");
}

String netSsid() { return WiFi.status() == WL_CONNECTED ? WiFi.SSID() : String(g_ap_on ? PROJECT_NAME : ""); }

int netRssi() { return WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0; }
