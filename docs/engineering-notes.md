# Engineering notes

How this project makes decisions, and the traps it has already fallen into. The
README tells the story and the build; `docs/firmware-core.md`, `docs/arm-calibration.md`
and `docs/bench-tests.md` hold the software detail and the measurements. This file is
the part a person needs before changing something: which values are measured, which
are still guesses, and what is not to be "tidied up" without knowing why it is there.

## How decisions are made here

- **Fun and learning come first.** ARTURION-X1 is a father-and-son project; the rover
  exists so a child can drive it, break it and understand it. A wrong guess that is
  found, explained and written down is a success, which is why this repository keeps
  the mistakes as well as the fixes.
- **Measured beats assumed.** Every number in these documents is either measured on
  this machine (with the tool named next to it) or explicitly marked as a hypothesis.
  A vendor's torque or runtime claim is not a measurement.
- **Small, one-at-a-time changes.** One rule per change, proven by the smallest test
  that can fail: a host test for logic, a bench script for hardware, the rover itself
  for the feel of it.
- **Safety is not a feature that can be postponed.** The drive has a deadman, a
  300 ms window enforced outside the control loop, and an explicit physical power
  switch. Software STOP is not a substitute for that switch.
- **Nothing is changed quietly.** Pins, protocol, calibration and servo windows are
  documented where they are used, and a change to them states its reason.

## Mechanical

- The chassis is 400 × 300 × 6 mm plywood, loaded through four wheels. Poplar keeps
  the mass down; the species actually used is written in the material notes, not
  assumed.
- The deck layout is the one the panel drawings show: arm **forward** of centre, camera
  **behind** the arm on a mast, sonar and bumpers on the nose, drive on the rear axle.
  Re-check the centre of gravity once the arm carries a load.
- Four wheels on fixed parallel axes, two driven (4×2). Skid steering needs lateral
  slip even with unpowered wheels; a full second deck is not part of the baseline.
- `mechanical/openscad/drive-assembly.scad` is parametric and carries the tyre
  clearance (`tire_interference`). Print a small test piece before a whole assembly.
- PETG for loaded mounts, PLA for prototypes, TPU for the tyre sleeves. M3 fasteners
  everywhere, so parts come off again.

## Electronics

- The low-battery threshold is a chosen number, not a discharged curve: this pack
  holds about 4.9 V until it does not, so 4.70 V catches the sag that comes before
  the drop rather than predicting remaining minutes.
- The TB6612FNG needs **both** direction inputs per channel. This is the fault that
  cost the most time: `AIN2` and `BIN1` were missing, one of them sitting on the same
  pin the other wheel's PWM used, so a motor came alive only while the other wheel
  moved. A direction input on a PWM pin is not a wiring detail, it is a fault that
  hides.
- Channel A drives the right wheel, channel B the left (see `config.h`). The drive
  code keeps the rover's own left and right in the protocol and swaps only at the
  bridge, so "left" means the same thing everywhere above the pins.
- Three INA219 monitors are mandatory (drive 0x41, arm 0x44, camera 0x45). Without
  them nothing knows what the motors draw, so arming is refused instead of pretending.
  Everything else on the I²C bus is optional and absent modules simply hide their card.
- Servo rail and motor rail are separate feeds from the same power bank, with motor
  return currents going to distribution and never through the ESP32. Bulk capacitors
  (470–1000 µF at VM, 1000–2200 µF at the servo rail) are part of the wiring, not an
  optional extra.
- A PCA9685 lies to you twice: a zero count means "never switch off", not "off", and
  the chip can lose its register file on a brownout. Both are handled in `pca9685.cpp`
  and both have been seen on this rover.

## Firmware

- **One version for both boards.** `FW_VERSION` (rover) and `NAVCAM_FW_VERSION`
  (camera) are bumped together and carry the same number, so the panel's footer
  can print the pair and colour it when it differs. Only the last digit moves for
  a normal change; a minor bump is the owner's decision; the major stays at 0.
- `millis()` differences are unsigned and wrap after 49.7 days. A *stored* deadline
  compared with a signed difference is correct only while the two are close: after
  2³¹ ms (24.855 days) it reads as "still in the future" again. The inrush window
  (`blank_window.h`) is state that clears itself for exactly that reason.
- `millis()` really can be zero. Using "since == 0" to mean "the timer is not
  running" loses the first second of every measurement taken from boot - the
  battery watch learned that one, and keeps a flag next to the timestamp instead.
- A failsafe checked inside a loop that is not running is not a failsafe. The 300 ms
  drive window lives in its own FreeRTOS task, and the brake it applies is held by the
  outputs themselves, under one mutex with the loop's writes.
- Checking a flag and then writing pins is two operations. Whoever writes the bridge
  owns it until the write is done.
- Wi-Fi modem sleep is the default and it looks exactly like a weak link: 100–300 ms
  per answer, TCP windows closing, a frame log full of gaps. Compare a ping against
  the camera before blaming airtime.
- One radio cannot serve two channels. An access point next to a router on another
  channel halves both; this rover is a plain client for that reason and joins a phone
  hotspot away from home.
- Buzzer, drive and servo PWM each live on their own LEDC group/timer, so tuning one
  cannot disturb another.

## Camera

- A preset is a bundle the camera owns; **mirror, flip and stream size are not
  part of any bundle**, so setting them must not demote a running `auto`/`night`
  to `manual`. One request that carried both a preset and a hand-set field used
  to do exactly that, which the owner reported as "auto does not always set the
  automatic mode" — the click worked, the next click on a chip took it away.

- The OV3660 module is bolted to the mast upside down, so `vflip` on is the upright
  picture. Mount it the other way up and the default in the firmware and the panel
  must change together.
- The sensor-window zoom was tried and disabled: `set_res_raw()` was accepted, the
  stream ran for a few seconds and then `esp_camera_fb_get()` blocked for ever.
  Zoom is a browser crop now, at the cost of resolution - which the panel states.
- One viewer per stream. A newcomer takes the port when it asks for `/stream`, and a
  socket that opens the port and says nothing is closed after 3 s, because an orphaned
  connection from a phone that lost Wi-Fi would otherwise hold the picture for ever.
- Everything the camera serves is read cross-origin by the panel, so every answer
  carries CORS headers; `/capture` reopens the sensor at full resolution and is never
  used for a live plot, which would freeze the video once a second.

## Third-party ideas

- **The arm is EEZYbotARM MK1, printed 1:1.** The mechanical design is
  [EEZYbotARM](https://www.instructables.com/EEZYbotARM/) by **theGHIZmo**
  ([STL files on Thingiverse](https://www.thingiverse.com/thing:1015238)),
  licensed [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/):
  attribution, non-commercial, share-alike. Nothing about its geometry was
  changed here and none of its model files are in this repository. **The
  software is ours** — the kinematics, the servo calibration, the firmware and
  the panel were written for this project and are MIT.
- **The camera enclosure is a Printables model printed as published:**
  [XIAO Sense Case (Seeed Studio ESP32S3 Sense) with Bracket](https://www.printables.com/model/905838-xiao-sense-case-seeed-studio-esp32s3-sense-with-br)
  by **Greg Thomas**, [CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/).
  The `camera_hook` fork in `mechanical/openscad/navcam-01-assembly.scad` is
  **derived from that model's hinge STL** and carries the same attribution and
  non-commercial terms — it is not MIT; the rest of the file is our own.
- **Everything else here is written for this project** — firmware, panel, drive,
  enclosures, panels, wheels, basket — MIT, see `LICENSE`. Libraries fetched at
  build time keep their own licences and are never vendored (WebSockets LGPL-2.1,
  ArduinoJson MIT, the Arduino ESP32 core LGPL-2.1, ws MIT, playwright-core
  Apache-2.0); the full list and the one historical Apache-2.0 example are in
  [THIRD-PARTY.md](../THIRD-PARTY.md).
