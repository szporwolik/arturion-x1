<p align="center">
  <img src="assets/logo.svg" alt="ARTURION-X1 logo" width="340">
</p>

# ARTURION-X1

**Small rover. Big curiosity.**

ARTURION-X1 is an experimental Mars-inspired rover built by a father and his seven-year-old son, Artur. It combines 3D-printed mechanisms, a plywood chassis, ESP32 microcontrollers and a browser-based mission control station into an affordable, modular educational robotics platform.

ARTURION stands for **Advanced Robotic Terrain Unit for Remote Inspection, Observation and Navigation**. X1 denotes the first experimental platform.

## Why it exists

Artur was seven when we started, and the idea was never to build the best rover
anyone has ever seen. It was to have a good time together and to learn something
at every step: wheels, gears, motors, current, radio, code. That is also why we
gave each other room to get it wrong — a measurement that turns out to be wrong, a
part that does not fit, an idea that looks silly an hour later. Nobody gets told
off for a mistake here: a mistake that is found, understood and written down
teaches more than a plan that happened to work, and this repository carries both.

## Project status

Early design and hardware procurement. The architecture below describes planned capabilities, not a fully assembled or validated rover.

## Planned capabilities

- Four-wheel chassis with two independently controlled DC gearmotors and differential steering.
- Browser-based mission control with keyboard, touch and compatible gamepad input.
- Live FPV video from a dedicated ESP32-S3 camera module.
- Six servo channels: four for a sampling arm and two for camera pan/tilt.
- Ultrasonic ranging, contact bump sensors, lighting and audible alerts.
- Local command watchdog and automatic motor stop on communication loss.
- Modular printed mounts, replaceable gears and interchangeable wheels.
- Offline operation over the rover's own Wi-Fi network.
- Optional simulated mission communication delay and telemetry logging.

## System architecture

```mermaid
flowchart TD
  G[Gamepad / keyboard / touch] --> B[Browser: Mission Control]
  B <-->|WebSocket commands and telemetry| C[ESP32-WROOM-32D Core]
  V[XIAO ESP32-S3 Sense] -->|HTTP MJPEG via rover Wi-Fi| B
  C -. Wi-Fi access point .- V
  C --> D[TB6612FNG motor driver]
  D --> M[Two N20 gearmotors]
  C --> P[PCA9685 servo controller]
  P --> S[Arm and camera servos]
  C --> I[Sensors and bump switches]
  C --> L[ULN2803A lighting driver]
```

The main ESP32 hosts the web interface and handles real-time control. The camera module produces its own JPEG/MJPEG stream; the browser renders it directly. In standalone access-point mode, camera traffic still traverses the main ESP32's Wi-Fi interface, but the core does not decode or re-encode video.

## Hardware overview

| Subsystem | Planned hardware |
|---|---|
| Main controller | ESP32-WROOM-32D development board |
| Camera | Seeed Studio XIAO ESP32-S3 Sense |
| Drive | 2 × GA12-N20, 3–6 V, nominal 100 RPM |
| Motor driver | TB6612FNG dual H-bridge |
| Servos | 6 × Miuzei metal-gear 9 g, nominal 180° |
| Servo controller | PCA9685, 16 channels |
| Lighting driver | ULN2803A |
| Sensors | HC-SR04, lever microswitches; additional modules for experiments |
| Power | 5 V USB power bank, nominal 10,000 mAh / 3 A target |
| Chassis | 400 × 300 × 6 mm plywood |
| Wheels | Four reused SUNLU spools (~200 mm) or plywood discs (150 × 6 mm) |
| Transmission | Replaceable printed spur gears; initial 4:1 reduction candidate |

## Repository layout

```text
arturion-x1/
├── firmware/
│   ├── core/           # Main ESP32 firmware (PlatformIO, HTTP + WebSocket)
│   └── navcam/         # Camera firmware
├── mission-control/    # HTML, CSS and JavaScript frontend
├── hardware/
│   ├── electronics/    # BOM, pinout and wiring notes
│   └── schematics/
├── mechanical/
│   ├── openscad/        # Parametric source models
│   ├── stl/
│   └── 3mf/
├── docs/               # Architecture and build documentation
├── missions/           # Experiments and mission logs
├── assets/             # Logo and shared media
└── README.md
```

The directory layout is in place. The core firmware, the camera and the mission
control panel contain code; the mechanical and hardware folders hold notes and
models only.

## Mission control and core firmware

The `mission-control/` panel is served directly by the core ESP32: it joins the
2.4 GHz Wi-Fi network, opens a WebSocket control channel and streams telemetry
at 10 Hz. The browser links an optional MJPEG camera by address, so a missing
camera never blocks driving or telemetry, and it drives from a gamepad,
keyboard or touch pad with a 300 ms command watchdog on the rover.

The panel speaks Polish and English (switch in the top bar). The drive is armed
only while a deadman input is held — LB on the gamepad or Shift on the keyboard
— and STOP latches a fault. The emergency stop in the status strip cuts the
drive and blocks the arm whatever the pad is doing, and the fault has to be
cleared on purpose before anything moves again. The layout is three columns:
the drive, the camera pan/tilt sliders, the arm sliders and the log on the left,
the image-and-sound card in the middle, and the rover drawings with telemetry on
the right. The camera card also takes snapshots and plays the module's audio stream,
and holds a small picture column next to the frame: five presets (auto, night, dark,
sun, manual), four sliders, seven colour-filter chips, two more chips that toggle the
picture's orientation (mirror and upside down), and a stream group with three sizes
(low, medium, high - low by default) and 1x/2x/4x digital zoom done in the browser: the panel
crops the middle of the frame it already has and scales it up, so the camera is never asked
to do anything, the switch is instant, and 4x is the ceiling because that is already an 80x60
crop out of a 320x240 stream (a saved snapshot is the cropped region at the camera's full
resolution, never an enlarged one). The card
header next to the picture state shows the stream's frames per second and its real
pixel size, and the
shutter is the first button in the picture panel itself, above the presets, saving a
snapshot at the camera's full 1600x1200.
Above the frame two plots describe the picture itself — a brightness histogram and a
motion trace — and the card above them plots the signal strength of both radios. Beside
the three audio plots, in the same shape as the picture card above them — plots stacked in
the left column, one under another, and the sound panel on the right — sit the sound
switch (on by default) and the listening volume, then the gain and filter controls, all
drawn on one fixed decibel
scale, so a quieter room really is a
dimmer picture and the gain knob visibly lifts it. The gain is auto or manual −20…+24 dB
and is printed twice, in decibels and as the plain multiplier (+6 dB is ×2), while one
filter — low-pass, high-pass, band-pass or band-stop — draws its own response curve over
the spectrum and shades what it removes on the spectrogram. The gain and the filter are
computed by the browser, on the sound it plays, so the picture and the speaker always agree
and the camera's processor has nothing to do but send the microphone's raw signal. Every number carries the unit
it was measured in: dBm for signal, dB and × for gain, Hz and kHz for frequency, kl./s for
frame rate, °C for the chip, percent of the picture for brightness and motion.
Only one panel drives: a second one on the same rover takes the sticks when it
connects, and every other panel gets a full-page notice naming the holder with a
"Przejmij sterowanie" button - and stops polling the camera and lets go of the
video and sound, so a spectator never takes the camera from the panel that is
driving. An emergency STOP works from every panel.
On the picture itself the brand, camera pose, camera label and clock sit on small dark
plates with an accent hairline, so they stay readable on a bright sky or a white sheet -
on screen and in saved snapshots alike.
Gamepad mapping, camera addresses and language are stored on the rover, so a new
device starts fully configured.
Web assets are minified and gzipped during the build, and the firmware uses a
custom partition table so the application slot is 1.75 MB instead of 1.25 MB.

Build, flash and protocol details, including the local `secrets.h` setup, are
documented in [docs/firmware-core.md](docs/firmware-core.md). Opening
`mission-control/index.html` without a rover runs the same panel in a clearly
labelled simulation mode.

## Camera and microphone (navcam)

The camera head is a **Seeed Studio XIAO ESP32S3 Sense** running our own firmware
from [firmware/navcam](firmware/navcam). No third-party source code sits in the
repository: the camera and the microphones are reached through the libraries of
the Arduino ESP32 core (`esp_camera`, `ESP_I2S`), and the pin numbers come from
the pin tables Seeed publishes for the expansion board
([camera](https://wiki.seeedstudio.com/xiao_esp32s3_camera_usage/),
[microphone](https://wiki.seeedstudio.com/xiao_esp32s3_sense_mic/)).

It serves the panel directly:

| Address | What it returns |
|---|---|
| `:81/stream` | MJPEG 640×480, paced to 18 fps |
| `:80/capture` | one JPEG still at 1600×1200, whatever the stream size |
| `:82/audio.wav` | endless WAV, 16 kHz mono from the PDM microphones |
| `:80/status` | firmware, address, RSSI, fps, microphone level |
| `:80/settings` | picture settings: presets, brightness, contrast, saturation, sharpness, colour effect, mirror, flip and stream size (`zoom` is accepted but unused — the panel zooms in the browser) |

The camera picks its own network: it tries the home Wi-Fi for 12 seconds and
falls back to the rover's access point at `192.168.4.2`. At home the panel finds
it by name (`http://arturion-x1-cam01.local`) and the video never goes through
the rover; in the yard a phone joined to `ARTURION-X1` reaches the same camera on
the access point. The rover itself is a station *and* an access point at the same
time (`sta+ap`), so both ways of driving work without changing anything.

All answers carry `Access-Control-Allow-Origin: *`, so the panel reads pixels
and sound straight from the camera — the brightness histogram, the motion trace
and the three audio plots work without loading the rover's control loop. The
microphone samples carry a constant offset of about 1 630 counts; the firmware
subtracts the mean of every 16 ms block, without which the level meter would
only ever show the offset.

The rover is driven from this picture, so the video path is trimmed for latency:
the camera grabs the frame *before* waiting for the frame interval, sends it at
JPEG quality 16 (17.6 kB per frame) and writes it in two socket calls; the panel
parses the MJPEG itself and draws it to a canvas, replacing a frame that is still
decoding instead of queueing it, and the brightness and motion plots read that
canvas rather than pulling extra stills.

Measured on the board: **18.2 fps delivered, 0 frames dropped, empty buffer,
first frame 43 ms after the panel asks** (122 ms before the tuning), 26 ms per
frame on the wire, stills 15–22 kB with no failure in 16 back-to-back requests
during video and sound, sound at real-time 32 kB/s. Link quality dominates — the
same code gave 14.8 fps at −77 dBm and 18.2 fps at −54 dBm.
## Firmware updates over Wi-Fi

The first firmware on each board goes in through the cable. After that both the
rover and the camera update over the network, with nothing to press and nothing
to unplug — each listens for `espota` on UDP 3232 (ArduinoOTA) and takes a
password from its git-ignored `secrets.h`:

```powershell
$env:OTA_PASSWORD = "the password from secrets.h"
pio run -e core-ota   -t upload    # rover,   arturion-x1.local
pio run -e navcam-ota -t upload    # camera,  arturion-x1-cam01.local
```

Both boards keep two application slots, so a firmware that fails to boot can
always fall back to the previous one; the camera reports the slot it is running
in `/status` (`"ota":"app0"` or `"app1"`), which flips on every update. Leave the
password out of `secrets.h` and the listener never starts.

`espota` carries the application only, so a panel-only change used to mean a
cable. It does not any more: `POST /api/panel` takes the gzipped bundle, with the
same password in a header, writes it beside the running one and swaps it in only
once the whole file has arrived and looks like gzip:

```powershell
cd firmware/core
pio run -e core -t buildfs        # data/index.html.gz
curl -X POST --data-binary "@data/index.html.gz" `
     -H "Content-Type: application/octet-stream" `
     -H "X-Ota-Password: the password from secrets.h" `
     http://arturion-x1.local/api/panel
```

It answers `{"ok":true,"bytes":61578,"free":315392}` and reboots; measured on the
board, the new panel was on the air 8 s after the request. A wrong password is a
`403` that writes nothing and restarts nothing, and an interrupted upload leaves
the old panel running.

Build, flash, endpoints and limitations: [firmware/navcam/README.md](firmware/navcam/README.md).

## Development roadmap

- [ ] Verify motor stall current, power-bank behavior and actual component masses.
- [ ] Assemble and test a single wheel, hub, shaft and reduction gearbox.
- [ ] Build four-wheel rolling chassis and validate steering on a smooth floor.
- [ ] Bring up motor control, local failsafes and sensors.
- [ ] Implement web mission control and gamepad compatibility tests.
- [ ] Integrate camera and measure video latency and control responsiveness.
- [ ] Build and calibrate the robotic arm and pan/tilt mechanism.
- [ ] Integrate lighting and telemetry; document the first mission.

## Safety and limitations

This is a low-voltage educational prototype, not a ride-on vehicle or a safety-rated autonomous robot. Keep fingers away from gears and servo linkages. Test with wheels raised, supervise children, limit motor and servo current, and provide a physical means of disconnecting power. Do not rely on video, ultrasonic sensing or a browser connection as the sole safety mechanism.

## First mission

**Mission 001 — First Drive:** demonstrate controlled forward/reverse motion, steering and automatic stop on loss of communication.

## License

Not selected yet. No open-source license is implied until one is added by the project owner.
