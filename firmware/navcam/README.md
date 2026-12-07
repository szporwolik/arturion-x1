# navcam — the camera and microphone head

The camera is a **Seeed Studio XIAO ESP32S3 Sense** plugged into USB. It runs our
own firmware, written for this project, in `src/main.cpp` and `src/config.h`.
No third-party source code lives in the repository: the camera and the
microphone are reached through the libraries that come with the Arduino ESP32
core (`esp_camera`, `ESP_I2S`), which PlatformIO pulls in at build time.

The pin numbers in `src/config.h` are the ones Seeed publishes for the Sense
expansion board — facts, not code:
<https://wiki.seeedstudio.com/xiao_esp32s3_camera_usage/> and
<https://wiki.seeedstudio.com/xiao_esp32s3_sense_mic/>.

## What it serves

Three small servers, each in its own task, so a long-lived response can never
block a short one:

| Address | What it returns |
|---|---|
| `:80/` | a small page with the picture, the addresses and the microphone level |
| `:80/status` | JSON: firmware, name, running slot, address, RSSI, uptime, fps, frame count, mic level, and `crop`/`winW` — the fraction of the sensor width the window really covers, so the panel can put an angle on the picture |
| `:80/preview` | one frame at whatever size the stream is running, with no rebuild |
| `:80/capture` | one JPEG still at the sensor's full 1600×1200 — the panel's snapshots and its plots |
| `:80/settings` | picture settings: read them, or change them with query arguments |
| `:81/stream` | MJPEG, the live picture in the panel, paced to 18 fps |
| `:82/audio.wav` | endless WAV, 16 kHz mono PCM16, chunked so a browser can play it (the panel pumps it with `fetch` to keep its own 180 ms latency) |

### Stream size and zoom

Two more arguments decide what the picture costs and what it looks at:

| Field | Range | Meaning |
|---|---|---|
| `size` | 0, 1, 2 | 0 Niska 320×240 (the default), 1 Średnia 640×480, 2 Wysoka 800×600 |
| `zoom` | 1 … 3 | 1 full view, 2 the middle half, 3 the middle third |

Neither is done in software on the ESP32. `size` reopens the sensor at another
framesize; `zoom` was meant to move the sensor's own readout window into the
middle of the array (registers 0x3800–0x3812, read back from the driver first so
binned and unbinned modes both work) and ask for the same number of output
pixels, so a zoomed picture is a genuine crop **and costs exactly the same
bandwidth**.

**On the OV3660 in this board that crop does not survive**: the window is
accepted, the stream runs for a few seconds and then the driver blocks for ever
inside `esp_camera_fb_get()`, freezing the picture and every other camera
endpoint (measured 2026-12-02 — the details are in `docs/firmware-core.md`).
Freeing it needs a driver teardown while a task is blocked there, which reboots
the board. So `CAM_ZOOM_ALLOWED` is 0: the firmware reports `zoom: 1` and
`zoomOk: false`, the panel does the zoom itself by cropping the frame it already
receives (so the chips work again, see `docs/firmware-core.md`), and the crop
code stays behind the flag for a sensor revision that can take it.

Both mean tearing the camera down and starting it again, because the driver
sizes its frame buffers for the framesize it was opened with. A rebuild takes a
fraction of a second and the MJPEG connection survives it: the streaming task
holds one mutex from taking a frame to giving it back, so a rebuild waits for the
frame in flight instead of pulling the buffer out from under the socket.

`:80/capture` is a full-resolution still by the same route: the camera is
reopened at 1600×1200, given three frames to settle its auto-exposure, one frame
is copied out to PSRAM, and the camera goes back to the size the panel was
watching. At `zoom` 3 the still is the middle third at the sensor's own pixel
size (about 680×512) rather than an upscaled one.

### Picture settings

`/settings` with no arguments reports the current state; with arguments it
changes the picture. The panel uses nothing else, so a browser can play with the
same URL by hand:

```
/settings                              -> {"preset":"auto","brightness":0,...}
/settings?preset=night                 -> gain ceiling 128x, exposure +2
/settings?brightness=2&effect=2        -> manual, brighter, black and white
/settings?effect=0&mirror=1&preset=auto
```

| Field | Range | Meaning |
|---|---|---|
| `preset` | `auto`, `night`, `dark`, `sunny`, `manual` | a bundle the sensor applies |
| `brightness`, `contrast`, `saturation` | −2 … +2 | the sensor's own ranges |
| `sharpness` | 0 … 2 | edge enhancement |
| `effect` | 0 … 6 | none, negative, black and white, red, green, blue, sepia |
| `mirror`, `flip` | 0 / 1 | orientation |
| `size`, `zoom` | 0…2, 1…3 | stream size and digital zoom, see above |

Any explicit value other than `preset` moves the state to `manual`, so the
presets never half-apply. `auto` hands control back to the sensor. The panel
stores the last values in the rover's `/config.json` (`cam.view`) and pushes
them here when it connects.

**A setting survives the driver being rebuilt.** Six things rebuild the camera —
a still (`/capture` rebuilds twice, at 1600×1200 and back), a change of `size`, an
automatic recovery, the boot retry — and each one closes the driver and opens it
again, which resets every sensor register. So the settings live in `ViewSettings`
and are re-applied by one function on every rebuild:

- brightness, contrast, saturation, sharpness, effect, mirror and flip, always;
- the exposure side of a preset (`gainceiling`, `ae_level`, `aec2`) once somebody
  has chosen a preset, because before that the sensor's own defaults are what a
  fresh boot has always looked like;
- the colour default for this sensor (`saturation = -2` on an OV3660) only at the
  first `esp_camera_init()` of a boot, never again. It used to be re-applied on
  every rebuild, so taking a photo quietly changed the picture while the panel
  still showed the same preset name.

Measured 2026-12-07 with `tools/bench/cam-settings.py`: after preset *sunny* and a
hand-set saturation, a still moved the frame by 0.5 % of luma and 3.2 % of chroma
and a size round trip by 0.9 % and 2.1 %, against 2.7 % of drift with nothing
happening at all. The same script measures what the old behaviour cost by setting
the forced value on purpose: 27 % of chroma.

**Everything that touches the sensor holds one mutex.** `g_camGate` is taken for a
whole frame grab, for a rebuild, and — since 2026-12-07 — also by `/settings` and
by the quality restore at the end of a stream, which used to call into the driver
unprotected. `esp_camera_sensor_get()` returns a pointer into driver state that
`esp_camera_deinit()` frees, so an unguarded `set_*` can land in a driver another
task is closing. Callers that already hold the gate use the `…Locked()` variants;
the mutex is not recursive and taking it twice in one path is a deadlock.
`tools/bench/cam-stress.py` is the "everything at once" check.

**The gate is for the camera, not for the network.** A frame is copied into a PSRAM
buffer that is reused for the whole session, the driver buffer is returned, and the
gate is released *before* the socket write. Holding it across `client.write()` meant
a viewer that read slowly — or stopped reading — kept `/settings`, `/preview` and
`/capture` waiting for seconds per frame, because the send timeout is 3 s. The
quality step now uses the previous frame's write time, one frame of lag on an
adjustment that moves over many frames. Measured 2026-12-07 with
`tools/bench/cam-slow-viewer.py`, with a viewer that had stopped reading and its
socket still open: `/status` 41 ms, `/settings` 54 ms, a still 1.8 s.

`/settings` answers `applied`. If the camera gate cannot be taken (a wedged frame
grab) or a rebuild fails, the stored values are put back and the answer says
`applied: false`, so the panel can retry instead of showing a setting the sensor
never took.

**The frame-grab watchdog uses a flag, not a trick.** `g_grabActive` says a grab is
inside the driver and `g_grabSince` is the real `millis()` at its start; the rule is
`grabLooksStuck()` in `src/grab_watch.h`, a signed difference so the `millis()` wrap
is handled. It used to mark "in flight" by forcing the low bit of the timestamp
(`millis() | 1`), which for an even millisecond pointed one millisecond into the
future: a watchdog reading it in that same millisecond computed an age of
4 294 967 295 ms and restarted a healthy camera. Before restarting, the task
re-checks that it is the same grab still in flight. Twelve host checks, including
the old arithmetic, live in `tools/host-test/grab_test.cpp`.

Every answer carries `Access-Control-Allow-Origin: *`. That is what lets the
panel read pixels (brightness histogram, motion trace) and sound (spectrogram,
spectrum, oscillogram) **straight from the camera**, instead of asking the rover
to relay them and steal frames from its control loop.

The camera's audio carries a constant offset of about 1 630 counts on this
board; the firmware subtracts the mean of every 16 ms block before sending, so
the level meter and the spectrum show the room, not the offset.

## Build and flash

```sh
cd firmware/navcam
cp src/secrets.h.example src/secrets.h    # then edit: network name and password
pio run                                   # build
pio run -t upload                         # flash
pio device monitor -b 115200              # prints the address it got from DHCP
```

`secrets.h` is git-ignored. If the upload cannot open the port, hold **BOOT**,
tap **RST**, release **BOOT**, then upload again — the same dance the core board
needs.

### Firmware updates over Wi-Fi

After that first cable flash the camera updates itself over the network: it
listens for `espota` on UDP 3232 (ArduinoOTA) as soon as `NAVCAM_OTA_PASSWORD`
is set in `src/secrets.h`.

```powershell
$env:OTA_PASSWORD = "the same password as in secrets.h"
cd firmware/navcam
pio run -e navcam-ota -t upload                  # uses arturion-x1-cam01.local
# if this computer cannot resolve .local:
pio run -e navcam-ota -t upload --upload-port arturion-x1-cam01.local
```

The video and sound tasks stop sending when the update starts, so the upload
gets the whole radio; the panel keeps the last picture until the camera reboots
on the new firmware. `partitions.csv` keeps two application slots for exactly
this reason, so a failed upload still boots. `/status` reports which slot is
running (`"ota":"app0"` or `"app1"`): an update flips it every time, which is
the quickest way to see that the new image really is on the board.

Leave `NAVCAM_OTA_PASSWORD` out and the listener never starts — no unauthenticated
way to replace the camera's firmware.

The serial monitor ends with the addresses:

```
Nazwa w sieci (DHCP): arturion-x1-cam01
Adres: http://192.168.x.x
mDNS: http://arturion-x1-cam01.local
Gotowe: / , /status , /capture na porcie 80, /stream na 81, /audio.wav na 82
```

## The name it answers to

`NAVCAM_HOSTNAME` in `src/config.h` is `arturion-x1-cam01`, and it is used for
both things a network can ask for:

- the **DHCP hostname**, so the router's client list shows
  `arturion-x1` (the rover) and `arturion-x1-cam01` (this camera) side by side
  instead of a nameless `espressif` module;
- the **mDNS name**, so `http://arturion-x1-cam01.local` works wherever the
  device resolving it speaks mDNS — which is how the panel finds the camera
  without being told an address.

`/status` reports it as `"host":"arturion-x1-cam01"`, and the camera's own page
prints it, so there is no guessing which module is on the bench.

## Which network it joins

The camera is a plain client, exactly like the rover: it joins the home Wi-Fi,
and away from home it joins the same phone hotspot the rover uses. The rover has
no access point of its own any more (removed from the core on 2026-12-03), so
there is nothing to fall back to — for a session in the yard, put the hotspot's
SSID and password in `src/secrets.h` (`NAVCAM_HOME_SSID`,
`NAVCAM_HOME_PASSWORD`). At home the panel reaches the camera directly by name
(`http://arturion-x1-cam01.local`) at full speed.

The camera serves its ports, retries the sensor and accepts updates whether or
not the network is there: `setup()` starts the three servers, the camera, the
microphone and OTA first, then makes one join attempt (12 s). If that fails the
loop retries every 5 seconds for ever, so a router or hotspot that comes up
later is picked up without a reboot.

If the link drops, the same retry brings it back without anyone power-cycling
the camera.

## Pointing the panel at it

Normally nothing has to be typed: the panel derives all three addresses from the
camera's name — stream `http://arturion-x1-cam01.local:81/stream`, still
`/capture`, sound `:82/audio.wav`. The settings dialog (gear icon → **Kamera**)
still accepts explicit addresses; a value typed there wins over the default.

## When things go wrong

The camera hangs off a rover that is driven by a child, so it is built to come
back by itself instead of waiting for someone to power-cycle it:

| Symptom | What the camera does |
|---|---|
| sensor returns no frames (brownout, ribbon, wedged driver) | after ~40 failed grabs the camera driver is torn down and started again; three failed recoveries in a row reboot the board |
| camera did not start at boot | retried every 10 s, and the heartbeat line in the serial log says `kamera=brak` meanwhile |
| Wi-Fi link lost (rover restarted, router rebooted) | reconnects to the network it chose every 5 s, on its own |
| viewer disconnects | the stream and audio handlers drop the client at once, so the next phone can connect |
| a second viewer asks for the picture while one is watching | the newest viewer wins: the newcomer's request line is read, and only when it asks for `/stream` does it take the port. Anything else (a probe that only connects, a wrong path, a request that never ends) is answered and closed without touching the session on screen |
| a connection opens the stream port and says nothing | closed after `STREAM_REQUEST_TIMEOUT_MS` (3 s), and at most `STREAM_REQUEST_MAX` (256) bytes of its request line are ever read. Before 0.1.31 there was no deadline: a phone that lost Wi-Fi mid-handshake could hold the port for ever and no other viewer could take the picture |
| update in progress | streaming and sound stop so the radio belongs to the upload; recovery and reboots are suppressed until it finishes |
| unexpected restart | the serial log prints the reason (`power-on`, `brownout`, `panic`, `task watchdog`, …) before anything else |

## Measured on the board (2026-12-02)

| | |
|---|---|
| video | 640×480 MJPEG, 18.2 fps delivered, 17.6 kB per frame, 26 ms on the wire |
| stills | 15–22 kB per JPEG at 640×480, no failures in 16 back-to-back requests during video + sound (firmware 0.4.0; 0.1.1 takes stills at 1600×1200 and has not been measured here) |
| sound | 32 kB/s, real-time 16 kHz mono, quiet room 9–36 counts RMS |
| load | 11–15 fps with video *and* sound streaming; heap steady at ~208 kB free |
| update | over-the-air upload of the whole image in 76–101 s, slot flips `app0 → app1 → app0` |

## Heat (measured 2026-12-06)

The board sits in a small printed case with no airflow and reported **82.5 °C** on its
own die thermometer while streaming 12 fps QVGA with the sound on. Nothing in the frame
path needs a fast processor — the sensor hands over finished JPEGs and the ESP only
copies them to a socket — so the clock, the transmit power and the sensor's own clock
were turned down one at a time, and every step was re-measured:

| setting | die temperature | frame rate | quality |
|---|---:|---:|---:|
| 240 MHz, transmit 19.5 dBm (the defaults) | 82.5 °C | 12 fps | 22 |
| 160 MHz, transmit 11 dBm | 80.5 °C | 12 fps | 22 |
| 80 MHz, transmit 11 dBm | 78.5 °C | 11–12 fps | 22 |
| 80 MHz, transmit 11 dBm, sensor clock 10 MHz | **74.5 °C** | 12 fps | 22 |

All of it is one place — `CAM_CPU_MHZ`, `CAM_TX_POWER_DBM` and `CAM_XCLK_HZ` in
`src/config.h` — so any of it can be raised again if a longer link ever needs it.
Checked at the new settings rather than assumed: QVGA and SVGA both still stream at
12 fps (22 kB frames at 800×600), a 1600×1200 still comes back in 1.8 s, the sound
still carries its full 32 kB/s, and the reported RSSI did not move (−63 → −61 dBm at
the same distance). What is left of the 74 °C is the sensor, the power amplifier and
the regulator on a very small board: a heatsink or a hole in the case will do more than
another hundred lines of firmware.

## What it does not do yet

- No pan/tilt: those servos are driven by the core board through the PCA9685.
  The camera sliders in the panel move them, not this board.
- Stream size (Niska/Średnia/Wysoka) and 1×–3× zoom *are* adjustable at run
  time through `/settings` since 0.1.1, together with brightness, contrast,
  saturation, sharpness, colour effect, mirror and flip. The sensor-window zoom
  is the one piece of 0.1.1 that has not yet been checked on the board: it is
  written to fall back safely (the full window is put back and `zoomOk` goes
  false) if the OV3660 refuses the crop.
- One viewer per stream, one listener per sound port. A second viewer takes the
  stream over as soon as it asks for `/stream` (newest wins, since 0.1.31 the
  request line is checked before the port changes hands and a silent newcomer is
  closed after 3 s), and both ports drop a client that stops reading after two
  seconds so a closed tab cannot lock them.
- Fixed address at home: a DHCP reservation in the router (`arturion-x1-cam01.local`), so the
  IP does not move between boots. The panel still uses the name, so this is a
  fallback rather than something to configure.