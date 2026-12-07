# Core firmware and mission control

`firmware/core` is the ARTURION-X1 core controller firmware. It joins the
2.4 GHz Wi-Fi network, serves the mission-control panel from LittleFS and owns
the WebSocket control link. `mission-control/` holds the browser sources; they
are copied into `firmware/core/data/` at build time, so edit the sources in
`mission-control/` and never the generated `data/` directory.

## Build and flash

```powershell
python -m pip install platformio rjsmin rcssmin
cd firmware/core

# one-time: create the local, gitignored secrets file
Copy-Item include\secrets.example.h include\secrets.h
# ...then edit SSID candidates, Wi-Fi password, fallback AP password and
# OTA_PASSWORD (leave OTA_PASSWORD out and over-the-air updates stay off)

pio run -t uploadfs   # web assets -> LittleFS
pio run -t upload     # firmware
pio device monitor -b 115200
```

`rjsmin`/`rcssmin` are optional: without them the assets are only gzipped.

### Firmware updates over Wi-Fi

The board listens for `espota` on UDP 3232 (ArduinoOTA) once `OTA_PASSWORD` is
set in `secrets.h`, so every update after the first one needs no cable, no
BOOT/RST and no disassembly — the rover can sit on the floor:

```powershell
$env:OTA_PASSWORD = "the same password as in secrets.h"
cd firmware/core
pio run -e core-ota -t upload          # uses arturion-x1.local
# if this computer cannot resolve .local:
pio run -e core-ota -t upload --upload-port <the rover's address>
```

The old image stays in the other application slot until the new one has booted,
so a failed upload leaves a working rover. An upload cuts the drive immediately
(`onStart` stops the motors and drops the driver into standby) and the panel
reconnects by itself after the reboot.

`espota` carries the application only, and the panel is a file in LittleFS, so a
panel-only change used to mean a cable. `POST /api/panel` closes that gap: it
takes the gzipped bundle as a raw body with the OTA password in a header, writes
it beside the running one and swaps it in only when the whole file has arrived
and starts with the gzip magic, then reboots:

```powershell
cd firmware/core
pio run -e core -t buildfs                                           # data/index.html.gz
curl -X POST --data-binary "@data/index.html.gz" `
     -H "Content-Type: application/octet-stream" `
     -H "X-Ota-Password: the password from secrets.h" `
     http://arturion-x1.local/api/panel
```

It answers `{"ok":true,"bytes":61578,"free":315392}` and restarts half a second
later; a wrong password or a bundle that is not gzip gets `403`/`400` and leaves
the running panel untouched. Measured on the board (2026-12-02): 61 578 bytes in
one request, panel replaced, board back with 0.1.19, `identity` requests then
404 because the plain copy is gone — a browser always sends
`Accept-Encoding: gzip`, and it was 218 kB of LittleFS that the next upload
needs. The build now ships only the gzipped bundle for the same reason.

The very first update still goes through the cable, and so does any change to
`partitions_arturion.csv`. When flashing by hand with `esptool`,
write `boot_app0.bin` too — it resets the OTA selector, otherwise the board
keeps booting the slot an earlier over-the-air update filled:

```powershell
esptool --chip esp32 --port COM10 --baud 460800 --before no-reset --after no-reset `
  write-flash 0xe000 "$env:USERPROFILE\.platformio\packages\framework-arduinoespressif32\tools\partitions\boot_app0.bin" `
              0x10000 firmware.bin 0x390000 littlefs.bin
```

**Cable flashing when the buttons are awkward (2026-12-03).** This board's CH340
has no DTR/RTS wiring, so the chip only enters the ROM downloader while somebody
holds BOOT and taps EN — and coordinating that with a ten second `Connecting...`
window is what produced a string of `Wrong boot mode detected (0x13)`. What works
is a long connect window: run esptool with `--connect-attempts 120` (about three
minutes of trying) and press BOOT+EN at any point inside it. Two more details from
that session: once the chip is in the downloader it stays there until something
syncs, so a **second** run with `--before no-reset --baud 115200` finishes the job
without touching the buttons again (460800 baud produced `Invalid head of packet`
on this cable and 115200 wrote the whole 1.21 MB in 71 s with the hash verified);
and a cable flash writing the bootloader, the partition table and `boot_app0` as
well is the clean way out of a state where espota fails with `error 3 (receive)`.

### Flash layout

The board uses `partitions_arturion.csv` instead of the stock table because the
default 1.25 MB application slot was already 84% full:

| Region | Offset | Size | Purpose |
|---|---|---:|---|
| nvs | 0x9000 | 20 KB | Wi-Fi calibration and settings |
| otadata | 0xE000 | 8 KB | OTA selector |
| app0 | 0x10000 | 1.75 MB | Firmware (64% used) |
| app1 | 0x1D0000 | 1.75 MB | OTA target, same size as app0 |
| littlefs | 0x390000 | 384 KB | Web panel, future mission logs |
| coredump | 0x3F0000 | 64 KB | Crash dump |

Flashing this table once is required; afterwards the cable is only needed for a
table change - the firmware goes over Wi-Fi with `espota` and the panel goes over
Wi-Fi with `POST /api/panel`.

### Web asset pipeline

`scripts/copy_web.py` runs before every build and `uploadfs`:

1. reads `mission-control/index.html`, `styles.css`, `i18n.js` and `app.js`,
2. minifies CSS/JS and inlines them, plus the favicon as a data URI,
3. writes a single gzipped `data/index.html.gz`.

One request instead of six matters because the Arduino `WebServer` handles one
client at a time and closes the connection after every response; parallel asset
requests occasionally came back truncated. Final size: 219 kB minified, 60 kB
gzipped. Only the gzipped file is stored: every browser accepts it, and the plain
copy was 218 kB of a 384 kB filesystem that `POST /api/panel` needs to hold a new
bundle beside the running one. A client that does not send `Accept-Encoding: gzip`
(e.g. `curl` without `--compressed`) gets `404`.

Sources stay split in `mission-control/` for local development: open
`mission-control/index.html` over any static server and it loads the three files
normally.

Some ESP32-WROOM-32D boards do not wire the USB-serial DTR/RTS lines to
IO0/EN. If the upload fails with `Wrong boot mode detected`, hold **BOOT**,
tap **RST**, release BOOT and retry the upload command.

Never commit `include/secrets.h`; it is listed in the repository `.gitignore`.

## Startup behaviour

1. Drive outputs are initialised safe: motor direction pins low, PWM duty 0,
   TB6612 `STBY` low (standby), no arming.
2. LittleFS is mounted and the panel is served on port 80.
3. `WiFi.mode(WIFI_STA)`: the rover is a plain client, with no access point of
   its own. One radio doing one job — an AP on a different channel than the
   router made every transfer stall for seconds (see the README).
4. The Wi-Fi station tries the network that worked before this power cycle first,
   straight from NVS (`Preferences`, namespace `wifi`) and without a scan, because
   scanning plus joining used to be the slowest part of a cold start. If that
   fails it scans only 2.4 GHz channels, logs every visible SSID with RSSI and
   channel, and tries the SSIDs listed in `secrets.h` in order, followed by any
   other SSID sharing the primary name prefix, strongest signal first (maximum
   four attempts, 10 s each). A phone hotspot for the yard is one more entry in
   `kSsidCandidates`, with the shared `WIFI_PASS`.
5. If no candidate connects the rover simply keeps looking: `wifiMaintain()`
   retries the remembered network every 20 s and rescans every 60 s, so a hotspot
   switched on after the rover booted is still found. `/api/status` reports `mode`
   as `sta`, or `offline` while there is no link.
6. `http://arturion-x1.local/` is advertised over mDNS; the address itself comes
   from the router or the hotspot, so the panel's settings dialog holds it.

While the link is up the gateway is probed once a minute with a TCP connect. A
refused or accepted connect proves the IP path works; two probes that run out
their 500 ms timeout in a row mean the association is a **zombie** — the driver
reports `WL_CONNECTED`, RSSI keeps moving with the beacons, and nothing gets
through — so the rover rejoins by itself instead of waiting to be power cycled
(2026-12-03: exactly that, `[stat]` printing a healthy address over the cable
while ping, HTTP and OTA were all dead).

The ESP32 cannot see 5 GHz networks. An SSID that only exists on the 5 GHz
radio never appears in the scan and is skipped.

## Mission control panel

The panel is served by the core and works without any installation:

- **Language switch (PL / EN)** in the top bar. Polish is the default; the
  choice is remembered per browser.
- **Status pills**: LINK (is the panel talking to the rover, tooltip shows the
  address), NET (the SSID the rover joined) and PAD, plus a one-line status strip
  with the current state and, on
  its right, a permanent motor indicator: green `silniki wyłączone` while
  nothing is unlocked, red `silniki aktywne` while a shoulder button has them
  open. Strength is read from the `Łączność` card and nowhere else, and the
  telemetry card is the two machines' health — address, uptime, RAM, flash, CPU,
  chip temperature, connected panels, the same for the camera minus flash — with
  no `Sieć`, `Sygnał` or `Firmware` rows: the name is the NET pill, the strength
  is the plot, and the two versions are the footer (2026-12-07, "mamy to u góry").
- **Link card (`Łączność`)**: the card above the image holds one wide plot — one
  sample a second (five-minute rolling window) for both links — the rover in
  accent orange, the camera in cool blue — with the level word and dBm beside
  each line (`Łazik`, `Kamera`; the same names the telemetry card uses).
  The background is banded with the same five colours (`bardzo dobry` ≥ −55 dBm,
  `dobry` ≥ −65, `średni` ≥ −75, `zły` ≥ −85, `bardzo zły` below), and both ends
  of the axis are labelled with the same two extreme words, so the top of the
  plot and the caption of the line never disagree; driving
  away from the router shows the lines sinking into the red band; a gap means
  that device was silent, not that the link jumped. The plot's word for received
  power is `Sygnał`, not `Zasięg`: RSSI is dBm, not a distance.
- **Picture plots**: the brightness histogram and the motion trace moved out of
  the link card and sit inside the image-and-sound card, directly above the
  picture — they describe what the camera sees, so they belong with it, and the
  link card keeps only what is about the radio. They are fed **from the canvas
  the video is already drawn on**: every 150 ms the last decoded frame is copied
  into a 64×48 scratch canvas and sampled, so a plot follows the picture with one
  frame of delay and costs no request at all (measured: 6 samples/s with a live
  stream and exactly one still request per session). Without a live canvas they
  fall back to a once-a-second poll of the camera's `/preview`, which returns the
  current streaming frame without reopening the camera — `/capture` would freeze
  the video for a second, so it is never used for this. Motion is normalised to a
  350 ms reference interval, so the number means the same at any sampling rate.
- **No-link popup**: whenever the panel is not talking to the rover (no address,
  connecting, or link lost) a small pill appears at the bottom of the screen
  saying `Brak połączenia z łazikiem — próbuję ponownie…`, and the telemetry card
  labels its numbers `brak łącza`. A full-size notice says the same thing once a
  link has been lost or the page has been trying for 8 s, and it carries its own
  `Ustawienia połączenia` button: without it the notice would cover the gear and
  the address field would be unreachable exactly when it is needed. It is
  translated like the rest of the panel (it used to be hard-coded Polish). There
  is no separate simulation mode and no frame around the panel: a two-second
  hiccup used to look like a mode the panel had entered. Both notices disappear
  on the first telemetry frame back.
- **Emergency stop**: a red "Awaryjne zatrzymanie" button sits in the middle of
  the status strip. It ignores the pad, sends `stop`, zeroes the drive, stops
  sending servo targets (the arm holds the position it had) and latches a
  fault, and nothing moves again until the fault is cleared on purpose — while
  it stands the panel refuses to arm on the deadman, refuses servo commands
  (sliders snap back) and the rover rejects `arm` and `servo` too. The same
  button then turns amber and reads "Skasuj błąd", so the way out is always in
  exactly the same place; the fault banner in the telemetry card carries the
  same action. Space on the keyboard and Y on the pad do the same thing, and B
  on the pad (or B/C on the keyboard) clears the fault.
- **Drive with a deadman input**: the drive is only armed while LB on the
  gamepad or Shift on the keyboard is held. Releasing it
  disarms immediately. There is no separate arm button; a stop latches a fault
  that must be cleared before the drive can be armed again.
- **No on-screen stick**: the card that used to carry the round stick is the
  function row now — headlights, horn, clear-fault — because the pad, the
  keyboard and a phone's own touch controls all drive and a fourth set of
  controls for two wheels was one too many. The stick went on 2026-12-07 with
  the `pointer` deadman, `renderStick()`, `renderDuty()` and the Gaz/Skręt/
  Lewe/Prawe read-outs; `computeInput()` now reads pad, then keyboard. Keyboard
  WASD/arrows plus Shift remain the only drive that does not need a pad.
- **Rover top view**: rear-left and rear-right wheels show the real drive
  output (direction and magnitude) as a bar inside the wheel, the front axle is
  drawn as a dashed, empty wheel because it is free, and the camera and arm show
  their commanded positions. There is no legend under the drawings any more:
  every number it used to repeat already sits in the function card and in the
  telemetry, so the card carries the pictures only. The
  drawing follows the planned chassis
  layout: the front axle sits further from the nose than the rear axle sits from
  the tail, so the long nose and the short tail are visible. The arm is mounted
  forward and drawn as a plan projection — only the base servo swings it
  sideways, while the shoulder and elbow just shorten the outline, which is why
  the side view next to it exists. The camera sits **behind** the arm, on a mast
  above the rear deck: it is drawn as a head with a lens, over a dashed boom
  footprint and a soft shadow (it is higher than the arm, hence drawn on top),
  and it turns with the pan servo. A front sonar sits on the nose with a beam
  whose length follows the measured distance (red tint under 30 cm, nothing at
  all when there is no reading yet); the beam is drawn at the roughly 15°
  half-angle the HC-SR04 really listens in, and four bumper pads — front-left,
  front-right, rear-left, rear-right — light up on contact.
- **Rover side view**: the same rover from the side, because the top view cannot
  show how the joints bend. The turret and the arm are at the front, the camera
  hangs on a mast at the rear and only its **tilt** is drawn here (pan is the
  top view's job). There is no base dial: the base rotation is already visible
  above. The shoulder stops before the arm can swing through the deck and the
  forearm is drawn resting on it instead of passing through, so the picture
  shows a mechanical limit rather than an idealised robot. Both drawings sit
  side by side and small, bottom-aligned so the two captions line up: they are a
  glanceable status panel, not a poster, and the column underneath them has a
  power card and telemetry that matter more on a 1080p screen.
- **Camera tilt, and which way is up**: the tilt servo is not mirrored in
  firmware (`SERVO_INVERT_5 0`) and the module is bolted to the mast upside
  down, so the panel inverts the tilt **once**, in one function, for both the
  HUD number and the side-view drawing. Measured 2026-12-07 by commanding servo
  5 to 30 % and then 70 % and comparing two stills: the higher value points the
  lens **up** (the desk leaves the frame, the arm and the wall come in). The
  readout therefore says a negative angle while the camera looks up, and the
  drawing turns the camera the same way, so the number and the picture can never
  disagree. Pan is the opposite case and is mirrored in the firmware, because
  "right" at the stick must move the picture right.
- **What the panel does not do any more**: there are no arm or camera sliders.
  The pad owns both (LB for drive and camera, RB for the arm), so a column of
  sliders was six controls that duplicated the stick and cost the whole left
  column on a screen where the distance and air cards are worth more. The
  channels are unchanged: a script or the bench console still drives every
  joint, and `servo`/`servo_us` on the WebSocket are untouched.
- **Log card**: its own card under the air sensor, one line per event with a
  timestamp (link, arming, faults, camera, snapshots, gamepad), repeats
  collapsing into a counter, warnings in amber and faults in red. It grows into
  whatever height the left column has left over and scrolls once it is full, so
  a chatty session never pushes the page around.
- **Layout**: the left column holds the function card, the distance card, the air card
  and the log underneath them, the centre is the signal plot and the image and
  sound card, and the right column shows the two rover drawings, the power card
  and telemetry. Only the left column stretches with the page row and hands its
  spare height to the log list; the image-and-sound card is sized by its own
  content, so a taller neighbour can never pull the video frame out of shape.
- **Power card, two sizes**: `Kompakt` (the default, remembered on the device)
  shows each circuit's current, its status pill and a short trend; `Szczegóły`
  adds voltage, power, peak, energy, charge, the plot caption and the two reset
  buttons. Hiding rows changes the card's height, and the `ResizeObserver` on
  the grid redraws the canvases into their new box, so no chart is left
  squashed. Measured at 1920×1080 on the published panel: the card is 464 px
  compact against 828 px in detail, which is what lets the drawings, the power
  card and telemetry share a 1080p screen without a scroll for the right column.
- **Credit line**: under the grid, `Artur i Szymon · zobacz kod źródłowy` with
  the repository mark, so the build has a name on it and a way back to the
  source, plus both firmware versions (`łazik 0.5.0 · kamera 0.5.0`). The two
  numbers are printed from telemetry and from the camera's `/status`, and they go
  amber when they differ: the boards are built together and carry one number, so
  a pair that disagrees means one of them is stale. A camera that has not
  answered shows a dash instead of a guess. It is plain text and one link: no
  scripts, no fonts, no network calls.
- **Camera in settings**: the MJPEG address is entered in the settings dialog,
  not next to the video. A missing camera leaves an empty frame with a single
  button that opens those settings.
- **The frame is 4:3 and fills the card**: the video box keeps the camera's own
  640×480 shape, so the picture is not letterboxed and no space is spent on
  black bars.
- **How the card reflows**: the picture and its settings column sit side by side
  while the card is wide enough, and stack when it is not — but the switch is a
  viewport media query, so it has to follow the page grid rather than taste.
  Three states: above 1320 px three page columns leave the middle one narrow, so
  the picture goes full width of the card with the settings in a multi-column
  grid underneath; between 1320 and 1240 the middle column spans the page and the
  settings column comes back beside the picture; below 1240 the same wide card
  keeps them side by side, and below 820 the card is a phone, so it stacks again.
  The picture is capped at 54vh tall and its width is tied to that cap
  (`min(100%, 72vh)` = 54vh × 4/3), so it is exactly 4:3 — without that the
  aspect ratio would shrink the width once the height hit the cap and leave a
  hole beside the picture. The only exception is a phone narrower than 320 px,
  where the 240 px minimum height wins and the video is pillarboxed a little.
  Card headers wrap instead of clipping their tags
  (frames per second, camera state) on a narrow screen.
- **The stream is pumped, not an `<img>`**: the panel reads the MJPEG response
  with `fetch()`, cuts it into frames on the boundary marker and hands each one
  to `createImageBitmap()` and a canvas. A frame that arrives while the previous
  one is still being decoded is dropped instead of queued, so the picture stays
  as fresh as the link allows and a slow laptop cannot build up seconds of
  delay. Because the pixels sit on a canvas the browser is allowed to read them,
  which is what feeds the snapshot button and the two image plots.
- **Picture controls beside the frame**: a narrow column on the right of the
  video holds five presets (`Auto`, `Noc`, `Ciemno`, `Słońce`, `Ręcznie`), four
  sliders (jasność, kontrast, nasycenie, ostrość), seven colour-filter chips
  (brak, czarno-białe, sepia, negatyw, czerwień, zieleń, błękit) that light up
  one at a time, plus an orientation group of two toggle chips — `Lustro`
  (mirror) and `Do góry nogami` (flip) — which stay on until clicked again, so
  the picture settings read as one family of filters instead of filters plus a
  pair of checkboxes. Both chips start unlit: `Lustro` because nothing is
  mirrored, `Do góry nogami` because the sensor's inverted mount is corrected by
  the camera itself, so the picture on screen is the normal one (see below).
  Every change — presets, sliders, filters, mirror and flip — is sent to the camera's `/settings` and stored in
  `/config.json` under `cam.view`, so the picture a child just set up survives a
  reload and follows to another device. On connect the panel reads the camera's
  own state first and shows that, not a guess, and it pushes a stored *preset* as
  a preset — not as five manual values — which is what used to demote a saved
  `Auto` to `manual` on every page load.
- **The camera hangs upside down, and only one end says so** (2026-12-02, revised
  2026-12-03): the navcam starts with `vflip` on (`g_view.flip = 1`, and the
  OV3660 path forces it too) because the module is bolted to the mast inverted,
  so `flip = 1` *is* the upright picture. The panel's defaults have to agree —
  it sends its whole view on every connect, so a `flip: 0` default would turn the
  world upside down the moment the page loads — and they do (`flip: 1`).
  Verified against the real camera by setting the registers to the four
  combinations and reading the stills: `mirror=0, flip=1` is the upright picture
  and `flip=0` puts the keyboard on the ceiling. What was wrong was the chip:
  it lit up on a normal boot, which reads as "the picture is being altered"
  when in fact nothing is. `orientIsOn()` is now the one place the two senses
  differ — `Do góry nogami` lights when the picture is deliberately upside down
  (`flip = 0`) and stays dark for the normal, upright one. The register itself,
  the wire format and the stored `cam.view` are untouched, so no camera needs
  reflashing for this.
- **Zoom by cropping in the browser**: three chips, `1×`, `2×` and `4×`. The
  panel takes the middle 1/1, 1/2 or 1/4 of the frame it already has and scales
  it back up into the same canvas, so the picture itself is all that changes —
  the camera is never asked to do anything, nothing extra travels over Wi-Fi, and
  the switch is instant. Each chip's tooltip quotes the pixels that step would be
  made of at the current stream size (`4× — 80 px obrazu`), which is the honest
  cost and the reason 4× is the ceiling: at 320×240 that is already a 80×60 crop,
  and 8× would be a 40×30 mosaic. The HUD plate and every burned-in snapshot say
  `CAM-01 · MJPEG · 2×` when a zoom is on and just `CAM-01 · MJPEG` at 1×, and a
  photograph is always the cropped region at full sensor resolution (400×300 at
  4× from a 1600×1200 still) rather than an enlarged one. There is no angle in
  degrees anywhere any more: an earlier version carried a field-of-view figure
  with a `Przelicz` calibration (measure the frame width at a known distance), and
  it earned its removal — the number was a guess with a tilde in front of it, it
  needed measuring with a ruler, and it told nobody anything the pixel count does
  not tell better. A saved profile that still says `zoom: 3` snaps to the nearest
  chip, so a chip is always lit and the crop always matches it.
- **Stream size, zoom and fps**: under those groups sits `Strumień` — three size
  chips (`Niska`, `Średnia`, `Wysoka`, default Niska) and three zoom chips
  (`1×`, `2×`, `4×`). Only `size` goes to the camera; the zoom is the panel's own
  crop. The card header
  next to `OBRAZ JEST` carries the stream's own numbers, read from the camera's
  `/status`: frames per second and the **real** pixel size (`17 kl./s ·
  320×240 px`), so a child can see what the picture really is rather than guess.
- **Digital zoom is switched off, because this sensor cannot survive it**
  (2026-12-02, measured on the board). The crop was written into the sensor's
  window registers with `set_res_raw`, exactly as the driver intends, and it
  looked like a success: `/settings` answered, the stream ran at 18 fps for three
  or four seconds, `/status` reported `crop: 0.5`. Then `esp_camera_fb_get()`
  blocked inside the driver for ever — the panel showed a still frame, the stream
  port sent its headers and then nothing, `/capture` and `/preview` answered
  `503 camera busy`, and only `/status` kept working because it never waits for a
  frame. Recovering needed `esp_camera_deinit()` while a task sat blocked in the
  driver, which trips a FreeRTOS assert (`xTaskRemoveFromEventList`, tasks.c:3894)
  and reboots the board. That is a freeze with a crash for afters, so the crop is
  now compiled out (`CAM_ZOOM_ALLOWED 0` in the navcam config) and the zoom moved
  to where it costs nothing: the panel crops the frame it already has and scales
  the middle 1/1, 1/2 or 1/4 of it back up into the same canvas, so the camera is
  never asked to do anything and `zoom` is not even in the `/settings` query any
  more. What a display zoom cannot
  do is invent detail: the pixels were never sent, so 4× looks softer, and the
  saved photograph is the cropped region at native resolution rather than an
  enlarged one. The camera code stays behind the flag for the day a sensor
  revision survives it. A new watchdog covers the general case —
  every frame grab is stamped, and a grab still in flight after 3 s restarts the
  board instead of leaving the camera holding its own gate for ever.
- **Aiming the camera and the arm is the pad's job**: LB drives and moves the
  camera, RB works the arm, so the panel carries no arm or camera sliders — see
  the layout note above. The picture panel keeps the image controls and the
  sound panel keeps the audio ones.
- **Snapshots**: the shutter is the first control in the picture panel (`Obraz`),
  full width above the presets — the same shape as the sound switch in the sound
  panel, because a control that belongs to a panel lives in that panel, on the
  same left edge as the sliders under it. It copies the live canvas — the frame
  the operator is looking at, at the stream resolution — stamps the HUD on it and
  saves it locally, so the picture costs nothing on the wire and cannot disturb
  the link. With nothing on screen it opens the camera's own `/capture` in a tab
  instead. **The rover is not part of this any more**: it used to relay the still
  through `GET /api/snapshot`, and that single request held the control loop for
  seconds — clicking "save a picture" is how the operator used to lose the link
  (the frame log of 2026-12-03 shows the socket dying 0.3 s after the photo
  arrived). The endpoint is gone with the relay. The file is named
  `arturion-YYYYMMDD-HHMMSS.jpg`.
- **HUD on the live frame and on snapshots**: corner brackets, the centre
  reticle, `ARTURION-X1` in the top-left, the camera pose in the top-right
  (`obrót −8° · pochylenie +31°`, degrees from the servo position with 0° at the
  middle of the travel and the tilt sign inverted — see the tilt note above),
  `CAM-01 · MJPEG` in the bottom-left and a timestamp in the bottom-right in
  ISO 8601 shape on local time without a zone suffix (`2026-12-01T00:19:49`). On
  screen the clock ticks once a second; saved snapshots carry the same set drawn
  onto the pixels. **Every label sits on its own dark plate** — the panel's navy,
  a 1 px accent hairline, a soft shadow — because the picture is whatever the
  rover is looking at: a bright sky or a white sheet would swallow a plain text
  shadow. Brackets, reticle and crosshair are drawn as a dark edge under a bright
  stroke for the same reason, and the label plate carries a small lit lamp (this
  is a camera, and it is looking). The reticle, brand and clock only appear over
  a live frame, so they never land on the empty-state button; the pose readout
  stays visible because it is live control feedback, and on a narrow screen it
  replaces the brand watermark while the fixed CAM label steps aside so the two
  bottom plates cannot meet. The BAT plate sits **8 px** above the CAM plate, in
  both the CSS and the snapshot painter: at 4 px the two touched on a 10 px font,
  which the owner spotted as a collision before anything else went wrong.
- **Audio**: an optional audio address drives an `<audio>` element with a
  play/pause button and volume. The browser only starts playback on a click, so
  the button doubles as the required user gesture. Without an address the
  button stays disabled. The snapshot and sound buttons carry muted line icons
  that brighten on hover and invert to dark on the accent colour when active,
  matching the toolbar icons.
- **Image plots**: under the frame two small plots describe the picture, both
  computed in the browser. "Jasność obrazu" is a 32-bin histogram of pixel
  luminance with `ciemno` / `jasno` at its ends and the mean brightness in the
  caption (0 % black, 100 % white); the bars are scaled to the tallest bin, which
  is what makes the *shape* readable, and the tooltip says so instead of letting
  anyone read a bar as "percent of the picture". "Ruch w obrazie" is a line of
  the last 60 samples of mean absolute luminance change (`wcześniej` / `teraz`)
  on a fixed 0–100 % axis — the same number the caption prints, so the height and
  the reading never disagree. While the video runs they are sampled from the
  **live canvas** every 350 ms — no extra request, no frame stolen from the
  stream, no radio time spent twice. When no video is running they fall back to
  the camera's own `/preview` once a second (the rover is not involved at all);
  polling stops when the tab is hidden, when no camera address is set and after
  three failures in a row (with one line in the log explaining that the camera
  refuses to hand over frames).
- **Audio scope**: under the snapshot and sound buttons three plots follow the
  playing audio, and they take the same shape as the picture above them: the
  plots stack in the left column, one under another, each across that whole
  column, with the gain and filter panel on the right at 214 px — so the picture
  card and the sound deck present one column of controls, aligned to the same
  edge. Side by side, the three plots shared those 400 px and each got a 127 px
  sliver, too narrow to read a spectrum in. Below 1320 px the deck folds to a
  single column exactly where the picture card folds its settings under the
  frame. The plots are: a spectrogram ("Spektrogram", time and frequency as
  colour), a frequency spectrum ("Widmo częstotliwości") with a 4096-sample
  window (about 85 ms at 48 kHz, drawn on a 60 Hz–8 kHz log axis so speech
  harmonics are visible) and a triggered oscillogram ("Oscylogram"). Each
  caption carries a one-line tooltip saying what the picture shows and which way
  the axes run, because "spectrum" and "oscillogram" are new words at this age. The spectrum
  carries plain `nisko` / `wysoko` labels at both ends of the axis; the
  spectrogram used to stamp the same two words up its side, which read as noise
  on a bright heat map and never matched the dim mono of its neighbours, so it
  has no words of its own any more — it shares its frequency axis with the
  spectrum beside it and its tooltip says which way is up.

  The vertical scale is **absolute**: the analyser's fixed −95…−15 dB window
  becomes the height of a bar (linear in dB, the way a real analyser draws it),
  and the spectrogram paints the same numbers into its palette. A frame was
  once normalised to its own loudest bin, which made a quiet room look exactly
  like a loud one and turned the gain knob into a no-op on the screen; now the
  same loudness always paints the same brightness, so the picture can be
  compared across seconds and `jaśniej = głośniej` is literally true. The
  oscillogram is absolute too — full height is the loudest level the converter
  can report — and each pixel column shows the whole min…max range it covers, so
  an 8 kHz tone no longer aliases into a slow phantom wobble. The dashed filter
  curve shares the bars' axis (0 dB at the top, −80 dB at the floor), which is
  what makes "the bars vanish under the line" an honest picture.

  The plots only run while sound is playing and need readable
  samples: a cross-origin camera must send `Access-Control-Allow-Origin`,
  otherwise the panel says so in the log and leaves the plots empty rather than
  muting the audio.
- **Latency: the panel pumps the sound itself** (2026-12-02). A `<audio>` element
  keeps a cushion to ride out network jitter, and that cushion is the delay
  between what the microphone hears and what the plots draw. Measured on a
  loopback mock, the element wandered between **13 ms and 972 ms** of latency in
  a minute and settled wherever the browser felt safe; on a real Wi-Fi link it
  simply buffers more. So the panel now reads the WAV with `fetch()`, walks the
  RIFF chunks to find the format (`PCM16`, mono or stereo — the camera is
  16 kHz mono), converts each block to samples itself and schedules it on the
  audio clock in 60 ms blocks. Latency is then a number we chose, and the reserve
  *is* that number — so it is not a constant any more. The pump starts at the
  fast end (**90 ms**), grows by **50 ms** every time a block arrives too late to
  be played on time, and creeps back down **10 ms** per calm 10 s until it is
  fast again. Measured on the loopback mock: **106–127 ms** against the 199–231 ms
  the old fixed 180 ms reserve produced; with `JITTER_MS=60` injected the reserve
  climbed 0.09 → 0.14 after a single late block and relaxed back to 0.13
  afterwards, so a noisy link finds its own floor and a healthy one stays quick.
  A dropped block also resets the clock to live (counted in `audioPump.resyncs`)
  instead of queueing stale audio, and a router buffer that flushes a second at
  once cannot build a tail either — anything older than 1.5 s is discarded. If
  the camera does not speak plain PCM WAV the panel falls back to the old media
  element, so a stream it cannot parse still plays (without the pump's advantage).
- **Volume, gain and the analysis are three different things**: the automatic or
  manual level sits on its own gain node, the listener's volume on a second one
  *after* the analyser tap, and the analyser's own smoothing was lowered from
  0.55 to 0.25 because 0.55 added about a fifth of a second of visible decay on
  top of everything else. Turning the speaker down therefore no longer empties
  the plots (it did while volume was folded into the gain node, and Chrome scales
  what a `MediaElementSource` hands over by the element's own volume), and a
  clap reaches the spectrum in the frame it happens.
- **All of the sound processing happens in the browser, none on the ESP**
  (2026-12-02, measured): the camera sends 16 kHz mono PCM16 with only the
  microphone's DC offset removed, because that offset is a hardware artefact
  and not a filter; everything else — gain, the biquad, the analysers — is
  Web Audio in the panel. The graph is `source → gainNode → filterNode →
  {fft, wave, volumeNode → destination}`, so the plots and the speaker are fed
  by the same filtered signal, and the automatic level taps `gainNode` before
  the filter so a low pass cannot fool it into undoing its own dip. Proven on
  the mock rather than assumed: reading a second of `/audio.wav` straight from
  the server and running a Goertzel on it gives amplitude 9000 at 220 Hz and
  9000 at 1000 Hz, i.e. both tones leave the camera untouched, while an
  analyser tapping `volumeNode` — the last node before `destination`, the
  closest thing to a microphone held to the speaker — reads:

  | filter | node | heard 220 Hz | heard 1 kHz | plot 220 Hz | plot 1 kHz |
  |---|---|---|---|---|---|
  | all-pass | 8000 Hz | −25.4 dB | −25.4 dB | −25.0 dB | −25.4 dB |
  | low-pass | 401 Hz | −24.2 dB | −40.5 dB | −23.7 dB | −40.5 dB |
  | high-pass | 1198 Hz | −54.8 dB | −26.9 dB | −54.3 dB | −26.9 dB |
  | band-stop (±1 kHz) | 1000 Hz | −25.5 dB | −105.0 dB | −25.1 dB | −105.7 dB |
  | band-pass (±1 kHz) | 1000 Hz | −45.7 dB | −25.4 dB | −45.3 dB | −25.4 dB |

  The heard and the plotted column agree within half a decibel at every
  setting, the `<audio>` element's own volume stays pinned at 1 so nothing
  bypasses the chain, and the low-pass figure — about 15 dB of cut an octave
  and a bit above the corner — is what a 12 dB/octave biquad should do. Both
  knob groups say so in a tooltip: the filter costs the ESP nothing because the
  ESP never sees the sound.
- **The plots draw per display frame, not per timer** (2026-12-02). A 12 fps
  `setInterval` was the last fixed delay in the chain: a clap that had already
  reached the analyser still waited up to 83 ms for the next tick. `drawScope`
  now runs on `requestAnimationFrame`, so the spectrum and the oscillogram
  follow the screen (~60 Hz), while the spectrogram keeps writing **30 new
  columns per second** on its own clock — otherwise its time axis would stretch
  by the frame rate. Verified on the mock: 293 canvas clears per second, and the
  1 kHz burst lands once per second with 127 px of history covering 4.2 s.
- **Audio knobs beside the plots**: gain and one biquad sit in the same card,
  wired into the Web Audio graph between the source and the analysers, so the
  plots and the speaker hear exactly the same signal. Gain is `auto` — it follows
  the room, so a whisper and a shout both land mid-scale — or manual, −20…+24 dB.
  The automatic level is measured **before** the filter and integrated as an
  error (`autoDb += needed × 0.08`), so it settles exactly where the measured
  RMS equals the target instead of stopping half-way, and a low pass cannot be
  cancelled by a gain that keeps chasing it. The readout shows both languages at
  once: decibels on the first line and the plain multiplier under them
  (`+6 dB` / `×2`, `−6 dB` / `×0.5`, `0 dB` / `×1`), because "×2 is twice as
  loud" is a sentence a child can check by ear while "6 dB" is not.
  The filter is off, low-pass, high-pass, band-pass or band-stop at a 60 Hz–8 kHz
  cutoff, and a width slider that becomes the Q of the two band filters. The
  chips carry the proper names — `Dolnoprzepustowy`, `Górnoprzepustowy`,
  `Pasmowoprzepustowy`, `Pasmowozaporowy` (Web Audio calls the last one
  `notch`) — with a one-line tooltip each, because "pasmowozaporowy" is exactly
  the kind of word a child can learn here instead of "ten trzeci przycisk".
  Every change shows on the pictures: the spectrum gets the node's own response
  curve from `getFrequencyResponse`, while the spectrogram shades the rejected
  band with a hatched DOM layer that stays put while the history scrolls
  underneath — around the band for a pass filter, over the hole in the middle for
  a band-stop. The
  sound settings live in `localStorage`, so a reload keeps what a child set up.
- **Audio button as the status light**: the sound switch sits at the top of the
  sound panel, in the right-hand column above the volume slider, and it is the
  status light itself — the old "dźwięk włączony / wyłączony" caption is gone,
  because the button itself says it: a speaker icon and the panel's normal
  border while silent, pause bars and
  the accent fill while it plays (`aria-pressed` for screen readers), with the
  three plots right underneath showing what is actually arriving. Without an
  audio address the button is disabled and its tooltip says so.
- **Sound is on by default** (2026-12-02): the panel starts the microphone as
  soon as a frame arrives, and the button remembers an operator who turned it
  off (`cam.audioOn` in `localStorage`). A browser will not let an untouched
  page make noise, and starting the pump against a suspended audio clock would
  queue blocks for a clock that never advances, so `startAudioWanted()` asks
  once: if the context comes back suspended the panel arms a one-shot
  `pointerdown`/`keydown` listener — the same first touch that arms the sticks —
  and only then starts the pump. Verified by making `resume()` refuse: the
  button stayed silent and unpressed with the pump stopped, and the first
  synthetic pointer press resumed the context and started the stream (blocks
  began counting again, `#cam-scope` went live). Two failures in a row is a
  camera with nothing to give, so it stops retrying by itself and leaves the
  button to the operator.
- **Charts card above the picture** (`Łączność`): the link strength of both
  devices (rover and camera, two colours, one sample a second, five minutes of
  history) sits in its own card over the camera card; the brightness and motion
  plots live inside the image card, above the frame.
- **Settings stored on the rover**: gamepad mapping, camera address and
  language are written to `/config.json` in LittleFS through `POST /api/config`
  and read back with `GET /api/config` on connect, so a new phone or laptop on
  the same network starts fully configured.
- **Settings dialog**: rover address with auto-detection, camera tab, gamepad
  choice, a live monitor of every axis and button, axis assignment (steer,
  throttle, camera pan/tilt), per-axis inversion, dead zone, a second and wider
  dead zone for the base joint, and button rebinding for deadman, STOP, arm mode,
  lights, beacon and clear. The base has its own zone because it is the one joint
  a resting stick can move by accident: a cheap stick that comes back to 0.1
  instead of 0 still clears a 14 % zone and leaves the turret creeping. The base
  uses `max(deadzone, baseDeadzone)` (22 % by default); the D-pad and the slider
  are unaffected because both are deliberate.
- **Default gamepad profile** (Xbox / GameSir T4n Lite): the sticks do nothing
  until a shoulder button selects a mode. LB: the left stick drives, the right
  stick pans and tilts the camera (Minecraft-style move and look). RB: both
  sticks move the arm — left X base, left Y shoulder, right X elbow, right Y
  gripper, with the D-pad and LT/RT as extra base and gripper axes. Buttons work
  in every mode: D-pad up toggles the lights, X sounds the horn, A toggles the
  beacon, B clears a fault, Y stops. (A pad whose hat is an axis instead of four
  buttons can rebind the lights to anything from the settings dialog.)
- **Keyboard**: WASD/arrows drive, Shift enables driving, Space or Y stops,
  L lights, B or C clears a fault, Q/E pan the camera.
- **Optional camera**: type the MJPEG address; a missing camera never blocks
  driving or telemetry, and an unreachable one is reported after 7 s.
- **No rover**: nothing on the panel pretends to be live. The wheels do not
  turn, holding the deadman logs that the drive stays disarmed, and the no-link
  notices stay up until telemetry returns.

## Control protocol

WebSocket endpoint: `ws://<rover>:81/`, JSON text frames carrying a `type`
string. Every frame is independent: no handshake state, no binary packing, so a
new message can be added on either side without touching the others. The panel
keeps a registry of known types (used for the tooltips in the frame log) and
ignores unknown ones instead of failing.

### Cadence and limits

The rates are deliberate: fast enough that the rover feels direct on the pad,
slow enough that the ESP32 is never the bottleneck.

| traffic | rate | why |
|---|---|---|
| `drive` | 25 Hz | below the 300 ms watchdog with a wide margin, smooth ramping |
| `servo` | ~16 Hz (60 ms) plus only on change (0.4% dead band) | one servo per frame, no floods |
| `ping` | 0.5 Hz | keeps ownership alive (owner timeout 8 s) |
| `telemetry` | 10 Hz | fast enough for the gauge needles, cheap on the radio |
| any type | hard cap 90 frames/s | last-resort guard in the panel; `stop`, `arm`, `claim`, `release` and `clear` bypass it |

A runaway page therefore cannot drown the link, and a dropped frame can never
be a safety command. Reconnects use exponential backoff (1.5 s, ×1.6, max 10 s)
and then settle into a slow 10 s beat that never gives up, so a rover switched
back on is picked up without a page reload or somebody retyping the address.

Client to core:

| type | fields | meaning |
|---|---|---|
| `hello` | `name` | request firmware/host info; the name is remembered |
| `claim` | `name` | take the sticks — always granted, newest panel wins |
| `release` | – | give up ownership (stops drive if armed) the next panel gets it |
| `arm` | `armed` | explicit arm/disarm; refused while a fault is latched |
| `drive` | `t`, `s`, `seq` | throttle and steering in [-1, 1] |
| `stop` | – | immediate stop, disarm and latch a fault; **allowed from any panel** |
| `clear` | – | clear a latched fault without arming |
| `servo` | `id` (0–5), `value` (0–1) | servo target; the joint walks to it at `servo.slewPerSec`, refused while a fault is latched |
| `servo_cfg` | `slew` (0.2–20 /s), and optionally `id` (0–5) with `minUs`/`maxUs` | ramp rate for every joint, or one channel's pulse window; the ack carries what is in force |
| `sonar` | `selftest` (any value) | bench self-test of the first rangefinder: trigger read-back, echo edges since boot, echo millivolts and one blocking `pulseIn()`; refused while armed |
| `lamps` | `check`: `posA` / `posB` / `stop` / `head` / `off` | a wiring check: blink that one PCA channel (1, 3, 2, 4) for 30 s so a lamp can be matched to a channel by eye, then hand it back to the logic; `off` cancels early |
| `light` | `id` (`front`/`rear`/`beacon`), `on` | `front` switches the headlights on PCA channel 4; `rear` and `beacon` are still only remembered |
| `sound` | `warning`, `horn`, `tune`, `say` | hold-to-sound request for the buzzer; the panel repeats it five times a second while a button is down, and anything not refreshed within 400 ms stops. `tune` plays „Wlazł kotek na płotek" (the D-pad's right key, no shoulder down); `say` is a one-shot interjection named by mood and key — `happy-up`, `happy-down`, `happy-left`, `happy-right`, `sad-up`, `sad-down`, `sad-left`, `sad-right` — that ends by itself, sent by any D-pad key with LB (happy) or RB (sad) held |
| `test_arm` | `armed`, `max` (0.05–0.60) | arm/disarm the bench diagnostic; disarms normal driving |
| `test_drive` | `left`, `right` (-1…1) | hold-to-run setpoint, scaled by the test ceiling; the 300 ms watchdog applies |
| `power` | `section` (`drive`/`arm`/`navcam`/`all`), `what` (`peak`/`energy`/`alarm`/`all`) | reset a peak, the energy counters or a latched overload |
| `drive_cfg` | `invertLeft`, `invertRight`, `slew` (0.2–20 /s), `max` (0.05–1), `mode` (`coast`/`brake`/`standby`) | motor polarity, ramp rate, duty ceiling and bridge state; refused while armed |
| `ping` | `t` | heartbeat and round-trip probe |
| `boot` | `password` (the OTA one) | stop the drive, drive GPIO0 low and reset into the ROM serial bootloader, so a cable flash needs no BOOT/EN dance |

**Control changes hands, it is not fought over.** Exactly one panel holds the
sticks: the newest one to connect takes them, and a `claim` from any panel is
always granted (the drive stops first if it was armed, so nothing keeps moving
under a panel that no longer has control). Every other panel is told who has it
and becomes a spectator — a full-page notice naming that panel, with a "take
over" button. Two children arguing over the rover can therefore always settle it
from the screen, and nobody is stuck behind a panel that has gone away.

The owner has to send something at least every 8 s (the panel pings every 2 s).
A panel that disappears without closing its socket — Wi-Fi drop, closed tab,
sleeping laptop — cannot lock the next one out: after 8 s of silence the newest
remaining panel is promoted, and when the owner disconnects the same happens
immediately. If no panel is left, control is simply free.

The panels in the hand-over notice are identified by a name the panel sends
(`claim`/`hello`, stored per device in the browser, defaulting to a
browser · OS guess — a web page cannot read the machine's hostname) plus the
address the rover sees the socket coming from.

A socket that stays open but stops *reading* is a different failure, and a
nastier one: `broadcastTXT` waits for the socket to drain, so one frozen tab
stalled the whole control loop, which then looked like a dead rover — loop load
at 95–99 %, drive faults and truncated HTTP answers for minutes. Telemetry is
now written per client with `sendTXT`: a client not heard from for 15 s
(`TELEMETRY_CLIENT_TIMEOUT_MS`) is skipped for that frame, and one whose sends
fail three times is disconnected. Verified on the HW-394 board with a WebSocket
client that completed the handshake and never read a byte: for 50 s the loop
stayed at 54–65 % (`cpu`) and `/api/status` answered in 28–647 ms.

A *weak* link does the same thing without any misbehaving client. The ESP32
`WiFiClient::write` waits up to a second per retry and retries ten times when the
peer's window is closed, so a single telemetry frame can hold the loop for
seconds: measured with one panel attached, `/api/status` answered in 7.4 s and
telemetry arrived at 1.5 Hz instead of 10 Hz, while with no client it answered in
0.1–0.3 s. Three guards now stand in front of that write:

- **A governor on the rate.** Two writes slower than 40 ms inside one second and
  the telemetry rate drops a step, from 10 Hz to 5, 3.3, 2.5 and 2 Hz; one clean
  second gives a step back. A frame that is never sent cannot stall the loop, and
  at 2 Hz a gauge still visibly moves while the link recovers.
- **A room check.** A frame is only sent when lwIP says the socket can take bytes
  right now — a `select()` for writability with no timeout, which costs nothing
  and needs no buffer arithmetic. `availableForWrite()` cannot be used: it answers
  0 on this core even while data flows.
- **The command window is repaid.** A write that took longer than
  `TELEMETRY_SLOW_SEND_MS` gives its duration back to the drive watchdog
  (`lastDriveMs_ += tookMs`), because the loop was busy being ours, not silent
  because the operator let go. Without it, a two second write looks exactly like a
  missing panel and stops the drive for a fault nobody caused.

**0.3.2 replaced that whole path with a queue.** The room check above turned out
to be insufficient: `select()` reports a socket writable as soon as it has room
for *one* byte, so a 1.4 kB frame still waited for the rest of the buffer, and the
write itself was invisible to `maxMs` because the frame that would have reported
it could not be sent either. The frame log of 2026-12-03 02:20 is the proof — the
rover's own `ms` counter jumped 68951 → 73094 (4.1 s) while the sonar was reading
at 10 Hz (`ok` 543 → 1094, six timeouts, seven retries in 57 s) and the panel saw
pressure and distance freeze and then jump. The LED on GPIO2 was not involved:
it is two `digitalWrite` calls and one `connectedClients()` per second.

Every outgoing frame now leaves through `WebController::queueFrame`:

- The payload is wrapped in a text frame by hand (`0x81`, then 1, 2 or 8 length
  bytes) and written straight to the socket with `MSG_DONTWAIT`, bypassing
  `WebSocketsServer::sendTXT` and therefore `NetworkClient::write` entirely.
- A partial write is normal: the offset into the frame is remembered and
  `pumpSends()` continues it on the next pass of the loop, so a congested socket
  costs a few microseconds per pass instead of a second.
- Each client slot holds **one frame in flight and one waiting**. A newer
  telemetry frame takes the waiting slot (a stale reading is worth less than the
  next one, and `net.skip` counts the replacements); a fault, a hand-over, an
  `ack` or an `error` is *critical* and is never dropped for a gauge.
- A frame the peer has not taken for `WS_SEND_STUCK_MS` (4 s) closes the client
  instead of being resumed: half a frame on the wire cannot be repaired, and the
  panel reconnects in under a second. A new client on a recycled slot inherits
  nothing (`resetSend`).
- **Only clients that finished the upgrade get frames.** `WebSocketsServer`'s
  `clientIsConnected()` answers *true* from the moment the TCP socket is accepted
  (status `WSC_HEADER`), while the browser is still waiting for the HTTP 101. The
  first 0.3.2 wrote telemetry into that socket and the handshake died with
  "Expected HTTP/" on every connection — the panel could not connect at all. The
  class now keeps its own `clientReady_`, set on `WStype_CONNECTED` and cleared on
  `WStype_DISCONNECTED`, and `queueFrame()` refuses anything else.

Verified on the board after the flash: alone, a client sees **9.8 Hz with
`net.stallMs` ≤ 27 ms, no `slow` frames and the loop never blocked**; the same
client with a second socket that completes the handshake and then stops reading
still sees the loop at **`stallMs` ≤ 98 ms**, while the stalled peer is closed
with `client 1 took no data for 4004 ms, closing` about four seconds later. The
0.3.1 firmware, with the same stalled peer, blocked for 4.1 s.

The governor stays (its input is now "frames that needed longer than 40 ms to
drain"), and so does the quiet-client timeout; the repayment and the skip-two
logic are gone with the blocking write they defended against.

The counters ride along in telemetry as `net.skip`, `net.slow`, `net.maxMs`,
`net.room`, `net.div`, `net.stall` and `net.stallMs`. `room` is now the last
probe: `1` writable, `0` full, `-1` the probe failed, `-2` the library gave no
socket. `stallMs` is the worst gap between two passes of the loop in the last
second and `stall` counts passes blocked for more than 300 ms: a frozen panel and
a frozen rover look identical from a browser, and this is the number that tells
them apart. The measurements that mattered: with one panel attached and RSSI −52
the worst write was 93 ms and the longest gap 411 ms (1052 ms and 1310 ms before
the guards), and after Wi-Fi modem sleep was turned off (see the README) ping fell
from 174 ms to 8 ms, telemetry sat at 10 Hz with a worst gap of 153 ms, and a
silence longer than 6 s shows the no-link popup instead of a mode.

Core to client:

| type | payload | meaning |
|---|---|---|
| `hello` | `fw`, `host`, `wsPort`, `armed` | link identification |
| `claimed` | `client` | control ownership granted (also sent to the newest panel on connect) |
| `owner` | `name`, `ip`, `client` | someone else holds the sticks; empty name = control is free |
| `ack` | `what` | arm/disarm/stop/clear/servo/light confirmation |
| `error` | `message` | rejected command |
| `fault` | `reason`, `armed` | latched stop reason |
| `pong` | `t`, `ms` | ping reply |
| `telemetry` | see below | broadcast at 10 Hz |

Telemetry fields: `ms`, `uptime`, `armed`, `fault`, `throttle`, `steer`,
`left`, `right` (duty, -1..1), `seq`, `cmd`, `rssi`, `mode` (`sta`/`ap`),
`ip`, `ssid`, `clients`, `control`, `controlName`, `controlIp`, `fw`, `heap`,
`fs`, `cpu`, `temp`, `volt`, `distance`, `bump`, `servos`, `lights`, `lamps`,
`bridge`, `test`, `sonar`, `buzzer`, `net` and `power` (see below). Sensor values are `null` until
the hardware exists. `distance` is the sonar median in centimetres or `null`; `bump` is four
booleans in the order front-left, front-right, rear-left, rear-right, or `null`
while the switches are unwired; `volt` is supply volts or `null` without a
divider. The rover still sends `distance` and `bump` because the two drawings
consume them (sonar beam, bumper pads) — the telemetry card no longer lists the
three placeholder rows it used to ("Sterowanie", "Odległość", "Zderzaki"),
which only ever showed a dash or "brak czujnika". `control` is the client index
that holds the sticks (-1 when free) and `controlName`/`controlIp` say who that
is — the panel turns itself into a spectator from those fields alone, so a panel
that missed the `owner` frame still learns about a hand-over within 100 ms.

- `heap` is `{free, total}` in bytes; the panel shows used/total.
- `fs` is `{used, total}` for the LittleFS partition.
- `lamps` is `{position, stop, head, moving, ok, reg}`: the four driving lamps on
  PCA9685 channels 1-4 (two position lamps, the stop lamp and the headlights), what
  the firmware is holding, and the four LED registers read back after each write the
  way `beacon.reg` does. `stop` is `!moving`, and `moving` is the drive's own duty
  above `LIGHT_MOVING_DUTY`, so the lamp cannot disagree with the wheels.
- `net` is `{skip, slow, maxMs, room, div, stall, stallMs, clients}`: frames the
  send queue replaced or dropped on purpose (a fresher reading took the slot, or a
  client that had stopped reading was closed), frames that needed longer than
  `TELEMETRY_SLOW_SEND_MS` (40 ms) to drain into the socket, the longest such
  frame since boot, the result of the last socket probe (`1` writable, `0` full,
  `-1` probe failed, `-2` no socket), the current telemetry divider (1 = 10 Hz,
  5 = 2 Hz), control passes that were blocked for longer than the 300 ms command
  watchdog, the worst single gap between two passes in the last second, and the
  number of connected panels. It is the number to look at when a panel falls into
  its offline state: a healthy link keeps `slow`, `maxMs` and `stallMs` near
  zero, and a frozen panel next to `stallMs: 0` means the rover was answering all
  along.
- `cpu` is the share of wall time spent inside the control loop, sampled once a
  second — a cheap load estimate, not an idle-task measurement. The panel labels
  it "Obciążenie CPU" because that is the word everyone expects, and the tooltip
  on the row spells out what it really measures ("how much of the processor
  time the rover program loop uses"). The loop now
  ends each cycle with a 1 ms sleep: without it the loop runs back to back and
  the figure would always read ~100%, and the board would run hotter for no
  benefit. Every timing in the firmware is in the tens of milliseconds, so the
  sleep is invisible to control and telemetry.
- `temp` is the ESP32 die temperature in °C from the internal sensor, shown as
  "Temperatura CPU" in the telemetry card so nobody reads it as air temperature.
  It runs a few degrees above ambient and is not calibrated per chip; treat it
  as a trend, not a thermometer.
- Mains or battery voltage is not measured yet: the board has no divider on an
  ADC pin, so `volt` is sent as `null`. The field and its panel row already
  exist — the row stays hidden while the value is null — so fitting the divider
  is a firmware-only change: read the pin with `analogRead`, convert through the
  divider ratio and the ADC calibration, publish volts as a number. Never
  overload `temp` with it.


## Frame log (debug panel)

The terminal icon in the top bar opens a floating log of every frame in both
directions: time to the millisecond, direction, type, size and the raw JSON.
The window is dragged by its title bar and remembers its position per browser
(stored as `debug.pos`), clamped so the title bar always stays on screen. The
buttons in the header stay clickable — dragging only starts on the empty part of
the bar.
Clicking a row expands pretty-printed JSON; the filter accepts a type or any
substring of the payload; TX and RX can be hidden separately; "changes only"
collapses a repeated identical frame into a `×N` counter (handy against 10 Hz
telemetry). The log keeps 1000 frames in memory and 300 rows in the DOM, has
pause (frames keep buffering, the list freezes) and clear, and two ways out:
**Kopiuj** puts the visible frames on the clipboard and **Eksport** saves them
as `arturion-frames-YYYY-MM-DD-HHMMSS.txt` with a one-line header (date, host,
frame count) so a bug report carries its own context. The panel is served over
plain HTTP from the rover, and `navigator.clipboard` only exists in a secure
context, so the copy path falls back to a temporary textarea plus
`document.execCommand('copy')`; if even that is refused the log says so and
points at Eksport, which needs no clipboard permission at all. Dropped frames
appear as red `✕` rows, so a saturated link is visible instead of silent.

Everything the panel sends goes through one `send()` helper that records the
frame, so the log cannot disagree with reality. `window.arturion` exposes
`state`, `wire`, `send`, `connect` and the servo helpers for console work.

A closed debug window costs nothing: frames go into the in-memory ring, but DOM
rows are only built while the dialog is open, and they are built in one batch per
120 ms with a single listener for the whole list instead of one per row — ten
messages in a 100 ms window used to mean ten layouts and ten closures. Opening
the dialog renders the ring again. Measured in this browser with the log open and
300 rows churning at 10 Hz telemetry: no long task over 50 ms, 7 ms frame interval
median; at a 6× CPU throttle (a device far slower than this laptop) the median
stayed at 7 ms and the worst frame at 125 ms, against 250 ms median and 548 long
tasks before the batching.

## Planned: per-servo PID

The servo path is meant to grow a small controller per channel without changing
the message set:

```json
{ "type": "servo", "id": 2, "value": 0.62, "pid": { "p": 1.2, "i": 0.0, "d": 0.05 } }
```

`pid` is optional and overrides the stored gains for that channel; a `pid`
message (`{"type":"pid","id":2,"p":…}`) would set them persistently. The type is
already reserved in the panel's registry so the log labels it, and the rover
keeps the gains in `/config.json` once a feedback source (potentiometer or the
servo's own position report) exists. Nothing on the firmware side reads these
fields yet.

## Two panels on one rover

A second phone or laptop on the same rover is normal in this project — the child
drives, the parent wants to watch. Exactly one panel holds the sticks:

- The **newest** panel to connect gets them, and any panel can take them back
  with the `Przejmij sterowanie` button, so nothing is ever locked out and
  nobody has to hunt through settings.
- Every other panel turns into a **spectator**: a full-page notice says
  `Sterowanie z innego panelu` and names the panel that drives
  (`Laptop-B · 192.168.1.20` — a browser cannot read the computer's hostname, so
  the name is a per-device setting with a browser · OS guess as the default, and
  the address comes from the rover's socket). The notice carries the two buttons
  that matter: take over, or **STOP** — an emergency stop is allowed from every
  panel, holder or not.
- A spectator is silent on every channel that costs the link something: no
  camera `/status` poll, no stills for the brightness and motion plots, and it
  lets go of the video stream and the sound. That last part matters: the camera
  accepts one viewer per stream, so without it the watching panel would steal the
  camera from the panel that is driving. All of it comes back the moment control
  returns.
- If the owner vanishes (Wi-Fi drop, closed tab, sleeping laptop) the newest
  remaining panel is promoted after 8 s without a heartbeat, or immediately when
  the socket closes. With no panel left, control is free and the next `claim`
  takes it.

## Failsafes

- Boot state is disarmed with the driver in standby.
- `drive` commands older than 300 ms release the drive (`command timeout`): the
  duty is cut and the bridge brakes, but nothing latches, because a gap in the
  stream is a Wi-Fi problem and not a decision by the operator. Holding the
  deadman again arms it.
- **The 300 ms window is enforced outside the control loop, and the brake is held.**
  The loop can be held for seconds by a socket — the framework's HTTP server waits up
  to `HTTP_MAX_DATA_WAIT` (5 s) for a request body — and a timeout checked inside a
  loop that is not running is not a timeout. `DriveWatchdog`
  (`src/safety.{h,cpp}`, a FreeRTOS task, 10 ms period) reads the armed flag and the
  timestamp of the last accepted drive frame, and writes the TB6612 short brake
  straight to the pins when the window expires. The hold lives with the outputs:
  `driveShortBrake()` sets a flag that *every* write to the bridge checks, so
  `Drive::update()`, `setMode()`, `cut()` and `begin()` all produce the brake while it
  is held, and only an accepted command or a disarm releases it. Without that, a loop
  that came back a few milliseconds after the failsafe fired put its old duty
  straight back (measured on the host before the fix: PWM 204/204 with the brake
  already "applied"). Normal driving and the bench `test_drive` are both watched —
  they declare the same window. Measured on 2026-12-07: a partial HTTP request held
  the loop for 5.1 s and the brake came at 301–310 ms, with telemetry reporting
  `safety.trips`, `safety.gapMs` and `net.stall`/`net.stallMs` afterwards.
- **The hold flag and the pin writes are one operation.** Checking the flag and then
  writing four direction inputs and two PWMs leaves a gap in which the failsafe task
  can run, set the hold and brake — and the loop then finishes its write with the old
  duty. That was reproduced on the host by yielding at the first pin write
  (`tripped=1`, `held=1`, PWM 204/204). `drive.cpp` now owns an output mutex:
  `applyOutputs()` takes it, asks the hold, and either brakes or calls
  `writeOutputsLocked()`, while `driveShortBrake()`/`driveReleaseBrake()` take the same
  mutex. `tools/host-test/safety_test.cpp` runs the drive loop and the failsafe in two
  threads and fails with the mutex removed, which is the only way to know that test
  is not decorative.
- Releasing the deadman brakes the rover where it is instead of letting it coast:
  the wheels must be stopped by the time the operator's thumb is off the button,
  which is what "I am not controlling it any more" has to mean for a machine that
  drives itself into a fence otherwise.
- Losing the control client while armed stops the drive, and so does a control
  hand-over: the newest panel takes the sticks, and the previous one's "hold the
  deadman" no longer means anything.
- Duty changes ramp at 3.0 per second instead of stepping.
- What does latch is what a person asked for: `stop`, a DRIVE overcurrent and the
  bootloader. `clear` releases it, `arm` and `servo` are refused while it stands,
  so a latched stop cannot be undone by simply pressing the deadman again.
- A hidden tab closes its socket instead of going quiet with the deadman still
  held, and reconnects when it comes back, so the rover sees a clean disconnect
  rather than a client that has silently stopped talking. Either way the drive
  stops and the panel comes back with `napęd rozbrojony` in the log; pressing the
  deadman drives on. Captured on the bench (2026-12-04): a 572 ms telemetry gap
  was enough to trip the watchdog, which is why it must not latch — one gap would
  otherwise have left a fault to clear by hand.
- The boot log prints the reset reason (`power-on`, `brownout`, `panic`,
  `task watchdog`, …), which is the first thing worth knowing after a power
  glitch: a brownout and a panic need very different fixes.
- The buzzer is silent from boot, and every stop silences it as well: `stopAll()`
  mutes it before it touches the motors, so a latched STOP cannot leave a horn
  sounding. A `sound` request that is not repeated within 400 ms expires on its
  own, which covers the case where the panel lost the release event rather than
  the whole link.

## Servos (PCA9685)

The four arm joints and the two camera axes are driven by a PCA9685 at 0x40 on
the same 100 kHz bus, 50 Hz, 12-bit. It is optional hardware with the same rule
as the air sensor: probed once at boot, absent means servo.present: false and a
servo command is refused with servo driver missing instead of being swallowed.

- **Ids are channels.** servo id 0 is the arm base on PCA channel 0, 1 shoulder,
  2 elbow, 3 gripper, 4 camera pan, 5 tilt — the panel's SERVO_BASE…SERVO_TILT
  constants and PCA_ARM_BASE…PCA_CAM_TILT in config.h agree, so the handler
  writes channel = id with no translation table to drift.
- **50 Hz** comes from PRESCALE = 25 MHz / (4096 x 50 Hz) - 1 = 121, written
  while MODE1 has the oscillator asleep, then MODE2 = OUTDRV (totem pole) and
  MODE1 = auto-increment. [pca] 0x40 ready: 16 channels at 50 Hz (prescale 121),
  all outputs off is the line that proves it.
- **The pulse windows live per channel, in `config.h`** (`SERVO_WINDOW_n_MIN`/`_MAX`),
  not the 500-2500 us the servos claim and not one number for all six: the
  firmware does not know where a joint's mechanical stop is, so each window is a
  calibration that was measured. They are base 600-2400, shoulder 300-2700,
  elbow 400-2700, gripper 1000-2000 us. Widen one only after measuring that joint
  with the arm free.
- **A pulse outside a channel's window is refused, not clamped.** This is the
  rule every path obeys - the panel's `servo` value, `servo_us`, the console's
  raw `servo <id> <us>`, `same` and the sweep tool all go through
  `Pca9685::setPulse()`, which writes nothing and answers false when the pulse is
  out of range. Clamping was the old behaviour and it was worse: a joint was
  driven to a limit nobody asked for and the command reported success. The window
  itself is changed by `win <id> <min> <max>` in the bench console (RAM only) or
  `servo_cfg {id, minUs, maxUs}` over the WebSocket, and `setRange()` keeps any
  new window inside the hard bounds (`SERVO_HARD_MIN_US` 200, `SERVO_HARD_MAX_US`
  2700) with at least 100 us of travel, so a typo cannot become a calibration.
- **Degrees are the window, not a mapping.** `deg <id> <0..180>` in the bench console
  steps the same 0..1 value `pct` steps, one degree at a time: 0 degrees is one end of
  the channel's window and 180 the other, inversion included, so on the shoulder
  `deg 1 0` writes 2700 us and `deg 1 180` writes 300 us with 13.33 us per degree in
  between. Nothing is solved and no link length is involved - it is only a friendlier
  denominator for a hand on a keyboard, and it exists because "0 to 180" is how the
  joint is talked about while "300 to 2700 us" is how it is measured.
- **Every output is off at boot**, which is a decision, not an omission: a servo
  driver that energises all sixteen channels and parks them at 1500 us makes the
  arm jump the moment the rover is powered. The first servo command energises
  its channel and it holds from then on — including through an emergency stop,
  which stops *sending* targets rather than cutting the pulses.
- **A value is 0..1** across that window, so 0.5 is 1500 us. The watchdog is
  deliberately not applied to servos: a joint that lets go because the panel
  hiccuped is worse than one that holds.
- **Joints are ramped, not stepped.** A frame sets the target only; `rampServos()`
  walks each channel towards its own target at `SERVO_SLEW_PER_SEC` (2.0/s, a full
  sweep in half a second), one write per `SERVO_RAMP_MS` (20 ms) and only when the
  change is worth a pulse (`SERVO_WRITE_EPSILON`). A slider jump is otherwise one
  frame asking for the servo's stall current until the joint arrives, and the INA219
  on the arm rail is the part that notices. The rate is tunable at runtime with
  `servo_cfg` and reported as `servo.slewPerSec`.
- **The ramp budget is per channel, not global.** Two joints commanded at once both
  travel at the full rate — the arm and the camera together included — because
  nothing here takes turns; the panel sends one frame per joint and each channel
  ramps on its own. What the ramp removes is the step, which is the part that spikes
  the rail, not the movement.
- **The first command to a joint is not ramped**: a channel that has never been
  given a pulse is slack, so it has no position to ramp from. It is written where
  the operator asked and ramped from there.
- **A STOP cancels the ramp it interrupts.** `stopAll()` calls `freezeServos()`,
  which sets every driven joint's target to the pulse already written to the chip:
  the joint stands where the stop found it instead of finishing a journey nobody
  asked it to finish any more, and `clear` cannot resume the old ramp. What happens
  next is the hold timeout, unchanged — a joint nobody refreshes is released after
  `SERVO_HOLD_TIMEOUT_MS`. Whether a stopped arm should hold or go slack is still
  the owner's decision, and this function does not make it.
- **`servo_us` obeys the fault too.** A raw pulse used to be a way past a latched
  STOP; it now answers `fault latched, clear first` like every other servo command,
  and it records the pulse in the ramp model so a later freeze or ramp starts from
  where the joint really is.
- **A rebuilt chip is not believed.** `Pca9685::recover()` switches every output off,
  and the ramp remembers what it last wrote, so "the value has not changed" used to
  skip the one write that brings a held joint back. The chip counts its generations
  (`begin()` and every successful `recover()` bump it, published as `servo.pcaGen`)
  and the ramp invalidates its memory when the number moves: every channel that is
  still being driven is written again, released and expired ones stay off.
  `{"type":"pca","what":"recover"}` (refused while armed) forces the case so it can
  be tested instead of waited for. Measured 2026-12-07: a joint held at 0.500 kept
  its pulse through a rebuild (1528 us before, 1528 us after, generation 1 -> 2)
  while a released joint stayed at "no pulse".
- Telemetry carries servo: {present, minUs, maxUs, slewPerSec} and /api/status the
  same, so a rover without the driver looks normal and a rover with it can be told
  apart. `servos[]` is the pulse the joints are being *driven* with, not the last
  target: mid-ramp the two differ, and a panel that reconnects should start from
  the truth.

Verified on the board 2026-12-04: `servo.present: true`, and the readback is the
proof that matters — commanding id 0 to 0.50 / 0.25 / 0.75 made the chip report
1499 / 1250 / 1748 us, and commanding ids 1 and 2 to 0.75 moved exactly channels 1
and 2 to 1748 us while 0 and 3 stayed at 1499. The arm rail behind INA219 0x44 then
read **10–11 mA** with the joints holding and **130 mA** while four of them moved,
against a 2500 mA trip: the monitor sees the servos, which is the point of that branch.

Two things cost an hour and are worth remembering. On this board the servo rows are
fed from the header's V+ pin, **not** from the screw terminal — a terminal with 5 V
on it and dead rows looks exactly like a broken driver, and neither the register write
nor `OE` (measured 0 V, outputs enabled) was at fault. And a telemetry frame that
carries no `servo` object leaves the reader looking at the previous readback: the
display lags, the chip does not.

### Measured travel, and what the bench changed

`tools/bench/servo-sweep.js` steps one channel and records the arm rail current
at every step, which is the only way to find a joint's real window without a
scope. What the current said on 2026-12-04, one servo per channel, arm free to
move:

| channel | what the current said | window tried |
|---|---|---|
| 0 base | a stop at 1000 us (332 mA mean, **845 mA peak**) and no movement above about 1550 | 1050-1500 us |
| 1 shoulder | quiet to 1400 us, then 606-628 mA against a stop all the way to 2000 | 1000-1400 us |
| 2 elbow | 19 mA flat across the whole range, no bursts at all | "not moving" |
| 3 gripper | 126-155 mA at every width | "bound at all times" |

Those readings were later found to describe servo units that never positioned at
all: the same channels do move, and the owner's eye put the real travel far
wider. The calibration in `config.h` is therefore the by-eye one, not the 0.4.12
table - base 600-2400 us over 180 degrees, shoulder 300-2700 us, elbow 400-2700 us
(12.8 us per degree over the 2300 us span), gripper still on the untested
1000-2000 us default - with a per-channel inversion flag for the joints mounted the
other way round. `servo_cfg {id, minUs, maxUs}` sets a window at runtime, `servo_us
{id, us}` writes raw microseconds inside it, and telemetry publishes the windows
as `servo.rangeMinUs` / `servo.rangeMaxUs`.

### The shoulder's lower end, measured again on 2026-12-05

The shoulder window used to stop at 400 us, and the owner asked for the arm to be
able to go below the platform when the panel says 180. Re-measured with the arm on
its platform, one pulse at a time and three seconds to settle each (the console's
`servo` line now prints the readback and the arm rail current with every write):

| pulse | arm rail | what it means |
|---:|---:|---|
| 400 us | 13 mA | free |
| 360 us | 18 mA | free |
| 320 us | 14 mA | free |
| 300 us | 15 mA | free, and the lowest pose the mount reaches |
| 280 us | 624 mA | against the stop - this is where the joint ends |
| 260 us | 600 mA | still pushing, nothing moving |

So `SERVO_WINDOW_1_MIN` is 300 us: the joint travels there without forcing
anything, and the firmware now refuses everything below it instead of driving the
servo into its stop. A coarse sweep of the same channel (2700, 2400, 2000, 1600,
1200, 800, 500, 300 us) read 13 mA at the top, **537-577 mA at every pulse in
between**, and 20 mA at the bottom. Two ends free and the middle straining is the
signature of a servo holding the arm against gravity with very little margin - it
is not a window problem and no pulse value fixes it. The 9 g servos are the weak
part of this arm; a counterweight, a spring, or an MG996R-class shoulder servo is
the next thing to try, and the INA219 on the arm rail (trip 2500 mA) is what keeps
a strained shoulder from becoming a hot one.

What the sweep did prove about the design: one INA219 covers the whole arm, so a
stall is visible only as a rise in the total - 606 mA for two seconds was one
joint against a stop. Per-servo protection needs per-servo sensing, or a window
tight enough that the stop is never reached. The windows are that second thing,
and they are only ever as good as the calibration behind them.

## Why the link dies when nobody is driving it

The router's own log answers the question that no amount of measuring from
the laptop could: on 2026-12-04 the router wrote

    wlceventd_proc_event(494): eth5: Deauth_ind <rover-mac>, status: 0,
      reason: Disassociated due to inactivity (4), rssi:0

at 03:51:31, and the same board only re-associated at **04:02:01** — ten and a
half minutes later, which is exactly WIFI_IDLE_REJOIN_MS. The sequence is:
the AP stops hearing frames from the rover, its inactivity timer expires, it
deauthenticates the station; the ESP32 driver keeps reporting WL_CONNECTED
because it never saw the deauth frame (the same zombie seen on 2026-12-03); the
rover goes on sending into a link that is gone, and only the ten-minute fallback
brings it back. Every symptom followed from that: 0.2 Hz telemetry, a 274 kB
panel download taking 21 s or breaking off, and a perfectly healthy HTTP server
answering in 115 ms in between.

Two changes in 0.4.6, both aimed at the cause rather than the symptom:

- **A keep-alive that the AP's timer can see.** Every WIFI_KEEPALIVE_MS (30 s)
  the rover sends one byte of UDP to the gateway on port 9 (discard). No socket
  state, no reply expected, nothing that can block the loop — but it is an
  outgoing frame, and outgoing frames are what an inactivity timer counts. A rover
  with no panel attached used to send nothing at all for hours, which is what
  invited the deauthentication in the first place.
- **The zombie check now needs a reason to expect traffic.** wifiIdleRejoin()
  only fires while a panel is connected (hasClients()), and the threshold went
  from ten minutes to WIFI_IDLE_REJOIN_MS = 120 s. Silence with a panel attached
  is an outage a child notices within seconds; silence with nobody attached is a
  rover standing on a shelf.

Built but not yet verified on the board: the rover was in the zombie state the
build was finished, so the OTA had nothing to talk to.

## Surviving a bad link

The rover sits on the floor and is driven by a child, so "it just works again"
matters more than elegance. What the panel does on its own, without a reload:
| What went wrong | What happens |
|---|---|
| Rover reboots (power blip, update) | socket closes, panel reconnects with 1.5 s → 10 s backoff, then keeps a slow 10 s beat **for ever** instead of giving up |
| Socket stays open but goes silent | 6 s without telemetry is treated as a dead link: the panel logs `cisza z łazika`, closes and reopens the socket |
| Camera reboots or loses power | the picture goes to "kamera nie odpowiada" and a retry runs every 2 s, growing to 10 s; the first frame that arrives restores the view **and** re-syncs the picture settings |
| Camera stalls without closing the socket | after 4 s without a new frame the panel says `obraz stanął`, relinks, and shows the honest empty state instead of a frozen picture |
| Camera answers only on the other address | the name is tried first, the access-point address second, and both again on every retry |
| Tab hidden or closed | socket closed on purpose (no silent client), drive released by the command timeout |

### Measuring a link that is struggling

The send queue distinguishes two things that look alike from a browser: a link
that is slow, and a peer that has stopped reading. They need two clocks, and using
one for both is what hid congestion until 2026-12-07:

- `sendStartMs_` is when the frame in flight began to go on the wire. Its age is
  what the frame cost, and that is what the governor's `txSlow_` and `txMaxMs_`
  are made of. Every successful partial write refreshed the *other* clock, so
  measuring the frame with it reported zero for the frame that had just finished
  and the governor never saw a slow link.
- `sendSinceMs_` is when the socket last took a byte. Its age answers "has this
  peer stopped reading", and reaching `WS_SEND_STUCK_MS` closes the client,
  because half a frame on the wire cannot be repaired.

A replaced waiting frame now counts as congestion as well (`txSkipped_`): a link
that cannot drain the frame it already has is exactly the link that should drop to
a lower telemetry rate. Measured with `tools/bench/tx-pressure.js` on 2026-12-07: a
second client reading one frame per 250 ms produced `net.slow` 0 → 11,
`net.maxMs` 2713 ms and `net.div` 5, and the rate came back to 10 Hz once that
client left.

The stall counters were half-blind in the same way: the gap between two *passes*
cannot see a block that happens *inside* one. `net.stallMs` and the `stalled` test
that decides between "cut now" and "release the drive" also look at how long the
sockets held the current pass, which is the number that matters — a pass that
waited 5.1 s in `http_.handleClient()` entered on time.

On the camera side the same idea: a sensor that returns no frames for ~half a
second gets its driver torn down and restarted (three failed recoveries in a row
reboot the board), a camera that failed at boot is retried every 10 s, the Wi-Fi
reconnects every 5 s, and nothing of that ever runs while an update is being
written.

## Panel configuration API

`GET /api/config` returns the stored JSON (or `{}` when nothing is stored) and
`POST /api/config` replaces it. The body must be JSON and is limited to 2 KB;
the file lives at `/config.json` on LittleFS. There is no authentication — the
endpoint is reachable from the same local network as the control socket, which
is already unauthenticated by design. Do not expose the rover to untrusted
networks.

Payload written by the panel:

```json
{
  "cam": {
    "url": "http://192.168.1.42:81/stream",
    "snapshot": "http://192.168.1.42:81/capture",
    "audio": "http://192.168.1.42:81/audio.wav"
  },
  "pad": { "id": "", "mapping": { "deadzone": 0.14, "axes": {}, "invert": {}, "buttons": {} } },
  "ui": { "lang": "pl" }
}
```

`cam.snapshot` and `cam.audio` are optional; the panel derives the snapshot
address from the stream origin plus `/capture` when the field is empty.

## Panel upload

`POST /api/panel` replaces the panel bundle in LittleFS without a cable. The
body is the gzipped `index.html.gz` exactly as `pio run -e core -t buildfs`
writes it, and the `X-Ota-Password` header must equal `OTA_PASSWORD` from
`secrets.h` — the check runs before a single byte reaches the disk, so a stranger
cannot fill the filesystem by guessing.

- The file is written to `/panel.new` as it arrives (1436-byte chunks) and is
  capped at 240 kB; an upload that exceeds the cap is dropped, not truncated.
- **Received and written are counted apart**, and a write that stores fewer bytes
  than it was handed aborts the upload. Counting only what the write reported let a
  short write shrink the file and the expectation together, so a truncated bundle
  passed the completeness check; the declared `Content-Length` has to match what
  arrived as well.
- It replaces `/index.html.gz` only when it is complete and looks like a gzip
  member: `1f 8b 08` (deflate) with the reserved flag bits clear. Anything else is
  deleted and answered with `400`, leaving the running panel alone.
- **The swap is transactional.** The running panel is renamed to `/panel.old`, the
  new one is renamed into place, and the backup is removed only after that worked.
  A failed second rename puts the old one back before answering `500`, and
  `panelRecoverSwap()` at boot repairs a restart caught between the two renames - and
  drops an unfinished `/panel.new`. A panel that is deleted before its replacement is
  in place leaves a rover with no interface at all, and the only way back would be a
  cable.
- The free space is checked first. The old plain `/index.html` is dropped to make
  room if that is what makes the difference, and it is removed after a successful
  swap (the build no longer writes one at all).
- Answers `{"ok":true,"bytes":61578,"free":315392}` and reboots after 800 ms so
  the next request gets the new file. `403` names the reason (password, no room,
  short write), `400` means the body was not a complete gzipped panel.

Measured on the board, 2026-12-02: 61 578 bytes accepted in one request, panel
replaced and 0.1.19 back on the air in 8 s; a wrong password answered `403` with
`uptime` continuing to climb, so nothing was written and nothing restarted.
Measured again 2026-12-07 with `tools/bench/panel-upload-test.py`: wrong password
`403`, a body that is not gzip `400`, a body shorter than its `Content-Length` a
closed connection - and the panel served unchanged after each of those; the real
bundle `200`, byte-identical after the reboot.

## Snapshot relay (removed)

`GET /api/snapshot` used to fetch the camera's still and stream it back over the
rover's own origin, for cameras that send no CORS header. It blocked the main
loop for 0.2–0.6 s on a good day and for seconds on a busy one, which is exactly
the bug the operator hit: the log of 2026-12-03 has the socket dying right after
the photo arrived. The panel now builds a snapshot from the canvas it already
owns, so the endpoint was deleted — the rover no longer relays images at all,
and there is nothing left in the loop that waits on the camera.

## Navcam (camera head)

The camera is a Seeed Studio XIAO ESP32S3 Sense running our own firmware
(`firmware/navcam/src/main.cpp`): no third-party source in the repository, only
the `esp_camera` and `ESP_I2S` libraries of the Arduino ESP32 core. Three small
servers, each in its own task, so a long-lived response never blocks a short one:

| Address | What it returns |
|---|---|
| `:81/stream` | MJPEG, 320×240 / 640×480 / 800×600 at the panel's choice, paced to 12 fps |
| `:80/preview` | one frame at the streaming size, no rebuild — what the panel's picture plots read |
| `:80/capture` | one JPEG still at 1600×1200 |
| `:82/audio.wav` | endless WAV, 16 kHz mono, chunked |
| `:80/status` | firmware, address, RSSI, uptime, fps, the real picture size, mic level, size/zoom, and `crop`/`winW` (window ÷ sensor width, measured from the sensor registers) |
| `:80/settings` | picture settings as JSON, and the way to change them (including size and zoom) |
| `:80/` | a small page: stream, addresses, live mic level |

The camera is a plain client of the same network as the rover, so it is reached
directly by name — `http://arturion-x1-cam01.local` — and the panel talks to it at
full speed while the rover never touches the video. Away from home both the rover
and the camera join the phone hotspot, and the panel's camera field (stored on the
rover) holds whatever address that network gives it.

The name is one constant, `NAVCAM_HOSTNAME` in the camera's `src/config.h`, and
it drives both the DHCP hostname (so a router's client list reads `arturion-x1`
and `arturion-x1-cam01` side by side rather than a nameless `espressif`) and the
mDNS name the panel resolves. `/status` echoes it as `"host"`.

**Forwarding through the rover was measured and rejected.** With the rover piping
the camera's ports to the rest of the network, the single radio had to carry every
frame twice: 4 fps instead of 15, and sessions died on a stale socket. The camera
being a plain client of the same network gives 14.6 fps at the same place.

Every answer carries `Access-Control-Allow-Origin: *`. The panel therefore reads
pixels and sound **directly** from the camera: the brightness histogram, the
motion trace, the snapshots and the three audio plots never touch the rover, and
its control loop is not involved while they run.

Details that cost time and are worth keeping:

- **the capture happens before the pacing wait**, not after it. Waiting first
  means handing the viewer a frame up to one interval old before the shutter
  even opens; capturing first and sleeping afterwards keeps the picture as fresh
  as the link allows (measured: first frame 122 → 64 ms, 14.8 → 18.2 fps at the
  same target interval);
- the frame is **17.6 kB at JPEG quality 16** instead of 21 kB at 12: fewer bytes
  to push means less time on the wire per frame (30 → 26 ms), and at 640×480 the
  difference is invisible on a rover camera. Quality moved on to **22** and the
  pace to **12 fps** (0.1.18) after the rover's own telemetry showed what the
  video costs: at 800×600 / 18 fps / quality 16 the camera moved about 330 kB/s
  and the rover's socket writes waited seconds. The stream is a driving aid, and
  the rover's control channel goes first;
- a frame costs **two writes**, not three: the boundary and the headers go out
  together, and the trailing CRLF belongs to the next boundary;
- the stream must be **paced from the start of the frame cycle**; measuring the
  interval from the end of the previous write adds the write to every frame;
- `setNoDelay(true)` on every streaming socket, or Nagle adds ~40 ms per frame;
- a client that connects and never reads would hold the port forever, so both
  streaming handlers drop a client whose write fails or takes over two seconds,
  and `SO_SNDTIMEO` turns a blocked write into a short write instead of a hang;
- `NetworkClient::availableForWrite()` returned 0 on this board even while data
  was flowing, so stall detection uses the **duration of the write** instead;
- the audio answer is **chunked**: a browser given a `Content-Length`, or a WAV
  header that claims a size, waits for data that will never end and gives up;
- the microphones carry a constant offset of about 1 630 counts; the mean of
  every 16 ms block is subtracted, otherwise the level reads the offset.

### Picture settings

`/settings` is the camera's remote control for the picture. With no arguments it
reports the state; with arguments it applies them, and any explicit *picture* value
moves the state to `manual`. Orientation and stream size are not picture values:
they never demote a running preset, so turning the camera over or dropping to a
smaller stream leaves `auto` on:

```
/settings                              -> {"preset":"auto","brightness":0,...}
/settings?preset=night                 -> gain ceiling 128x, exposure +2
/settings?brightness=2&effect=2        -> manual, brighter, black and white
/settings?mirror=1&flip=0&size=1       -> still whatever preset was running
```

| Field | Range | Meaning |
|---|---|---|
| `preset` | `auto`, `night`, `dark`, `sunny`, `manual` | a bundle applied by the sensor |
| `brightness`, `contrast`, `saturation` | −2 … +2 | the sensor's own slider ranges |
| `sharpness` | 0 … 2 | extra edge enhancement |
| `effect` | 0 … 6 | none, negative, black and white, red, green, blue, sepia |
| `mirror`, `flip` | 0 / 1 | orientation — `flip = 1` is the upright picture (the module is mounted inverted), `flip = 0` is upside down; the panel's chip shows the second, not the register |
| `size` | 0 … 2 | stream size: 0 Niska 320×240 (default), 1 Średnia 640×480, 2 Wysoka 800×600 |
| `zoom` | 1 … 3 | **not used**: the panel does the zoom itself by cropping the frame, so the camera stays at 1× |

`auto` hands control back to the sensor; `night` and `dark` raise the gain
ceiling and exposure for the yard after dark; `sunny` lowers them so a bright
afternoon does not wash the picture out. The panel keeps the last set of values
in `/config.json` (`cam.view`) so a new phone starts with the same picture, and
pushes them to the camera when it connects.

`size` is handled inside the sensor, not by re-encoding anything: a new size
reopens the camera at another framesize. A `zoom` was meant to shrink the sensor's
own readout window while asking for the same number of output pixels, so the JPEG
stays the same size and the picture is a real crop rather than an enlarged blur;
the window registers are read back from the driver before they are changed, which
is what makes the same code work in binned (QVGA/VGA/SVGA) and unbinned modes. The
sensor freezes under that crop, so the path is compiled out and the camera always
answers `zoom: 1` with `zoomOk: false`; the panel zooms by cropping the frame in
the browser instead. Both changes rebuild the camera, which
takes a fraction of a second; the streaming task holds one mutex from taking a
frame to giving it back, so the rebuild waits for the frame in flight and the
MJPEG connection survives. `:80/capture` uses the same route: it reopens the
camera at 1600×1200, lets the exposure settle for three frames, copies one frame
to PSRAM, then puts the camera back to the size the panel was watching.

Measured on the board (2026-12-02, camera at −54 dBm): **18.2 fps** delivered to
the panel, 17.6 kB per frame, 26 ms per frame on the wire, first frame **43 ms**
after the panel asks (was 122 ms and 21 kB before the tuning); stills 15–22 kB
with no failures in 16 back-to-back requests during video + sound; sound at
real-time 32 kB/s. The link quality dominates everything above: the same code
measured 14.8 fps at −77 dBm and 18.2 fps at −54 dBm.
## Drive control (TB6612FNG)

- **The seven signals, verified against the harness on 2026-12-04.** Every one of
  them is needed, and a direction input is not interchangeable with a PWM one:

  | TB6612 | ESP32 | carries |
  |---|---:|---|
  | `PWMA` | 25 | right wheel speed (20 kHz PWM) |
  | `AIN1` | 26 | right wheel forward (static level) |
  | `AIN2` | 27 | right wheel reverse (static level) |
  | `PWMB` | 32 | left wheel speed (20 kHz PWM) |
  | `BIN1` | 18 | left wheel forward (static level) |
  | `BIN2` | 19 | left wheel backward (static level) |
  | `STBY` | 23 | out of standby |

  Two halves of that cost an evening: with `AIN1` and `BIN2` wired but `AIN2` and
  `BIN1` missing, each motor turned in one direction only, and the drive rail said
  so — the right wheel measured **1 mA** in reverse and the left **15 mA** forward
  while the other two directions drew 41–52 mA. Worse, `AIN2` was landed on
  GPIO 32, which this firmware drives as `PWMB`: a direction input fed with the
  *other* wheel's PWM is high only while that wheel is moving, so the failure
  looked intermittent. Measured after the two wires were added, all eight cases:
  left ±0.6 → 48/44 mA, right ±0.6 → 41/47 mA, both forward 58 mA, both reverse
  79 mA, spins 81/36 mA (max 81). A direction input belongs on a digital pin.

- **PWM**: LEDC on GPIO 25 and 32, 20 kHz, 10-bit compare (0–1023). 10 bits at
  20 kHz is the most the peripheral allows from the 80 MHz APB clock, and 20 kHz
  keeps the motors out of the audible range.
- **Which channel is which wheel**: A (25/26/27) drives the **right** wheel and B
  (32/18/19) the **left**, because the motor leads reach the bridge that way
  round. `Drive::applyOutputs()` swaps them there and nowhere else: the protocol,
  the telemetry (`left`/`right` and `bridge.rawLeft`/`rawRight`) and the panel all
  keep speaking about the rover's own left and right.
- **Soft start**: below `DRIVE_SOFT_START_UNTIL` (0.35) a side that is heading up
  ramps at `DRIVE_SOFT_START_PER_SEC` (1.2 per second) instead of the normal 3.0,
  and never slower than the `drive_cfg` slew if the operator asked for a gentler
  one. A full-throttle start therefore takes about 0.5 s: the gearboxes get a
  push, not a kick, and the mast stops rocking. Measured on the host with the
  real `drive.cpp`: 0.024 duty after 20 ms (0.060 before the change), 0.24 after
  200 ms, still 1.0 after half a second, and a configured slew of 0.5 stays the
  slower of the two (0.100 at 200 ms). Telemetry reports the pair as
  `bridge.slew` and `bridge.soft`.
- **Ramp**: duty moves towards the command at `DRIVE_SLEW_PER_SEC` (3.0 per
  second), so a full-scale request takes about a third of a second. The same
  ramp is the soft stop.
- **Reversal**: a side that is told to turn the other way ramps to zero, holds
  there for `DRIVE_ZERO_HOLD_MS` (25 ms) and only then ramps the other way.
  Flipping the H-bridge at speed brakes through the windings and pulls a spike.
- **Modes** are explicit, because "stopped" has three meanings on this chip:

| Mode | STBY | AIN1/AIN2 | Outputs | When |
|---|---|---|---|---|
| `standby` | LOW | low | high-Z, logic reset | after boot |
| `coast` | HIGH | low/low | high-Z, wheels free | bench work, pushing the rover by hand |
| `brake` | HIGH | high/high | windings shorted (short brake) | deadman released, stop, fault, control hand-over |
| `run` | HIGH | direction | driven | armed |

- **Differential mix**: `left = throttle + steering`, `right = throttle −
  steering`, both clamped to [-1, 1]. The panel sends the pair; the rover never
  sees a "turn left" command.
- **`drive_cfg`** changes polarity per side (no rewiring when a motor spins the
  wrong way), the ramp rate, the duty ceiling and the bridge mode. It is refused
  while the drive or the test is armed, and it is not persisted: after a reboot
  the values from `config.h` apply again.
- **Failsafes**: STBY is pulled down by 10 kΩ on the board and driven LOW in
  `begin()` before the PWM pins are touched; the drive is disarmed at boot; a
  command older than `COMMAND_TIMEOUT_MS` (300 ms) releases it — wheels stopped,
  nothing to clear; an operator STOP, a DRIVE overcurrent or the bootloader
  latch a fault; losing the control panel and a control hand-over release it.
  Telemetry never refreshes the watchdog — only a `drive`/`test_drive` frame
  does.

## Bench tests

`tools/bench/` holds two harnesses that drive the rover over the same WebSocket
the panel uses: `drive-test.js` cycles every direction with arm/disarm between
phases and exercises the stop latch and the deadman, `duty-sweep.js` holds one
duty at a time and writes a CSV for the dynamometer. Measured results — currents,
voltages, duty tracking, thermal, link — are in [bench-tests.md](./bench-tests.md).

## Current monitoring (INA219)
Three monitors, one per circuit, all with the R100 (0.1 Ω) shunt the breakouts
carry:

| Section | Address | Load | Trip default |
|---|---|---:|---:|
| DRIVE | 0x41 | both N20 motors through the TB6612 | 2000 mA |
| ARM | 0x44 | four arm servos | 2500 mA |
| NAVCAM | 0x45 | two camera servos | 1500 mA |

**All three are mandatory.** They are what the overload protection is made of, so
`PowerMonitor::missingMask()` is checked on every arm request and published on
every frame:

```json
"health": {"ok": false, "missing": "0x44 0x45"}
```

`PowerMonitor::missingList()` renders the addresses that did not answer.
With `health.ok = false` the panel shows its full-screen CHECK ENGINE card
(`#health`, amber rather than red: a repair, not an emergency in progress) naming
those addresses, and `arm`, `test_arm` and therefore every drive frame are refused
with `power monitors missing`. `PowerMonitor::begin()` probes once before anything
reads the mask — without that the boot log announced three missing monitors on
every start while the first poll three milliseconds later found all three — and a
device that is absent is re-probed every `POWER_RETRY_PERIOD_MS` (3 s), so a
repaired connector is picked up without a restart.

Calibration is `current_lsb = 100 µA` and `calibration = 4096`, with the PGA at
/8 (±320 mV) and 4-sample averaging on both channels. That gives a 3.2 A window
and a 2 mW power LSB. **3.2 A is the measurement ceiling, not a rating**; a
reading pinned at full scale is counted as invalid instead of integrated, and
0.1 Ω at 2 A already dissipates 0.4 W in the shunt.

- **Sampling**: each device is read every `POWER_SAMPLE_PERIOD_MS` (50 ms, so
  20 Hz) with four short register reads whose every transfer is bounded by the
  I²C timeout. Nothing waits for a conversion — the chip converts continuously
  on its own.
- **Missing device**: after three failed reads in a row the section is marked
  offline, its numbers become `null` in telemetry, and a probe is retried every
  three seconds. A missing INA219 never blocks, restarts or slows anything else;
  the boot log and `/api/status?scan=1` list what the bus actually contains.
- **Integrals**: charge (mAh) and energy (Wh) accumulate from current × time,
  using the measured bus voltage, over intervals no longer than 2 s. The peak is
  latched until reset, so a spike between two telemetry frames is never lost.
- **Overload detection** per section: a configurable trip threshold, a 250 ms
  confirmation time, a 400 ms blanking window after arming (inrush is not a
  fault), a 10 % release margin and a latched alarm carrying its reason and the
  peak that caused it. Alarms need an explicit `power`/`alarm` reset; clearing a
  DRIVE alarm also clears the drive fault it latched. A stale or missing reading
  never trips an alarm — the status pill already says the number is not live.
- **The blanking window is a state, not a deadline** (`src/blank_window.h`). It
  used to be `nowMs - blankUntilMs_ < 0` on a stamp that stayed in memory for the
  life of the board, which is correct for 400 ms and wrong again 2³¹ ms later
  (about 24.855 days), when the signed difference turns negative a second time and
  overload detection switches itself off for a window that ended a month ago. That
  is a fault nobody can see and no 24-hour test can find. `BlankWindow::running()`
  answers false and forgets the deadline the first time it is asked after the
  window, so no arithmetic over an old timestamp exists at all. Telemetry carries
  `limit.blank` (this is an inrush window, not dead protection) and
  `limit.active = protectionActive && !inrush`.
- **DRIVE trip** puts the bridge in standby (`STBY` low) and latches the fault.
  ARM and NAVCAM trips latch and are reported, but no power switch exists yet.
- **The battery gets one verdict for the whole pack** (`src/battery_watch.h`,
  fed from the same readings): the worst of the sections that are answering, so the
  rail with the least headroom decides. It goes low after
  `LOW_BATTERY_CONFIRM_MS` (2 s) under `LOW_BATTERY_MV` (4.70 V) — a motor starting
  pulls the rail down for tens of milliseconds and must not raise a warning — and
  clears only after as long above the higher `LOW_BATTERY_CLEAR_MV` (4.80 V), so a
  rail sitting on the line cannot flicker. A missing reading changes nothing:
  an INA219 that stopped answering is not evidence about the pack. While it stands
  the buzzer plays one soft chirp every `LOW_BATTERY_CHIRP_MS` (15 s) and the panel
  draws its BAT plate. 4.70 V is a reasoned threshold, not a discharge curve: the
  bench runs measured 4.94 V idle and 4.86–4.90 V at full duty. `battery_watch.h`
  is host-tested (`tools/host-test/battery_test.cpp`), including the 15 s cadence
  and the "millis() can be 0" trap that a `since == 0` test would fall into.

Telemetry shape, per section, at 10 Hz:

```json
"power": {
  "drive": {
    "status": "ok", "present": true, "valid": true,
    "mv": 5003, "ma": 412, "mw": 2060, "shunt": 41.2,
    "peakMa": 1840, "mah": 12.4, "wh": 0.062, "ageMs": 18,
    "err": 0, "bad": 0, "ovf": 0,
    "limit": {"warnMa": 1600, "tripMa": 2000, "tripMs": 250,
              "rangeMa": 3276, "active": true, "blank": false},
    "alarm": {"active": false, "reason": "", "peakMa": 0, "ms": 0}
  },
  "arm": {"...": "same"},
  "navcam": {"...": "same"},
  "battery": {
    "low": false, "critical": false, "mv": 4924,
    "warnMv": 4700, "clearMv": 4800, "chirpMs": 15000, "sinceMs": 0, "chirps": 0
  },
  "bus": {"devices": 1200, "errors": 3, "timeouts": 0}
}
```

`ma`, `mv`, `mw` and `shunt` are `null` whenever the section is offline or
stale, so the panel shows a dash instead of a remembered number. `active` on
`limit` means the device answers, a threshold is set **and** no inrush window is
running; `blank` says which of the two is missing. `battery` is the one verdict for
the pack rather than a fourth measurement: `mv` is the worst rail seen, and the
panel draws its BAT plate from `low`/`critical` alone, never from a number it
picked itself.

## Motor test mode

A diagnostic for the bench that is **no longer wired to the panel** (2026-12-03:
the card is gone, the commands remain for a scripted session):

- Two setpoints, −100 % … +100 %, one per side; the negative half is reverse.
- A duty limit between 10 % and 60 %, default 25 %, capped by
  `TEST_MAX_PWM_LIMIT` (0.60) on the rover whatever the caller asks for.
- **Hold-to-run**: a client streams `test_drive` at 25 Hz, so releasing, hiding
  the tab, dropping the link or losing the panel all end with the motors stopped
  by the 300 ms watchdog.
- **Time limit**: `TEST_TIME_LIMIT_MS` (10 s) stops the test and reports why.
- **Exclusive**: `test_arm` disarms normal driving and `arm` stops an armed
  test; a `drive` frame during a test is rejected with an error.
- Telemetry still carries the block (`test` with the bridge mode, the raw duty
  per side, the DRIVE current and how long the test has been armed), so a
  script can watch it; the panel simply ignores it now.

## Air sensor (AHT20 + BMP280)
The combo module on the I²C bus: AHT20 at `0x38` for temperature and humidity,
BMP280 at `0x76` or `0x77` for pressure. `EnvironmentSensor`
(`src/environment_sensor.{h,cpp}`) is the whole driver, and it is also the pattern
for every optional sensor after it.

- **Probed once, at boot.** `begin()` pings `0x38` and reads the status register
  (`0x71`, bit 3 = calibrated); the BMP280 has to answer `0xD0` with `0x58`, so a
  BME280 (`0x60`, different humidity maths) is not mistaken for one. Whatever is
  not there stays `present: false`, and the panel hides its card instead of
  showing dashes. Nothing retries later: a sensor plugged in while the rover runs
  needs a reboot, which is the same rule the pilot uses for the whole bus.
- **Nothing blocks.** The AHT20 needs 80 ms between its trigger (`0xAC 0x33
  0x00`) and its answer, so `poll()` is two steps: trigger, return, and 80 ms
  later read seven bytes. The BMP280 runs in normal mode (0xF4 = 0x93, 2× oversam-
  pling on both channels) and is only read. One pair of measurements every
  `kPollPeriodMs` (2 s) — a room does not change faster.
- **Compensation** is Bosch's float algorithm from the BMP280 datasheet, checked
  against the datasheet's own worked example: the coefficients it publishes with
  `adc_T = 519888` and `adc_P = 415148` give **25.08 °C and 1006.53 hPa**, and the
  host test asserts exactly that. Note the trap: BMP280's `t_fine` is divided by
  5120 for degrees, while the BME280's identically named variable is divided by
  100 — using the wrong one reads 1284 °C instead of 25 °C, which is how this was
  found.
- **Which value comes from which chip**: temperature and humidity from the AHT20
  when it is present (one die, one pair), temperature from the BMP280 only when
  the AHT20 is missing *or has gone quiet*, pressure always from the BMP280. A
  null field means "no chip is giving me this, now", never zero.
- **Each chip has its own freshness.** They are two chips on one board with
  separate lives, so they keep separate readings and separate timestamps
  (`ahtOkMs_`, `bmpOkMs_`) and `publishFresh()` decides what may be published. A
  field is sent only while its own chip answered within `kStaleMs` (three poll
  periods, 6 s); after that it is `NaN` in the driver and `null` in telemetry, and
  the panel draws a dash and a gap. One shared "last good" stamp used to let a
  working BMP280 make a silent AHT20 look current — the humidity then sat on the
  card and in the chart for hours, reading like a new measurement. `ageMs` is the
  age of the *youngest* section and is never used to claim a field is fresh.
- **Altitude is not computed here.** It needs the operator's reference pressure,
  so telemetry carries `hPa` and the panel does the arithmetic.

Telemetry block:

```json
"env": {
  "present": true, "aht20": true, "bmp280": true,
  "tempC": 23.5, "humPct": 46.2, "hPa": 1006.5,
  "ageMs": 300, "ok": 5, "err": 0
}
```

`present` is what the panel keys on. With no module it is `false` and the card
does not exist; with half the module it is `true`, the missing quantity is `null`
and the card's tag names the chips that did answer. A chip that was found at boot
and then stopped answering turns its own fields `null` after 6 s, one at a time —
which is why the card can lose the humidity without losing the pressure.

## Distance sensor

One HC-SR04 on the nose, and the module is written so a second one costs only a
line in `config.h`. It is a gauge: measured, published, drawn — and never wired
into the drive.

- **Wiring**: VCC 5 V, TRIG GPIO33, ECHO GPIO34 through 68 kΩ / 100 kΩ
  (`5 × 100/168 = 2.98 V`). GPIO34 is input-only, so nothing else may use it.
- **Timing**: a 10 µs trigger, then a state machine waits for the echo. The pulse
  is captured by a GPIO interrupt that only stamps two timestamps; the width is
  turned into centimetres at 58 µs/cm. No measurement ever blocks — the 30 ms
  timeout is checked from the main loop, which is also what keeps the 50 Hz drive
  ramp, the 300 ms failsafe and the I²C reads untouched.
- **Rate**: one measurement per `SONAR_PERIOD_MS` (100 ms, 10 Hz). A sensor that
  never answers costs a trigger and a flag per 100 ms, nothing more.
- **One retry inside the slot** (`SONAR_RETRIES`): a ping that times out is sent
  again before the slot is given up. Measured on this rover, **467 of 869 pings
  never came back** (104 s of telemetry: `ok` 302 → 704, `timeout` 1752 → 2219)
  while the motors were idle at 4–5 mA, so the misses are not the power rail; the
  median was starving and the card sat in `STALE` for runs of 4–8 s. A retry is
  acoustically safe because a 400 cm echo needs 23 ms and the first ping's window
  is already 30 ms. `sonar.retry` in telemetry counts them.
- **Filtering**: only measurements inside 2–400 cm are kept; the last five go
  through a median, so a single bad echo cannot move the number on the card. The
  raw value stays in telemetry for debugging.
- **Status** is one of `valid`, `timeout` (no echo within 30 ms), `stale` (no
  valid reading for 1.5 s), `outOfRange` (an echo outside 2–400 cm) or
  `offline` (never a valid reading since boot). A card with no reading shows a
  dash, never a made-up distance and never "clear".
- **Several sensors**: `RangeMonitor` only lets one transducer ping at a time and
  leaves a `SONAR_GAP_MS` (25 ms) quiet gap afterwards, because two HC-SR04s that
  fire together hear each other's burst. The second sensor is added in
  `RangeMonitor::begin()` with its own pins and interrupt slot.
- **No guard.** There used to be a `ProximityGuard` with warning/protection modes
  that could scale or refuse forward throttle. It was removed on purpose: the
  sensor is allowed to inform the operator, not to take the sticks. `web.cpp`
  passes the operator's throttle and steering to the bridge unchanged, and the
  only things that may stop the drive are STOP ALL, the command watchdog, a lost
  panel and a DRIVE overcurrent.

Telemetry block:

```json
"sonar": {
  "status": "valid", "cm": 87.4, "raw": 86.1, "median": 5,
  "ageMs": 40, "ok": 1204, "timeout": 3, "range": 0,
  "verdict": "near", "periodMs": 100, "timeoutMs": 30, "sensors": 1
}
```

`cm` is the median and is `null` unless the status is `valid`; `distance` (the
field the rover drawings already read) carries the same value or `null`.
`verdict` is `clear`, `near`, `close`, `collision` or `unknown`, computed from
the display bands `SONAR_NEAR_CM` 50, `SONAR_CLOSE_CM` 25 and
`SONAR_COLLISION_CM` 15 in `config.h` — the same numbers the gauge paints. It is
a caption, not a decision.

## Status LED

The blue LED these boards carry on D2, on **GPIO2**, is the rover's answer to
"is it alive, and is anybody driving it?" — the one thing worth knowing while
standing next to it with a gamepad and no laptop in hand:

| State | Meaning |
|---|---|
| three short blinks every 2 s | no Wi-Fi link at all; the rover is still looking |
| one short blink every 2 s | on the network, no panel listening |
| slow blink (1 Hz) | a panel is connected, the drive is disarmed |
| fast blink (4 Hz) | the drive is armed |

`StatusLed` (`src/status_led.{h,cpp}`) is a pin, a timestamp and a comparison: no
timers, no blocking, and the state change acts on the same loop pass rather than
waiting out the current half-period. `wifiStatus().connected`,
`WebController::panelConnected()` and `armed()` are the three inputs; `main.cpp`
feeds them once per pass, and every change prints one line (`[led] no wifi link`,
`[led] waiting for a panel`, `[led] panel connected`, `[led] armed`) so the log
says what the light is doing.

The two "waiting" states exist because of 2026-12-03: the LED used to be **off**
whenever no panel was connected, so a rover with a dead link and a rover that was
not powered looked exactly the same — "po ponownym podpięciu zasilania nie wstał?"
with the board running happily and printing `[stat]` over the cable. Now a rover
that is simply alone blinks; only a board with no power is dark.

GPIO2 is a strapping pin (it must not be pulled high at reset for the ROM to
enter download mode), so the pin is left alone until `setup()` and only then
driven. `STATUS_LED_ACTIVE_HIGH` covers boards whose LED is wired cathode-to-pin.

## Buzzer, warning signal and horn

A KY-006 passive buzzer on GPIO4: `S` to the pin, `-` to ground, the middle pin
unused. Passive means the element only sounds while a square wave arrives, so the
firmware generates it. Everything lives in `Buzzer` (`src/buzzer.{h,cpp}`); the
WebSocket side is one command and one telemetry block.

- **LEDC channel 8**, 10 bit. An ESP32 LEDC channel belongs to a speed group —
  channels 0–7 are group 0, 8–15 are group 1 — and each group has its own set of
  timers; `ledcAttachChannel` picks a free timer inside the channel's group. The
  drive takes channels 0 and 1 automatically, so the buzzer on 8 can retune its
  own timer at will without touching the 20 kHz motor PWM. `begin()` uses
  `ledcAttachChannel` with an explicit channel and refuses to fall back to
  another one: a silent buzzer is a nuisance, a buzzer that stole the motor timer
  would be a fault.
- **States and priority**: `silent` < `warning` < `tune` / `happy` / `sad` <
  `battery` < `strain` < `horn`. `horn` is chosen whenever a horn request is alive,
  then `strain` while the arm is over its current, then a low-battery chirp, then
  the music, then `warning`. The state is recomputed every loop pass, so the horn
  pre-empts a beep inside the same millisecond and the pattern resumes when it goes
  away — no sound is ever queued and two can never overlap.
- **Pattern without blocking**: the warning is one timestamp plus two durations.
  `loop()` flips the gate every `BUZZER_WARNING_ON_MS` (150 ms) and
  `BUZZER_WARNING_OFF_MS` (350 ms); nothing calls `delay()`.
  `ledcWriteTone` sets the frequency once and `ledcWrite(pin, 512)` gates the
  50 % duty (0 or 512 at 10 bits), which is why the tone can be switched without
  the timer being retuned each time.
- **Frequencies**: warning 2 kHz, horn 2.8 kHz — different enough to tell apart
  from across the room with the eyes on the rover.
- **Failsafe**: the buzzer is silent from boot, every stop silences it (operator
  STOP and drive overcurrent through `stopAll()`, a released drive through
  `releaseDrive()`), a silent owner silences it, and a request that is not
  refreshed within `BUZZER_COMMAND_TIMEOUT_MS` (400 ms) expires on its own. While a fault is
  latched, `sound` frames are ignored rather than rejected — the engines are dead,
  so the rover has nothing to announce. Nothing resumes after a reconnect: a sound
  only ever exists because frames keep arriving.
- **Rate**: while a button is held the panel sends at 5 Hz and stays inside the
  same 300 ms command watchdog that governs the drive; frame count is unchanged
  when nothing is held.

Telemetry block:

```json
"buzzer": {
  "state": "tune", "sounding": true, "warning": false, "horn": false,
  "tune": true, "say": "", "strain": false, "battery": false,
  "hz": 523, "beeps": 37, "attached": true,
  "warningHz": 2800, "hornHz": 2000, "onMs": 250, "offMs": 750, "ageMs": 88
}
```

`state` is `silent`, `warning`, `tune`, `happy`, `sad`, `strain`, `battery` or
`horn`; `sounding` says whether the gate is open at that instant, so a warning reads
as a square wave
of true/false and the melody as its own rhythm of notes and rests; `hz` is the note
being played while the tune or an interjection runs, and `say` says which one-shot
is in flight (`""` when none is). `attached` is false when LEDC refused the
channel, in which case the rest of the firmware carries on as if the buzzer were
absent. `beeps` counts completed beeps since boot and is what makes a stuck
pattern visible at a glance.

## Current limitations

- The drive is wired, every wheel has turned in every direction and the rover
  drives on the floor; the bench numbers are in
  [bench-tests.md](./bench-tests.md). What is still missing is a measured stall
  current, so the overload threshold stays a starting value.
- The INA219 thresholds are starting values, never calibrated against these
  motors and servos. Treat "protection active" as "the detector is running".
- The servos are driven and calibrated on the bench: the PCA9685 answers, all six
  channels move, and the windows in `config.h` are the by-eye ones. See
  [arm-calibration.md](./arm-calibration.md). The four lamps and the beacon are
  wired through the ULN2803A and are driven by the firmware; the bump switches are
  unwired, and the MPU6050 is on the I²C bus plan but nothing reads it.
- The HC-SR04 measures and shows what it measures; it reads across the range on
  the rover, but the numbers have not yet been compared against a ruler. The band
  edges (50/25/15 cm) are display colours, not measured stopping distances.
- The buzzer sounds on the real board - the warning pattern, the horn, the eight
  motifs, the tune and both boot chimes have been recorded through the camera's
  microphone - but how loud it is, and how it sounds, are the operator's ear away
  from being described honestly.
- ARM and NAVCAM overloads latch and are reported, but nothing removes servo
  power: the MOSFET switch per rail is not fitted.
- No encoders, so no measured speed is reported.
- The camera is linked by the browser directly (its MJPEG stream is parsed by
  the panel and drawn to a canvas; stills and sound come from the camera's own
  endpoints); the rover never touches the video.
- Both boards hold DHCP reservations on the home network, and the addresses move
  when a board is swapped: the current rover address is in `/api/status` and in the
  panel's settings dialog, and the camera answers on `arturion-x1-cam01.local`. The panel
  addresses both by name, so the numbers are only a fallback for a device without
  mDNS.
- Control is plain HTTP/WS on a trusted local network. Do not expose it to the
  internet.
