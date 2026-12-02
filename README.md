<p align="center">
  <img src="assets/logo.svg" alt="ARTURION-X1 logo" width="340">
</p>

# ARTURION-X1

**Small rover. Big curiosity.**

ARTURION-X1 is an experimental Mars-inspired rover built by father and son (Artur). It combines 3D-printed mechanisms, a plywood chassis, ESP32 microcontrollers and a browser-based mission control station into an affordable, modular educational robotics platform.

ARTURION stands for **Advanced Robotic Terrain Unit for Remote Inspection, Observation and Navigation**. X1 denotes the first experimental platform.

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
the right. The camera card also takes snapshots and plays the module's audio stream.
Gamepad mapping, camera addresses and language are stored on the rover, so a new
device starts fully configured.
Web assets are minified and gzipped during the build, and the firmware uses a
custom partition table so the application slot is 1.75 MB instead of 1.25 MB.

Build, flash and protocol details, including the local `secrets.h` setup, are
documented in [docs/firmware-core.md](docs/firmware-core.md). Opening
`mission-control/index.html` without a rover runs the same panel in a clearly
labelled simulation mode.

## Camera (navcam)

The camera head is a **Seeed Studio XIAO ESP32S3 Sense**. It does not run
firmware written here: it runs the camera web server that ships with the
Arduino ESP32 core, built for this board, so there was nothing to invent and
nothing to maintain. It already provides the MJPEG stream and single JPEG stills
the panel needs.

- **Project used** — `CameraWebServer` from the Arduino ESP32 core:
  <https://github.com/espressif/arduino-esp32/tree/4.0.0/libraries/ESP32/examples/Camera/CameraWebServer>
  (Apache-2.0, © Espressif Systems), with the Espressif camera driver
  <https://github.com/espressif/esp32-camera>.
- **Seeed's tutorial** for this exact board, including the camera pinout and the
  PSRAM requirement: <https://wiki.seeedstudio.com/xiao_esp32s3_camera_usage/>.
- **Our copy** lives in [firmware/navcam](firmware/navcam). Only what the rover
  runs is vendored: the upstream browser UI (147 kB) and the pin maps of twenty
  other boards are left out. Five changes are marked `ARTURION-X1` — camera
  model, Wi-Fi credentials from a git-ignored `secrets.h`, 640×480 start, a small
  page instead of the upstream UI, and a XIAO-only pin file. Which file belongs
  to whom, and the full Apache-2.0 text, are listed in
  [firmware/navcam/THIRD-PARTY.md](firmware/navcam/THIRD-PARTY.md).
- Build, flash, endpoints and limitations: [firmware/navcam/README.md](firmware/navcam/README.md).

Measured on the board: 640×480 MJPEG at about 25 frames/s (~500 kB/s), stills
15–21 kB. The panel points at `http://<camera-ip>:81/stream` and
`http://<camera-ip>/capture`; both addresses are stored on the rover, so every
device opening the panel inherits them. The camera has no audio endpoint and no
CORS header, so the brightness and motion plots read pixels through the rover's
`/api/snapshot` relay instead of the camera directly.

The microphones on the Sense board were checked and work (PDM on GPIO42/GPIO41,
16 kHz mono), but the upstream firmware does not stream them: quiet room measures
13–36 counts RMS, a sound 200–1700, with a constant offset of about 1 630 counts
that any level meter has to subtract first. Streaming audio would be our own code
to write, not somebody else's to copy.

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
