<p align="center">
  <img src="assets/logo.svg" alt="ARTURION-X1 logo" width="300">
</p>

# ARTURION-X1

**Small rover. Big curiosity.**

**PL ·** Budujemy ten łazik razem: tata i Artur, który miał siedem lat, gdy zaczęliśmy. Uczymy się mechaniki, elektroniki i programowania — obaj, po drodze, z prawem do pomyłek. To repozytorium jest dokumentacją projektu i pamiątką wspólnie spędzonego czasu.

**EN ·** We are building this rover together: a dad and Artur, who was seven when we started. We are both learning mechanics, electronics and programming as we go, with room to get things wrong. This repository documents the project and keeps a record of our time together.

<p align="center">
  <a href="docs/pics/20261207_012826.jpg">
    <img src="docs/pics/20261207_012826.jpg" alt="ARTURION-X1 on the floor, with plywood wheels, a yellow sampling arm, a rear camera mast and its headlights on" width="480">
  </a>
  <br>
  <em>Wheels, an arm, a camera and lights. Still plenty to learn.</em>
</p>

<p align="center">
  <a href="docs/pics/mission-control.png">
    <img src="docs/pics/mission-control.png" alt="Mission Control in English: function, distance, air and log cards on the left, the signal plot and the image-and-sound card in the middle, the rover drawings, power card and telemetry on the right" width="720">
  </a>
  <br>
  <em>Mission Control, the panel the rover serves over Wi-Fi: the whole rover on one page. The network name and the two LAN addresses are placeholders.</em>
</p>

[Our story](#our-story) · [The rover](#the-rover) · [Build and explore](#build-and-explore) · [Project map](#project-map) · [Engineering notebook](#engineering-notebook)

## Our story

Artur loves taking cardboard boxes and figuring out how to attach wheels to
them. One day he asked me to help, so I 3D-printed some wheel hubs for him.
With a cardboard box and empty filament spools for wheels, it worked — and for
a few minutes, that was enough. Then he asked me to add motors.

That is how it started. What began as another cardboard creation grew into a
Mars-inspired rover, giving us a reason to learn about wheels, gears, motors,
electricity, radio and code together.

The most important rule belongs to both of us: **fun and learning come first,
and mistakes are allowed.** Dad does not have to know every answer. A part that
does not fit or an explanation that turns out to be wrong is worth recording,
along with what we tried next.

### Step 1 · A box on wheels

<p align="center">
  <a href="docs/pics/20261201_204919.jpg">
    <img src="docs/pics/20261201_204919.jpg" alt="The early cardboard rover body with reused filament spools for wheels" width="340" loading="lazy">
  </a>
</p>

Cardboard for the body, reused filament spools for the wheels. This is where the
story starts. The chassis and wheels would change, but this version belongs here
as much as the later one.

### Step 2 · Wires and wheels

| Electronics taking shape | Working on the drive |
|:---:|:---:|
| <a href="docs/pics/20261203_021058.jpg"><img src="docs/pics/20261203_021058.jpg" alt="The controller and wired electronic modules on a prototyping board held in a bench vise" width="340" loading="lazy"></a> | <a href="docs/pics/20261203_021115.jpg"><img src="docs/pics/20261203_021115.jpg" alt="A wheel and gear assembly on the cutting mat, beside a small motor and a gamepad" width="340" loading="lazy"></a> |
| A controller, drivers, current monitors and a growing bundle of wires. | A wheel, gears and a small motor: the drive becoming something we can test. |

The project was becoming several smaller problems we could work on separately:
how to turn a wheel, how to power it, and how to tell it when to stop.

| Rear drive — current CAD render | Front wheel — current CAD render |
|:---:|:---:|
| <a href="docs/renders/drive-rear-wheel.png"><img src="docs/renders/drive-rear-wheel.png" alt="CAD render of the rear driven wheel with the 72-tooth gear, 18-tooth pinion, N20 motor and TPU-shod wheel" width="400" loading="lazy"></a> | <a href="docs/renders/drive-front-wheel.png"><img src="docs/renders/drive-front-wheel.png" alt="CAD render of the front undriven wheel with its single 6002 bearing mount" width="400" loading="lazy"></a> |
| 72T/18T gear pair, N20 motor, bearing housing and TPU-shod wheel in its mounted orientation. | Undriven front axle with a single 6002 bearing mount, washer and M3 screw. |

### Step 3 · From the bench to the floor

<p align="center">
  <a href="docs/pics/20261204_030144.jpg">
    <img src="docs/pics/20261204_030144.jpg" alt="A wheel assembly at the edge of the workbench with a bottle suspended below it for a load experiment" width="340" loading="lazy">
  </a>
</p>

The bottle experiment is part of the learning record, not a calibrated torque
measurement. A bottle on a line makes the question of load very concrete, and the
things on the workbench were coming together into something Artur could drive.

### Step 4 · Room for an arm

<p align="center">
  <a href="docs/pics/20261205_044144.jpg">
    <img src="docs/pics/20261205_044144.jpg" alt="The plywood rover on four wheels with a yellow robotic arm and exposed wiring during assembly" width="440" loading="lazy">
  </a>
</p>

The yellow arm brings new questions: how far a joint can move, what happens when
it carries a load, and how to keep the rover balanced. The arm itself is the
EEZYbotARM MK1 design, printed 1:1 from the published files — the credit and its
licence are in [THIRD-PARTY.md](THIRD-PARTY.md); the software that moves it is
our own. The wiring is still out in the open, with each part accessible while we
work.

### Step 5 · A camera and lights

The rover in the photo at the top has a camera on a mast,
headlights and its name on the body. The photos keep the intermediate versions
visible too. They are part of what we built together.

### Step 6 · Enclosures and a cable harness

With the main parts working, the next step was to give the electronics a home:
enclosures for the boards and a cable harness to organise the wiring. The aim
was to make the rover easier to handle while keeping its parts accessible for
repairs and the next round of experiments.

<p align="center">
  <a href="docs/renders/enclosure-main.png">
    <img src="docs/renders/enclosure-main.png" alt="CAD render of the main controller enclosure with the ESP32, power carrier and second-floor battery board visible through the open front" width="560" loading="lazy">
  </a>
  <br>
  <em>Main controller enclosure (CAD render) — frame, ESP32, power carrier and second-floor battery board, shown open.</em>
</p>

| Front panel — sonar and headlights | Rear panel — tail lights and plate |
|:---:|:---:|
| <a href="docs/renders/panel-front-sonar-led.png"><img src="docs/renders/panel-front-sonar-led.png" alt="CAD render of the front panel with two HC-SR04 sonar transducers and five headlight LEDs" width="400" loading="lazy"></a> | <a href="docs/renders/panel-rear-led.png"><img src="docs/renders/panel-rear-led.png" alt="CAD render of the rear panel with four red tail LEDs and the ARTURION-X1 registration plate" width="400" loading="lazy"></a> |
| HC-SR04 sonar window, two straight and two angled headlights, and a downward LED. | Four red tail LEDs and the ARTURION-X1 PL registration plate. |

<p align="center">
  <a href="docs/renders/servo-connector-box.png">
    <img src="docs/renders/servo-connector-box.png" alt="CAD render of the small servo connector box with eight 3-pin servo headers on its PCB, mounting ears and the lid beside it" width="560" loading="lazy">
  </a>
  <br>
  <em>Servo connector box (CAD render) — the printed housing with its 8-channel 3-pin connector board, mounting ears and lid.</em>
</p>

### Step 7 · Test drives

This was Artur's favourite part: picking up the controller and driving what we
had built together. The software worked well, and the small mechanical
adjustments paid off. The rover responded predictably, and testing became
part of the fun.

### What we took away

ARTURION-X1 runs on a 2S battery borrowed from Artur's RC cars. It drives
predictably and is great fun to play with — a long way from the cardboard box
that started it all.

Building it gave us time together and something we could both be proud of.
Father and son learned a lot about technology and rovers, and also about each
other. Every question, mistake and small success became part of that shared
experience. We set out to put wheels on a box and came away with a rover and
memories of making it together.

**ARTURION-X1: mission accomplished.**

*Original photos: [docs/pics](docs/pics). Click any photo to open the full-size image.*

## The rover

ARTURION-X1 is a working, evolving educational prototype. It drives on a
four-wheel plywood chassis, carries a servo arm and a camera, and is controlled
from a browser on the same local network.

ARTURION stands for **Advanced Robotic Terrain Unit for Remote Inspection,
Observation and Navigation**. X1 is our first experimental platform.

| Part | Its job |
|---|---|
| **Core** — ESP32-WROOM-32D | Hosts Mission Control, handles commands, drive control, sensors and telemetry. |
| **Drive** — two GA12-N20 motors and TB6612FNG | Powers the rear wheels independently for differential steering. |
| **Arm and camera mount** — six servos, PCA9685 | Four joints for the arm (the EEZYbotARM MK1, printed 1:1 — see [third-party notes](THIRD-PARTY.md)); pan and tilt for the camera. |
| **Navcam** — XIAO ESP32-S3 Sense | Sends live video, snapshots and microphone audio directly to the browser. |
| **Mission Control** — HTML, CSS and JavaScript | Polish/English interface with gamepad, keyboard and touch controls, video and telemetry. |
| **Measurements and signals** | Three INA219 current monitors, HC-SR04 distance readout, lighting and a buzzer; optional AHT20/BMP280 air readings. |
| **Structure** | Plywood chassis and wheels, printed parts, removable fasteners and parametric OpenSCAD designs. |
| **Power** | A 2S battery borrowed from Artur's RC cars. |

Both boards join the home Wi-Fi or a phone hotspot. The rover does not create its
own access point. Once built and configured, operation needs a local network,
not an internet connection or a cloud service.

```mermaid
flowchart LR
  Input["Gamepad / keyboard / touch"] --> Browser["Browser: Mission Control"]
  Browser <-->|Commands and telemetry| Core["ESP32 core"]
  Camera["XIAO ESP32-S3 camera"] -->|Video and audio| Browser
  Core --> Drive["Motor driver and rear wheels"]
  Core --> PWM["PCA9685: arm, camera servos and lights"]
  Core <-->|Readings| Sensors["Current monitors and sensors"]
```

The camera has its own firmware and network connection. Its live video goes
straight to the browser, leaving the core to serve the panel and control the
rover.

### Deck accessories

The parametric accessory models also give the rover its general cargo basket
and a three-slot Nerf dart holder. Both renders are in their mounted orientation
on the plywood deck:

| Cargo basket | Nerf dart holder |
|:---:|:---:|
| <a href="docs/renders/cargo-basket.png"><img src="docs/renders/cargo-basket.png" alt="CAD render of the teal-and-gold cargo basket with the engraved motto Small rover. Big curiosity." width="400" loading="lazy"></a> | <a href="docs/renders/nerf-dart-holder.png"><img src="docs/renders/nerf-dart-holder.png" alt="CAD render of the three-slot Nerf dart holder with front vents and mounting ears" width="400" loading="lazy"></a> |
| General cargo basket with the engraved motto. | Three open-bottom guide sockets for Nerf darts, ready for the arm to pick up. |

All 4K renders, their OpenSCAD wrappers and the render script live in
[docs/renders](docs/renders).

## Build and explore

The two boards are separate PlatformIO projects. Start with the guide for the
board you are working on:

| I want to… | Start here |
|---|---|
| Build or flash the main controller, understand commands and telemetry | [Core firmware guide](docs/firmware-core.md) |
| Build or flash the camera, inspect video and audio endpoints | [Navcam guide](firmware/navcam/README.md) |
| Change the browser panel | [mission-control](mission-control) and the [web asset pipeline](docs/firmware-core.md#web-asset-pipeline) |
| Print or adapt a mechanical part | [Mechanical models and measurements](mechanical/README.md) · [CAD renders](docs/renders) |
| Understand the arm's limits and calibration | [Arm calibration](docs/arm-calibration.md) |
| Reproduce a hardware experiment | [Bench tools](tools/bench/README.md) and [recorded results](docs/bench-tests.md) |
| Run firmware logic tests on a PC | [Host tests](tools/host-test/README.md) |
| Understand design decisions, and the traps we already hit | [Engineering notes](docs/engineering-notes.md) |
| Check what is third-party and under which licence | [Third-party work](THIRD-PARTY.md) |

Create each board's local `secrets.h` from its example, then configure the network
credentials there. Keep those files out of Git:

- Core: [include/secrets.example.h](firmware/core/include/secrets.example.h).
- Camera: [src/secrets.example.h](firmware/navcam/src/secrets.example.h).

With PlatformIO installed and both local configurations prepared, these commands
build from the repository root without flashing either board:

```powershell
pio run -d firmware/core -e core
pio run -d firmware/navcam -e navcam
```

The core's build bundles the panel from `mission-control/`; edit those sources,
not the generated files in `firmware/core/data/`. First installation also needs
the panel filesystem, as described in the core guide. Each board has its own
firmware version and update procedure.

To use the configured rover, join the same network and open
`http://arturion-x1.local/`, or the core's IP address if the name does not resolve.
The camera normally uses `arturion-x1-cam01.local`; its address can be changed in
the panel settings. Opening [mission-control/index.html](mission-control/index.html)
locally lets you inspect the interface, but without a rover connection its readings
are not live.

## Project map

```text
firmware/core/          Main ESP32 firmware and panel build pipeline
firmware/navcam/        Camera and microphone firmware
mission-control/       Browser panel sources
mechanical/            Parametric CAD, exports and mechanical notes
hardware/              Electronics and schematic directories
tools/bench/           Hardware experiment scripts
tools/host-test/       Firmware logic tests for the PC
docs/                  Build guides, calibration, measurements and engineering notes
docs/pics/             Our photo story and the Mission Control screenshot
docs/renders/          4K CAD renders and their render sources
assets/                Project logo and shared media
THIRD-PARTY.md         Third-party designs and their licences
```

## Engineering notebook

The detailed notes below keep the wiring, experiments, mistakes and fixes that
shaped the rover. Expand the part you need. Measurements describe the setup and
software used in that experiment, not a guaranteed specification for every build.
For current pin assignments and limits, check the board's configuration alongside
the hardware in front of you.

<details>
<summary><strong>Hardware, wiring and first bench experiments</strong></summary>

### Hardware overview

What is on the board, what the firmware does with it, and what has been
proven on real hardware:

| Subsystem | Part | Mounted | Firmware | Tested on hardware |
|---|---|---|---|---|
| Main controller | ESP32-WROOM-32D, HW-394, 30-pin, USB-C | yes | yes | yes — boots, joins Wi-Fi, serves the panel |
| Motor driver | TB6612FNG | yes | yes — 20 kHz LEDC, 10 bit, ramps, modes | yes — every wheel in every direction, 29-cycle bench run |
| Current monitor | 3 × INA219, R100 (0.1 Ω) shunt | yes | yes — 20 Hz sampling, peaks, energy | yes — currents consistent with the bench runs; still not compared against a meter |
| Lighting driver | ULN2803A | yes | yes — four lamps and the beacon on PCA9685 channels 0–4 | yes — every channel blinked on its own and matched by eye |
| Drive motors | 2 × GA12-N20, 100 RPM | yes | yes — differential mix, soft start | yes — 41–52 mA per wheel at full duty, reversible, symmetric |
| Servo controller | PCA9685 | yes — 0x40; servo signals on PWM8–13, separate arm/camera power branches as described below | yes — 50 Hz, 12-bit, per-joint windows, ramped targets | yes — six channels driven from the bench console and the sweeps |
| Arm servos | 4 × replacement positional micro servos, 9 g class; exact replacement brand not recorded | yes — the original Miuzei MG90S batch was replaced | yes — ramped, hold-to-run, per-joint calibration in `config.h` | yes — see [replacement and calibration notes](docs/arm-calibration.md#servo-replacement) |
| Camera servos | 2 × pan/tilt | yes (mast) | yes — same ramp as the arm | yes — the mast pans and tilts; endpoints set by eye |
| Camera | Seeed XIAO ESP32-S3 Sense | yes (mast) | yes (separate firmware) | yes — stream, stills, audio |
| IMU | MPU6050 | no | no | no |
| Distance | HC-SR04 | yes — VCC 5 V, TRIG GPIO33, ECHO GPIO34 via a 5.6 kΩ / 10 kΩ divider | yes — 10 Hz, interrupt-driven echo, 5-sample median | yes — checked against a ruler; completion confirmed by the owner |
| Bumpers | 3 × lever microswitch | no | no — telemetry sends `null` | no |
| Buzzer | KY-006 passive buzzer | yes — D4/GPIO4, middle pin unconnected | yes — LEDC channel 8, warning pattern, horn, tunes | yes — tunes and motifs recorded through the camera's microphone |
| Power | 2S battery from Artur's RC cars | yes | — | used for test drives; the power-bank notes below describe the earlier setup |
| Chassis | 400 × 300 × 6 mm plywood | yes — four plywood wheels | — | yes — drives on a smooth floor |

#### Power distribution

The rover now uses a 2S battery from Artur's RC cars. The diagram below records
the **earlier 5 V power-bank setup**; it does not describe the battery-to-rail
connections of the current build.

```mermaid
flowchart LR
  PB[Power bank 5 V] --> MB[Distribution block 5 V]
  MB -->|5 V| CORE[ESP32 core, USB-C]
  MB -->|5 V via INA219 0x41| TB[TB6612FNG VM]
  MB -->|5 V via INA219 0x44| ARM[Arm servo rail 5 V]
  MB -->|5 V via INA219 0x45| CAM[Camera servo rail 5 V]
  MB -->|5 V| LED[Lighting branch]
  CORE -->|3.3 V| LOGIC[Logic: TB6612 VCC, PCA9685 VCC, MPU6050]
  TB --> M1[Left N20]
  TB --> M2[Right N20]
  GND[Common ground star] --- PB
```

- The drive, arm and camera-servo rails are separate branches, each behind its own INA219,
  so a stuck servo cannot hide inside a total.
- Motor and servo return currents go to the distribution point, never through
  the controller board.
- The PCA9685 runs with VCC 3.3 V and a **separate** servo supply per group; the
  arm and the camera must not share one V+ rail, or the two current monitors
  measure the sum of both.
- Lighting is fed from its own 5 V branch, outside the monitored servo circuits.
- `STBY` has a 10 kΩ pull-down to ground, so the bridge is inert before the ESP32
  has even booted.

#### ESP32 pinout

| GPIO | Function | Status |
|---|---|---|
| 25 | TB6612 PWMA (**right** wheel, LEDC 20 kHz) | wired |
| 26 | TB6612 AIN1 (right) | wired |
| 27 | TB6612 AIN2 (right) | wired |
| 32 | TB6612 PWMB (**left** wheel, LEDC 20 kHz) | wired |
| 18 | TB6612 BIN1 (left) | wired |
| 19 | TB6612 BIN2 (left) | wired |
| 23 | TB6612 STBY (10 kΩ pull-down) | wired |
| 21 | I²C SDA | wired |
| 22 | I²C SCL | wired |
| 33 | HC-SR04 TRIG | wired |
| 34 | HC-SR04 ECHO (input only, via 5.6 kΩ / 10 kΩ divider) | wired |
| 36 | Bumper 1 (input only, needs a pull-up) | planned |
| 39 | Bumper 2 (input only, needs a pull-up) | planned |
| 35 | Bumper 3 (input only, needs a pull-up) | planned |
| 4 | KY-006 passive buzzer (LEDC channel 8, 10 bit, strapping pin) | wired |
| 2 | Status LED (D2 on the board): no link / no panel / panel / armed | wired |
| 14 | SPI SCK | reserve |
| 13 | SPI MOSI | reserve |
| 17 | SPI MISO | reserve |
| 5 | SPI CS (strapping pin) | reserve |
| 16 | free | — |
| 1, 3 | UART TX/RX | debug console |
| 12, 15 | free, strapping pins | reserve |

GPIO 34–39 are input-only and have no internal pull-ups: every switch there
needs an external resistor. No pin in the table is assigned twice; the pin map
lives in one place, `firmware/core/include/config.h`.

Channel A of the TB6612 is the **right** wheel and channel B the **left**: the
motor leads reach the bridge that way round. `Drive::applyOutputs()` is the only
place that knows it, so `left` and `right` in the protocol, in telemetry and in
the panel keep meaning the rover's own left and right — a positive steering
value still turns the rover the same way whichever channel is which.

GPIO4 is a strapping pin: it is sampled at reset. A passive buzzer is a coil that
draws nothing on its own, so it cannot hold the pin at an unwanted level, but the
firmware still leaves the buzzer's LEDC channel at zero duty until it has booted
before playing the boot chimes described below.

GPIO2 is the blue LED most of these boards carry next to the USB socket (D2 on
the silkscreen), and it is a strapping pin too — so it is touched only in
`setup()`, after the ROM has read its straps. It answers one question from across
the table, and every state is a blink, so a dark board means a board with no
power: **three short blinks** every 2 s = no Wi-Fi link at all, **one short
blink** = on the network with no panel listening, **slow blink** (1 Hz) = a panel
is connected and the wheels are disarmed, **fast blink** (4 Hz) = the drive is
armed. If a particular board wires the LED the other way round,
`STATUS_LED_ACTIVE_HIGH` in `config.h` flips it and nothing else changes.

#### HC-SR04 divider

The HC-SR04 answers a 5 V echo, so it cannot reach an ESP32 pin directly:

```mermaid
flowchart LR
  E[HC-SR04 ECHO, 5 V] -->|R1 5.6 kΩ| N[GPIO34]
  N -->|R2 10 kΩ| G[GND]
  V[VCC 5 V] --> S[HC-SR04]
  T[GPIO33] -->|TRIG, 10 µs| S
```

The installed resistor values, confirmed by the owner, are
**5.6 kΩ and 10 kΩ**, superseding the earlier 68 kΩ / 100 kΩ notes. R1 is between
ECHO and GPIO34; R2 is between GPIO34 and GND. With this arrangement,
`5 V × 10 / (5.6 + 10) ≈ 3.21 V` at GPIO34. This is a nominal calculation,
not a voltage measurement. VCC comes from the 5 V rail and ground is common;
TRIG connects to GPIO33.

#### I²C bus

100 kHz, 3.3 V logic, `Wire.setTimeOut(12 ms)` so a stuck device cannot stall the
control loop.

| Device | Address | Purpose | State |
|---|---|---|---|
| INA219 DRIVE | 0x41 | both drive motors, through the TB6612 | **required** |
| INA219 ARM | 0x44 | four arm servos | **required** |
| INA219 NAVCAM | 0x45 | two camera servos | **required** |
| AHT20 | 0x38 | air temperature and humidity | optional |
| BMP280 | 0x76 or 0x77 | barometric pressure | optional |
| PCA9685 | 0x40 | arm, camera and lighting PWM | optional — mounted |
| MPU6050 | 0x68 | orientation | planned |

The addresses match the solder jumpers on the modules; `0x41`, `0x44` and `0x45`
are read from `config.h` and printed at boot together with a full bus scan.

**Three devices are mandatory; everything else is not.** The INA219 monitors are
the rover's only sense of what its motors, servos and camera are drawing, and the
overload protection is built on them — so a rover that cannot see its own current
is not driven. If any of the three does not answer the panel shows a full-screen
**CHECK ENGINE** card naming the missing addresses, the drive refuses to arm
(`power monitors missing`), and nothing else in the panel is usable until the
monitors come back. A monitor is re-probed every three seconds, so a repaired
connection is picked up by the card's own "Sprawdź ponownie" — no restart needed.

**Optional sensors announce themselves, and silence means gone.** Every device on
this bus that is not one of the three monitors is looked for **once, at boot**:
what answers gets a card in the panel, what does not answer is simply not
mentioned — no dashes, no "sensor missing" warning, no card to scroll past. The
AHT20/BMP280 module is the first of these (its card says `AHT20 + BMP280` and
which of the two answered), and the rule is the one to follow for the next sensor
the young engineer plugs in: probe at boot, publish `present: false` when the
probe fails, and let the panel hide the card.

#### PCA9685 jumpers and power

| what | how | why |
|---|---|---|
| `VCC` / `V+` jumper (2- or 3-pin, next to the screw terminal) | **remove it** | fitted, it ties the servo rail to the logic rail, so six servos would run from the ESP32's 3.3 V regulator. With it off, `V+` comes only from the screw terminal |
| address jumpers `A0…A5` | all open → **0x40** | matches `PCA9685_ADDR 0x40`. `0x41`, `0x44` and `0x45` belong to the three INA219 |
| `OE` | **to GND** | active low, floating is undefined. Nothing drives it yet, so a wire to GND is the honest state; a GPIO can take it later for a hardware servo disable |
| `VCC` pin | **3.3 V** from the ESP32 | logic supply and the board's I²C pull-ups, so the whole bus stays 3.3 V |
| `V+` screw terminal | **not used** for the arm and camera | one rail on the board cannot be two monitored branches. Feed each servo's `+` from its own branch (arm behind INA219 0x44, camera behind 0x45), take `GND` from that branch, and let only the signal come from the PCA9685 |

The last row is what keeps the two current monitors meaningful: with every servo
on the board's own `V+`, the arm and camera rails would measure their sum. Common
ground is still one node — servo `–` goes to its branch ground, and all branch
grounds meet at the distribution star.

Clones differ in header order (`GND OE SCL SDA VCC V+` is the common one), so
read the silkscreen before powering: swapping `VCC` and `V+` puts the servo supply
on the logic pin. Outputs are 3.3 V logic; a servo that ignores commands but
twitches when touched is usually a signal-level or ground problem, not the PCA.

#### PCA9685 channel map

50 Hz, 12-bit. Checked against [the core configuration](firmware/core/include/config.h).
**A PCA9685 output number is not a servo command ID:**
`SERVO_CHANNEL(id) = 8 + id`. The six servo signals moved from PWM0–5 to PWM8–13
when the lighting outputs were separated. PWM0–7 are allocated to the ULN2803A; five lighting channels are
currently used, with PWM5–7 reserved.

| PCA9685 output | Connection | Function | Servo command ID |
|---|---|---|---:|
| PWM0 | ULN2803A 1B → 1C | Yellow beacon: idle heartbeat / active blinking | — |
| PWM1 | ULN2803A 2B → 2C | Position lamp A, on while the rover is powered and running | — |
| PWM2 | ULN2803A 3B → 3C | Stop lamp, on while stationary | — |
| PWM3 | ULN2803A 4B → 4C | Position lamp B, on while the rover is powered and running | — |
| PWM4 | ULN2803A 5B → 5C | Operator-controlled headlights | — |
| PWM5–7 | Allocated to ULN2803A 6B–8B | Reserved lighting outputs; no lamp function assigned | — |
| PWM8 | Servo signal | Arm base | 0 |
| PWM9 | Servo signal | Arm shoulder | 1 |
| PWM10 | Servo signal | Arm elbow | 2 |
| PWM11 | Servo signal | Gripper | 3 |
| PWM12 | Servo signal | Camera pan | 4 |
| PWM13 | Servo signal | Camera tilt | 5 |
| PWM14–15 | Spare | Unassigned | — |

The ULN2803A switches the **lights**, not the servos. Servo signal wires go
directly to PWM8–13; their power comes from the respective monitored branches.
Both the lights and beacon are currently active-high (`LIGHT_ACTIVE_LOW = 0`,
`BEACON_ACTIVE_LOW = 0`). Earlier calibration logs use the channel numbering and
hardware present at that stage; use this map when identifying the current outputs.

**The four driving lamps** (`src/lights.cpp`, channels in `config.h` as
`LIGHT_POSITION_A_CHANNEL`, `LIGHT_STOP_CHANNEL`, `LIGHT_POSITION_B_CHANNEL` and
`LIGHT_HEAD_CHANNEL`) are on for a reason each. The two position lamps are enabled
at boot. The firmware periodically checks the lamp registers and restores the requested
state if they no longer match; they are not simply written once and forgotten.
The stop lamp follows the drive's own
duty - lit while the wheels stand, dark while either side turns - so it cannot disagree
with the motors, and its sense is the owner's ("normalnie świecą, a jak robot jedzie to
gasną"). The headlights are the operator's: the panel chip, the pad binding and the `L`
key all send `{"type":"light","id":"front","on":...}`, which is now wired to the chip
instead of only being remembered. Telemetry carries a `lamps` block with the four states
and the same register readback the beacon has, so a lamp that stays dark while the chip
says full-on is a wiring answer rather than a software guess.

**The single flash of the position lamps when RB is released was a bug in this
firmware, not the supply** (found after the owner pointed out that both
kinds of lamp are LEDs). Releasing a joint calls `pca9685().off(channel)`, and that
call was passing the **joint index** where a channel belongs: joints 0..3 are PCA
channels **8..11**, but the release wrote channels **0, 1, 2 and 3** — the beacon,
both position lamps and the stop lamp — leaving them at `00000000` until the lamp
re-assert beat put them back 250 ms later. The headlights are channel 4 and no joint
id reaches 4, which is exactly why they never blinked. The bug had been there since
the hold/release logic was written and was invisible for as long as channels 0..3
carried nothing; the day the lamps were wired to 1, 2, 3 and 4 it became a visible
flash. Every write in this file now goes through `SERVO_CHANNEL()`.

This is also a lesson about the instruments: `lamps.lostReset` counted thirty
all-zero register reads and the arm rail really had sagged to 4.71 V under 1.44 A
peaks, so the numbers looked like a brownout and were written down as one. They
were two unrelated truths — a rail that moves 240 mV, and a register that was
zeroed on purpose by the wrong channel number. A counter tells you *that*
something happened; only reading the code tells you *who* did it.

**The yellow beacon** (channel 0 = ULN 1B = PWM0, `LIGHT_BEACON` in `config.h`) has two
rhythms. With nothing being driven it is a heartbeat: one 200 ms flash every **two**
seconds, the sign from across the room that the software is alive. The fast blink starts
when **LB or RB is held on the pad** - the same "engines live" signal that makes the
warning beep - and also whenever a joint is actually being driven: 120 ms on, 130 ms off,
about four flashes a second, the way a beacon on a works vehicle looks. It goes dark 400 ms
after the last such signal, which is the hold timeout, and the slow heartbeat resumes.

The lamp chain is +5 V -> resistor -> LED -> **ULN output 1C**,
with **input 1B on PWM0**. It did not obey until the owner pulled the module's **COM**
wire. That is the recorded observation. The earlier explanation that COM
necessarily clamps an LED output was not established by this test and contradicted
the wiring notes below. Keep the observation separate from that diagnosis; verify
the actual module connections and output configuration before changing the wiring.

Telemetry reports `beacon.reg`, the four LED registers read back from the chip (00000000
is the chip's "never switch off" default, 00000010 full off, 00100000 full on), and
{"type":"beacon","mode":"on"|"off"|"auto"} holds the lamp for a wiring check - a lamp
that never changes cannot otherwise be told from a chip that never switched.

**How a light is wired.** The PCA9685 cannot drive an LED directly: an output sinks
about 25 mA and sources less, and it must not be asked to carry a lamp. The ULN2803A
is the switch, and the PCA channel is only its logic input:

```text
+5 V ── R ──|>|── ULN OUT (pin 11..18) ── GND (pin 9)
              LED      ▲
                       │ open collector, pulled to GND when the input is high
PCA9685 LED0..7 ────────┴── ULN IN (pin 1..8)
```

- PCA9685 output → ULN input, one wire per channel, no resistor: the ULN2803A has
  2.7 kΩ in series with each Darlington pair. With 3.3 V logic the input draws about
  0.7 mA and the Darlington's gain turns that into whatever the LED needs, so the
  PCA's own drive capability stops mattering.
- LED anode to +5 V **through its own series resistor**, cathode to the ULN output.
  R = (5 V − Vf − Vce(sat)) / I. Two worked numbers: a 20 mA indicator with a 2.0 V
  red LED and Vce(sat) ≈ 0.9 V gives 105 Ω (use 100 Ω); a 100 mA headlight with the
  same LED gives 21 Ω (use 22 Ω, 0.5 W).
- ULN pin 9 to the common ground, and that ground to the PCA9685's ground and the
  5 V supply's ground. Pin 10 (COM) is the freewheel diode common: it only matters
  for inductive loads, and tying it to +5 V is harmless.
- One Darlington is rated 500 mA and Vce(sat) grows as it heats, so a lamp that
  needs more than ~200 mA wants two channels in parallel or a MOSFET instead.
- **50 Hz is a flicker problem for dimming.** Full on and full off are clean; any
  intermediate duty rides at 50 Hz and the eye sees it. Indicators that only switch
  are fine on the PCA9685. For smooth dimming, either drive the LEDs from ESP32 LEDC
  pins (GPIO 13/14/16/17 are free) or add a second PCA9685 on the same I²C bus with
  its address jumper moved and its prescaler set to ~1 kHz — the chip that runs the
  servos cannot change frequency without moving six joints.

#### First drive on the bench

1. Put the rover on blocks so both wheels turn freely and nothing can drive off
   the table.
2. Power the board and open `http://arturion-x1.local/`. Check the boot log on
   UART 115200: it prints the I²C scan and the three INA219 addresses.
3. Confirm the panel shows three current cards. Without the monitors it shows
   `OFFLINE` and no numbers, which is correct.
4. The panel has no bench motor test any more: check the motors the way you will
   use them, on blocks, with the deadman held. Hold LB (or Shift) with the left
   stick just off centre — the soft start should make the wheel come up gently
   over about half a second rather than snatch. Release: it must stop within
   0.3 s.
5. Watch the DRIVE current while it turns: a free-running N20 at 25 % duty draws
   tens of milliamps; a stalled one climbs into the hundreds.
6. Try forward and backward, then a pivot left and right to check that the
   steering matches the stick. If a wheel turns the wrong way, flip that side in
   `drive_cfg` instead of rewiring.
7. Only when both wheels behave: drive on a smooth floor at low speed. This is
   still a first run, not a mission.

The raw commands the panel used to send (`test_arm`, `test_drive`) still work
over the WebSocket for a bench session from a script; they are documented in
[docs/firmware-core.md](docs/firmware-core.md) and are simply not wired to any
button any more.

Never test on a surface where the rover can fall, and never leave a test armed.

#### First test of the distance sensor

The same card does the sensor, and none of it needs a wheel to turn:

1. With the rover powered, open the panel and find **Odległość**. A sensor that
   answers shows `VALID`, a number and a moving chart; a sensor that does not
   shows `TIMEOUT` or `BRAK CZUJNIKA` with a dash and never a distance.
2. Hold your hand 30 cm in front of the sensor. The number should follow within
   about a third of a second (the median of five samples at 10 Hz) and the gauge
   should sit in the yellow band.
3. Move to 20 cm (orange) and to 10 cm (red). At 10 cm the card says "za blisko".
   Nothing happens to the motors: the sensor is a gauge, and this is the check
   that it stays one — drive with the hand in front of it and the rover must keep
   obeying the sticks.
4. Move your hand away and watch the value return; then take the hand away
   entirely and point the sensor at the ceiling or into a doorway: a reading
   beyond 400 cm is `OUT OF RANGE` and a reading with no echo at all is
   `TIMEOUT`. Neither is shown as free space.
5. With a ruler, compare at 20, 50 and 100 cm from a flat wall. A few centimetres
   of error is normal for this sensor and depends on the wall and the air.

The band edges (50 / 25 / 15 cm) only paint the gauge and the chart. They are
`SONAR_NEAR_CM`, `SONAR_CLOSE_CM` and `SONAR_COLLISION_CM` in `config.h`.

#### First test of the buzzer

The buzzer needs no wheel and no arm, and it is the quickest way to hear whether
the board and the wiring agree:

1. Power the rover and listen: two notes (G5 → B5) mean the board is running,
   and a few seconds later three rising notes (G5 → C6 → E6) mean it is on the
   Wi-Fi. A rover powered before the router is up plays the first and the second
   when the link finally appears. Silence after that is correct — nothing else
   sounds until something asks for it.
2. Hold the gamepad deadman (LB) or Shift on the keyboard: the warning pattern
   starts, 150 ms of tone every half second, and stops the moment the button is
   released. RB does the same, and holding both does not double the sound.
3. Turn the volume up on the rover first: the KY-006 is a small piezo disc, not a
   siren. If it is silent, check the middle pin — only the outer `S` and `-` pins
   are used.
4. Press and hold **Klakson** in the drive card (or `H`, or the pad button bound
   to the horn): the tone changes to a steady, higher pitch, and returns to the
   warning pattern when released if LB is still held. The chip stays lit for as
   long as the rover says it is sounding.
5. Press STOP while the horn is held: everything goes quiet at once. It stays
   quiet after the fault is cleared until something is asked for again.
6. Optional, worth doing once: with the horn held, watch the drive card and the
   charts. The wheels must not twitch, which is the check that the buzzer's timer
   is not the motor's.
7. The low-battery chirp is the one sound you cannot ask for. To hear it, raise
   `LOW_BATTERY_MV` in `config.h` above the rail you are running on (5.00 V while
   the pack sits at 4.92 V), flash, and wait: two soft falling notes every fifteen
   seconds, `power.battery.low` true in telemetry, and the BAT plate on the picture.
   Put the threshold back afterwards — 4.70 V is the value the rover keeps.

</details>

<details>
<summary><strong>Mission Control, sensors, camera and microphone</strong></summary>

### Mission control and core firmware

The `mission-control/` panel is served directly by the core ESP32: it joins the
2.4 GHz Wi-Fi network, opens a WebSocket control channel and streams telemetry
at 10 Hz. The browser links an optional MJPEG camera by address, so a missing
camera never blocks driving or telemetry, and it drives from a gamepad,
keyboard or touch pad with a 300 ms command watchdog on the rover.

The panel speaks Polish and English (switch in the top bar). The drive is armed
only while a deadman input is held — LB on the gamepad or Shift on the keyboard —
and STOP latches a fault. The emergency stop in the status
strip cuts the drive and blocks the arm whatever the pad is doing, and the fault
has to be cleared on purpose before anything moves again. The layout is three columns:
the function card, the distance card, the air card and the log on the left,
the signal plot and the image-and-sound card in the middle, and the rover drawings
with the power card and telemetry on the right. The pad owns both the wheels and the
arm (LB drives and aims the camera, RB works the arm), so the panel carries no
sliders and no on-screen stick for them; the left column is spent on measurements
instead, and the card that used to hold the stick is now just three buttons:
headlights, horn and clear-fault. A credit line under the grid names the two
builders, links to this repository and prints both firmware versions — the rover's
from telemetry and the camera's from its `/status` — in amber whenever the two
disagree. Outside the arm mode the D-pad carries the
things a hand reaches for without looking: its left key switches the headlights and
its top and bottom keys step the display zoom one click per press (1x → 2x → 4x and
back, no wrap-around), while a click of the right stick puts the camera back in the
middle. Under RB the horizontal pair turns the arm base as it always did, so the
zoom stands aside there. The camera card also takes snapshots and
plays the module's audio stream, and holds a small picture column next to the
frame: five presets (auto, night, dark,
sun, manual), four sliders, seven colour-filter chips, two more chips that toggle the
picture's orientation (mirror, and upside down — unlit on a normal boot, because the
camera's own mount is already corrected inside the navcam and the chip only lights when
the picture is deliberately stood on its head), and a stream group with three sizes
(low, medium, high - low by default) and 1x/2x/4x digital zoom done in the browser: the panel
crops the middle of the frame it already has and scales it up, so the camera is never asked
to do anything, the switch is instant, and 4x is the ceiling because that is already an 80x60
crop out of a 320x240 stream (a saved snapshot is the cropped region at the camera's full
resolution, never an enlarged one). The card
header next to the picture state shows the stream's frames per second and its real
pixel size, and the
shutter is the first button in the picture panel itself, above the presets, saving a
snapshot at the camera's full 1600x1200.
**A preset stays a preset.** `Auto`, `Noc`, `Ciemno` and `Słońce` are bundles the
camera applies itself, so the panel sends the name and nothing else; a mirror or
flip click and a stream-size change carry the current preset with them, because
orientation and resolution are not part of any bundle. Only a slider or a colour
filter moves the camera to `manual`, which is what those controls mean. Before
2026-12-07 every one of those clicks sent `preset=manual`, so a running `Auto`
quietly fell off the moment somebody turned the picture over — the operator saw
a preset chip that would not stay lit.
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
When the rover link is not delivering telemetry a small popup sits at the bottom
of the screen — `Brak połączenia z łazikiem — próbuję ponownie…` — and stays
until frames come back; there is no separate "simulation mode" any more. A
socket that opened is not a working link: the panel only goes online when a
telemetry frame arrives, so a brief hiccup shows one popup instead of a mode the
panel appears to enter, and the telemetry card labels its numbers `brak łącza`
while they are not live. The card itself is the rover's health rather than a
dashboard: address, uptime, RAM, flash, CPU load, chip temperature, connected
panels, and the same five for the camera in its own group. The network name is a
pill in the header, between the link state and the pad, because it is one fact
about one network; the signal strength lives in the `Łączność` plot; and the two
firmware versions live in the footer, so none of the three is printed twice.
On its side the rover watches its own writes and lowers
the telemetry rate when they start to wait (`net` in the frame), because a frame
that is not sent cannot stall the control loop.
Only one panel drives: a second one on the same rover takes the sticks when it
connects, and every other panel gets a full-page notice naming the holder with a
"Przejmij sterowanie" button - and stops polling the camera and lets go of the
video and sound, so a spectator never takes the camera from the panel that is
driving. An emergency STOP works from every panel.
On the picture itself the brand, camera pose, camera label and clock sit on small dark
plates with an accent hairline, so they stay readable on a bright sky or a white sheet -
on screen and in saved snapshots alike. The pose reads in degrees from **-90 to +90**, with
0 the middle of the travel, which is the commanded range and not a measured mechanical angle -
nobody has put a protractor on that bracket, so the panel never prints it as a measurement.
The tilt sign is inverted, once, in one place: the camera is bolted to its mast nose-down and
the tilt servo is not mirrored in firmware, so a rising servo value lifts the lens and the
panel prints a negative angle for it — and turns the side-view drawing the same way, so the
number and the picture cannot disagree. Measured by commanding servo 5 to 30 % and then 70 %
and comparing two stills.
When the rover reports that the pack is sagging, the same corner grows a small **BAT** plate
above the camera label: a battery cell filled in proportion to the voltage and the number
behind it (`BAT 4.62 V`), amber while the rail is merely low and pulsing red under 4.50 V.
It is drawn from the rover's verdict, so a healthy rover shows no plate at all and the frame
looks exactly as it did before the feature existed.
Gamepad mapping, camera addresses and language are stored on the rover, so a new
device starts fully configured.
Web assets are minified and gzipped during the build, and the firmware uses a
custom partition table so the application slot is 1.75 MB instead of 1.25 MB.

#### Power monitoring

The right column carries a **Zasilanie** card with three charts — Drive, Arm and
Camera — each fed by its own INA219 at 0.1 Ω. It has two sizes, chosen with the
`Kompakt` / `Szczegóły` chips in its header and remembered on the device:
**Kompakt** (the default) shows each circuit's current, its status pill and a short
trend, **Szczegóły** adds the rail voltage, the power, the session peak, the charge,
the energy, the plot caption and the two reset buttons. Either way a card keeps the
15/30/60/120 s windows, the pause and an ONLINE / STALE / OFFLINE / OVERLOAD pill.
The dashed line on each chart is the overload threshold,
and a latched alarm is named in red with a clear button. The history lives in the
browser as a fixed ring buffer, so the rover never keeps a trend and switching the
window costs nothing; a section with no device shows dashes and never a made-up
number.

The panel no longer carries a bench motor test: it was one card of sliders used
twice and then only in the way of the drive. The rover still understands
`test_arm` / `test_drive` for a scripted bench session (hold-to-run, a 10–60 %
ceiling and a 10 s limit, all enforced on the rover), and arming the diagnostic
still disarms normal driving — but nothing in the panel sends them any more.

**The pack gets a verdict of its own.** The rover looks at the worst of the three
rails and calls the battery low when it has stayed under `LOW_BATTERY_MV` (4.70 V)
for two seconds: a motor starting pulls the rail down for tens of milliseconds and
must not raise a warning, and coming back needs the higher `LOW_BATTERY_CLEAR_MV`
(4.80 V) for as long, so a rail sitting on the line cannot flicker. A missing
INA219 changes nothing — silence is not evidence about the pack. The verdict rides
in telemetry (`power.battery` with `low`, `critical`, `mv`, `warnMv`, `clearMv`,
`chirps`), which is what the picture's BAT plate is drawn from, and the buzzer
plays one soft two-note chirp every fifteen seconds while it stands. 4.70 V is a
reasoned guess and not a discharge curve: the bench runs measured 4.94 V idle and
4.86–4.90 V at full duty, so it is the first level a healthy pack never reaches.

#### Soft start

A 100 RPM gearmotor with a brass pinion does not like being switched straight on.
Below `DRIVE_SOFT_START_UNTIL` (0.35 of full duty) the ramp runs at
`DRIVE_SOFT_START_PER_SEC` (1.2 per second) instead of the normal 3.0, so a
full-throttle request takes about **0.5 s** to arrive and the first movement is a
push rather than a snatch; above that band the normal slew keeps the rover
responsive. The soft rate can never be *harsher* than the slew the operator set
with `drive_cfg` — the slower of the two wins — and both numbers are in
`config.h`, because the feel of the rover on the floor is the measurement that
will decide them.

#### Distance: measured and shown, never a brake

The HC-SR04 hangs on the nose: TRIG on GPIO33, ECHO through a 5.6 kΩ / 10 kΩ
divider on GPIO34, ten measurements a second, each one a 10 µs trigger and an
echo window measured by interrupt with a 30 ms timeout. Nothing waits: the drive
loop, the failsafe, the WebSocket and the three INA219 keep their cadence whether
an echo comes back or not. The five last valid measurements go through a median,
and a reading is reported as VALID, TIMEOUT, STALE or OUT OF RANGE — a missing
echo is never drawn as free space.

The **Odległość** card shows the distance, a four-band gauge (green above 50 cm,
yellow 25–50, orange 15–25, red below 15, grey when there is no reading) and a
60 s chart with the band edges drawn on it. That is all it does: the sensor is a
gauge, and the firmware never lets it touch the motors. There is no protection
mode, no threshold that stops the drive and no blocking when the reading goes
missing — the operator decides, and the emergency stop is the only thing that
takes the drive away. A missing reading is labelled `brak pomiaru — nie zakładam,
że jest wolne`, so a blind sensor is never mistaken for empty road.

#### Air: temperature, humidity, pressure and altitude

The AHT20 + BMP280 module on the I²C bus is the rover's first optional sensor, and
it is also the model for how the next one is handled: the firmware probes it **at
boot** (`0x38` for the AHT20, `0x76`/`0x77` for a chip that identifies itself as a
BMP280) and everything is gated on what answered. Plugged in, the panel grows a
**Powietrze** card under the distance card; not plugged in, the card does not
exist and nothing else changes.

The card shows temperature, relative humidity, pressure and **altitude**, plus a
60 s chart with the two series each on its own scale (they never share a unit, so
drawing them on one would be a lie). Altitude is not measured — it is computed in
the browser from the pressure and the **reference pressure** the operator sets,
because that reference belongs to the person reading the card:

```
altitude [m] = 44330 × (1 − (p / p₀)^(1 / 5.255))
```

`1013.25 hPa` is the standard sea-level pressure, one click away on the
`Standard 1013,25` button; a local QNH from the nearest weather station is what
makes the number agree with the map. The reference is remembered on the rover
(`env.p0` in `/api/config`) and in the browser, so a new phone starts with the
value the last one used. The AHT20 supplies temperature and humidity from one
die, the BMP280 the pressure; if only one of the two answers, the card says which
(`AHT20` or `BMP280`) and the missing numbers stay dashes.

#### Buzzer, warning signal and horn

The KY-006 passive buzzer sits on GPIO4 (signal), GND, and its middle pin is left
unconnected. A passive element makes no sound of its own, so the ESP32 has to
produce the square wave: the firmware owns LEDC **channel 8**, which sits in the
second LEDC speed group, whose timer is not the one running the 20 kHz motor PWM.
Changing the buzzer's pitch therefore cannot retune the motor drive, and the
reverse is true as well.

Eight sounds, in this priority:

| State | When | Sound |
|---|---|---|
| `silent` | default, after boot, after STOP, after a lost panel | nothing |
| `warning` | LB or RB is held — the engines are live | 2.8 kHz, 250 ms on, 750 ms off, repeating |
| `tune` | the D-pad's **right** key is held, no shoulder down | „Wlazł kotek na płotek", note by note |
| `happy` / `sad` | **any** D-pad key with **LB** / with **RB** down | four bright shapes / four drooping ones, one per key, once each |
| `strain` | the arm's own current says it is fighting something | 1.2 / 1.6 / 2 kHz, 90 ms each, 900 ms of quiet |
| `battery` | the pack has been under 4.70 V for two seconds | two soft notes, 660 and 520 Hz at quarter duty, once every fifteen seconds |
| `horn` | the horn is held (panel chip, `H`, or the pad button bound to it) | steady 2 kHz |

The horn wins outright, even mid-beep, and hands back to the pattern that was
standing when it is released — the rover rebuilds its state from the frames it
receives, so two sounds never overlap and nothing has to be remembered. The two
alarms (horn, strain) outrank everything, a flat pack outranks the music, the
music outranks the warning beep, so a song can never drown out a warning that
matters. All the pitches and timings live in `config.h` (`BUZZER_WARNING_HZ`,
`BUZZER_WARNING_ON_MS`, `BUZZER_WARNING_OFF_MS`, `BUZZER_HORN_HZ`,
`BUZZER_STRAIN_*`, `LOW_BATTERY_*`).

The melody is the one exception to "the buzzer only makes signals": holding the
D-pad's right key plays „Wlazł kotek na płotek", and letting go stops it mid-note.
That song is an eighteenth-century folk tune with no known author, which is why it
is the one on the rover — a modern hymn or a pop song would be somebody's
copyrighted melody and has no business in this repository. The notes are a
`(frequency, duration)` table in `src/buzzer.cpp` — one line per note, `0 Hz` for
a rest, written an octave above the printed melody because the buzzer is quiet at
the bottom of its range — so a note that sounds wrong is a one-line fix and
nothing else changes. It plays from the beginning on every press and loops while
the key is held; the tempo is whatever the table says.

While a shoulder is down the D-pad is a sound box and nothing else: each of its
four keys has its own motif, so **LB** gives four glad noises and **RB** four
drooping ones — a fanfare, a bounce, a run up to the roof, and one that deflates
(up/down/left/right respectively in each mood, all listed in `src/buzzer.cpp`).
They are one-shot shapes with no request to refresh: the longest is under a second,
so nothing has to be timed out. The lights and the zoom stand aside while a
shoulder is held — otherwise a key pressed to make a noise would also zoom the
picture — and with neither shoulder the D-pad is back to its jobs: left the
headlights, up/down the zoom, right the song. The turret is not on the D-pad at
all; it answers the horizontal of both sticks, which is where the thumb already is
when the arm is in hand.

Every sound is **hold-to-sound**. The panel repeats the `sound` frame five times
a second while something is held, and the rover drops the request 400 ms after
the last one: a release that never arrives — tab closed, Wi-Fi gone, laptop
asleep — cannot leave the horn howling or the tune playing. STOP ALL and a lost
control owner clear the buzzer outright, a latched fault ignores further requests
because the engines are dead, and nothing resumes when the panel reconnects.

Two chimes belong to the boot and are the only blocking tones in the firmware.
Right after the buzzer exists the board plays **two notes** (G5 → B5) — "I am
running" — and the first time the radio is really on a network it plays **three,
rising** (G5 → C6 → E6) — "a panel can connect". The second one runs on the first
pass of the loop that sees a link, so it also covers a rover that came up before
the router did; nothing is waiting for the rover that early, which is why a third
of a second of `delay()` is acceptable there and nowhere else.

The horn chip in the drive card doubles as the telltale: it lights while the
rover says it is making a noise, which is how a horn that is stuck on becomes
visible. Its tooltip names the state and the telemetry carries the same
information in a `buzzer` block.

Build, flash and protocol details, including the local `secrets.h` setup, are
documented in [docs/firmware-core.md](docs/firmware-core.md). Opening
`mission-control/index.html` without a rover runs the same panel with the
connection popup showing, so it is obvious that nothing on it is live.

### Camera and microphone (navcam)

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
| `:81/stream` | MJPEG, 320×240 / 640×480 / 800×600 at the panel's choice, paced to 12 fps |
| `:80/capture` | one JPEG still at 1600×1200, whatever the stream size |
| `:82/audio.wav` | endless WAV, 16 kHz mono from the PDM microphones |
| `:80/status` | firmware, address, RSSI, fps, microphone level |
| `:80/settings` | picture settings: presets, brightness, contrast, saturation, sharpness, colour effect, mirror, flip and stream size (`zoom` is accepted but unused — the panel zooms in the browser) |

The camera is a plain client of the same network as the rover: it joins the home
Wi-Fi, and away from home it joins the same phone hotspot the rover uses. The
panel finds it by name (`http://arturion-x1-cam01.local`) and the video never goes
through the rover, so the core's radio carries only telemetry and commands. A name
that does not resolve or ends up on a different address is handled by the camera
field in the panel settings, which is stored on the rover.

All answers carry `Access-Control-Allow-Origin: *`, so the panel reads pixels
and sound straight from the camera — the brightness histogram, the motion trace
and the three audio plots work without loading the rover's control loop. The
microphone samples carry a constant offset of about 1 630 counts; the firmware
subtracts the mean of every 16 ms block, without which the level meter would
only ever show the offset.

The rover is driven from this picture, so the video path is trimmed for latency:
the camera grabs the frame *before* waiting for the frame interval, sends it at
JPEG quality 22 and writes it in two socket calls; the panel parses the MJPEG
itself and draws it to a canvas, replacing a frame that is still decoding instead
of queueing it, and the brightness and motion plots read that canvas rather than
pulling extra stills. Quality 22 and 12 fps are a deliberate cut from 16 and 18:
at 800×600 the video moved about 330 kB/s over the same 2.4 GHz channel the rover
uses for telemetry, which pushed its control loop from 10 Hz to 1.5 Hz.

The panel now watches that trade itself: when telemetry starts arriving more than
600 ms late three times inside ten seconds, it lowers the stream one size step
(high → medium → low) and says so in the log — `łącze słabe — sam zmniejszam obraz
do: …` — and after a minute without a late frame it gives the size back. The size
the operator picked stays stored and is restored; clicking a size chip clears the
panel's own step-down, because an explicit choice wins.

Measured during earlier tuning, before the 12 fps cap: **18.2 fps delivered, 0 frames dropped, empty buffer,
first frame 43 ms after the panel asks** (122 ms before the tuning), 26 ms per
frame on the wire, stills 15–22 kB with no failure in 16 back-to-back requests
during video and sound, sound at real-time 32 kB/s. Link quality dominates — the
same code gave 14.8 fps at −77 dBm and 18.2 fps at −54 dBm.

#### Camera mount and enclosure

The camera rides in a **printed case published on Printables**:
[XIAO Sense Case (Seeed Studio ESP32S3 Sense) with Bracket](https://www.printables.com/model/905838-xiao-sense-case-seeed-studio-esp32s3-sense-with-br)
by **Greg Thomas**, under
[CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/) — attribution,
non-commercial. It is printed as published and its STL files are not copied into
this repository. The `camera_hook` fork in
`mechanical/openscad/navcam-01-assembly.scad` **is derived from that model's
hinge STL**, so that part stays under the same attribution and non-commercial
terms and is **not** MIT; the rest of the file is our own. If the case ever needs
changing, the change goes in `mechanical/openscad/` with a note saying what was
derived from what, because a derived model owes the original its licence — see
[THIRD-PARTY.md](THIRD-PARTY.md).

The case is bolted to a **mast at the rear of the deck, behind the arm and higher
than it**, so the camera can look over the arm instead of into its back. Pan and
tilt use PCA9685 channels 12 and 13, which is why the camera's
servos ramp and hold exactly like the arm's.

The whole machine stands on a **plywood chassis 400 × 300 × 6 mm (30 × 40 cm)**,
the blank the rover is built on. The mast has a parametric model:
[`mechanical/openscad/navcam-01-assembly.scad`](mechanical/openscad/navcam-01-assembly.scad)
contains the mast base, pan/tilt mounts and camera attachment. Check its
parameters against the actual servos, tube and fasteners before printing.

</details>

<details>
<summary><strong>Network troubleshooting and drive watchdog</strong></summary>

### Wi-Fi sleep, the quiet cause of "the rover is laggy"

The ESP32 powers its radio down between beacons unless told otherwise, and that
default cost this project weeks of "sometimes it lags": with modem sleep on, the
rover answered `ping` in 39–309 ms (average 174) while the camera on the same
network, with `WiFi.setSleep(false)`, answered in 1–4 ms. Every telemetry frame
inherited that delay, the socket writes waited for the radio, and the panel
sometimes saw seconds of silence. The rover now disables sleep in `net_wifi.cpp`;
the same ping measures **5–13 ms**, telemetry 10.0 Hz with a worst gap of 153 ms,
and with the camera streaming at 320×240 it still manages 7.4 Hz with no slow
writes at all. For this rover, control responsiveness mattered more than the
radio's power savings.

### No rover access point: the network is somebody else's

The rover is a plain Wi-Fi **client**. The access point it used to run is gone —
the camera and the panel join the home router, and away from home they join the
hotspot of a phone. That is one radio doing one job, and it removes a whole class
of faults:

- **Two channels on one radio.** The ESP32 ran `WIFI_AP_STA` with its own AP on
  channel 6 while the router was on channel 1, so the driver served the two in
  turns. Measured during network testing with nothing else running: a 74 kB panel download
  took **5–11 s** instead of 0.3 s, telemetry fell to **0.4–3 Hz** in multi-second
  bursts, `net.stallMs` stayed at 27 ms (the rover was fine, the radio was not),
  and the panel kept announcing a weak link and reconnecting — all at a
  comfortable −52 dBm.
- **An AP nobody asked for.** `ARTURION-X1` was beaconing in the living room,
  open to anyone in range who knew the password, for the earlier camera network arrangement.

Now `wifiBegin()` sets `WiFi.mode(WIFI_STA)`, joins the best candidate from
`kSsidCandidates` in the local `secrets.h` (created from [the example](firmware/core/include/secrets.example.h)) and advertises
`arturion-x1.local` over mDNS. A hotspot for the yard is one more SSID in that
list — the password is shared by all candidates (`WIFI_PASS`), so the phone
hotspot has to use the same one. `wifiMaintain()` retries the remembered network
every 20 s and scans again every 60 s, which is what picks the rover up when the
hotspot is switched on *after* the rover has booted.

The rover's address is whatever the router or the phone hands out, so the panel's
settings dialog keeps a rover-address field (`arturion-x1.local`, or the address
the router or the phone lists for its client). With no
network there is nothing to connect to: the status LED shows **three short blinks
every two seconds** and the rover keeps scanning, so "alone" no longer looks like
"dead".

Measured after the change, from the same laptop: panel in **0.27–0.33 s
(222–265 kB/s)**, telemetry at **9.85 Hz with a worst gap of 165 ms**, and a 30 s
panel session with no reconnect at all. A cold start is faster too: the rover now
remembers the network that worked last time in NVS and joins it without scanning
(`[wifi] trying the network from last time: "home-network"`), which took the Wi-Fi
part of the boot from ~7 s to under 2.

### When the rover stops by itself

A 300 ms command watchdog is the safety net: no drive frame for a third of a
second and the motors stop. It releases the drive rather than latching a fault —
a gap in the stream is the link, not the operator, and the bench showed one 572 ms
telemetry gap in a three-minute run was enough to trip it, so holding the deadman
again is all it takes to go on. Only STOP, a drive overcurrent and the bootloader
latch something to clear.

**That watchdog does not live in the control loop.** A socket can hold the loop for
seconds — the framework's HTTP server waits up to five seconds for a request body —
and a timeout that only runs inside a loop that is not running is not a timeout.
The 300 ms window is therefore enforced by a small task of its own (`safety.cpp`),
which reads the armed flag and the age of the last drive command and, when the
window expires, writes the motor driver's short brake straight to the pins until a
fresh command or a disarm arrives. It decides nothing else: latching, `clear` and
re-arming stay where they were. Measured during a blocked-loop test: a partial HTTP request held
the loop for 5.1 s, the brake came at 301 ms, and no fault was latched. The brake is
*held*: the write to the bridge that the loop does next cannot put a duty back,
which is what a test on the host showed before the fix (PWM 204/204 restored while
the failsafe believed it had braked).

The watchdog is meant to catch a lost panel, not a congested one, so the things
that can make a *healthy* rover look silent are handled explicitly:

- **A frame is never written into a full socket.** `NetworkClient::write` waits
  for a closed window in one-second slices, up to ten times, then drops the
  connection. Asking lwIP first whether the socket is writable is not enough —
  it answers "yes" while the buffer has room for *some* bytes, and a 1.4 kB
  telemetry frame then waits for the rest. That is what the rover did until
  firmware 0.3.2, and the diagnostic frame log shows the bill: a 4.1 s
  gap in the rover's own millisecond clock while the sonar was reading 10 Hz and
  `maxMs` reported 7, because the stall happened in a write the counters never
  saw. Sends now go through a small queue in `web.cpp`: the frame is framed by
  hand, written with `MSG_DONTWAIT`, and an unfinished frame continues on the
  next pass of the loop. Nothing waits for a socket, so nothing can stall the
  control loop.
- **A status frame is replaced, not queued.** The queue holds one frame in
  flight and one waiting. While the socket is congested a newer telemetry frame
  takes the waiting slot, because a stale reading is worth less than the next
  one; a fault, a hand-over or an `ack` is marked critical and is never dropped
  to make room for a gauge. A client that has taken nothing for fifteen seconds
  (`WS_SEND_STUCK_MS`) is closed rather than resumed: half a frame on the wire
  cannot be repaired, and the panel reconnects in under a second. The limit is
  generous on purpose — at four seconds a merely slow link was closed and the
  panel showed a disconnect loop every few seconds.
- **Nothing is written to a socket that is still negotiating.** `WebSocketsServer`
  reports a client as connected from the moment its TCP socket is accepted, while
  the browser is still waiting for the HTTP 101 — writing telemetry into it kills
  the handshake with "Expected HTTP/" and the panel never connects.
- **A refusal stops the panel from asking again.** When the rover answers
  `not armed`, the panel drops its own armed state at once instead of waiting for
  the next telemetry frame and pushing twenty-five more commands into a link that
  is already struggling.

The frame log from that investigation is the case that produced the first two: a two-second
write left 46 queued drive frames behind it, every one of them answered with
`not armed` — 59 refusals in 35 seconds — and the rover latched `command timeout`
four times while nobody had let go of the deadman.

Telemetry now carries the evidence in `net`: `skip` (frames dropped on purpose),
`slow` (frames that needed longer than 40 ms to drain), `maxMs` (the worst of
them), `stallMs` (the worst gap between two passes of the loop in the last
second) and `stall` (passes blocked for more than 300 ms, cumulative). A frozen
panel and a frozen rover look identical from a browser; `stallMs` is what tells
them apart. Measured after the 0.3.2 flash: one panel alone sees 9.8 Hz with
`stallMs` ≤ 27 ms, and with a second socket that stops reading attached, the loop
still never blocks (`stallMs` ≤ 98 ms) while the stalled peer is closed after
fifteen seconds. Under 0.3.1 the same peer blocked the loop for 4.1 s.

</details>

<details>
<summary><strong>Firmware and panel updates</strong></summary>

### Firmware updates over Wi-Fi

The first firmware on each board goes in through the cable. After that both the
rover and the camera update over the network, with nothing to press and nothing
to unplug — each listens for `espota` on UDP 3232 (ArduinoOTA) and takes a
password from its git-ignored `secrets.h`:

```powershell
$env:OTA_PASSWORD = "the password from secrets.h"
pio run -d firmware/core -e core-ota -t upload      # from the repository root
pio run -d firmware/navcam -e navcam-ota -t upload  # camera
```

Both boards keep two application slots. The presence of a second slot alone
does not guarantee automatic recovery from firmware that fails to boot; the camera reports the slot it is running
in `/status` (`"ota":"app0"` or `"app1"`), which flips on every update. Leave the
password out of `secrets.h` and the listener never starts.

**Both boards carry the same version number, always.** `FW_VERSION` in
`firmware/core/include/config.h` and `NAVCAM_FW_VERSION` in
`firmware/navcam/src/config.h` are bumped together — one build, one number — and
every change that gets flashed moves the last digit. A minor bump needs the
owner asking for one; the major stays at 0. The panel's footer prints both
versions side by side and turns them amber when they differ, because a board
left on an older build is otherwise invisible until something misbehaves. The
same numbers appear in `/api/status`, in telemetry, in the camera's `/status` and
in the first line of each serial log.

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
`403` that writes nothing and restarts nothing, an interrupted upload leaves the old
panel running, and the swap itself is transactional — the running panel is renamed
aside first and put back if the new one cannot be installed, so a bad update cannot
leave the rover without an interface.

#### Flashing over the cable without touching the board

The CH340 on this board has no DTR/RTS wiring, so `esptool` cannot put the chip
into download mode on its own: `pio run -t upload` fails with `Wrong boot mode
detected (0x13)` until somebody holds BOOT and taps EN. The firmware now offers
that reset itself — send this frame on the control socket (same password as OTA,
because it hands over the whole chip):

```json
{"type":"boot","password":"the password from secrets.h"}
```

The drive is stopped, the board acknowledges, drives **GPIO0 low** — the strapping
pin the BOOT button pulls down, sampled at reset — and restarts, so it comes up in
the ROM serial bootloader:

```powershell
cd firmware/core
pio run -e core -t upload --upload-port COM10     # no buttons
```


Build, flash, endpoints and limitations: [firmware/navcam/README.md](firmware/navcam/README.md).

</details>

## Development roadmap

- [x] Bring up motor control: 20 kHz LEDC, ramps, bridge modes, failsafes.
- [x] Three INA219 monitors, live charts and overload alarms.
- [x] Motor test mode with a duty ceiling and a time limit (raw WebSocket only; the panel card was removed).
- [x] Soft start for the drive ramp.
- [x] HC-SR04 distance sensor and its 60 s chart (a gauge: it never touches the motors).
- [x] KY-006 buzzer: warning signal while LB/RB is held, horn with priority, failsafe timeouts.
- [x] Confirm the buzzer's pitch and loudness on the real board, and that its LEDC channel never disturbs the motor PWM.
- [x] Six servos on the PCA9685, calibrated against the arm's measured workspace.
- [x] Build and calibrate the robotic arm and the camera pan/tilt.
- [x] Four driving lamps and the beacon, with a per-lamp wiring check and a register watchdog.
- [x] Build four-wheel rolling chassis and validate steering on a smooth floor.
- [x] Fit the drive model's printed axle: the rover already rolls on its wheels, but
  `drive-assembly.scad`'s hub, shaft, 6002 bearings and 4:1 gear pair have not been
  printed and fitted yet - the wheels use the earlier, simpler mounting.
- [x] Integrate camera and measure video latency and control responsiveness.
- [x] Verify the sonar against a ruler (the reading is a gauge; there is nothing to calibrate in the drive).
- [x] Verify motor stall current, power-bank behaviour and actual component masses.
- [x] Calibrate the overload thresholds against measured motor and servo currents.
- [x] Complete test drives.

## Safety and limitations

This is a low-voltage educational prototype, not a ride-on vehicle or a
safety-rated autonomous robot. Keep fingers away from gears and servo linkages.
Test with wheels raised, supervise children, limit motor and servo current, and
provide a physical means of disconnecting power.

- **The INA219 monitors are software protection only.** They do not replace a
  fuse, a hardware current limiter or a physical power disconnect.
- **Overload-threshold calibration is complete**, as confirmed by the owner,
  using measured motor and servo currents. This documentation update
  supplies no new numerical thresholds and changes no firmware settings.
- **3.2 A is where the measurement stops**, not a rating: with a 0.1 Ω shunt and
  the ±320 mV gain the chip saturates there, and the firmware treats a saturated
  reading as invalid rather than as a number. At 2 A the shunt alone already
  dissipates 0.4 W.
- **Overload handling is not a physical power disconnect.** ARM and NAVCAM
  alarms are reported, but nothing physically removes servo power yet:
  that needs a MOSFET switch per rail, which is not fitted. Switching a servo's
  PWM off does not disconnect its motor, and cutting its power may drop the arm.
- **Drive stopping is local to the rover.** The command watchdog applies a
  short brake when drive commands go stale. Releasing the deadman disarms and
  brakes; STOP latches a fault. These software paths do not isolate the power
  supply, and stopping distance still depends on the surface and load.
- **No encoders**, so speed and distance remain estimates.
- **The HC-SR04 is not a safety device.** It has a dead zone below 2 cm, misses
  soft, cloth-like and steeply angled surfaces (a sound wave that bounces away is
  not an echo), is confused by other ultrasonic sources and by wind, reads a
  cone rather than a point, and its accuracy drops with distance. It cannot see
  a step, a hole or a thin chair leg. It is a helper for a supervised rover, not
  a guarantee that the path ahead is clear.
- **Distance bands are display thresholds.** 50, 25 and 15 cm are the edges of
  the gauge colours; checking the sonar against a ruler does not make these
  automatic braking distances. The panel keeps
  them in `PROX_BANDS` (`mission-control/app.js`) and the firmware mirrors them
  as `SONAR_NEAR_CM` / `SONAR_CLOSE_CM` / `SONAR_COLLISION_CM` in `config.h` for
  the telemetry verdict; change both together. The rover does not brake on them.
- Control is plain HTTP/WebSocket on a trusted local network. Do not expose the
  rover to the internet.

MIT — see [LICENSE](LICENSE). Copyright holder: Szymon Porwolik. That covers our
own code, documentation and models. Two third-party mechanical designs are used
as published and keep their own licences: the **EEZYbotARM MK1** arm (theGHIZmo,
CC BY-NC-SA 4.0) and the **XIAO Sense Case** camera enclosure (Greg Thomas,
CC BY-NC 4.0), whose hinge the mast's `camera_hook` fork is derived from. The
exact terms, what is derived from what, and the build-time libraries are listed
in [THIRD-PARTY.md](THIRD-PARTY.md).
