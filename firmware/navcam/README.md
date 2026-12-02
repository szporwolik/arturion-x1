# navcam — the camera head

The camera is a **Seeed Studio XIAO ESP32S3 Sense** plugged into USB. It does not
run firmware written for this project: it runs the camera web server that ships
with the Arduino ESP32 core, built for this board. That server already speaks
exactly what the panel needs — an MJPEG stream, single JPEG stills and a small
settings page — so there was nothing to invent.

## Where the code comes from

- **The project we use** — `CameraWebServer` from the Arduino ESP32 core:
  <https://github.com/espressif/arduino-esp32/tree/4.0.0/libraries/ESP32/examples/Camera/CameraWebServer>
  Apache-2.0, © Espressif Systems.
- **Espressif camera driver** behind it — <https://github.com/espressif/esp32-camera>.
- **Seeed's tutorial** for this exact board (wiring, PSRAM setting, Arduino IDE
  equivalent of everything below): <https://wiki.seeedstudio.com/xiao_esp32s3_camera_usage/>.
- **Board** — <https://www.seeedstudio.com/XIAO-ESP32S3-Sense-p-5639.html>.

The files under `src/` are that example, copied in so the build is reproducible
offline. Four lines differ from upstream, each marked `ARTURION-X1` in the code:

| File | Change | Why |
|---|---|---|
| `src/board_config.h` | `CAMERA_MODEL_XIAO_ESP32S3` selected instead of `ESP_EYE` | correct pins for the XIAO Sense camera |
| `src/CameraWebServer.ino` | Wi-Fi credentials read from `src/secrets.h` | no password in the repository |
| `src/CameraWebServer.ino` | stream starts at `FRAMESIZE_VGA` (640×480) instead of QVGA | the panel's target size |
| `src/app_httpd.cpp` | nothing — verbatim | |

`camera_index.h` (the camera's own settings page) and `camera_pins.h` are
verbatim upstream too.

## Build and flash

```sh
cd firmware/navcam
cp src/secrets.h.example src/secrets.h    # then edit: network name and password
pio run                                   # build
pio run -t upload                         # flash
pio device monitor -b 115200              # shows the address it got from DHCP
```

`secrets.h` is git-ignored. If the upload cannot open the port, hold **BOOT**,
tap **RST**, release **BOOT**, then upload again — the same dance the core board
needs.

The serial monitor ends with:

```
WiFi connected
Camera Ready! Use 'http://192.168.x.x' to connect
```

Write that address down; the panel needs it. The stream is on the next port up,
so the addresses are `http://192.168.x.x:81/stream` and
`http://192.168.x.x/capture`.

## Endpoints it serves

The example runs **two** small web servers: the pages on port 80 and the stream
on port 81.

| Path | What it returns |
|---|---|
| `/stream` on port **81** | MJPEG stream, the live picture in the panel |
| `/capture` on port 80 | one JPEG still, used for snapshots |
| `/` | the upstream settings page (resolution, flip, brightness) |
| `/control?var=…&val=…` | the settings that page writes |

Leave `/resolution` alone: it is the upstream window-crop debug endpoint, and
calling it with the wrong parameters wrecks the sensor window until the next
reboot (a still then answers HTTP 500).

Measured on this board with the antenna fitted: **640×480, ~25 frames/s,
~500 kB/s**, single JPEG about 21 kB.

There is **no audio endpoint** and no CORS header. The panel therefore reads
pixels through the rover's relay (`/api/snapshot`), not directly from the camera.

## Pointing the panel at it

Settings (gear icon) → **Kamera**:

- stream address: `http://192.168.x.x:81/stream`
- still address: `http://192.168.x.x/capture`

Both are stored on the rover (`/api/config`), so every device that opens the
panel inherits them.

## What it does not do yet

- No pan/tilt: the servos are driven from the core board through the PCA9685,
  not from the camera board. The camera sliders in the panel move those servos.
- No microphone stream, even though the XIAO Sense has microphones.
- No fixed address: it takes whatever DHCP gives it. Reserve the address in the
  router if the panel keeps losing the camera.
- Resolution is whatever the camera page last selected; a reboot returns it to
  640×480.
