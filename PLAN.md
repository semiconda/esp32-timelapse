# esp32-timelapse: plan (v1, after the user's answers and the independent review)

Local working document. Follows `SPEC.md` v1 (scope §3). Tasks in **priority order**: if time runs out, the
later ones are dropped first, and the list says what is left. Status: `todo`, `doing`, `done`, `deferred`.

Dependencies: the interface (SPEC §5) and `lib/core` come before the firmware modules that use them; the app
(A5–A8) needs only the interface and can be written in parallel with B. **No flashing today** (user): track B is
written and built today, and run on the board later, each run with the user's OK (it replaces the Fraunhofer
firmware and its data).

## Track 0: method

| # | Task | Done when | Status |
|---|---|---|---|
| 0.1 | Questions asked, answers folded in (SPEC §11) | no open question blocks A or B | done |
| 0.2 | Independent review in a fresh session; every item answered in SPEC §12 (folded in, or deferred with its feature) | SPEC §12 lists each item's fate | done |
| 0.3 | Commit `Spec and plan v1, after review` and push (user: publish v1; unfreeze, commit, push, freeze again) | commit on GitHub before any code commit | todo |

## Track A: without the board (today)

| # | Task | Done when | Status |
|---|---|---|---|
| A1 | `platformio.ini` (S3, 16 MB, OPI PSRAM), `partitions.csv` (nvs, one 3 MB app, LittleFS for photos), build script packing `data/` gzipped into `src/web_assets.h` | `pio run` builds; the build log shows the partition table used, and its offsets and sizes add up to 16 MB (runtime check: B1) | todo |
| A2 | `lib/core` schedule: due times, missed slots (interval/2), end by frames or duration, session IDs, file names | test file compiles (`pio test --without-uploading --without-testing`); cases of SPEC §8 written | todo |
| A3 | `lib/core` exposure: linear metering helpers, controller (k, s_eff by interval), quantiser (lines, gain table, 1/120 s rounding, limits) | same; cases: step ≤ s_eff, converges to L*, lock constant, 2→3 lines quantisation, 60 Hz rounding | todo |
| A4 | `lib/core` storage estimate (reserve, mean of last 10, per preset) and CSV line formatting | same; cases: frames left for given sizes and reserve | todo |
| A5 | App: views of SPEC §7, API client per SPEC §5, mock backend (fake sessions, frames drawn in code), dark theme | browser test: each view shows its listed elements in mock mode from file:// | todo |
| A6 | Player: fps, range, skip, timing maths | browser test: N frames at f fps → N/f s; range and skip select the right frames | todo |
| A7 | Deflicker (centred median, linear light, clamp) and timestamp overlay (corner, size, session time zone) | browser test 5 of SPEC §8 passes | todo |
| A8 | Export: format choice, frames drawn one by one, batches of 20, progress, cancel, frame counting, warnings | browser test: format choice and frame scheduling; real export checked by hand in desktop Edge | todo |
| A9 | README draft (flashing, first setup, Wi-Fi, focusing, phone limits, troubleshooting) for the user to edit | user approves the wording | todo |

## Track B: firmware (written and built today, run on the board later)

| # | Task | Done when (user reports) | Status |
|---|---|---|---|
| B1 | Bring-up: serial log, PSRAM, partition dump at boot, camera init with the Freenove pinout, PID 0x3660, LittleFS mounted, one photo | serial lines copied back | todo (build) |
| B2 | Measure per preset: capture time, photo and preview size, frame period and lines (VTS) | numbers replace SPEC §4.2 estimates | deferred to board |
| B3 | Network: station + AP fallback, mDNS, Wi-Fi settings, NTP, phone time, IP in log and app | phone reaches the app at home and on 192.168.4.1 | todo (build) |
| B4 | Web server serving the packed app and the SPEC §5 API; settings in NVS; live preview and focus mode | focus score rises when the lens is turned to sharp; settings survive a reboot | todo (build) |
| B5 | Capture task: sessions, 2 discarded frames, photo, one decode → preview + metering, log, storage full, reboot closing | test 1 of SPEC §8 | todo (build) |
| B6 | Exposure on the sensor: manual registers, quantiser, calibration of the gain table, lock, anti-banding | test 4 of SPEC §8 | todo (build) |
| B7 | Reliability: task watchdog, camera re-init, error count, debug build fault injection | tests 6 and 8 of SPEC §8 | todo (build) |
| B8 | `pio test` on the board, one run, with the user's OK | all `lib/core` tests pass over serial | deferred to board |
| B9 | Video on both phones with a real session | test 2 of SPEC §8 on Android Chrome and iPhone Safari | deferred to board |

## Track C: end and deferred

| # | Task | Status |
|---|---|---|
| C1 | Measured numbers with method (SPEC §10), README and website | after B |
| C2 | Website (user's words), GitHub Pages, wall card `"extra"`, PROGRESS.md entry, each on the user's word | after B |
| C3 | Box: board holding and cable entry decided with the user, OpenSCAD installed then and recorded for removal | deferred |
| C4 | Deferred features of SPEC §3: microSD, ZIP, scheduled start, daily window, full-size export, slow white balance, captive portal | deferred |
