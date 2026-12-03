#include "store.h"

#include <LittleFS.h>

bool storeBegin() {
    if (!LittleFS.begin(true, "/littlefs", 10, "spiffs")) {
        Serial.println("[store] LittleFS mount failed");
        return false;
    }
    Serial.printf("[store] LittleFS %.2f MB, %.2f MB free\n", storeTotal() / 1048576.0, storeFree() / 1048576.0);
    return true;
}

fs::FS& storeFs() { return LittleFS; }

const char* storeBackend() { return "flash"; }

uint64_t storeTotal() { return LittleFS.totalBytes(); }

uint64_t storeFree() { return LittleFS.totalBytes() - LittleFS.usedBytes(); }

bool storeMkdirs(const char* path) {
    String p(path), part;
    int from = 1;
    while (true) {
        int slash = p.indexOf('/', from);
        part = slash < 0 ? p : p.substring(0, slash);
        if (!LittleFS.exists(part) && !LittleFS.mkdir(part)) return false;
        if (slash < 0) return true;
        from = slash + 1;
    }
}

bool storeWrite(const char* path, const uint8_t* data, size_t len) {
    File f = LittleFS.open(path, FILE_WRITE);
    if (!f) return false;
    size_t done = f.write(data, len);
    f.close();
    if (done != len) {
        LittleFS.remove(path);
        return false;
    }
    return true;
}

bool storeAppend(const char* path, const char* text) {
    File f = LittleFS.open(path, FILE_APPEND);
    if (!f) return false;
    size_t len = strlen(text);
    bool ok = f.write((const uint8_t*)text, len) == len;
    f.close();
    return ok;
}

bool storeRemoveTree(const char* path) {
    File dir = LittleFS.open(path);
    if (!dir) return false;
    if (!dir.isDirectory()) {
        dir.close();
        return LittleFS.remove(path);
    }
    String child;
    while (true) {
        File f = dir.openNextFile();
        if (!f) break;
        child = String(path) + "/" + f.name();
        bool sub = f.isDirectory();
        f.close();
        if (sub ? !storeRemoveTree(child.c_str()) : !LittleFS.remove(child)) return false;
    }
    dir.close();
    return LittleFS.rmdir(path);
}

bool storeReadJson(const char* path, JsonDocument& doc) {
    File f = LittleFS.open(path, FILE_READ);
    if (!f) return false;
    DeserializationError e = deserializeJson(doc, f);
    f.close();
    return !e;
}

bool storeWriteJson(const char* path, const JsonDocument& doc) {
    String tmp = String(path) + ".tmp";
    File f = LittleFS.open(tmp, FILE_WRITE);
    if (!f) return false;
    size_t n = serializeJson(doc, f);
    f.close();
    if (n == 0) return false;
    LittleFS.remove(path);
    return LittleFS.rename(tmp, path);
}
