# navcam — the camera head

The camera is a **Seeed Studio XIAO ESP32S3 Sense** plugged into USB. It does not
run firmware written for this project: it runs the camera web server that ships
with the Arduino ESP32 core, built for this board. That server already speaks
exactly what the panel needs — an MJPEG stream and single JPEG stills — so there
was nothing to invent.

## Where the code comes from

- **The project we use** — `CameraWebServer` from the Arduino ESP32 core:
  <https://github.com/espressif/arduino-esp32/tree/4.0.0/libraries/ESP32/examples/Camera/CameraWebServer>
  Apache-2.0, © Espressif Systems.
- **Espressif camera driver** behind it — <https://github.com/espressif/esp32-camera>.
- **Seeed's tutorial** for this exact board (wiring, PSRAM setting, Arduino IDE
  equivalent of everything below): <https://wiki.seeedstudio.com/xiao_esp32s3_camera_usage/>.
- **Board** — <https://www.seeedstudio.com/XIAO-ESP32S3-Sense-p-5639.html>.

Only what the rover actually runs is copied into `src/`. The upstream example
also carries a 147 kB browser UI and the pin maps of about twenty other boards;
neither is used here, so neither is vendored. Which file is whose, and what was
changed, is listed in [THIRD-PARTY.md](THIRD-PARTY.md), together with the full
Apache-2.0 text in [LICENSE-APACHE-2.0.txt](LICENSE-APACHE-2.0.txt). Five things
differ from upstream, each marked `ARTURION-X1` in the code:

| File | Change | Why |
|---|---|---|
| `src/board_config.h` | `CAMERA_MODEL_XIAO_ESP32S3` selected instead of `ESP_EYE` | correct pins for the XIAO Sense camera |
| `src/CameraWebServer.ino` | Wi-Fi credentials read from `src/secrets.h` | no password in the repository |
| `src/CameraWebServer.ino` | stream starts at `FRAMESIZE_VGA` (640×480) instead of QVGA | the panel's target size |
| `src/app_httpd.cpp` | `/` serves a small page instead of the upstream UI | the panel is the UI; drops `camera_index.h` |
| `src/camera_pins.h` | reduced to the XIAO block plus the two microphone pins | readable pinout, no dead boards |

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
| `/` | a small page with the stream and the two addresses above |
| `/control?var=…&val=…` | sensor settings (frame size, flip, brightness…) |

Leave `/resolution` alone: it is the upstream window-crop debug endpoint, and
calling it with the wrong parameters wrecks the sensor window until the next
reboot (a still then answers HTTP 500).

Measured on this board with the antenna fitted: **640×480, ~25 frames/s,
~500 kB/s**, single JPEG 15–21 kB.

There is **no audio endpoint** and no CORS header. The panel therefore reads
pixels through the rover's relay (`/api/snapshot`), not directly from the camera.

## Microphone — works, not streamed

The two PDM microphones on the Sense board are wired to **GPIO42 (CLK)** and
**GPIO41 (DATA)**. Checked on the hardware with a temporary sketch outside this
repository (16 kHz, mono, 16-bit, `I2S_MODE_PDM_RX`):

| State | AC RMS | AC peak |
|---|---:|---:|
| quiet room | 13–36 counts | 45–270 |
| a sound in the room | 200–1700 counts | 2 400–29 000 |

Two findings worth remembering before anyone writes an audio endpoint:

- The samples carry a **constant offset of about 1 630 counts**. Raw RMS without
  subtracting it reads a flat ~1 750 whatever the room does — that number is the
  offset, not the sound. Any level meter or spectrum must remove the mean first.
- The upstream firmware has no audio endpoint at all, so the panel's audio
  button stays disabled until someone adds one. That is our own code to write,
  with no third-party licence attached.

## Pointing the panel at it

Settings (gear icon) → **Kamera**:

- stream address: `http://192.168.x.x:81/stream`
- still address: `http://192.168.x.x/capture`

Both are stored on the rover (`/api/config`), so every device that opens the
panel inherits them.

## What it does not do yet

- No pan/tilt: the servos are driven from the core board through the PCA9685,
  not from the camera board. The camera sliders in the panel move those servos.
- No microphone stream (see above), even though the microphones themselves work.
- No fixed address: it takes whatever DHCP gives it. Reserve the address in the
  router if the panel keeps losing the camera.
- No settings UI: the upstream page was dropped, so frame size and flipping are
  set in the sketch, not in a browser.
