// esp32-timelapse: a standalone time-lapse camera. See README.md.
#include <Arduino.h>
#include <esp_partition.h>
#include <esp_task_wdt.h>

#include "capture.h"
#include "config.h"
#include "net.h"
#include "settings.h"
#include "store.h"
#include "timekeeping.h"
#include "web.h"

static void printPartitions() {
    esp_partition_iterator_t it = esp_partition_find(ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, nullptr);
    for (; it; it = esp_partition_next(it)) {
        const esp_partition_t* p = esp_partition_get(it);
        Serial.printf("[boot] partition %-8s type %d/%-3d at 0x%06lx, %lu KB\n", p->label, p->type, p->subtype,
                      (unsigned long)p->address, (unsigned long)(p->size / 1024));
    }
    esp_partition_iterator_release(it);
}

void setup() {
    Serial.begin(115200);
    delay(500);
    Serial.printf("\n[boot] %s %s, reset reason: %s\n", PROJECT_NAME, FW_VERSION, resetReasonText());
    Serial.printf("[boot] PSRAM %u bytes (%u free), flash %u bytes\n", ESP.getPsramSize(), ESP.getFreePsram(),
                  ESP.getFlashChipSize());
    printPartitions();
    esp_err_t wdt = esp_task_wdt_init(WATCHDOG_TIMEOUT_S, true);  // a hung capture task resets the board
    Serial.printf("[boot] watchdog %d s: %s\n", WATCHDOG_TIMEOUT_S, esp_err_to_name(wdt));
    settingsLoad();
    storeBegin();
    netBegin();
    timeBegin();
    captureBegin();
    webBegin();
    Serial.printf("[boot] ready: http://%s.local or http://%s (AP password \"%s\" unless changed)\n", PROJECT_NAME,
                  netIp().c_str(), AP_DEFAULT_PASSWORD);
}

void loop() {
    netLoop();
    delay(200);
}
