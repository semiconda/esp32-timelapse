// Wall clock (SPEC §4.4): UTC from NTP or from the phone. The schedule never uses it: it runs on
// esp_timer_get_time(), so setting the clock never moves a frame.
#pragma once
#include <stdint.h>

void timeBegin();                       // starts NTP (works once the station is connected)
bool timeIsSet();
const char* timeSource();               // "ntp", "phone" or "none"
int64_t utcMs();                        // 0 when not set
bool timeSetFromPhone(int64_t utc_ms);  // ignored if NTP set the clock in the last hour
