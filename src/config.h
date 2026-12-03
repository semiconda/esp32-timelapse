// Names, versions and pins of esp32-timelapse.
#pragma once

#define PROJECT_NAME "esp32-timelapse"  // app title, AP SSID, mDNS name: change here only
#define FW_VERSION "1.0.0"
#define AP_DEFAULT_PASSWORD "timelapse"  // WPA2 needs at least 8 characters

// Freenove ESP32-S3-WROOM CAM pinout (same as CAMERA_MODEL_ESP32S3_EYE). Assumed; checked at bring-up (B1).
#define CAM_PIN_PWDN -1
#define CAM_PIN_RESET -1
#define CAM_PIN_XCLK 15
#define CAM_PIN_SIOD 4
#define CAM_PIN_SIOC 5
#define CAM_PIN_Y9 16
#define CAM_PIN_Y8 17
#define CAM_PIN_Y7 18
#define CAM_PIN_Y6 12
#define CAM_PIN_Y5 10
#define CAM_PIN_Y4 8
#define CAM_PIN_Y3 9
#define CAM_PIN_Y2 11
#define CAM_PIN_VSYNC 6
#define CAM_PIN_HREF 7
#define CAM_PIN_PCLK 13

#define WATCHDOG_TIMEOUT_S 30
