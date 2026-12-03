# Timelapse: specification (draft v0, before the user's answers)

Local working document (gitignored). Written 2026-12-03 from the brief `esp32-timelapse.md` (the vision, step 1 of the
course's AI method). **Not reviewed and not agreed yet**: the next step is to ask the user the questions in §10,
fold the answers in, then have a fresh Claude session review this file and `PLAN.md` (course method step 3).
Items marked **Proposed** are Claude's suggestions, not decisions. The brief stays the full feature list; this
file says what it means in numbers, what the user sees, and how each part is tested.

## 1. What it is

A standalone time-lapse camera: an ESP32-S3 camera board photographs a scene at a fixed interval for hours to
weeks, stores the photos (microSD when present, else internal flash), and serves a web app with which a phone
sets it up, watches it, and **assembles the video on the phone**. No cloud, no AI, no CDN; internet only for
optional NTP time. Uses: plants indoors (days to weeks), outdoor scenes (sky, weather), including at night.

Course frame: an option for Project 3 of the course, done in addition to the Fraunhofer spectrometer and
**independent of it** (no shared code or files; facts about the board may be repeated here).

## 2. Decided by the brief

- Board ESP32-S3-N16R8-CAM (Freenove ESP32-S3-WROOM CAM clone), 16 MB flash, 8 MB OPI PSRAM, OV3660 camera
  (2048×1536 max), lens focused by hand. Permanent USB-C power; no battery, no deep sleep, no OTA.
- No microSD card yet: version 1 works from internal flash (LittleFS) and switches to a FAT32 card when one is
  inserted.
- Name not chosen: placeholder `Timelapse`, through one constant (`PROJECT_NAME` in firmware, `project_name` in
  the enclosure model).
- Wi-Fi: station with AP fallback (default), station only, AP only; mDNS; time by NTP or from the phone.
- Features: brief §4 (capture, exposure, storage, web app, video on the phone, reliability). Enclosure: brief §5.
- Version 1 excludes brief §9 (day-night ramp, resume after power cut, temperature, light control), but the
  exposure loop and session state are structured so they can be added.
- Author name wherever one is needed (README, website, wall card, enclosure): **semiconda** (user's standing rule).

## 3. Numbers that shape the design

### Video length from capture settings
Video duration = frames / playback fps; frames = capture duration / interval.

| Subject | Interval | Duration | Frames | Video at 30 fps |
|---|---|---|---|---|
| Clouds, sky | 5 s | 2 h | 1 440 | 48 s |
| Sunset to night | 10 s | 3 h | 1 080 | 36 s |
| Plant growth | 5 min | 7 days | 2 016 | 67 s |
| Plant growth | 15 min | 30 days | 2 880 | 96 s |

The app shows this calculation live in the settings (**Proposed**), so the user picks an interval from the
video length they want.

### Storage
JPEG size depends on the scene and the quality setting; first estimates, **to be measured at bring-up**:
roughly 40–80 KB at 800×600 and 250–500 KB at 2048×1536 (quality 10–12), plus a preview copy (about 15–30 KB
at 640×480 or 10 KB at 320×240).

Internal flash: the default 16 MB partition table (`default_16MB.csv`) keeps two app slots for OTA and leaves
3.375 MB for LittleFS (checked in the installed `default_16MB.csv`). The framework also ships
`large_spiffs_16MB.csv` (6.9 MB) and `app3M_spiffs9M_fact512k_16MB.csv` (9.4 MB). **Proposed:** since there is
no OTA, a custom table with one 3 MB app slot and 12.9 MB of LittleFS, roughly four times the default. Even so, internal flash holds only a few hundred
frames at 800×600 (about 12.9 MB / 70 KB ≈ 180 with previews), which is one short session: the app must say so
before starting.

microSD: a 32 GB card holds about 100 000 frames at 2048×1536 (≈ 300 KB + preview), i.e. weeks at 1-minute
intervals.

### Timing
Frames are scheduled on absolute times (start + k·interval) from a monotonic clock, never "interval after the
previous frame", so delays do not accumulate. A frame that cannot be taken on time is logged as missed, not
shifted. Capture of one full-resolution JPEG takes some hundreds of ms (to measure), so the shortest useful
interval at full resolution is about 1 s, as the brief says.

### Exposure smoothing
The firmware loop measures the mean brightness B of each frame (or a metering zone), compares it with a target
B* and changes the exposure by at most a fixed step per frame, in stops (EV = log2 of exposure × gain):
ΔEV = clamp(k·log2(B*/B), −s, +s), with k and s configurable (**Proposed** defaults: k = 0.5, s = 1/3 stop).
Exposure is lengthened first up to the maximum exposure, then gain up to the maximum gain. Lock mode freezes
exposure, gain and white balance at the values of the moment.

### Focus score
Variance of the Laplacian over the central part of a grayscale preview: higher is sharper. Shown live while
the user turns the lens; the best value seen so far is shown next to it.

### Deflicker (at render time, on the phone)
For frame i with mean brightness m_i, the target is the moving average M_i over a window of w frames; the frame
is multiplied by M_i / m_i (clamped, **Proposed** to 0.5–2). A constant scene stays unchanged; a single bright
frame is pulled back to its neighbours.

## 4. What the user sees (phone app)

Views (brief §4.4, §4.5): **Dashboard** (status, frames, countdown, last photo, storage, time sync, Wi-Fi,
uptime, error count) · **Preview** (live image, rule-of-thirds grid, focus score) · **Settings** (capture,
exposure, schedule, Wi-Fi, time zone) · **Sessions** (list, rename, delete, thumbnails, full frame, download,
ZIP) · **Video** (player with fps, range, skip, deflicker, timestamp overlay, export with MediaRecorder).
Dark theme by default, mobile first, works offline (no CDN; anything vendored into `data/`).

**Mock mode** (brief §7): `data/index.html` opened on a desktop browser from disk runs with fake sessions and
generated frames, so the UI and video export are developed without the device.

## 5. Firmware structure (brief §2, §4.6)

Capture runs in its own task, independent of the web server and Wi-Fi; a hardware watchdog; camera
re-initialisation after errors; serial log at every milestone. Frame buffers in PSRAM, never many full frames in
memory. Pure logic (scheduling, time windows, exposure ramp, storage estimates, file naming, deflicker maths)
in `lib/core/` without Arduino dependencies, unit-tested on the PC (`native` env).

Sessions: one folder per session (`/sessions/<id>/`), frames `00001.jpg`…, previews (**Proposed**
`p00001.jpg` or a `preview/` subfolder), `session.json` (settings snapshot), `log.csv` (frame, timestamp,
synchronised flag, exposure, gain, mean brightness, RSSI; **Proposed:** also a missed-frame flag and an error
column).

## 6. Tests (how we know it is right)

Predicted without the program, checked on the device:
1. **Interval accuracy:** at a 2 s interval for 10 min, exactly 300 frames (±1 at the ends), every timestamp
   within ±50 ms (**Proposed** tolerance) of start + k·2 s, no drift over the run; 0 missed frames while the
   phone browses the web app.
2. **Video length:** an export of N frames at f fps lasts N/f s (e.g. 300 frames at 30 fps = 10.0 s).
3. **Storage estimate:** the predicted frames-left before a session agrees with the frames actually written
   when storage fills, within **Proposed** 10 %.
4. **Exposure smoothing:** covering the lens for 30 s and uncovering it, no consecutive frames differ by more
   than the step limit s in EV (read from the log); in lock mode exposure and gain stay constant.
5. **Deflicker:** a mock sequence with one frame doubled in brightness comes out within a few % of its neighbours.
6. **Wi-Fi independence:** pulling the router power during a 2 s session loses no frame; AP fallback appears
   after the configured delay.
7. **Time:** after a power cut without network, frames are marked unsynchronised and relative timing stays
   right; opening the app sets the time.

Unit tests (native, brief §7): schedule and daily windows across midnight and time zones, exposure ramp,
deflicker, storage estimates, file naming. Mock-mode browser tests for the app and the export.

## 7. Enclosure (brief §5, at the end)

Parametric OpenSCAD, outdoor and rain-resistant: overlapping lid with gasket groove, sealed window with lens
hood, cable entry from below with strain relief, silica gel space, 1/4"-20 tripod nut, strap slots, tilt hinge,
name embossed or engraved, PETG/ASA, no supports where possible, clearance 0.25 mm. Board and camera
dimensions: brief §5 says to ask the user to measure (see §10). Tools (OpenSCAD, a slicer) installed only
when the enclosure is made, and recorded in `handover.md` for removal.

## 8. Website, wall, course

One public repository and one project website (`index.html` at the root, GitHub Pages), a card on the class wall
(`../showcase-2026`). Website wording written or approved by the user: impersonal, no em-dash asides, only
what exists.

## 9. Measured numbers (for the website; to confirm with the user)

**Proposed:** interval accuracy (timestamp error, ms), capture time per frame at each resolution (ms), JPEG
size per resolution (KB) and frames per GB, video export speed on the phone (frames/s), focus score range.

## 10. Questions for the user (ask these first, before any code)

1. **Deadline** for this project (Fraunhofer's was 2026-12-03).
2. **Course frame:** both projects are Project 3. One wall card says `project` `"3"`; is this one also `"3"`,
   or `"extra"`? Its own public repository and website (course rule: one project = one repository)?
3. **Name:** still open; the repository name follows it. Keep `Timelapse` for now?
4. **One board for both projects, or two?** With one board, the firmware is swapped by reflashing (each project
   keeps its own settings layout, but NVS and LittleFS are overwritten).
5. **Time zone default:** the brief says Asia/Singapore (UTC+8); the user is in Taiwan (Asia/Taipei, also UTC+8,
   no daylight saving): keep or change?
6. **Partition table:** accept the proposed single app slot with about 12.9 MB of LittleFS (§3)?
7. **Board and camera dimensions** for the enclosure: measure (brief §5), or take them from online sources as
   for Fraunhofer? **Window material** (acrylic or glass disc, its diameter and thickness)?
8. **Preview size** (640×480 or 320×240) and default capture resolution without SD (brief: e.g. 800×600).
9. **Video export:** which phone and browser (Android Chrome gives WebM, iPhone Safari MP4)? It sets the format
   tests and the "too heavy" warning thresholds.
10. **Exposure defaults** (k, s, maximum exposure and gain) and the deflicker clamp: accept the proposals?
11. **Measured numbers** for the website: which of §9?
12. **Storage full:** stop (default) or allow deleting the oldest session after confirmation?
