#include "capture.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <freertos/semphr.h>
#include <math.h>

#include <algorithm>
#include <vector>

#include "camera.h"
#include "config.h"
#include "exposure.h"
#include "log_csv.h"
#include "net.h"
#include "presets.h"
#include "schedule.h"
#include "settings.h"
#include "storage_math.h"
#include "store.h"
#include "timekeeping.h"

static const int PREVIEW_JPEG_QUALITY = 70;  // fmt2jpg scale: higher is better
static const int DISCARD_FRAMES = 2;         // stale buffer and late exposure settings (SPEC §4.5)
static const uint32_t LIVE_HOLD_MS = 3000;   // live frames are made while the app asked in the last 3 s

struct Session {
    bool active = false;
    bool started = false;        // camera set up and t0 fixed by the capture task
    bool stop_requested = false;
    char id[8] = "";
    String name, state, end_reason;
    tl::Preset preset = tl::Preset::Standard;
    String tz_name;
    int16_t tz_offset_min = 0;
    Settings cfg;                // frozen settings snapshot (exposure, orientation)
    tl::Schedule sched;
    int64_t start_utc_ms = 0;
    uint32_t k = 0, frames = 0, missed = 0, errors = 0;
    uint64_t bytes = 0;
    tl::SizeAverage avg;
};

static SemaphoreHandle_t g_mx;
static Session g_s;
static uint32_t g_errors = 0;  // since boot, all sessions and live frames

// live frames (capture task writes, web reads)
static volatile uint32_t g_live_until = 0;
static volatile bool g_live_focus = false;
static uint8_t* g_live_buf = nullptr;
static size_t g_live_len = 0;
static double g_live_score = 0, g_live_mean = 0;

#ifdef TL_DEBUG
static volatile bool g_dbg_hang = false, g_dbg_camfail = false;
#endif

struct Lock {
    Lock() { xSemaphoreTake(g_mx, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(g_mx); }
};

const char* resetReasonText() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON: return "power-on";
        case ESP_RST_SW: return "software";
        case ESP_RST_PANIC: return "panic";
        case ESP_RST_INT_WDT: return "watchdog (interrupt)";
        case ESP_RST_TASK_WDT: return "watchdog (task)";
        case ESP_RST_WDT: return "watchdog";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_DEEPSLEEP: return "deep sleep";
        case ESP_RST_EXT: return "reset pin";
        default: return "unknown";
    }
}

static const char* endTypeName(tl::EndType e) {
    return e == tl::EndType::Frames ? "frames" : e == tl::EndType::Duration ? "duration" : "none";
}

// ---- session JSON (SPEC §5 `session`) ----

static void sessionToJson(const Session& s, JsonObject o) {
    const tl::PresetInfo& p = tl::presetInfo(s.preset);
    o["id"] = s.id;
    o["name"] = s.name;
    o["state"] = s.state;
    if (s.end_reason.isEmpty()) o["end_reason"] = nullptr;
    else o["end_reason"] = s.end_reason;
    o["preset"] = p.name;
    o["width"] = p.width;
    o["height"] = p.height;
    o["preview_width"] = p.width / p.preview_div;
    o["preview_height"] = p.height / p.preview_div;
    o["interval_s"] = s.sched.interval_ms / 1000;
    JsonObject end = o["end"].to<JsonObject>();
    end["type"] = endTypeName(s.sched.end);
    end["value"] = s.sched.end_value;
    JsonObject tz = o["tz"].to<JsonObject>();
    tz["name"] = s.tz_name;
    tz["offset_min"] = s.tz_offset_min;
    if (s.start_utc_ms) o["start_utc_ms"] = s.start_utc_ms;
    else o["start_utc_ms"] = nullptr;
    o["frames"] = s.frames;
    o["missed"] = s.missed;
    o["errors"] = s.errors;
    o["bytes"] = s.bytes;
    exposureToJson(s.cfg, o["exposure"].to<JsonObject>());
    o["rotate180"] = s.cfg.rotate180;
    o["mirror"] = s.cfg.mirror;
    if (s.active) {
        int64_t now = esp_timer_get_time();
        int64_t due = s.started ? tl::dueUs(s.sched, s.k) : now;
        o["next_due_ms"] = due > now ? (due - now) / 1000 : 0;
        uint32_t left = tl::framesLeft(storeFree(), storeTotal(), s.avg.mean(p.nominal_bytes));
        o["frames_left"] = left;
        o["time_left_s"] = (uint64_t)left * (s.sched.interval_ms / 1000);
    }
}

static String sessionDir(const char* id) { return String("/s/") + id; }

static void writeSessionFile(const JsonDocument& doc, const char* id) {
    String path = sessionDir(id) + "/session.json";
    if (!storeWriteJson(path.c_str(), doc)) Serial.printf("[capture] could not write %s\n", path.c_str());
}

// Snapshot under the lock, write outside it.
static void saveSession() {
    JsonDocument doc;
    char id[8];
    {
        Lock l;
        sessionToJson(g_s, doc.to<JsonObject>());
        strcpy(id, g_s.id);
    }
    writeSessionFile(doc, id);
}

static void appendLog(const tl::LogRow& r) {
    char line[200];
    if (tl::formatLogRow(line, sizeof line, r) < 0) return;
    String path = sessionDir(g_s.id) + "/log.csv";
    storeAppend(path.c_str(), line);
}

// ---- camera modes used by the capture task ----

enum class CamMode { None, Live, Focus, Session };
static CamMode g_mode = CamMode::None;
static tl::SensorModel g_model;
static tl::ExposureSetting g_exp;

static tl::ExposureLimits limitsFor(const Settings& c, uint32_t interval_ms, double capture_us) {
    tl::ExposureLimits lim;
    lim.max_exposure_us = c.max_exposure_ms * 1000.0;
    lim.max_gain = pow(10.0, c.max_gain_db / 20.0);
    lim.mains_hz = c.mains_hz;
    lim.interval_us = interval_ms * 1000.0;
    lim.capture_us = capture_us;
    return lim;
}

// Preset, orientation and a starting exposure measured by the sensor's own auto exposure, then manual.
static void setupSessionCamera(const Session& s) {
    camOrientation(s.cfg.rotate180, s.cfg.mirror);
    camSetPreset(s.preset);
    camAuto(true);
    for (int i = 0; i < 15; i++) {  // let the sensor's auto exposure settle on the scene (about 2 s)
        camera_fb_t* fb = esp_camera_fb_get();
        esp_task_wdt_reset();
        if (!fb) break;  // a dead camera shows up as an error at the first frame
        esp_camera_fb_return(fb);
    }
    g_model = camSensorModel();
    camReadExposure(&g_exp, g_model);
    tl::ExposureLimits lim = limitsFor(s.cfg, s.sched.interval_ms, 500e3);
    g_exp = tl::quantise(g_exp.ev, g_model, lim);
    camAuto(false);
    if (s.cfg.lock) camLockWhiteBalance();
    camApplyExposure(g_exp);
    g_mode = CamMode::Session;
    Serial.printf("[capture] start exposure %.0f us, gain %.2f, EV %.2f\n", g_exp.exposure_us, g_exp.gain, g_exp.ev);
}

static void finish(const char* reason) {
    {
        Lock l;
        if (!g_s.active) return;
        g_s.active = false;
        g_s.state = "done";
        g_s.end_reason = reason;
    }
    saveSession();
    g_mode = CamMode::None;
    Serial.printf("[capture] session %s ended: %s, %lu frames, %lu missed\n", g_s.id, reason,
                  (unsigned long)g_s.frames, (unsigned long)g_s.missed);
}

static void logSlot(uint32_t k, const char* status) {
    tl::LogRow r;
    r.k = k;
    r.t_ms = (tl::dueUs(g_s.sched, k) - g_s.sched.t0_us) / 1000;
    r.synced = timeIsSet();
    r.utc_ms = g_s.start_utc_ms ? g_s.start_utc_ms + r.t_ms : 0;
    r.rssi = netRssi();
    r.status = status;
    appendLog(r);
}

static void frameError(uint32_t k, const char* what) {
    {
        Lock l;
        g_s.errors++;
        g_errors++;
        g_s.k++;
    }
    String status = String("error:") + what;
    logSlot(k, status.c_str());
    saveSession();
    if (camReinit()) {
        camOrientation(g_s.cfg.rotate180, g_s.cfg.mirror);
        camSetPreset(g_s.preset);
        camAuto(false);
        if (g_s.cfg.lock) camReapplyWhiteBalance();  // the session's gains, not a fresh lock on a reset sensor
        camApplyExposure(g_exp);
    }
}

static void takeFrame(uint32_t k) {
    const tl::PresetInfo& p = tl::presetInfo(g_s.preset);
    uint32_t need = g_s.avg.mean(p.nominal_bytes);
    if (tl::framesLeft(storeFree(), storeTotal(), need) < 1) {
        bool was_paused;
        {
            Lock l;
            was_paused = g_s.state == "paused_full";
            if (!was_paused) {
                g_s.state = "paused_full";
                g_s.missed++;
                g_s.k++;
            }
        }
        if (was_paused) {
            finish("full");  // no space was freed before this planned photo
        } else {
            Serial.println("[capture] storage full: paused until the next planned photo");
            logSlot(k, "missed:full");
            saveSession();
        }
        return;
    }

    int64_t t_start = esp_timer_get_time();
#ifdef TL_DEBUG
    if (g_dbg_camfail) {
        g_dbg_camfail = false;
        camDeinit();
    }
#endif
    camera_fb_t* fb = camGrabFresh(DISCARD_FRAMES);
    if (!fb) return frameError(k, "camera");
    // start of the kept frame's readout, stamped by the driver on the schedule's clock (esp_timer)
    int64_t ts = (int64_t)fb->timestamp.tv_sec * 1000000 + fb->timestamp.tv_usec;
    uint32_t n = g_s.frames + 1;
    char full[48], prev[48];
    tl::framePath(full, sizeof full, g_s.id, "full", n);
    tl::framePath(prev, sizeof prev, g_s.id, "prev", n);
    size_t photo_len = fb->len;
    bool ok = storeWrite(full, fb->buf, fb->len);
    uint8_t* pv = nullptr;
    size_t pv_len = 0;
    FrameStats st;
    bool pv_ok = ok && camPreviewAndMeter(fb->buf, fb->len, p.preview_div, PREVIEW_JPEG_QUALITY, &pv, &pv_len, &st);
    esp_camera_fb_return(fb);
    if (pv_ok) pv_ok = storeWrite(prev, pv, pv_len);
    free(pv);
    if (!ok || !pv_ok) {
        storeFs().remove(full);
        storeRefreshFree();
        // a failed write with little space left means the storage is full: handled at the next slot
        if (tl::framesLeft(storeFree(), storeTotal(), need) < 1) {
            Lock l;
            g_s.missed++;
            g_s.k++;
            logSlot(k, "missed:full");
            return;
        }
        return frameError(k, ok ? "preview" : "write");
    }

    tl::ExposureSetting used = g_exp;
    tl::LogRow r;
    r.n = n;
    r.k = k;
    r.t_ms = (ts - g_s.sched.t0_us) / 1000;
    r.synced = timeIsSet();
    r.utc_ms = g_s.start_utc_ms ? g_s.start_utc_ms + r.t_ms : 0;
    r.exposure_us = used.exposure_us;
    r.gain = used.gain;
    r.ev = used.ev;
    r.mean_y = st.mean_y;
    r.mean_linear = st.mean_linear;
    r.clipped_pct = st.clipped_pct;
    r.rssi = netRssi();
    r.bytes = photo_len + pv_len;
    r.capture_ms = (esp_timer_get_time() - t_start) / 1000;
    appendLog(r);

    if (!g_s.cfg.lock) {
        tl::ExposureParams ep;
        ep.k = g_s.cfg.k;
        ep.s = g_s.cfg.s;
        double interval_s = g_s.sched.interval_ms / 1000.0;
        double next = used.ev + tl::exposureStep(ep, st.mean_linear, interval_s);
        g_exp = tl::quantise(next, g_model, limitsFor(g_s.cfg, g_s.sched.interval_ms, r.capture_ms * 1000.0));
        camApplyExposure(g_exp);
    }
    {
        Lock l;
        if (g_s.state == "paused_full") g_s.state = "running";
        g_s.frames = n;
        g_s.k++;
        g_s.bytes += r.bytes;
        g_s.avg.add(r.bytes);
    }
    saveSession();
    storeRefreshFree();  // slow, so after the photo rather than before the next one
    Serial.printf("[capture] %s frame %lu (slot %lu), %u KB, %lu ms, mean Y %.0f\n", g_s.id, (unsigned long)n,
                  (unsigned long)k, (unsigned)(r.bytes / 1024), (unsigned long)r.capture_ms, st.mean_y);
}

static void waitUntil(int64_t due_us) {
    int64_t wait = due_us - esp_timer_get_time();
    if (wait > 100000) {
        vTaskDelay(pdMS_TO_TICKS(100));  // stay responsive to stop and the watchdog
    } else if (wait > 2000) {
        vTaskDelay(pdMS_TO_TICKS((wait - 1500) / 1000));
    } else {
        while (esp_timer_get_time() < due_us) {
        }
    }
}

static void sessionStep() {
    bool stop, need_utc;
    {
        Lock l;
        stop = g_s.stop_requested;
        need_utc = g_s.start_utc_ms == 0 && timeIsSet();
        if (need_utc) g_s.start_utc_ms = utcMs() - (esp_timer_get_time() - g_s.sched.t0_us) / 1000;
    }
    if (stop) return finish("user");
    if (need_utc) saveSession();
    uint32_t k = g_s.k;
    if (tl::endReached(g_s.sched, k, g_s.frames)) return finish(endTypeName(g_s.sched.end));
    switch (tl::classify(g_s.sched, k, esp_timer_get_time())) {
        case tl::SlotAction::Wait:
            waitUntil(tl::dueUs(g_s.sched, k));
            break;
        case tl::SlotAction::Missed:
            {
                Lock l;
                g_s.missed++;
                g_s.k++;
            }
            logSlot(k, "missed");
            break;
        case tl::SlotAction::Capture:
            takeFrame(k);
            break;
    }
}

static void liveStep(bool focus) {
    CamMode want = focus ? CamMode::Focus : CamMode::Live;
    if (g_mode != want) {
        camOrientation(g_settings.rotate180, g_settings.mirror);
        if (focus) {
            camSetPreset(tl::Preset::Full);
            camAuto(true);
            for (int i = 0; i < 10; i++) {  // settle, then freeze exposure and gain for the focus run
                camera_fb_t* fb = esp_camera_fb_get();
                esp_task_wdt_reset();
                if (!fb) {  // camera dead: re-initialise rather than wait up to 8 s per try
                    g_errors++;
                    camReinit();
                    g_mode = CamMode::None;
                    return;
                }
                esp_camera_fb_return(fb);
            }
            tl::SensorModel m = camSensorModel();
            tl::ExposureSetting e;
            camReadExposure(&e, m);
            camAuto(false);
            camApplyExposure(e);
        } else {
            camSetLive();
            camAuto(true);
        }
        g_mode = want;
    }
    camera_fb_t* fb = camGrabFresh(focus ? 1 : 0);
    if (!fb) {
        g_errors++;
        camReinit();
        g_mode = CamMode::None;
        return;
    }
    uint8_t* jpg = nullptr;
    size_t len = 0;
    double score = 0, mean = 0;
    if (focus) {
        FrameStats st;
        camFocusScore(fb->buf, fb->len, &score, &mean);
        camPreviewAndMeter(fb->buf, fb->len, 4, PREVIEW_JPEG_QUALITY, &jpg, &len, &st);
    } else {
        jpg = (uint8_t*)ps_malloc(fb->len);
        if (jpg) {
            memcpy(jpg, fb->buf, fb->len);
            len = fb->len;
        }
    }
    esp_camera_fb_return(fb);
    if (!jpg) return;
    Lock l;
    free(g_live_buf);
    g_live_buf = jpg;
    g_live_len = len;
    g_live_score = score;
    g_live_mean = mean;
}

static void captureTask(void*) {
    esp_task_wdt_add(nullptr);
    bool cam_ok = camInit();
    for (;;) {
        esp_task_wdt_reset();
#ifdef TL_DEBUG
        while (g_dbg_hang) {
        }
#endif
        if (!cam_ok) {
            vTaskDelay(pdMS_TO_TICKS(2000));
            g_errors++;
            cam_ok = camReinit();
            continue;
        }
        bool active, started;
        {
            Lock l;
            active = g_s.active;
            started = g_s.started;
        }
        if (active && !started) {
            setupSessionCamera(g_s);
            {
                Lock l;
                g_s.sched.t0_us = esp_timer_get_time();
                if (timeIsSet()) g_s.start_utc_ms = utcMs();
                g_s.started = true;
            }
            saveSession();
        } else if (active) {
            sessionStep();
        } else if (millis() < g_live_until) {
            liveStep(g_live_focus);
        } else {
            g_mode = CamMode::None;
            vTaskDelay(pdMS_TO_TICKS(50));
        }
    }
}

// ---- boot ----

static void closeSessionsLeftOpen() {
    File dir = storeFs().open("/s");
    if (!dir || !dir.isDirectory()) {
        storeMkdirs("/s");
        return;
    }
    while (File f = dir.openNextFile()) {
        String path = String("/s/") + f.name() + "/session.json";
        f.close();
        JsonDocument doc;
        if (!storeReadJson(path.c_str(), doc)) continue;
        String state = doc["state"] | "";
        if (state == "done") continue;
        doc["state"] = "done";
        doc["end_reason"] = "reboot";
        doc["reset_reason"] = resetReasonText();
        doc.remove("next_due_ms");
        doc.remove("frames_left");
        doc.remove("time_left_s");
        storeWriteJson(path.c_str(), doc);
        Serial.printf("[capture] session %s closed: reboot (%s)\n", (const char*)(doc["id"] | "?"),
                      resetReasonText());
    }
}

void captureBegin() {
    g_mx = xSemaphoreCreateMutex();
    closeSessionsLeftOpen();
    // the capture task outranks the web server (async_tcp runs at priority 3)
    xTaskCreatePinnedToCore(captureTask, "capture", 16384, nullptr, 5, nullptr, 1);  // JPEG codecs need stack
}

// ---- web-facing functions ----

static void errorDoc(JsonDocument& out, const char* text) {
    out.clear();
    out["error"] = text;
}

int captureStart(JsonObjectConst req, JsonDocument& out) {
    Settings cfg = g_settings;
    String err;
    // the start request carries the capture fields at the top level (SPEC §5)
    JsonDocument wrap;
    JsonObject c = wrap["capture"].to<JsonObject>();
    if (!req["preset"].isNull()) c["preset"] = req["preset"];
    if (!req["interval_s"].isNull()) c["interval_s"] = req["interval_s"];
    if (!req["rotate180"].isNull()) c["rotate180"] = req["rotate180"];
    if (!req["mirror"].isNull()) c["mirror"] = req["mirror"];
    if (!req["exposure"].isNull()) wrap["exposure"] = req["exposure"];
    if (!req["tz"].isNull()) wrap["tz"] = req["tz"];
    if (!settingsFromJson(wrap.as<JsonObjectConst>(), cfg, err)) return errorDoc(out, err.c_str()), 400;
    tl::EndType end = tl::EndType::None;
    uint32_t end_value = 0;
    String et = req["end"]["type"] | "none";
    if (et == "frames") end = tl::EndType::Frames;
    else if (et == "duration") end = tl::EndType::Duration;
    else if (et != "none") return errorDoc(out, "end.type must be none, frames or duration"), 400;
    if (end != tl::EndType::None) {
        end_value = req["end"]["value"] | 0;
        if (end_value == 0) return errorDoc(out, "end.value must be at least 1"), 400;
    }
    const tl::PresetInfo& p = tl::presetInfo(cfg.preset);
    if (tl::framesLeft(storeFree(), storeTotal(), p.nominal_bytes) < 1)
        return errorDoc(out, "storage full: delete a session first"), 507;

    Preferences prefs;
    prefs.begin("timelapse", false);
    uint32_t counter = prefs.getUInt("sess_seq", 0) + 1;
    {
        Lock l;
        if (g_s.active) return errorDoc(out, "a session is already running"), 409;
        Session s;
        tl::sessionId(s.id, sizeof s.id, counter);
        String dir = sessionDir(s.id);
        if (!storeMkdirs((dir + "/full").c_str()) || !storeMkdirs((dir + "/prev").c_str())) {
            prefs.end();
            return errorDoc(out, "could not create the session folder"), 500;
        }
        prefs.putUInt("sess_seq", counter);
        String name = req["name"] | "";
        s.name = name.length() ? name : String("Session ") + counter;
        s.state = "running";
        s.preset = cfg.preset;
        s.tz_name = cfg.tz_name;
        s.tz_offset_min = cfg.tz_offset_min;
        s.cfg = cfg;
        s.sched.interval_ms = cfg.interval_s * 1000;
        s.sched.end = end;
        s.sched.end_value = end_value;
        s.active = true;
        g_s = s;
        storeAppend((dir + "/log.csv").c_str(), tl::LOG_HEADER);
        sessionToJson(g_s, out.to<JsonObject>());
    }
    prefs.end();
    g_settings = cfg;  // the last used preset, interval, exposure and time zone open the next start
    settingsSave();
    saveSession();
    Serial.printf("[capture] session %s started: %s, every %lu s\n", g_s.id, p.name, (unsigned long)cfg.interval_s);
    return 200;
}

int captureStop(JsonDocument& out) {
    Lock l;
    if (!g_s.active) return errorDoc(out, "no session is running"), 409;
    g_s.stop_requested = true;
    sessionToJson(g_s, out.to<JsonObject>());
    return 200;
}

void captureStatus(JsonObject status) {
    Lock l;
    status["errors"] = g_errors;
    if (g_s.active) sessionToJson(g_s, status["session"].to<JsonObject>());
    else status["session"] = nullptr;
    JsonObject est = status["storage"]["estimate"].to<JsonObject>();
    for (int i = 0; i < tl::PRESET_COUNT; i++) {
        const tl::PresetInfo& p = tl::presetInfo((tl::Preset)i);
        uint32_t per = (g_s.active && g_s.preset == (tl::Preset)i) ? g_s.avg.mean(p.nominal_bytes) : p.nominal_bytes;
        est[p.name] = tl::framesLeft(storeFree(), storeTotal(), per);
    }
}

bool sessionIdValid(const char* id) {
    if (!id || id[0] != 's' || strlen(id) < 2 || strlen(id) > 7) return false;
    for (const char* c = id + 1; *c; c++)
        if (*c < '0' || *c > '9') return false;
    return true;
}

void sessionsList(JsonArray out) {
    char active_id[8] = "";
    {
        Lock l;
        if (g_s.active) strcpy(active_id, g_s.id);
    }
    File dir = storeFs().open("/s");
    if (!dir) return;
    std::vector<String> ids;
    while (File f = dir.openNextFile()) {
        if (f.isDirectory() && sessionIdValid(f.name())) ids.push_back(f.name());
        f.close();
    }
    std::sort(ids.begin(), ids.end(), [](const String& a, const String& b) { return a > b; });  // newest first
    for (const String& id : ids) {
        JsonDocument one;
        if (sessionGet(id.c_str(), one) == 200) out.add(one.as<JsonObject>());
    }
}

int sessionGet(const char* id, JsonDocument& out) {
    if (!sessionIdValid(id)) return errorDoc(out, "bad session id"), 400;
    {
        Lock l;
        if (g_s.active && strcmp(id, g_s.id) == 0) {
            sessionToJson(g_s, out.to<JsonObject>());
            return 200;
        }
    }
    String path = sessionDir(id) + "/session.json";
    if (!storeReadJson(path.c_str(), out)) return errorDoc(out, "no such session"), 404;
    return 200;
}

int sessionRename(const char* id, const char* name, JsonDocument& out) {
    if (!name || !*name || strlen(name) > 60) return errorDoc(out, "the name needs 1-60 characters"), 400;
    {
        Lock l;
        if (g_s.active && strcmp(id, g_s.id) == 0) {
            g_s.name = name;
            sessionToJson(g_s, out.to<JsonObject>());
        }
    }
    if (!out.isNull()) {
        saveSession();
        return 200;
    }
    int code = sessionGet(id, out);
    if (code != 200) return code;
    out["name"] = name;
    writeSessionFile(out, id);
    return 200;
}

int sessionDelete(const char* id, JsonDocument& out) {
    if (!sessionIdValid(id)) return errorDoc(out, "bad session id"), 400;
    {
        Lock l;
        if (g_s.active && strcmp(id, g_s.id) == 0) return errorDoc(out, "the running session cannot be deleted"), 409;
    }
    if (!storeRemoveTree(sessionDir(id).c_str())) return errorDoc(out, "no such session"), 404;
    storeRefreshFree();
    out["ok"] = true;
    Serial.printf("[capture] session %s deleted\n", id);
    return 200;
}

bool liveGet(bool focus, uint8_t** buf, size_t* len, double* score, double* mean_y, String* preview_path) {
    Lock l;
    if (g_s.active) {
        if (g_s.frames == 0) return *preview_path = "", false;
        char p[48];
        tl::framePath(p, sizeof p, g_s.id, "prev", g_s.frames);
        *preview_path = p;
        return false;
    }
    g_live_focus = focus;
    g_live_until = millis() + LIVE_HOLD_MS;
    if (!g_live_buf) return *preview_path = "", false;
    *buf = (uint8_t*)ps_malloc(g_live_len);
    if (!*buf) return *preview_path = "", false;
    memcpy(*buf, g_live_buf, g_live_len);
    *len = g_live_len;
    *score = g_live_score;
    *mean_y = g_live_mean;
    return true;
}

#ifdef TL_DEBUG
void captureDebugHang() { g_dbg_hang = true; }
void captureDebugCamFail() { g_dbg_camfail = true; }
#endif
