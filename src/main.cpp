// esp32-timelapse: a standalone time-lapse camera. See README.md.
#include <Arduino.h>
#include <esp_partition.h>
#include <esp_task_wdt.h>

#include "camera.h"
#include "capture.h"
#include "config.h"
#include "console.h"
#include "net.h"
#include "settings.h"
#include "store.h"
#include "timekeeping.h"
#include "web.h"

static esp_err_t g_wdt_init = ESP_FAIL;

static void printPartitions() {
    esp_partition_iterator_t it = esp_partition_find(ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, nullptr);
    for (; it; it = esp_partition_next(it)) {
        const esp_partition_t* p = esp_partition_get(it);
        Serial.printf("[boot] partition %-8s type %d/%-3d at 0x%06lx, %lu KB\n", p->label, p->type, p->subtype,
                      (unsigned long)p->address, (unsigned long)(p->size / 1024));
    }
    esp_partition_iterator_release(it);
}

// Also called by the console command "info", since the boot log is printed before a PC can listen.
void printBootInfo() {
    Serial.printf("[boot] %s %s, reset reason: %s\n", PROJECT_NAME, FW_VERSION, resetReasonText());
    Serial.printf("[boot] PSRAM %u bytes (%u free), flash %u bytes\n", ESP.getPsramSize(), ESP.getFreePsram(),
                  ESP.getFlashChipSize());
    printPartitions();
    Serial.printf("[boot] watchdog %d s: %s\n", WATCHDOG_TIMEOUT_S, esp_err_to_name(g_wdt_init));
    if (camPid()) Serial.printf("[boot] camera PID 0x%04x\n", camPid());
    else Serial.println("[boot] camera: starting (type \"info\" again in a few seconds)");
}

void setup() {
    Serial.begin(115200);
    Serial.setDebugOutput(true);  // library and driver errors to this USB port too, not to the UART port
    delay(500);
    g_wdt_init = esp_task_wdt_init(WATCHDOG_TIMEOUT_S, true);  // a hung capture task resets the board
    printBootInfo();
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
    consoleLoop();
    delay(20);
}
