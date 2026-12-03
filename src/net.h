// Wi-Fi: station with AP fallback, station only, or AP only; mDNS. Capture never waits on it.
#pragma once
#include <Arduino.h>

void netBegin();      // starts the mode chosen in the settings
void netLoop();       // fallback and retry logic, called from loop()
void netRestart();    // after a change of Wi-Fi settings
void netRestartLater(uint32_t ms);  // the same, run by netLoop() after `ms` (safe from any task)
const char* netMode();  // "sta" or "ap" (the one the phone can use now)
String netIp();
String netSsid();
int netRssi();        // 0 when not connected as a station
