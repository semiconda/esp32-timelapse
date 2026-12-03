// Photo storage on LittleFS (SPEC §4.3, §6). The microSD backend is deferred; callers use only these
// functions so it can be added behind them.
#pragma once
#include <ArduinoJson.h>
#include <FS.h>

bool storeBegin();            // mounts LittleFS (formats it if it cannot be mounted)
fs::FS& storeFs();
const char* storeBackend();   // "flash"
uint64_t storeTotal();
uint64_t storeFree();          // cached: refreshed by storeRefreshFree() after writes and deletions
void storeRefreshFree();       // slow (walks the file system): call outside time-critical code
bool storeMkdirs(const char* path);  // creates each missing level
bool storeWrite(const char* path, const uint8_t* data, size_t len);  // false on a short write (file removed)
bool storeAppend(const char* path, const char* text);
bool storeRemoveTree(const char* path);
bool storeReadJson(const char* path, JsonDocument& doc);
bool storeWriteJson(const char* path, const JsonDocument& doc);  // via a temporary file, then rename
