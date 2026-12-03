#include "web.h"

#include <ArduinoJson.h>
#include <AsyncJson.h>
#include <ESPAsyncWebServer.h>

#include <memory>

#include "capture.h"
#include "config.h"
#include "net.h"
#include "settings.h"
#include "storage_math.h"
#include "store.h"
#include "timekeeping.h"
#include "web_assets.h"

static AsyncWebServer server(80);

static void sendJson(AsyncWebServerRequest* r, int code, const JsonDocument& doc) {
    String body;
    serializeJson(doc, body);
    AsyncWebServerResponse* resp = r->beginResponse(code, "application/json", body);
    resp->addHeader("Cache-Control", "no-store");
    r->send(resp);
}

static void sendError(AsyncWebServerRequest* r, int code, const char* text) {
    JsonDocument doc;
    doc["error"] = text;
    sendJson(r, code, doc);
}

static String param(AsyncWebServerRequest* r, const char* name) {
    return r->hasParam(name) ? r->getParam(name)->value() : String("");
}

static void onStatus(AsyncWebServerRequest* r) {
    JsonDocument doc;
    JsonObject s = doc.to<JsonObject>();
    s["name"] = PROJECT_NAME;
    s["fw"] = FW_VERSION;
    s["uptime_s"] = (uint32_t)(esp_timer_get_time() / 1000000);
    s["reset_reason"] = resetReasonText();
    JsonObject t = s["time"].to<JsonObject>();
    t["set"] = timeIsSet();
    t["source"] = timeSource();
    t["utc_ms"] = utcMs();
    JsonObject w = s["wifi"].to<JsonObject>();
    w["mode"] = netMode();
    w["ssid"] = netSsid();
    w["ip"] = netIp();
    w["rssi"] = netRssi();
    JsonObject st = s["storage"].to<JsonObject>();
    st["backend"] = storeBackend();
    st["total"] = storeTotal();
    st["free"] = storeFree();
    st["reserve"] = tl::reserveBytes(storeTotal());
    captureStatus(s);
    sendJson(r, 200, doc);
}

static void onGetSettings(AsyncWebServerRequest* r) {
    JsonDocument doc;
    settingsToJson(g_settings, doc.to<JsonObject>(), true);
    sendJson(r, 200, doc);
}

static void onPostSettings(AsyncWebServerRequest* r, JsonVariant& json) {
    Settings s = g_settings;
    String err;
    if (!settingsFromJson(json.as<JsonObjectConst>(), s, err)) return sendError(r, 400, err.c_str());
    bool wifi_changed = s.wifi_mode != g_settings.wifi_mode || s.ssid != g_settings.ssid ||
                        s.password != g_settings.password || s.ap_password != g_settings.ap_password;
    g_settings = s;
    settingsSave();
    onGetSettings(r);
    if (wifi_changed) {
        // apply after the response has left
        static esp_timer_handle_t t = nullptr;
        if (!t) {
            esp_timer_create_args_t a = {};
            a.callback = [](void*) { netRestart(); };
            a.name = "netRestart";
            esp_timer_create(&a, &t);
        }
        esp_timer_stop(t);
        esp_timer_start_once(t, 1500000);
    }
}

static void onPostTime(AsyncWebServerRequest* r, JsonVariant& json) {
    int64_t utc = json["utc_ms"] | (int64_t)0;
    JsonDocument doc;
    doc["ok"] = timeSetFromPhone(utc);
    doc["source"] = timeSource();
    sendJson(r, 200, doc);
}

static void onStart(AsyncWebServerRequest* r, JsonVariant& json) {
    JsonDocument out;
    int code = captureStart(json.as<JsonObjectConst>(), out);
    sendJson(r, code, out);
}

static void onStop(AsyncWebServerRequest* r) {
    JsonDocument out;
    int code = captureStop(out);
    sendJson(r, code, out);
}

static void onSessions(AsyncWebServerRequest* r) {
    JsonDocument doc;
    sessionsList(doc.to<JsonArray>());
    sendJson(r, 200, doc);
}

static void onSession(AsyncWebServerRequest* r) {
    JsonDocument doc;
    int code = sessionGet(param(r, "id").c_str(), doc);
    sendJson(r, code, doc);
}

static void onRename(AsyncWebServerRequest* r, JsonVariant& json) {
    JsonDocument out;
    String id = json["id"] | "";
    String name = json["name"] | "";
    if (!sessionIdValid(id.c_str())) return sendError(r, 400, "bad session id");
    int code = sessionRename(id.c_str(), name.c_str(), out);
    sendJson(r, code, out);
}

static void onDelete(AsyncWebServerRequest* r, JsonVariant& json) {
    JsonDocument out;
    String id = json["id"] | "";
    int code = sessionDelete(id.c_str(), out);
    sendJson(r, code, out);
}

static void onFrame(AsyncWebServerRequest* r) {
    String id = param(r, "id");
    long n = param(r, "n").toInt();
    String size = param(r, "size");
    if (!sessionIdValid(id.c_str()) || n < 1 || (size != "full" && size != "prev"))
        return sendError(r, 400, "need id, n >= 1 and size=full or prev");
    char path[48];
    tl::framePath(path, sizeof path, id.c_str(), size.c_str(), (uint32_t)n);
    if (!storeFs().exists(path)) return sendError(r, 404, "no such frame");
    AsyncWebServerResponse* resp = r->beginResponse(storeFs(), path, "image/jpeg");
    resp->addHeader("Cache-Control", "max-age=31536000, immutable");  // a frame never changes
    r->send(resp);
}

static void onLog(AsyncWebServerRequest* r) {
    String id = param(r, "id");
    if (!sessionIdValid(id.c_str())) return sendError(r, 400, "bad session id");
    String path = "/s/" + id + "/log.csv";
    if (!storeFs().exists(path)) return sendError(r, 404, "no such log");
    AsyncWebServerResponse* resp = r->beginResponse(storeFs(), path, "text/csv");
    resp->addHeader("Cache-Control", "no-store");
    r->send(resp);
}

static void onLive(AsyncWebServerRequest* r) {
    bool focus = param(r, "focus") == "1";
    uint8_t* buf = nullptr;
    size_t len = 0;
    double score = 0, mean = 0;
    String preview;
    if (liveGet(focus, &buf, &len, &score, &mean, &preview)) {
        std::shared_ptr<uint8_t> data(buf, free);  // freed when the response is done
        AsyncWebServerResponse* resp =
            r->beginResponse("image/jpeg", len, [data, len](uint8_t* out, size_t max, size_t index) -> size_t {
                size_t n = len - index < max ? len - index : max;
                memcpy(out, data.get() + index, n);
                return n;
            });
        resp->addHeader("Cache-Control", "no-store");
        resp->addHeader("X-Live", "1");
        resp->addHeader("X-Focus", String(score, 4));
        resp->addHeader("X-Mean", String(mean, 1));
        resp->addHeader("Access-Control-Expose-Headers", "X-Live, X-Focus, X-Mean");
        return r->send(resp);
    }
    if (preview.length() && storeFs().exists(preview)) {
        AsyncWebServerResponse* resp = r->beginResponse(storeFs(), preview, "image/jpeg");
        resp->addHeader("Cache-Control", "no-store");
        resp->addHeader("X-Live", "0");
        return r->send(resp);
    }
    sendError(r, 503, "no frame yet, try again");
}

static void addJsonRoute(const char* path, ArJsonRequestHandlerFunction fn) {
    AsyncCallbackJsonWebHandler* h = new AsyncCallbackJsonWebHandler(path, fn);
    h->setMethod(HTTP_POST);
    server.addHandler(h);
}

void webBegin() {
    for (size_t i = 0; i < WEB_ASSET_COUNT; i++) {
        const WebAsset* a = &WEB_ASSETS[i];
        auto send = [a](AsyncWebServerRequest* r) {
            AsyncWebServerResponse* resp = r->beginResponse(200, a->mime, a->data, a->len);
            resp->addHeader("Content-Encoding", "gzip");
            resp->addHeader("Cache-Control", "no-cache");
            r->send(resp);
        };
        server.on(a->path, HTTP_GET, send);
        if (strcmp(a->path, "/index.html") == 0) server.on("/", HTTP_GET, send);
    }
    server.on("/api/status", HTTP_GET, onStatus);
    server.on("/api/settings", HTTP_GET, onGetSettings);
    server.on("/api/sessions", HTTP_GET, onSessions);
    server.on("/api/session", HTTP_GET, onSession);
    server.on("/api/session/stop", HTTP_POST, onStop);
    server.on("/api/frame", HTTP_GET, onFrame);
    server.on("/api/log", HTTP_GET, onLog);
    server.on("/api/live", HTTP_GET, onLive);
    addJsonRoute("/api/settings", onPostSettings);
    addJsonRoute("/api/time", onPostTime);
    addJsonRoute("/api/session/start", onStart);
    addJsonRoute("/api/session/rename", onRename);
    addJsonRoute("/api/session/delete", onDelete);
#ifdef TL_DEBUG
    server.on("/api/debug/hang", HTTP_POST, [](AsyncWebServerRequest* r) {
        captureDebugHang();
        r->send(200, "text/plain", "capture task blocked: the watchdog resets the board");
    });
    server.on("/api/debug/camfail", HTTP_POST, [](AsyncWebServerRequest* r) {
        captureDebugCamFail();
        r->send(200, "text/plain", "camera deinitialised before the next frame");
    });
#endif
    server.onNotFound([](AsyncWebServerRequest* r) { sendError(r, 404, "not found"); });
    server.begin();
    Serial.printf("[web] server on port 80, %u app files\n", (unsigned)WEB_ASSET_COUNT);
}
