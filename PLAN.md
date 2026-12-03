# Timelapse: plan (draft v0, before the user's answers)

Local working document (gitignored). Follows the brief's milestones (`esp32-timelapse.md` §6), split into small tasks,
each with what "done" looks like. **Not reviewed:** answer `SPEC.md` §10 first, then a fresh-session review,
then commit `spec and plan v1` (course method). No code before that.

Tracks run in parallel where they do not depend on each other: **A** without the board, **B** on the board
(the user runs each check and reports), **C** at the end.

## Track 0: setup (no code)

| # | Task | Done when |
|---|---|---|
| 0.1 | Ask `SPEC.md` §10, fold the answers into SPEC and this plan | no open question blocks track A or B |
| 0.2 | Independent review in a fresh Claude session ("You did not write them. Find flaws…") | problems listed; the ones that matter folded in |
| 0.3 | Repository: name decided, folder initialised, public repository created (with the user's approval), `.gitignore` keeps working documents local | `spec and plan v1` is the first commit after `.gitignore`; pushed |

## Track A: without the board

| # | Task | Done when |
|---|---|---|
| A1 | `platformio.ini` (S3, 16 MB, OPI PSRAM, LittleFS, partition table per §10 answer), `native` env, folders of brief §2 | `pio run` builds; `pio test -e native` runs an empty test |
| A2 | `lib/core` schedule: absolute frame times, start/end, duration, frame count, daily window across midnight, time zone | native tests: brief §7 cases incl. a window 22:00–06:00 and a session crossing it |
| A3 | `lib/core` exposure ramp (ΔEV clamp, exposure then gain, lock) | native tests: step never above s; converges to target; lock constant |
| A4 | `lib/core` storage estimate and file naming | native tests: frames left for given sizes; names `00001.jpg`…, rollover beyond 99 999 decided |
| A5 | Web app skeleton in `data/` with mock mode (fake sessions, generated frames), dark theme, views of SPEC §4 | `data/index.html` from disk shows every view with mock data |
| A6 | Video player: fps, range, skip | mock session plays; N frames at f fps take N/f s |
| A7 | Deflicker and timestamp overlay (same maths as `lib/core`, in JS) | mock test: one doubled frame corrected within a few % |
| A8 | Export with MediaRecorder (WebM / MP4), batches, progress, cancel, heavy-job warning | an exported file plays; duration N/f; memory stays bounded on a long mock session |

## Track B: on the board

| # | Task | Done when (user reports) |
|---|---|---|
| B1 | Bring-up (M1): serial log, PSRAM size, camera init with the Freenove pinout, OV3660 PID, storage mounted (SD or LittleFS), one photo written | serial lines copied back; the photo's size in bytes |
| B2 | Measure: capture time and JPEG size per resolution and quality | table in SPEC §3, replacing the estimates |
| B3 | Network (M2): station + AP fallback, mDNS, Wi-Fi settings from the app, NTP or phone time | phone reaches `http://timelapse.local` at home and 192.168.4.1 in AP mode; time shown synchronised |
| B4 | Web basics (M3): dashboard, live preview with grid and focus score, settings in NVS | focus score rises when the lens is turned to sharp; settings survive a reboot |
| B5 | Capture engine (M4): sessions, previews, CSV log, start/stop, capture task | test 1 of SPEC §6 (300 frames in 10 min at 2 s, timestamps within tolerance) |
| B6 | Exposure (M5): smooth loop, lock, max exposure/gain, white balance | test 4 of SPEC §6 from the log |
| B7 | Scheduling (M6): scheduled start/end, duration/count, daily window, space estimate, storage full | a window session starts and stops on time; test 3 of SPEC §6 |
| B8 | Sessions UI (M7): list, thumbnails, frame viewer, downloads, ZIP stream | a session downloaded as ZIP opens on the PC with every frame |
| B9 | Video on the real phone (M8) with real sessions | a real session exported and played on the phone |
| B10 | Reliability (M9): watchdog, camera recovery, error count | test 6 of SPEC §6; a forced camera error recovers and is counted |

## Track C: end

| # | Task | Done when |
|---|---|---|
| C1 | Enclosure (M10, brief §5): install OpenSCAD then (recorded for removal), parametric model, STL per part, renders | renders approved by the user; STL exported |
| C2 | README (M11): flashing, first setup, Wi-Fi, focusing, outdoor installation, printing, troubleshooting | a reader can set it up from the README alone |
| C3 | Measured numbers with method (SPEC §9) | values and method in the README and the website |
| C4 | Website (user's words), GitHub Pages, wall card, PROGRESS.md entry in `class-board-2026` | page live, card on the wall, entry pushed on the user's word |
