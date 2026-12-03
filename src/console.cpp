#include "console.h"

#include <Arduino.h>
#include <ArduinoJson.h>

#include "capture.h"
#include "net.h"
#include "settings.h"
#include "storage_math.h"
#include "store.h"
#include "timekeeping.h"
#include "web.h"

void printBootInfo();  // main.cpp

static const char* HELP =
    "commands:\n"
    "  status | settings | set <json> | time <utc_ms>\n"
    "  start <json> | stop | sessions | session <id> | rename <id> <name> | delete <id>\n"
    "  log <id> | frame <id> <n> <full|prev> | snap [focus]\n"
    "  info | heap | ls [path] | reboot"
#ifdef TL_DEBUG
    " | hang | camfail"
#endif
    "\n";

static void printJson(const JsonDocument& doc) {
    serializeJson(doc, Serial);
    Serial.println();
}

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

// One line of base64 (at most 57 bytes in, 76 characters out).
static void printBase64Line(const uint8_t* p, size_t n) {
    char out[80];
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)p[i] << 16;
        if (i + 1 < n) v |= (uint32_t)p[i + 1] << 8;
        if (i + 2 < n) v |= p[i + 2];
        out[o++] = B64[(v >> 18) & 63];
        out[o++] = B64[(v >> 12) & 63];
        out[o++] = i + 1 < n ? B64[(v >> 6) & 63] : '=';
        out[o++] = i + 2 < n ? B64[v & 63] : '=';
    }
    out[o] = 0;
    Serial.println(out);
}

static void dumpBuffer(const char* name, const uint8_t* data, size_t len) {
    Serial.printf("BEGIN %s %u\n", name, (unsigned)len);
    for (size_t i = 0; i < len; i += 57) printBase64Line(data + i, len - i < 57 ? len - i : 57);
    Serial.println("END");
}

static int dumpFile(const char* path, const char* name) {
    File f = storeFs().open(path, FILE_READ);
    if (!f) return 404;
    Serial.printf("BEGIN %s %u\n", name, (unsigned)f.size());
    uint8_t buf[57];
    while (true) {
        size_t n = f.read(buf, sizeof buf);
        if (n == 0) break;
        printBase64Line(buf, n);
    }
    f.close();
    Serial.println("END");
    return 200;
}

static int cmdSnap(bool focus) {
    // ask for live frames for a while so the capture task makes fresh ones, then send the newest
    uint32_t until = millis() + (focus ? 6000 : 2000);
    uint8_t* buf = nullptr;
    size_t len = 0;
    double score = 0, mean = 0;
    String preview;
    while (millis() < until) {
        uint8_t* b = nullptr;
        size_t l = 0;
        if (liveGet(focus, &b, &l, &score, &mean, &preview)) {
            free(buf);
            buf = b;
            len = l;
        } else if (preview.length()) {
            break;  // a session runs: its latest preview instead
        }
        delay(200);
    }
    if (buf) {
        Serial.printf("focus %.4f mean %.1f\n", score, mean);
        dumpBuffer(focus ? "snap-focus.jpg" : "snap.jpg", buf, len);
        free(buf);
        return 200;
    }
    if (preview.length()) return dumpFile(preview.c_str(), "session-latest.jpg");
    return 503;
}

static void cmdHeap() {
    Serial.printf("uptime %lu s\n", (unsigned long)(esp_timer_get_time() / 1000000));
    Serial.printf("internal free %u, min %u, largest %u\n", heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                  heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    Serial.printf("psram free %u, min %u, largest %u\n", heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                  heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM),
                  heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    Serial.printf("storage total %llu, free %llu\n", (unsigned long long)storeTotal(), (unsigned long long)storeFree());
}

static void cmdLs(const String& path) {
    File dir = storeFs().open(path.length() ? path : String("/"));
    if (!dir || !dir.isDirectory()) {
        Serial.println("not a directory");
        return;
    }
    while (File f = dir.openNextFile()) {
        Serial.printf("%s%s %u\n", f.name(), f.isDirectory() ? "/" : "", (unsigned)f.size());
        f.close();
    }
}

static int runCommand(const String& line) {
    int sp = line.indexOf(' ');
    String cmd = sp < 0 ? line : line.substring(0, sp);
    String rest = sp < 0 ? String("") : line.substring(sp + 1);
    rest.trim();
    JsonDocument in, out;

    if (cmd == "help") {
        Serial.print(HELP);
        return 200;
    }
    if (cmd == "status") {
        webStatusJson(out.to<JsonObject>());
        printJson(out);
        return 200;
    }
    if (cmd == "settings") {
        settingsToJson(g_settings, out.to<JsonObject>(), true);
        printJson(out);
        return 200;
    }
    if (cmd == "set" || cmd == "start") {
        if (deserializeJson(in, rest)) {
            Serial.println("{\"error\":\"bad JSON\"}");
            return 400;
        }
        int code = cmd == "set" ? webApplySettings(in.as<JsonObjectConst>(), out) : captureStart(in.as<JsonObjectConst>(), out);
        printJson(out);
        return code;
    }
    if (cmd == "time") {
        bool ok = timeSetFromPhone(atoll(rest.c_str()));
        Serial.printf("{\"ok\":%s,\"source\":\"%s\"}\n", ok ? "true" : "false", timeSource());
        return 200;
    }
    if (cmd == "stop") {
        int code = captureStop(out);
        printJson(out);
        return code;
    }
    if (cmd == "sessions") {
        sessionsList(out.to<JsonArray>());
        printJson(out);
        return 200;
    }
    if (cmd == "session") {
        int code = sessionGet(rest.c_str(), out);
        printJson(out);
        return code;
    }
    if (cmd == "rename") {
        int sp2 = rest.indexOf(' ');
        if (sp2 < 0) return 400;
        String id = rest.substring(0, sp2), name = rest.substring(sp2 + 1);
        if (!sessionIdValid(id.c_str())) return 400;
        int code = sessionRename(id.c_str(), name.c_str(), out);
        printJson(out);
        return code;
    }
    if (cmd == "delete") {
        int code = sessionDelete(rest.c_str(), out);
        printJson(out);
        return code;
    }
    if (cmd == "log") {
        if (!sessionIdValid(rest.c_str())) return 400;
        String path = "/s/" + rest + "/log.csv";
        return dumpFile(path.c_str(), (rest + "-log.csv").c_str());
    }
    if (cmd == "frame") {
        char id[16] = "", size[8] = "";
        unsigned n = 0;
        if (sscanf(rest.c_str(), "%15s %u %7s", id, &n, size) != 3 || !sessionIdValid(id) || n < 1 ||
            (strcmp(size, "full") && strcmp(size, "prev")))
            return 400;
        char path[48], name[48];
        tl::framePath(path, sizeof path, id, size, n);
        snprintf(name, sizeof name, "%s-%06u-%s.jpg", id, n, size);
        return dumpFile(path, name);
    }
    if (cmd == "snap") return cmdSnap(rest == "focus");
    if (cmd == "info") {
        printBootInfo();
        return 200;
    }
    if (cmd == "heap") {
        cmdHeap();
        return 200;
    }
    if (cmd == "ls") {
        cmdLs(rest);
        return 200;
    }
    if (cmd == "reboot") {
        Serial.println("<<< 200");
        Serial.flush();
        delay(200);
        ESP.restart();
    }
#ifdef TL_DEBUG
    if (cmd == "hang") {
        captureDebugHang();
        return 200;
    }
    if (cmd == "camfail") {
        captureDebugCamFail();
        return 200;
    }
#endif
    Serial.print(HELP);
    return 404;
}

void consoleLoop() {
    static String line;
    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c == '\r') continue;
        if (c != '\n') {
            if (line.length() < 2048) line += c;
            continue;
        }
        line.trim();
        if (line.length()) {
            Serial.printf(">>> %s\n", line.c_str());
            int code = runCommand(line);
            Serial.printf("<<< %d\n", code);
        }
        line = "";
    }
}
