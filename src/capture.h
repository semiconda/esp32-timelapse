// Capture engine (SPEC §4.4–4.6, §6): sessions, the capture task, live frames. The capture task is the
// only user of the camera; web handlers talk to it through these functions, which never block for long.
#pragma once
#include <ArduinoJson.h>

void captureBegin();  // closes sessions left open by a reboot, starts the capture task

// Session control (SPEC §5). Return an HTTP status code; `out` receives the response body.
int captureStart(JsonObjectConst req, JsonDocument& out);
int captureStop(JsonDocument& out);

// Fills status.session (or null), status.errors and status.storage.estimate.
void captureStatus(JsonObject status);

// Sessions on disk.
void sessionsList(JsonArray out);
int sessionGet(const char* id, JsonDocument& out);
int sessionRename(const char* id, const char* name, JsonDocument& out);
int sessionDelete(const char* id, JsonDocument& out);
bool sessionIdValid(const char* id);  // "s" + digits only, so it is safe in a path

// Live preview: the latest live JPEG (copied, caller frees with free()), its focus score and mean luma.
// While a session runs, `preview_path` receives the latest preview file instead and the function returns false.
bool liveGet(bool focus, uint8_t** buf, size_t* len, double* score, double* mean_y, String* preview_path);

const char* resetReasonText();

#ifdef TL_DEBUG
void captureDebugHang();     // blocks the capture task: the watchdog must reset the board
void captureDebugCamFail();  // deinitialises the camera: the next frame fails and is recovered
#endif
