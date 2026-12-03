// Web server: the app packed in the firmware, and the API of SPEC §5.
#pragma once
#include <ArduinoJson.h>

void webBegin();

// Shared with the serial console, so both give the same answers.
void webStatusJson(JsonObject status);                     // body of GET /api/status
int webApplySettings(JsonObjectConst in, JsonDocument& out);  // POST /api/settings; returns the HTTP code
