# Third-party work and licences

Everything in this repository is our own work under the MIT licence (see
[LICENSE](LICENSE)), **except** the two third-party designs below. Those keep
their original licences; MIT does not apply to them, and the credit they require
is given here and in the files that use them.

## EEZYbotARM — the arm (mechanical design)

- **Design:** EEZYbotARM MK1 by **theGHIZmo** —
  [Instructables: EEZYbotARM](https://www.instructables.com/EEZYbotARM/);
  the STL files are published on
  [Thingiverse, thing 1015238](https://www.thingiverse.com/thing:1015238).
- **Licence:** [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/) —
  attribution, **non-commercial only**, share-alike.
- **How it is used here:** the arm on the rover is the published design printed
  **1:1**; nothing about its geometry was changed in this project, and none of
  its model files are in this repository. What we wrote is the **software** that
  drives it — the kinematics in `firmware/core/src/arm.cpp`, the servo
  calibration in `config.h`, the firmware and the mission-control panel — and
  that is ours, under MIT.
- If you reuse the arm, the CC BY-NC-SA terms travel with it: credit theGHIZmo,
  no commercial use, and derivatives under the same licence.

## XIAO Sense Case — the camera enclosure

- **Design:** *XIAO Sense Case (Seeed Studio ESP32S3 Sense) with Bracket* by
  **Greg Thomas** —
  [Printables model 905838](https://www.printables.com/model/905838-xiao-sense-case-seeed-studio-esp32s3-sense-with-br).
- **Licence:** [CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/) —
  attribution, **non-commercial only**.
- **How it is used here:** printed as published; its STL files are not in this
  repository.
- **One derived part lives in the repo:** the `camera_hook` module in
  [`mechanical/openscad/navcam-01-assembly.scad`](mechanical/openscad/navcam-01-assembly.scad)
  is a fork **derived from that model's hinge STL** (the mast model replaces the
  original hinge with a fork on the same axis). That module is an adaptation of
  Greg Thomas's model and stays under **CC BY-NC 4.0** — credit him, non-commercial
  only; it is **not** covered by MIT. The rest of the file (mast base, pan mount,
  pan/tilt head, beacon cap) and the other three `.scad` files are our own work.

## Software libraries (fetched at build time, not vendored)

Nothing third-party is committed to this repository; PlatformIO and npm download
these during a build and they keep their own licences:

| Library | Used by | Licence |
|---|---|---|
| links2004/WebSockets | core firmware | LGPL-2.1 |
| bblanchon/ArduinoJson | core firmware | MIT |
| Arduino ESP32 core (`esp_camera`, `ESP_I2S`, `ArduinoOTA`, …) | both firmwares | LGPL-2.1 (bundled ESP-IDF components under Apache-2.0 / BSD) |
| ws | bench tools (`tools/bench`) | MIT |
| playwright-core | bench tools (`tools/bench`, dev only) | Apache-2.0 |

One historical note, for the licence record: an early revision of the navcam
firmware vendored the **CameraWebServer** example from the Arduino ESP32 core
(Apache-2.0, Espressif) together with its licence header. It was replaced by our
own firmware on 2026-12-03; those early commits remain in the git history with
their headers intact.
