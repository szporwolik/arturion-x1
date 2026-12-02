# Third-party code in `firmware/navcam`

Most of this folder is **not** ARTURION-X1 code. It is the camera web server
example from the Arduino ESP32 core, which the camera head runs so the panel
gets an MJPEG stream without us writing and maintaining a camera firmware.

| File | Origin | Changes |
|---|---|---|
| `src/CameraWebServer.ino` | Arduino ESP32 core 4.0.0, `libraries/ESP32/examples/Camera/CameraWebServer` | header comment, Wi-Fi credentials read from `src/secrets.h`, start at `FRAMESIZE_VGA` |
| `src/board_config.h` | same | the `CAMERA_MODEL_XIAO_ESP32S3` model is the one selected |
| `src/app_httpd.cpp` | same | `index_handler` serves a small page instead of the 147 kB upstream UI; the `camera_index.h` include and `camera_index.h` itself are gone |
| `src/camera_pins.h` | same | reduced to the XIAO ESP32S3 pin block plus the two PDM microphone pins |
| `partitions.csv` | same | none |

Source of truth:
<https://github.com/espressif/arduino-esp32/tree/4.0.0/libraries/ESP32/examples/Camera/CameraWebServer>

Copyright © Espressif Systems (Shanghai) PTE LTD and others.
Licensed under the **Apache License, Version 2.0** — the full text is in
[LICENSE-APACHE-2.0.txt](LICENSE-APACHE-2.0.txt), and the notices inside
`app_httpd.cpp` are kept as they are.

The library behind the camera driver (`espressif/esp32-camera`) is not copied
here; PlatformIO pulls it from the Arduino core at build time.

The files that are ours — `platformio.ini`, `src/secrets.h.example`, the README
files and this notice — carry no third-party code.

## Why so little is vendored

Everything the rover needs is the stream and the stills. The upstream example
also ships a 147 kB browser UI (settings for resolution, flipping, face boxes)
and the pin maps of about twenty other boards. Neither is used here, so neither
is copied: less third-party code to review, and nothing in the repository that
we do not run.
