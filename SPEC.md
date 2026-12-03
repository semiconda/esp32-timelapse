# esp32-timelapse: specification (v1, after the user's answers and the independent review)

Local working document. Written 2026-12-03 from the brief `esp32-timelapse.md` (the vision, step 1 of the course's
AI method), the user's answers (§11) and an independent review in a fresh session (§12). Items marked
**Proposed** are Claude's choices for technical details, open to the user's correction; everything else is the
brief or the user's decision. The brief stays the full feature list; this file says what version 1 does, in
numbers, what the user sees, and how each part is tested.

## 1. What it is

A standalone time-lapse camera: an ESP32-S3 camera board photographs a scene at a fixed interval for hours to
weeks, stores the photos, and serves a web app with which a phone sets it up, watches it, and **assembles the
video on the phone**. No cloud, no AI, no CDN; internet only for optional NTP time. Uses: plants indoors (days to
weeks), outdoor scenes (sky, weather), including at night.

Course frame: an option for Project 3, wall card `"extra"`, done in addition to the Fraunhofer spectrometer and
**independent of it** (no shared code or files; facts about the board may be repeated here).

## 2. Decided

- Board ESP32-S3-N16R8-CAM (Freenove ESP32-S3-WROOM CAM clone), 16 MB flash, 8 MB OPI PSRAM, OV3660 camera
  (2048×1536 max), lens focused by hand. Permanent USB-C power; no battery, no deep sleep, no OTA.
- Name **`esp32-timelapse`** everywhere through one constant (`PROJECT_NAME` in firmware, `project_name` in the
  enclosure model): app title, AP SSID, mDNS `esp32-timelapse.local`, README, box. Author: **semiconda**.
- Wi-Fi: station with AP fallback (default), station only, AP only; mDNS; time by NTP or from the phone.
- One board shared with Fraunhofer, switched by reflashing. Reflashing the other project erases this one's photos.
- Deadline **2026-12-03**. Version 1 is the **core** of §3; the rest of the brief is listed in §3 as deferred.

## 3. Scope of version 1 (user, 2026-12-03: "core v1 today")

**In v1:** capture sessions on internal flash; quality presets with a live estimate of photos left; preview
copies; CSV log; start/stop now; end after a duration or a frame count; exposure loop with lock, maximum
exposure and gain, 60 Hz anti-banding; rotation 180° and mirror; live preview with grid and focus score;
settings in NVS; Wi-Fi station / AP / fallback, mDNS, NTP or phone time; dashboard; sessions list, rename,
delete, thumbnails, full frame, single-frame download, log download; video player (fps, range, skip),
deflicker, timestamp overlay (corner and size), export with MediaRecorder at preview size; storage-full pause;
watchdog and camera re-initialisation with an error count; mock mode.

**Deferred** (after today, in this order unless the user changes it): microSD backend (FAT32, subfolders), ZIP
download, scheduled start/end by date, daily time window, export from full-resolution frames, slowly adapting
white balance, captive portal, the box (§9), and brief §9 (day–night ramp, resume after power cut,
temperature, light control). The storage, schedule and exposure code are structured so these can be added.

**Today on the board: nothing** (user: no flashing today; the board waits for Fraunhofer's bring-up). Today the
firmware must build (`pio run`, and the test firmware must compile), and the app must pass its browser tests
in mock mode. Every on-board check of §8 waits for the user's go-ahead.

## 4. Numbers that shape the design

### 4.1 Video length from capture settings
Video duration = frames / playback fps; frames = capture duration / interval.

| Subject | Interval | Duration | Frames | Video at 30 fps | Fits on internal flash? |
|---|---|---|---|---|---|
| Clouds, sky | 5 s | 15 min | 180 | 6 s | yes, Standard |
| Clouds, sky | 5 s | 2 h | 1 440 | 48 s | no: microSD (deferred) |
| Sunset to night | 10 s | 3 h | 1 080 | 36 s | no: microSD |
| Plant growth | 5 min | 7 days | 2 016 | 67 s | no: microSD |
| Plant growth | 15 min | 30 days | 2 880 | 96 s | no: microSD |

**Version 1 cannot do the long uses**: internal flash holds about 180 Standard frames, i.e. 6 s of video at
30 fps. A 15-minute plant test fits (e.g. 180 frames at 5 s, or 15 h at 5 min). The app shows the calculation
live (frames, duration, video length, photos left) and says before starting when a session will not fit.

### 4.2 Quality presets (user: 3 presets)
The preview copy is made by decoding the photo with the JPEG decoder's built-in 1/2 or 1/4 scaling (the only
cheap sizes) and re-encoding it, so previews are about 400–512 px wide. JPEG quality is fixed per preset.

| Preset | Photo | Preview (scale) | Photo size, first estimate | Frames on flash (≈ 12.5 MB usable) |
|---|---|---|---|---|
| **Standard** (default) | 800×600 | 400×300 (1/2) | 40–80 KB | ≈ 180 |
| High | 1600×1200 | 400×300 (1/4) | 150–300 KB | ≈ 50 |
| Full | 2048×1536 | 512×384 (1/4) | 250–500 KB | ≈ 30 |

Preview copies: about 15–25 KB each (JPEG quality 70 **Proposed**). All sizes are **to be measured at
bring-up** (task B2) and replace these estimates.

### 4.3 Storage
Partition table (user): custom, one 3 MB app slot (no OTA), NVS, and **one LittleFS partition of about
12.9 MB that holds only photos**. The web app is **packed into the firmware** (user: gzipped files from `data/`
turned into a C header at build time), so updating the firmware keeps the photos; `uploadfs` is never used.
Reflashing with a different partition table, or the Fraunhofer firmware, still erases the photos.

- **Reserve:** LittleFS slows down and can fail when nearly full, and the log and `session.json` must stay
  writable. The usable space is the free space minus a reserve of **max(256 KB, 3 %)** (**Proposed**).
- **Estimate:** frames left = (free − reserve) / (photo + preview size), where the size is the mean of the last
  10 frames of the running session, or the preset's nominal size before the first frame. Time left = frames
  left × interval. Shown before and during a session, for each preset.
- **Storage full** (user): when the next frame would not fit, the session **pauses** and the app says so. If
  space is freed (the user deletes older sessions) before the next planned photo, capture continues with that
  photo. Otherwise the session **stops** and keeps everything taken so far. Deleting the active session is
  refused.

### 4.4 Timing and clocks
- **Schedule:** frame k is due at t₀ + k·interval, where t₀ is the session start on the monotonic clock
  `esp_timer_get_time()` (64-bit µs, no wrap; `millis()` is not used). Delays never accumulate.
- **Missed:** if a frame cannot start within **interval / 2** of its due time (**Proposed**), it is logged as
  missed and the next due slot is used. Frame numbers on disk stay consecutive; the log keeps the slot index k.
- **Duration** counts from the start, including missed slots; **frame count** counts saved frames.
- **Settings are frozen** in the session snapshot at start; changes apply to the next session.
- **Wall clock:** UTC = monotonic time + offset, the offset being set by NTP or by the phone. Changing the clock
  never moves the schedule. The log stores `t_ms` (monotonic, since the session start) for every frame;
  `session.json` stores `start_utc_ms` and how it is known. If the clock is set after the start, the start UTC
  is filled in then and every earlier frame gets its true time (start UTC + t_ms); the `synced` column says
  whether the clock was set when the frame was taken.
- **Drift:** the crystal is about ±40 ppm, i.e. up to 3.5 s per day between the schedule and real time
  (≈ 100 s over 30 days). Version 1 accepts it; UTC stamps of synchronised frames stay right because NTP
  corrects the offset.
- **Time zone** (user): chosen from a list when starting a session, opening on the last one used (NVS). Stored
  in `session.json` as an IANA name and its UTC offset in minutes. Logs store UTC only; the app converts for
  display and overlay. The list in v1 holds fixed-offset zones (Asia/Taipei and the others the user needs, no
  daylight saving); daylight saving only matters for the deferred daily window.
- **Session ID:** `s` + a 4-digit counter kept in NVS (`s0001`, `s0002`…), unique even with an unset clock.
  The displayed name defaults to the start date and time, or "Session N" when the clock is unset.
- **Capture time:** one full-resolution JPEG takes some hundreds of ms (to measure, B2), so the shortest
  interval is 1 s, with a preset-dependent minimum shown in the app once measured.

### 4.5 Capture pipeline (one decode per frame)
1. **Fresh frame:** camera in JPEG mode, one frame buffer in PSRAM, grab mode `CAMERA_GRAB_WHEN_EMPTY`. The
   buffered frame may be older than the trigger, so **2 frames are discarded** before the kept one
   (**Proposed**); this also covers new exposure settings, which act 1–2 frames late.
2. Write the photo `full/NNNNNN.jpg`.
3. Decode it once at the preview scale (1/2 or 1/4) to RGB565 in PSRAM (at most 512×384×2 = 384 KB). From this
   image: re-encode the preview `prev/NNNNNN.jpg`, and compute the **mean brightness** for the exposure loop.
4. Append the log line; update the exposure for the next frame.
A full-resolution RGB decode (9.4 MB in RGB888) is never made.

### 4.6 Exposure loop (physics)
- **Linear light:** JPEG pixel values are gamma-encoded. The loop converts each pixel's luma Y (0–255) to
  linear light with the sRGB curve (≈ (Y/255)^2.2, a 256-entry table) and meters the **mean linear light** L
  over the centre-weighted zone (centre 50 % of the image counted twice). Target L* = 0.18 (mid grey, Y ≈ 118).
  Clipped pixels (Y ≥ 250) bias L low; their fraction is logged.
- **Control:** ΔEV = clamp(k·log2(L*/L), −s_eff, +s_eff), with k = 0.5 and s = 1/3 stop (user). Now the error
  is in true stops, so k = 0.5 halves the remaining error at each frame.
- **Step for long intervals:** s_eff = s for intervals up to 60 s, and s × interval / 60 s above that, at most
  2 stops (**Proposed**): at a 15-minute interval a 6-stop change takes 3 frames instead of 18. For indoor plants
  under constant light, the app recommends **lock**.
- **EV and registers:** EV = log2(exposure time × linear gain). The exposure is set in whole sensor lines and the
  gain as a coarse index, and going from 2 to 3 lines is already 0.58 stop. The controller works in continuous
  EV, then a **quantiser** picks (lines, gain index) closest to the wanted EV, longest exposure first, then gain.
  The achieved EV (not the commanded one) is logged. The table from register values to stops is **calibrated on
  the board** (task B6: constant scene, known steps, measured linear brightness). Until calibrated, the
  datasheet nominal values are used and marked so.
- **Mains flicker:** Taiwan's mains are 60 Hz, so lights flicker at 120 Hz. When the exposure is ≥ 1/120 s, it
  is rounded to a whole multiple of 1/120 s (setting: 60 Hz default, 50 Hz, off). Below 1/120 s (daylight)
  banding under artificial light is possible and accepted.
- **Limits:** exposure ≤ the setting "max exposure", ≤ the sensor's longest exposure at that preset (one frame
  period, measured in B2; v1 does not stretch the frame timing), and ≤ interval − capture time. Gain ≤ "max
  gain". How dark a scene v1 can photograph is **measured** (B6) and published; it is not promised.
- **Lock:** freezes exposure, gain and white balance at the values of the moment. In auto mode the sensor's own
  white balance runs (colours may shift; slow white balance is deferred).

### 4.7 Focus score
- Shown in the Preview view when no session runs. **Focus mode** sets the camera to Full (2048×1536), freezes
  exposure and gain (so the noise level stays constant while the lens turns), and decodes only a **256×256
  full-resolution centre crop** (the decoder's per-block callback keeps only those pixels).
- Score = variance of the 4-neighbour Laplacian of the crop's luma / (mean luma)², so it does not change with
  brightness. The best score of the current focus run is shown next to it, and resets when the exposure or
  the scene's mean changes by more than 20 %.

### 4.8 Deflicker (on the phone only)
Only in the app's JavaScript (not in `lib/core`: the firmware never uses it). For frame i with mean linear light
m_i (computed by the app from the preview it draws), the target M_i is the **median** of m over a **centred**
window of w = 9 frames (**Proposed**; setting 3–31). At the start and end of the range the window is shifted to
stay inside the range. The frame is multiplied by g = M_i / m_i in linear light (clamped 0.5–2, user),
through a 256-entry table per frame. A single bright frame is then pulled to its neighbours (the median ignores
it), neighbours stay unchanged, and a slow change such as a sunset is followed without lag. Clipped pixels
cannot be recovered: a real 2× brightening that saturates parts of the frame is only partly corrected.

## 5. Firmware ↔ app interface (contract)

Plain HTTP and JSON, polled by the app (no WebSocket in v1). All times in ms. Errors: HTTP 4xx/5xx with
`{"error": "text"}`.

| Method, path | Request | Response |
|---|---|---|
| GET `/` and static files | | the app, gzipped, from the firmware |
| GET `/api/status` | | see below; the app polls it every 1 s |
| GET `/api/settings` | | `{ wifi:{mode:"sta_ap"/"sta"/"ap", ssid, ap_password, fallback_s}, capture:{preset:"standard"/"high"/"full", interval_s, rotate180, mirror}, exposure:{mode:"auto"/"lock", k, s, max_exposure_ms, max_gain_db, mains_hz}, tz:{name, offset_min} }` (Wi-Fi passwords returned as `""`) |
| POST `/api/settings` | the same object, partial allowed | the full settings; saved in NVS. Wi-Fi changes apply after the response |
| POST `/api/time` | `{ utc_ms }` | `{ ok:true }`; ignored if NTP already set the clock in the last hour |
| POST `/api/session/start` | `{ name, interval_s, preset, end:{type:"none"/"frames"/"duration", value}, tz:{name, offset_min}, exposure:{…} }` | the new session object |
| POST `/api/session/stop` | | the session object |
| GET `/api/sessions` | | `[ session ]`, newest first |
| GET `/api/session?id=` | | `session` |
| POST `/api/session/rename` | `{ id, name }` | `session` |
| POST `/api/session/delete` | `{ id }` | `{ ok:true }`; 409 for the active session |
| GET `/api/frame?id=&n=&size=full/prev` | | `image/jpeg`; n starts at 1 |
| GET `/api/log?id=` | | `text/csv` (§6) |
| GET `/api/live?focus=0/1` | | `image/jpeg` live frame (VGA, or the latest preview copy while a session runs); header `X-Focus` with the score when `focus=1`; header `X-Live: 0` when it is the latest preview copy |

`status` = `{ name, fw, uptime_s, errors, reset_reason, time:{set, source:"ntp"/"phone"/"none", utc_ms},
wifi:{mode:"sta"/"ap", ssid, ip, rssi}, storage:{backend:"flash", total, free, reserve,
estimate:{standard, high, full}}, session:null or session }`.

`session` = `{ id, name, state:"running"/"paused_full"/"done", end_reason:null/"user"/"frames"/"duration"/
"full"/"reboot", preset, width, height, interval_s, tz, start_utc_ms (null if unknown), frames, missed, errors,
bytes, next_due_ms, frames_left, time_left_s }`.

## 6. Files on the device

LittleFS, one folder per session: `/s/<id>/session.json` (the session object plus the frozen settings),
`/s/<id>/log.csv`, `/s/<id>/full/NNNNNN.jpg`, `/s/<id>/prev/NNNNNN.jpg`. Frame numbers have 6 digits and
simply grow to 7 if ever needed; files are found by number, not by sorting names. (FAT32's 65 534 entries per
folder and ZIP64 matter for the deferred microSD and ZIP; they will use subfolders of 10 000 frames.)

`log.csv` columns: `n,k,t_ms,utc_ms,synced,exposure_us,gain_db,ev,mean_y,mean_linear,clipped_pct,rssi,bytes,
capture_ms,status` with status `ok`, `missed` (n empty) or `error:<text>`. UTC is ISO-free (ms since 1970,
UTC); the app formats it in the session's time zone.

At boot, a session found in state `running` or `paused_full` is closed with `end_reason "reboot"` and the
reset reason (watchdog, brownout, power-on) in `session.json` (user: close it and show why; resume is
deferred).

## 7. What the user sees (phone app)

Views: **Dashboard** (state, frames, missed, next photo countdown, last photo, storage backend and space, photos
and time left, clock set or not, Wi-Fi mode, IP and signal, uptime, errors) · **Preview** (live image, grid,
focus mode and score; during a session, the latest photo with a note) · **Start / Settings** (preset with the
live estimate per preset, interval, end, time zone list, exposure, rotation, Wi-Fi, AP password) · **Sessions**
(list, rename, delete, thumbnails, full frame, download a frame, download the log) · **Video** (player with fps
10–60, range, skip, deflicker on/off and window, timestamp overlay on/off, corner, size, export).
Dark theme by default, mobile first, works offline; the IP is always shown.

- **Mock mode:** `data/index.html` opened from disk (file://) runs with fake sessions. To work from file://,
  the app uses classic scripts (no ES modules, no `fetch` of local files), and mock frames are **drawn in code
  onto canvases** (images loaded from file:// would taint the canvas and break `getImageData` and
  `captureStream`). On the device, frames are same-origin images and work the same way.
- **Export:** a canvas recorded with `MediaRecorder`; the format is the first one `MediaRecorder.isTypeSupported`
  accepts among MP4 (H.264), WebM VP9, WebM VP8. Frames are drawn one by one at 1/f s and fetched in batches of
  20 ahead, never all in memory. Recording runs in real time, so export takes as long as the video. The app
  counts the frames drawn and reports any that were late.
- **Phone limits shown in the app or README:** the page is plain `http://`, not a secure context, so the
  screen-on lock is unavailable: the app asks to keep the screen on during export. In AP mode, Android may
  leave a network "without internet": choose "stay connected". Android Chrome may not open `.local` names: use
  the IP. Downloading many full-size photos over Wi-Fi is slow (about 0.3–1 MB/s: 100 Full frames ≈ 40 MB ≈
  1–2 min); the app warns above 20 MB.
- **Access (user):** AP password `timelapse` by default (changeable), no login in the app: anyone on the same
  Wi-Fi can delete sessions; the README says so.

## 8. Tests (how we know it is right)

Predicted without the program, checked on the device (all after the user's go-ahead to flash):
1. **Interval accuracy, against an outside clock:** interval 2 s for 10 min, camera facing a phone showing a
   stopwatch with 1/100 s. Prediction: slots k = 0…299 fall in [0, 600 s), so exactly 300 frames and 0 missed;
   the stopwatch reading in frame n+1 minus frame n is 2.00 s ± 0.05 s for every pair (the screen refresh adds
   ±17 ms), with no trend over the run. During the run a second phone or PC downloads frames and polls the
   dashboard continuously.
2. **Video length:** an export of 300 frames at 30 fps gives a file whose duration is 10.0 s ± 0.2 s (read in
   a desktop player), and the app reports 300 frames drawn, 0 late. Checked in desktop Edge and on both phones
   (user: Android Chrome and iPhone Safari).
3. **Storage estimate:** on internal flash, Standard, 1 s interval: the frames-left value shown at frame 10
   predicts the frames actually saved when storage is full within 10 %, and the session pauses then stops as
   in §4.3.
4. **Exposure:** (a) calibration: constant scene, forced steps of 1/3 stop: the measured linear brightness ratio
   per step is 2^(1/3) ± 0.1 stop; (b) at 1 s interval, cover the lens for 60 s and uncover it: logged EV steps
   never exceed s (plus at most one quantisation step), and the measured brightness is back within 0.1 stop of
   the target within ⌈ΔEV / s⌉ + 3 frames; (c) lock: exposure and gain constant over 50 frames.
5. **Deflicker** (browser): constant mock sequence unchanged within 1 %; one frame at 2× linear light (no
   clipped pixels) comes out within 2 % of its neighbours, and the neighbours change by less than 1 %; a slow
   6-stop ramp over 100 frames is changed by less than 2 % (no lag).
6. **Wi-Fi independence:** pulling the router power during a 2 s session loses no frame; the AP appears after
   the fallback delay ± 5 s.
7. **Time:** without network after a power cut, a new session's frames are marked unsynchronised; opening the
   app sets the clock and the session's start time, and the earlier frames then show their true time.
8. **Reboot and recovery:** a debug build (`-DTL_DEBUG`) adds `/api/debug/hang` (blocks the capture task, the
   watchdog resets the board) and `/api/debug/camfail` (deinitialises the camera). Prediction: after a hang the
   session shows `end_reason "reboot"` with reason watchdog; after `camfail` the next frame fails, the camera is
   re-initialised, the error count goes up by 1 and the frame after that is saved. The ribbon cable is never
   unplugged under power (it can damage the module).

**Unit tests of `lib/core`** (schedule, missed slots, end conditions, exposure controller and quantiser, storage
estimate, file names, session IDs, time conversion): Unity tests run **on the board** in one `pio test` run
(user), which reflashes the shared board: only with the user's OK. Today they must compile
(`pio test --without-uploading --without-testing`).

**Browser tests** (headless Edge, ≥ 500 px wide): deflicker maths, video timing maths, export format choice,
and each view renders its required elements in mock mode (listed in the test file). The narrow phone layout is
checked by the user on the phones (headless Edge cannot go below 500 px). Real MediaRecorder export is checked
by hand (it may not record in headless mode).

## 9. Enclosure (deferred)

Version 1 (user): a simple 3D-printed box holding the board and the camera, the lens uncovered, dimensions from
online sources, the name on it. How the board is held (it has no mounting holes) and how the USB-C cable enters
are **decided with the user at the box step**. Optional later: the outdoor box of brief §5. OpenSCAD and a
slicer are installed only then, and recorded for removal.

## 10. Website, wall, measured numbers

One public repository, one project website (`index.html`, GitHub Pages), a wall card `"extra"`. Website wording
written or approved by the user: impersonal, no em-dash asides, only what exists. Measured numbers (user: all):
interval accuracy (ms, test 1 method), capture time per preset (ms), photo and preview size per preset (KB) and
frames per MB, export speed (real time: frames drawn on time), focus score range, darkest usable scene.

## 11. The user's answers (2026-12-03)

First round: 1 deadline today · 2 wall card `"extra"` · 3 name `esp32-timelapse` · 4 one board, reflashing ·
5 time zone from a list at each session start, opening on the last used · 6 quality toggle with a live
estimate; partition with about 12.9 MB for photos · 7 dimensions from online sources, simple box without
window, outdoor box later · 8 photo plus a small preview copy · 9 MP4 where supported · 10 exposure defaults
k = 0.5, s = 1/3 stop, deflicker clamp 0.5–2 accepted · 11 all measured numbers · 12 storage full: pause, continue
if space is freed before the next photo, else stop and keep everything · no PC unit tests, on the board instead.

After the review: core v1 today (§3) · 3 presets (§4.2) · session closed after any reboot, reason shown ·
Preview shows the latest photo during a session · web app inside the firmware · publish spec and plan v1 ·
AP password `timelapse`, no login · test phones: Android Chrome and iPhone Safari · board holding decided at the
box step · no flashing today · unit tests on the board in one run, later, with the user's OK.

## 12. Independent review (2026-12-03): what changed

Folded in: scope and deferred list (§3); what flash can hold (§4.1); API contract (§5); web app out of the photo
partition (§4.3); one decode per frame, preview sizes (§4.2, §4.5); preview during a session (§7); reboot
behaviour (§6); deflicker by centred median (§4.8); linear-light metering, quantiser and calibration, 60 Hz
anti-banding, interval-dependent step, exposure limits (§4.6); normalised focus on a full-resolution crop with
exposure frozen (§4.7); stale frames (§4.5); clock rules, session IDs, missed threshold (§4.4); reserve and
active-session protection (§4.3); file naming (§6); phone and file:// limits (§7); deflicker only in JS; tests
with outside references and fault injection (§8). Deferred with their feature: FAT32 limits, ZIP64, SD
detection, DST in daily windows, full-size export throughput, captive portal, rotation by 90°.
