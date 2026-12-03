#include "camera.h"

#include <Arduino.h>
#include <esp_jpg_decode.h>
#include <img_converters.h>
#include <math.h>

#include "config.h"
#include "focus.h"

// OV3660 registers (OV5640 family; checked on the board in B6): exposure in 1/16 lines over
// 0x3500[3:0], 0x3501, 0x3502; real gain × 16 over 0x350A[1:0], 0x350B; lines per frame (VTS) 0x380E/F.
static const int REG_EXP_H = 0x3500, REG_EXP_M = 0x3501, REG_EXP_L = 0x3502;
static const int REG_GAIN_H = 0x350A, REG_GAIN_L = 0x350B;
static const int REG_VTS_H = 0x380E, REG_VTS_L = 0x380F;

static uint16_t g_pid = 0;
static bool g_rotate180 = false, g_mirror = false;

static sensor_t* sensor() { return esp_camera_sensor_get(); }

bool camInit() {
    camera_config_t c = {};
    c.pin_pwdn = CAM_PIN_PWDN;
    c.pin_reset = CAM_PIN_RESET;
    c.pin_xclk = CAM_PIN_XCLK;
    c.pin_sccb_sda = CAM_PIN_SIOD;
    c.pin_sccb_scl = CAM_PIN_SIOC;
    c.pin_d7 = CAM_PIN_Y9;
    c.pin_d6 = CAM_PIN_Y8;
    c.pin_d5 = CAM_PIN_Y7;
    c.pin_d4 = CAM_PIN_Y6;
    c.pin_d3 = CAM_PIN_Y5;
    c.pin_d2 = CAM_PIN_Y4;
    c.pin_d1 = CAM_PIN_Y3;
    c.pin_d0 = CAM_PIN_Y2;
    c.pin_vsync = CAM_PIN_VSYNC;
    c.pin_href = CAM_PIN_HREF;
    c.pin_pclk = CAM_PIN_PCLK;
    c.xclk_freq_hz = 20000000;
    c.ledc_timer = LEDC_TIMER_0;
    c.ledc_channel = LEDC_CHANNEL_0;
    c.pixel_format = PIXFORMAT_JPEG;
    c.frame_size = FRAMESIZE_QXGA;  // buffer sized for the largest photo
    c.jpeg_quality = 10;
    c.fb_count = 1;
    c.fb_location = CAMERA_FB_IN_PSRAM;
    c.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
    esp_err_t err = esp_camera_init(&c);
    if (err != ESP_OK) {
        Serial.printf("[cam] init failed: 0x%x (%s). Check the ribbon cable and the pinout in config.h\n", err,
                      esp_err_to_name(err));
        return false;
    }
    g_pid = sensor()->id.PID;
    Serial.printf("[cam] sensor PID 0x%04x %s\n", g_pid, g_pid == OV3660_PID ? "(OV3660)" : "(not an OV3660!)");
    camOrientation(g_rotate180, g_mirror);
    return true;
}

void camDeinit() { esp_camera_deinit(); }

bool camReinit() {
    Serial.println("[cam] re-initialising after an error");
    camDeinit();
    delay(100);
    return camInit();
}

uint16_t camPid() { return g_pid; }

static bool setFrame(framesize_t fs, int quality) {
    sensor_t* s = sensor();
    if (!s) return false;
    s->set_quality(s, quality);
    return s->set_framesize(s, fs) == 0;
}

static framesize_t frameSizeOf(tl::Preset p) {
    switch (p) {
        case tl::Preset::High: return FRAMESIZE_UXGA;
        case tl::Preset::Full: return FRAMESIZE_QXGA;
        default: return FRAMESIZE_SVGA;
    }
}

bool camSetPreset(tl::Preset p) { return setFrame(frameSizeOf(p), tl::presetInfo(p).jpeg_quality); }

bool camSetLive() { return setFrame(FRAMESIZE_VGA, 12); }

void camOrientation(bool rotate180, bool mirror) {
    g_rotate180 = rotate180;
    g_mirror = mirror;
    sensor_t* s = sensor();
    if (!s) return;
    // rotation by 180° = vertical flip + horizontal mirror; "mirror" toggles the horizontal one
    s->set_vflip(s, CAM_BASE_VFLIP ^ (rotate180 ? 1 : 0));
    s->set_hmirror(s, CAM_BASE_HMIRROR ^ (rotate180 ? 1 : 0) ^ (mirror ? 1 : 0));
}

camera_fb_t* camGrabFresh(int discard) {
    for (int i = 0; i < discard; i++) {
        camera_fb_t* old = esp_camera_fb_get();
        if (!old) return nullptr;
        esp_camera_fb_return(old);
    }
    return esp_camera_fb_get();
}

void camAuto(bool on) {
    sensor_t* s = sensor();
    if (!s) return;
    s->set_exposure_ctrl(s, on ? 1 : 0);
    s->set_gain_ctrl(s, on ? 1 : 0);
    s->set_whitebal(s, 1);
    s->set_awb_gain(s, 1);
}

// White balance lock through the manual-gain path (0x3406[0] with the R, G, B gains in 0x3400-0x3405), as the
// OV5640-family drivers do; set_whitebal(0) would switch the ISP's AWB block off instead (0x5001[0]).
static const int REG_AWB_GAIN = 0x3400, REG_AWB_MANUAL = 0x3406;
static uint16_t g_wb[3];
static bool g_wb_valid = false;

void camLockWhiteBalance() {
    sensor_t* s = sensor();
    if (!s) return;
    for (int i = 0; i < 3; i++) g_wb[i] = s->get_reg(s, REG_AWB_GAIN + 2 * i, 0xFFFF) & 0x0FFF;
    g_wb_valid = true;
    camReapplyWhiteBalance();
    Serial.printf("[cam] white balance locked: R %u G %u B %u\n", g_wb[0], g_wb[1], g_wb[2]);
}

void camReapplyWhiteBalance() {
    sensor_t* s = sensor();
    if (!s || !g_wb_valid) return;
    for (int i = 0; i < 3; i++) s->set_reg(s, REG_AWB_GAIN + 2 * i, 0xFFFF, g_wb[i]);
    s->set_reg(s, REG_AWB_MANUAL, 0x01, 1);
}

static int reg(int r) { return sensor()->get_reg(sensor(), r, 0xFF); }

bool camReadExposure(tl::ExposureSetting* out, const tl::SensorModel& m) {
    if (!sensor()) return false;
    uint32_t raw = ((reg(REG_EXP_H) & 0x0F) << 16) | (reg(REG_EXP_M) << 8) | reg(REG_EXP_L);
    uint32_t gain16 = ((reg(REG_GAIN_H) & 0x03) << 8) | reg(REG_GAIN_L);
    out->lines = raw >> 4;
    if (out->lines < 1) out->lines = 1;
    out->gain = gain16 < 16 ? 1.0 : gain16 / 16.0;
    out->exposure_us = out->lines * m.line_us;
    out->ev = tl::evOf(out->exposure_us, out->gain);
    return true;
}

void camApplyExposure(const tl::ExposureSetting& e) {
    sensor_t* s = sensor();
    if (!s) return;
    uint32_t raw = e.lines << 4;
    uint32_t gain16 = (uint32_t)lround(e.gain * 16.0);
    s->set_reg(s, REG_EXP_H, 0x0F, (raw >> 16) & 0x0F);
    s->set_reg(s, REG_EXP_M, 0xFF, (raw >> 8) & 0xFF);
    s->set_reg(s, REG_EXP_L, 0xFF, raw & 0xFF);
    s->set_reg(s, REG_GAIN_H, 0x03, (gain16 >> 8) & 0x03);
    s->set_reg(s, REG_GAIN_L, 0xFF, gain16 & 0xFF);
}

tl::SensorModel camSensorModel() {
    tl::SensorModel m;
    if (!sensor()) return m;
    uint32_t vts = (reg(REG_VTS_H) << 8) | reg(REG_VTS_L);
    uint32_t vts2 = (reg(REG_VTS_H) << 8) | reg(REG_VTS_L);
    bool vts_ok = vts == vts2 && vts > 16 && vts < 0x2000;  // two equal reads: no SCCB error
    // frame period: shortest gap between frame-start stamps over a few grabs. With one frame buffer a frame is
    // queued at the next VSYNC and the buffer restarts only at the VSYNC after that, so the gap is 2 periods.
    int64_t best = 0, prev = 0;
    for (int i = 0; i < 5; i++) {
        camera_fb_t* fb = esp_camera_fb_get();
        if (!fb) break;
        int64_t t = (int64_t)fb->timestamp.tv_sec * 1000000 + fb->timestamp.tv_usec;
        esp_camera_fb_return(fb);
        if (prev && t > prev && (best == 0 || t - prev < best)) best = t - prev;
        prev = t;
    }
    if (vts_ok) {
        m.max_lines = vts - 4;
        m.line_us = best > 0 ? (double)best / (2.0 * vts) : 33333.0 / vts;  // else assume 30 fps
    }
    Serial.printf("[cam] VTS %lu lines%s, frame period %lld us, line %.2f us\n", (unsigned long)vts,
                  vts_ok ? "" : " (unreadable)", (long long)(best / 2), m.line_us);
    return m;
}

// ---- decoding ----

struct DecodeCtx {
    const uint8_t* src;
    size_t len;
    // preview + meter
    uint8_t* bgr = nullptr;
    int w = 0, h = 0;
    tl::Meter meter;
    // focus crop
    uint8_t* crop = nullptr;
    int cx0 = 0, cy0 = 0, cs = 0;
};

static size_t readerCb(void* arg, size_t index, uint8_t* buf, size_t len) {
    DecodeCtx* c = (DecodeCtx*)arg;
    if (index >= c->len) return 0;
    if (index + len > c->len) len = c->len - index;
    if (buf) memcpy(buf, c->src + index, len);
    return len;
}

static bool previewWriter(void* arg, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t* data) {
    DecodeCtx* c = (DecodeCtx*)arg;
    if (!data) {
        if (x == 0 && y == 0) {  // start: w, h are the output (scaled) size
            c->w = w;
            c->h = h;
            c->bgr = (uint8_t*)ps_malloc((size_t)w * h * 3);
            return c->bgr != nullptr;
        }
        return true;
    }
    if (!c->bgr) return false;  // the start call's result is ignored by the decoder: allocation may have failed
    for (int j = 0; j < h; j++) {
        int yy = y + j;
        for (int i = 0; i < w; i++, data += 3) {
            int xx = x + i;
            if (xx >= c->w || yy >= c->h) continue;
            uint8_t* d = c->bgr + ((size_t)yy * c->w + xx) * 3;
            d[0] = data[2];  // the camera library's RGB888 is stored B, G, R (checked at bring-up)
            d[1] = data[1];
            d[2] = data[0];
            c->meter.add(tl::luma(data[0], data[1], data[2]), tl::inCentre(xx, yy, c->w, c->h));
        }
    }
    return true;
}

bool camPreviewAndMeter(const uint8_t* jpg, size_t len, int div, int quality, uint8_t** out, size_t* out_len,
                        FrameStats* stats) {
    DecodeCtx c;
    c.src = jpg;
    c.len = len;
    jpg_scale_t scale = div >= 8 ? JPG_SCALE_8X : div >= 4 ? JPG_SCALE_4X : div >= 2 ? JPG_SCALE_2X : JPG_SCALE_NONE;
    esp_err_t err = esp_jpg_decode(len, scale, readerCb, previewWriter, &c);
    bool ok = err == ESP_OK && c.bgr;
    if (ok) {
        stats->mean_y = c.meter.meanY();
        stats->mean_linear = c.meter.meanLinear();
        stats->clipped_pct = c.meter.clippedPct();
        ok = fmt2jpg(c.bgr, (size_t)c.w * c.h * 3, c.w, c.h, PIXFORMAT_RGB888, quality, out, out_len);
        // the library's fixed 128 KB output buffer truncates silently: require a complete JPEG
        if (ok && (*out_len >= 128 * 1024 || *out_len < 4 || (*out)[*out_len - 2] != 0xFF ||
                   (*out)[*out_len - 1] != 0xD9)) {
            free(*out);
            *out = nullptr;
            *out_len = 0;
            ok = false;
        }
    }
    free(c.bgr);
    return ok;
}

static bool cropWriter(void* arg, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t* data) {
    DecodeCtx* c = (DecodeCtx*)arg;
    if (!data) {
        if (x == 0 && y == 0) {
            c->w = w;
            c->h = h;
            c->cs = w < 256 || h < 256 ? (w < h ? w : h) : 256;
            c->cx0 = (w - c->cs) / 2;
            c->cy0 = (h - c->cs) / 2;
            c->crop = (uint8_t*)ps_malloc((size_t)c->cs * c->cs);
            return c->crop != nullptr;
        }
        return true;
    }
    if (!c->crop) return false;
    // skip blocks outside the crop quickly
    if (x + w <= c->cx0 || x >= c->cx0 + c->cs || y + h <= c->cy0 || y >= c->cy0 + c->cs) return true;
    for (int j = 0; j < h; j++) {
        int yy = y + j - c->cy0;
        for (int i = 0; i < w; i++, data += 3) {
            int xx = x + i - c->cx0;
            if (xx < 0 || yy < 0 || xx >= c->cs || yy >= c->cs) continue;
            c->crop[yy * c->cs + xx] = tl::luma(data[0], data[1], data[2]);
        }
    }
    return true;
}

bool camFocusScore(const uint8_t* jpg, size_t len, double* score, double* mean_y) {
    DecodeCtx c;
    c.src = jpg;
    c.len = len;
    esp_err_t err = esp_jpg_decode(len, JPG_SCALE_NONE, readerCb, cropWriter, &c);
    bool ok = err == ESP_OK && c.crop;
    if (ok) {
        *score = tl::focusScore(c.crop, c.cs, c.cs);
        double sum = 0;
        for (int i = 0; i < c.cs * c.cs; i++) sum += c.crop[i];
        *mean_y = sum / (c.cs * c.cs);
    }
    free(c.crop);
    return ok;
}
