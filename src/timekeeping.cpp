#include "timekeeping.h"

#include <Arduino.h>
#include <esp_sntp.h>
#include <sys/time.h>

static volatile bool g_set = false;
static volatile const char* g_source = "none";
static volatile int64_t g_ntp_at_us = -1;  // monotonic time of the last NTP sync

static void onNtpSync(struct timeval*) {
    g_set = true;
    g_source = "ntp";
    g_ntp_at_us = esp_timer_get_time();
    Serial.printf("[time] NTP sync, UTC ms %lld\n", (long long)utcMs());
}

void timeBegin() {
    sntp_set_time_sync_notification_cb(onNtpSync);
    configTime(0, 0, "pool.ntp.org", "time.google.com");  // UTC; the app converts to the session's zone
}

bool timeIsSet() { return g_set; }

const char* timeSource() { return (const char*)g_source; }

int64_t utcMs() {
    if (!g_set) return 0;
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

bool timeSetFromPhone(int64_t utc_ms) {
    if (g_ntp_at_us >= 0 && esp_timer_get_time() - g_ntp_at_us < 3600LL * 1000000) return false;
    if (utc_ms < 1700000000000LL) return false;  // before 2023: not a real clock
    struct timeval tv;
    tv.tv_sec = utc_ms / 1000;
    tv.tv_usec = (utc_ms % 1000) * 1000;
    settimeofday(&tv, nullptr);
    g_set = true;
    g_source = "phone";
    Serial.printf("[time] set from the phone, UTC ms %lld\n", (long long)utc_ms);
    return true;
}
