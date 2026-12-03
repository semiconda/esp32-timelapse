// OV3660 camera (SPEC §4.5–4.7). Used only by the capture task.
#pragma once
#include <esp_camera.h>

#include "exposure.h"
#include "presets.h"

bool camInit();       // JPEG, one frame buffer in PSRAM, sized for 2048×1536
void camDeinit();
bool camReinit();     // after a capture error
uint16_t camPid();

bool camSetPreset(tl::Preset p);   // frame size and JPEG quality of a preset
bool camSetLive();                 // VGA for the live preview
void camOrientation(bool rotate180, bool mirror);

// A frame taken after the call: `discard` older frames are thrown away first (stale buffer, late settings).
camera_fb_t* camGrabFresh(int discard);

void camAuto(bool on);             // sensor auto exposure, gain and white balance
void camLockWhiteBalance();        // white balance frozen at its current gains (remembered)
void camReapplyWhiteBalance();     // the remembered gains again, e.g. after a camera re-init
bool camReadExposure(tl::ExposureSetting* out, const tl::SensorModel& m);  // current registers
void camApplyExposure(const tl::ExposureSetting& s);                     // manual registers

// Sensor model at the current frame size: lines per frame (VTS) and line time from the frame period.
tl::SensorModel camSensorModel();

struct FrameStats {
    double mean_y = 0, mean_linear = 0, clipped_pct = 0;
};

// Decodes the JPEG once at 1/div scale: re-encodes the preview (caller frees *out) and meters it.
bool camPreviewAndMeter(const uint8_t* jpg, size_t len, int div, int quality, uint8_t** out, size_t* out_len,
                        FrameStats* stats);

// Focus score of the 256×256 full-resolution centre crop (SPEC §4.7).
bool camFocusScore(const uint8_t* jpg, size_t len, double* score, double* mean_y);
