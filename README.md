# esp32-timelapse

A standalone time-lapse camera on an ESP32-S3-N16R8-CAM board. The board photographs a scene at a fixed interval,
stores the photos in its internal flash, and serves a web app. A phone uses the app to set up a session, watch
it, and assemble the video on the phone itself. No cloud and no internet are needed. The internet is used only,
when available, to set the clock (NTP).

By semiconda.

## Hardware

- ESP32-S3-N16R8-CAM board (a clone of the Freenove ESP32-S3-WROOM CAM): 16 MB flash, 8 MB PSRAM.
- OV3660 camera module (2048×1536), on the board's ribbon connector.
- A USB-C power supply, permanently connected.

## What it does

- Sessions: a photo every few seconds to every few hours, until stopped, after a number of photos, or after a
  duration. Each photo is due at a fixed time, so delays never add up. A photo that cannot be taken on time is
  logged as missed.
- Three quality presets: Standard 800×600, High 1600×1200, Full 2048×1536. Each photo also gets a small preview
  copy (400×300 or 512×384) for fast browsing and video assembly.
- Exposure adjusted gently from photo to photo (at most 1/3 stop per photo by default), or locked together with
  the white balance for constant light. Exposures are rounded to multiples of 1/120 s to avoid banding under
  60 Hz lights.
- A log per session (`log.csv`): time, exposure, gain, brightness, Wi-Fi signal and any missed photo.
- Video on the phone: frame rate, range, 1 photo out of N, deflicker, date and time overlay, export to MP4 or
  WebM with the browser's own recorder.

## Measured on the board

Indoor scene, 2026-12-03:

| Preset | Photo + preview | Capture time | Shortest reliable interval |
|---|---|---|---|
| Standard 800×600 | 20 to 30 KB | about 1.1 s | 3 s |
| High 1600×1200 | about 92 KB | about 2.9 s | 4 s |
| Full 2048×1536 | about 150 KB | about 4.3 s | 6 s |

The internal flash holds 12.9 MB of photos: a few hundred Standard photos. The app shows how many photos still
fit before and during a session. A microSD card is not supported yet.

At the shortest interval, photos can be missed once the memory is partly full. In two runs at 3 s (Standard)
until the memory was full, none of the first 50 photos was missed, then misses became more frequent as the
memory filled: 44 of 338 and 38 of 307 planned photos in all (2026-12-19). The delay before each photo grew from
about 0.17 s to 0.6 s while the capture itself kept the same time, so saving most likely slows down as the memory
fills. At 10 s, no photo was missed in a 55-minute run.

In a very dark scene, the board uses its longest exposure and a Full photo takes 7 to 8 s to capture, so at 6 s
about one photo in three is missed (2026-12-19). Use 8 s or more for Full in the dark.

## Build and flash

Requires [PlatformIO](https://platformio.org/). Connect the board's USB port labelled OTG (the ESP32-S3's own USB),
not the one labelled UART.

```
pio run -e esp32s3 -t upload
```

The very first upload over a board still running its factory firmware needs download mode: hold BOOT, press and
release RST, release BOOT, then upload. The serial port then appears under a new number. Later uploads work
without the buttons.

The web app in `data/` is packed into the firmware at build time, so updating the firmware keeps the photos.
Flashing a different firmware or partition table erases them.

## First setup

1. Power the board. Without a known home network it opens its own Wi-Fi network `esp32-timelapse`, password
   `timelapse`.
2. Join that network with the phone and open `http://192.168.4.1`.
3. Optionally, in Start → Device settings, enter a home Wi-Fi and save. The board joins it and shows its new
   address on the Home view. If the home Wi-Fi is lost for 30 s, the board opens its own network again and keeps
   photographing. On the home Wi-Fi, the phone keeps its internet while checking the board, any device at home
   can open the app, and the board sets its clock from the internet, so photo times are right even after a
   power cut without a phone opening the app. This mode, and setting the clock from the internet, are written
   but not tested yet.

Notes for phones:
- Android may warn that the board's own network has no internet: choose to stay connected.
- Android Chrome may not open `.local` names: use the address shown on the Home view.
- Keep the screen on during a video export.

The app has no login: anyone on the same Wi-Fi can open it and delete sessions.

## Focusing

Open Preview, switch on Focus mode, and turn the lens slowly. The sharpness score is measured on the centre of
the image at full resolution with the exposure frozen. Stop where it is highest.

## How the code is organised

- `src/`: the firmware. `capture.cpp` runs the photo schedule in its own task, so Wi-Fi and the web app never
  delay a photo. `camera.cpp` drives the OV3660 and makes the preview copies. `web.cpp` serves the app and the
  JSON API. `console.cpp` offers the same API over the USB cable. `net.cpp`, `timekeeping.cpp`, `store.cpp` and
  `settings.cpp` handle Wi-Fi, the clock, the photo storage and the saved settings.
- `lib/core/`: logic without hardware: schedule, exposure control, storage estimate, file names, focus score.
- `data/`: the phone app (plain HTML, CSS and JavaScript, no libraries), with a mock mode.
- `test/test_core/`: unit tests of `lib/core`, run on the board.
- `test/web/`: browser tests of the app and the video maths.
- `scripts/pack_web.py`: packs `data/` into the firmware.
- `tools/`: PC scripts that talk to the board over the USB cable (see Serial console).

## Tests

- On the board: `pio test -e esp32s3 --without-testing` uploads the unit tests, which run when the line `go` is
  sent over the serial port. All 21 pass.
- In a desktop browser, from disk: `test/web/video.test.html` and `test/web/app.test.html`.

## Mock mode

Opening `data/index.html` from disk runs the app with a fake board and fake sessions, for development without
the board.

## Serial console

At 115200 baud on the USB port, `help` lists the commands: status, start, stop, sessions, photos and logs as
base64, live snapshots, and the boot summary (`info`). It answers with the same JSON as the web API.

Two PC scripts in `tools/` use the console, so the board can be tested and its photos copied without joining
its Wi-Fi. They need Python with pyserial, for example PlatformIO's own Python
(`~/.platformio/penv/Scripts/python.exe` on Windows).

- `serial_console.py`: `ports` lists the serial ports, `mon COM5 20` prints everything the board writes for
  20 s, `cmd COM5 "status"` sends one command and prints the answer. Photos and logs in the answer are saved
  to `tools/out/`.
- `fetch_session.py COM5 s0020 333 prev photos/`: copies the log and all 333 previews of session `s0020` into
  `photos/`. Use `full` instead of `prev` for the full-size photos.

Opening the port with these scripts does not restart the board.

## Troubleshooting

- `info` on the serial console repeats the boot summary: memory, partitions, camera ID (0x3660 for the OV3660).
- "camera init failed": check the ribbon cable, with the power off.
- A session that ended by "reboot" shows the reason (power cut, brownout, watchdog) in the session list.
