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
pio run -e core-ota -t upload --upload-port arturion-x1.local
```

The old image stays in the other application slot until the new one has booted,
so a failed upload leaves a working rover. An upload cuts the drive immediately
(`onStart` stops the motors and drops the driver into standby) and the panel
reconnects by itself after the reboot.

The very first update still goes through the cable, and so does any change to
`partitions_arturion.csv` or to LittleFS. When flashing by hand with `esptool`,
write `boot_app0.bin` too — it resets the OTA selector, otherwise the board
keeps booting the slot an earlier over-the-air update filled:

```powershell
esptool --chip esp32 --port COM10 --baud 460800 --before no-reset --after no-reset `
  write-flash 0xe000 "$env:USERPROFILE\.platformio\packages\framework-arduinoespressif32\tools\partitions\boot_app0.bin" `
              0x10000 firmware.bin 0x390000 littlefs.bin
```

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

Flashing this table once is required; afterwards the cable is only needed for LittleFS or a table change - the firmware itself goes over Wi-Fi.

### Web asset pipeline

`scripts/copy_web.py` runs before every build and `uploadfs`:

1. reads `mission-control/index.html`, `styles.css`, `i18n.js` and `app.js`,
2. minifies CSS/JS and inlines them, plus the favicon as a data URI,
3. writes a single `data/index.html` and its gzip copy.

One request instead of six matters because the Arduino `WebServer` handles one
client at a time and closes the connection after every response; parallel asset
requests occasionally came back truncated. Final size: 171 kB minified, 47 kB
gzipped. The panel is served with `Content-Encoding: gzip` when the browser
accepts it and falls back to the plain file otherwise.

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
3. The access point `AP_SSID` / `AP_PASSWORD` comes up **first**, at
   192.168.4.1, and stays up. The rover works as a station and as an access
   point at the same time (`WiFi.mode(WIFI_AP_STA)`), because the camera has to
   be able to join even when no router is in range.
4. The Wi-Fi station then scans only 2.4 GHz channels and logs every visible
   SSID with RSSI and channel. It tries the SSIDs listed in `secrets.h` in
   order, followed by any other SSID sharing the primary name prefix, strongest
   signal first (maximum four attempts, 15 s each).
5. If no candidate connects, nothing else happens: the access point is already
   serving the panel and the camera. `/api/status` reports `mode` as `sta+ap`
   when both are up, `ap` when only the access point is.
6. `http://arturion-x1.local/` is advertised over mDNS for the station side;
   on the access point the panel lives at `http://192.168.4.1/`.

The ESP32 cannot see 5 GHz networks. An SSID that only exists on the 5 GHz
radio never appears in the scan and is skipped. The access point follows the
station channel, because both share one radio.

## Mission control panel

The panel is served by the core and works without any installation:

- **Language switch (PL / EN)** in the top bar. Polish is the default; the
  choice is remembered per browser.
- **Status pills**: LINK (is the panel talking to the rover, tooltip shows the
  address), SIGNAL and PAD, plus a one-line status strip with the current state
  and, on its right, a permanent motor indicator: green `silniki wyłączone`
  while nothing is unlocked, red `silniki aktywne` while a shoulder button has
  them open. SIGNAL speaks in words, not decibels —
  `bardzo dobry` (≥ −55 dBm), `dobry` (≥ −65), `średni` (≥ −75), `zły` (≥ −85),
  `bardzo zły` below that — and both the dot and the text take the colour of the
  step; the dBm value stays in the tooltip and in the telemetry card. Network
  name, drive armed state and uptime live in the telemetry card instead, so the
  header stays short.
- **Signal plot**: one wide plot just under the snapshot/sound buttons, above
  the audio scope, sampled once a second (five-minute rolling window) from the
  rover's telemetry. The background is banded with the same five colours, so
  driving away from the router shows the line sinking into the red band; a gap
  means telemetry was missing, not that the link jumped. It is the one plot that
  works with no camera and no microphone, so it sits where it is visible.
- **Simulation marker**: whenever the panel is not talking to the rover (no
  address, connecting, or link lost) the whole viewport gets a yellow frame and
  a `TRYB SYMULACJI` strip above the header, because every number on screen and
  every move of the arm is then produced by the panel itself. It disappears the
  moment telemetry starts arriving.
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
  gamepad or Shift on the keyboard is held. Releasing it disarms immediately.
  There is no separate arm button; a stop latches a fault that must be cleared
  before the drive can be armed again.
- **Rover top view**: rear-left and rear-right wheels show the real drive
  output (direction and magnitude) as a bar inside the wheel, the front axle is
  drawn as a dashed, empty wheel because it is free, and the camera and arm show
  their commanded positions. There is no legend under the drawings any more:
  every number it used to repeat already sits in the drive, camera and
  manipulator cards on the left, so the card carries the pictures only. The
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
  shows a mechanical limit rather than an idealised robot.
- **Manipulator**: six sliders for arm base, shoulder, elbow, gripper and
  camera pan/tilt; they feed the same channels as the gamepad.
- **Log card**: its own card under the manipulator, one line per event with a
  timestamp (link, arming, faults, camera, snapshots, gamepad), repeats
  collapsing into a counter, warnings in amber and faults in red. It grows into
  whatever height the left column has left over and scrolls once it is full, so
  a chatty session never pushes the page around.
- **Layout**: the left column holds the controls (drive, camera pan/tilt,
  manipulator) and the log card underneath them, the centre is the image and
  sound card only, and the right column shows the two rover drawings with
  telemetry. Only the left column stretches with the page row and hands its
  spare height to the log list; the image-and-sound card is sized by its own
  content, so a taller neighbour can never pull the video frame out of shape.
- **Camera in settings**: the MJPEG address is entered in the settings dialog,
  not next to the video. A missing camera leaves an empty frame with a single
  button that opens those settings.
- **The frame is 4:3 and fills the card**: the video box keeps the camera's own
  640×480 shape, so the picture is not letterboxed and no space is spent on
  black bars.
- **The stream is pumped, not an `<img>`**: the panel reads the MJPEG response
  with `fetch()`, cuts it into frames on the boundary marker and hands each one
  to `createImageBitmap()` and a canvas. A frame that arrives while the previous
  one is still being decoded is dropped instead of queued, so the picture stays
  as fresh as the link allows and a slow laptop cannot build up seconds of
  delay. Because the pixels sit on a canvas the browser is allowed to read them,
  which is what feeds the snapshot button and the two image plots.
- **Picture controls beside the frame**: a narrow column on the right of the
  video holds five presets (`Auto`, `Noc`, `Ciemno`, `Słońce`, `Ręcznie`), four
  sliders (jasność, kontrast, nasycenie, ostrość), seven colour filters
  (żaden, negatyw, czarno-białe, czerwony, zielony, niebieski, sepia) and a
  mirror switch. Every change is sent to the camera's `/settings` and stored in
  `/config.json` under `cam.view`, so the picture a child just set up survives a
  reload and follows to another device. On connect the panel reads the camera's
  own state first and shows that, not a guess.
- **Camera pan/tilt** has its own card in the left column, so aiming the camera
  is a control, not part of the video block; the manipulator card keeps the four
  arm channels.
- **Snapshots**: the camera card has a snapshot button. It first tries to grab
  the frame on screen through a canvas, then asks the rover for the still image
  (`GET /api/snapshot`, which the rover relays from the camera so the browser
  may read the pixels), then downloads the camera's own still endpoint
  (`/capture` by default, or the address given in settings), and as a last
  resort opens that image so the operator can save it. The file is named
  `arturion-YYYYMMDD-HHMMSS.jpg`. Which path worked is reported in the log.
- **HUD on the live frame and on snapshots**: corner brackets, the centre
  reticle, `ARTURION-X1` in the top-left, the camera pose in the top-right
  (`obrót 72% · pochylenie 30%`, the same numbers as the two sliders),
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
  bottom plates cannot meet.
- **Audio**: an optional audio address drives an `<audio>` element with a
  play/pause button and volume. The browser only starts playback on a click, so
  the button doubles as the required user gesture. Without an address the
  button stays disabled. The snapshot and sound buttons carry muted line icons
  that brighten on hover and invert to dark on the accent colour when active,
  matching the toolbar icons.
- **Image plots**: under the frame two small plots describe the picture, both
  computed in the browser. "Jasność obrazu" is a 32-bin histogram of pixel
  luminance with `ciemno` / `jasno` at its ends and the mean brightness in the
  caption; "Ruch w obrazie" is a line of the last 60 samples of mean absolute
  luminance change (`wcześniej` / `teraz`), scaled so a still scene stays flat
  and movement fills the plot. While the video runs they are sampled from the
  **live canvas** every 350 ms — no extra request, no frame stolen from the
  stream, no radio time spent twice. When no video is running the panel falls
  back to a still: the camera's own `/capture` when it sends CORS (the rover is
  not involved at all), otherwise the rover relay `/api/snapshot` every 2000 ms
  — that call blocks the rover's loop while it copies a frame, hence the slower
  cadence. Polling stops when the tab is hidden, when no camera address is set
  and after three failures in a row (with one line in the log explaining that
  the camera refuses to hand over frames).
- **Audio scope**: under the snapshot and sound buttons three plots follow the
  playing audio — a spectrogram ("Spektrogram", time and frequency as colour),
  a frequency spectrum ("Widmo częstotliwości") with a 4096-sample window (about
  85 ms, drawn on a 60 Hz–8 kHz log axis so speech harmonics are visible) and a
  triggered oscillogram ("Oscylogram"). Each caption carries a one-line tooltip
  saying what the picture shows and which way the axes run, because "spectrum"
  and "oscillogram" are new words at this age. The spectrum carries plain
  `nisko` / `wysoko` labels at both ends of the axis, and the spectrogram stamps
  the same two words up its side (high at the top, low at the bottom), so the
  picture reads as "low sounds on the left/bottom, high on the right/top"
  without a physics lecture. Levels are
  scaled to the loudest bin of each frame so quiet microphones still show
  something. The plots only run while sound is playing and need readable
  samples: a cross-origin camera must send `Access-Control-Allow-Origin`,
  otherwise the panel says so in the log and leaves the plots empty rather than
  muting the audio.
- **Settings stored on the rover**: gamepad mapping, camera address and
  language are written to `/config.json` in LittleFS through `POST /api/config`
  and read back with `GET /api/config` on connect, so a new phone or laptop on
  the same network starts fully configured.
- **Settings dialog**: rover address with auto-detection, camera tab, gamepad
  choice, a live monitor of every axis and button, axis assignment (steer,
  throttle, camera pan/tilt), per-axis inversion, dead zone, and button
  rebinding for deadman, STOP, arm mode, lights, beacon and clear.
- **Default gamepad profile** (Xbox / GameSir T4n Lite): the sticks do nothing
  until a shoulder button selects a mode. LB: the left stick drives, the right
  stick pans and tilts the camera (Minecraft-style move and look). RB: both
  sticks move the arm — left X base, left Y shoulder, right X elbow, right Y
  gripper, with the D-pad and LT/RT as extra base and gripper axes. Buttons work
  in every mode: A lights, X beacon, B clears a fault, Y stops.
- **Keyboard**: WASD/arrows drive, Shift enables driving, Space or Y stops,
  L lights, B or C clears a fault, Q/E pan the camera.
- **Optional camera**: type the MJPEG address; a missing camera never blocks
  driving or telemetry, and an unreachable one is reported after 7 s.
- **Simulation mode** when no rover is reachable, clearly labelled so nobody
  mistakes it for a live link.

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
and stop after four attempts, so an unconfigured or unreachable rover does not
spin forever.

Client to core:

| type | fields | meaning |
|---|---|---|
| `hello` | – | request firmware/host info |
| `claim` | – | become the single control owner |
| `release` | – | give up ownership (stops drive if armed) |
| `arm` | `armed` | explicit arm/disarm; refused while a fault is latched |
| `drive` | `t`, `s`, `seq` | throttle and steering in [-1, 1] |
| `stop` | – | immediate stop, disarm and latch a fault |
| `clear` | – | clear a latched fault without arming |
| `servo` | `id` (0–5), `value` (0–1) | servo target; refused while a fault is latched |
| `light` | `id` (`front`/`rear`/`beacon`), `on` | light state, stored only for now |
| `ping` | `t` | heartbeat and round-trip probe |

The control owner has to send something at least every 8 s (the panel pings
every 2 s). A panel that disappears without closing its socket — Wi-Fi drop,
closed tab, sleeping laptop — therefore cannot lock the next one out: once the
owner has been silent for 8 s, another client's `claim` takes over and any
armed drive is stopped first.

A socket that stays open but stops *reading* is a different failure, and a
nastier one: `broadcastTXT` waits for the socket to drain, so one frozen tab
stalled the whole control loop, which then looked like a dead rover — loop load
at 95–99 %, drive faults and truncated HTTP answers for minutes. Telemetry is
now written per client with `sendTXT`: a client not heard from for 15 s
(`TELEMETRY_CLIENT_TIMEOUT_MS`) is skipped for that frame, and one whose sends
fail three times is disconnected. Verified on the HW-394 board with a WebSocket
client that completed the handshake and never read a byte: for 50 s the loop
stayed at 54–65 % (`cpu`) and `/api/status` answered in 28–647 ms.

Core to client:

| type | payload | meaning |
|---|---|---|
| `hello` | `fw`, `host`, `wsPort`, `armed` | link identification |
| `claimed` | `client` | control ownership granted |
| `ack` | `what` | arm/disarm/stop/clear/servo/light confirmation |
| `error` | `message` | rejected command |
| `fault` | `reason`, `armed` | latched stop reason |
| `pong` | `t`, `ms` | ping reply |
| `telemetry` | see below | broadcast at 10 Hz |

Telemetry fields: `ms`, `uptime`, `armed`, `fault`, `throttle`, `steer`,
`left`, `right` (duty, -1..1), `seq`, `cmd`, `rssi`, `mode` (`sta`/`ap`),
`ip`, `ssid`, `clients`, `control`, `fw`, `heap`, `fs`, `cpu`, `temp`,
`volt`, `distance`, `bump`, `servos`, `lights`. Sensor values are `null` until
the hardware exists. `distance` is centimetres or `null`; `bump` is four
booleans in the order front-left, front-right, rear-left, rear-right, or `null`
while the switches are unwired; `volt` is supply volts or `null` without a
divider. The rover still sends `distance` and `bump` because the two drawings
consume them (sonar beam, bumper pads) — the telemetry card no longer lists the
three placeholder rows it used to ("Sterowanie", "Odległość", "Zderzaki"),
which only ever showed a dash or "brak czujnika". `control` stays in the frame
for the ownership logic even though nothing displays it now.

- `heap` is `{free, total}` in bytes; the panel shows used/total.
- `fs` is `{used, total}` for the LittleFS partition.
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

## Failsafes

- Boot state is disarmed with the driver in standby.
- `drive` commands older than 300 ms stop the drive (`command timeout`).
- Losing the control client while armed stops the drive.
- Duty changes ramp at 3.0 per second instead of stepping.
- Every stop latches a fault that only `clear` releases: `arm` and `servo` are
  refused while it stands, so a latched stop cannot be undone by simply
  pressing the deadman again.
- A hidden tab closes its socket instead of going quiet with the deadman still
  held, and reconnects when it comes back, so the rover sees a clean disconnect
  rather than a client that has silently stopped talking. Either way the drive
  stops: the command timeout latches `command timeout`, and the panel comes back
  showing the amber "Skasuj błąd" it must be cleared with.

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

## Snapshot relay

`GET /api/snapshot` fetches the still image from the camera named in
`/config.json` (`cam.snapshot`, or `cam.url` origin + `/capture`) and streams it
back over the rover's own origin. It is the fallback for cameras that send no
CORS header; the current navcam does send one, so the panel reads its pixels
directly and only falls back to this relay for other cameras.

- Responds `409` when no camera address is stored and `502` when the camera does
  not answer within the 4 s connect / 6 s read budget.
- Streams in 512-byte chunks with unknown content length, capped at 900 kB.
- Blocks the main loop while relaying (0.2–0.6 s on the local network), so the
  command watchdog is compensated by the blocked time; taking a photo cannot
  trip the 300 ms drive timeout.

## Navcam (camera head)

The camera is a Seeed Studio XIAO ESP32S3 Sense running our own firmware
(`firmware/navcam/src/main.cpp`): no third-party source in the repository, only
the `esp_camera` and `ESP_I2S` libraries of the Arduino ESP32 core. Three small
servers, each in its own task, so a long-lived response never blocks a short one:

| Address | What it returns |
|---|---|
| `:81/stream` | MJPEG 640×480, paced to 18 fps |
| `:80/capture` | one JPEG still |
| `:82/audio.wav` | endless WAV, 16 kHz mono, chunked |
| `:80/status` | firmware, address, RSSI, uptime, fps, frames, mic level |
| `:80/settings` | picture settings as JSON, and the way to change them |
| `:80/` | a small page: stream, addresses, live mic level |

The camera itself decides which network it joins: it tries the home network for
12 s and falls back to the rover's access point with the fixed address
192.168.4.2. At home it is reached directly by name —
`http://arturion-x1-cam01.local` — so the panel talks to it at full speed and
the rover never touches the video; in the yard a phone joined to `ARTURION-X1`
reaches the same camera at 192.168.4.2.

The name is one constant, `NAVCAM_HOSTNAME` in the camera's `src/config.h`, and
it drives both the DHCP hostname (so a router's client list reads `arturion-x1`
and `arturion-x1-cam01` side by side rather than a nameless `espressif`) and the
mDNS name the panel resolves. `/status` echoes it as `"host"`.

**Forwarding through the rover was measured and rejected.** With the camera on
the rover's access point and the rover piping its ports to the home network, the
single radio had to carry every frame twice: 4 fps instead of 15, and sessions
died on a stale socket. The camera preferring the home network gives 14.6 fps at
the same place, so that is what the firmware does.

Every answer carries `Access-Control-Allow-Origin: *`. The panel therefore reads
pixels and sound **directly** from the camera: the brightness histogram, the
motion trace and the three audio plots no longer depend on `/api/snapshot`, and
the rover's control loop is not touched while they run.

Details that cost time and are worth keeping:

- **the capture happens before the pacing wait**, not after it. Waiting first
  means handing the viewer a frame up to one interval old before the shutter
  even opens; capturing first and sleeping afterwards keeps the picture as fresh
  as the link allows (measured: first frame 122 → 64 ms, 14.8 → 18.2 fps at the
  same target interval);
- the frame is **17.6 kB at JPEG quality 16** instead of 21 kB at 12: fewer bytes
  to push means less time on the wire per frame (30 → 26 ms), and at 640×480 the
  difference is invisible on a rover camera;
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
reports the state; with arguments it applies them, and any explicit value moves
the state to `manual`:

```
/settings                              -> {"preset":"auto","brightness":0,...}
/settings?preset=night                 -> gain ceiling 128x, exposure +2
/settings?brightness=2&effect=2        -> manual, brighter, black and white
```

| Field | Range | Meaning |
|---|---|---|
| `preset` | `auto`, `night`, `dark`, `sunny`, `manual` | a bundle applied by the sensor |
| `brightness`, `contrast`, `saturation` | −2 … +2 | the sensor's own slider ranges |
| `sharpness` | 0 … 2 | extra edge enhancement |
| `effect` | 0 … 6 | none, negative, black and white, red, green, blue, sepia |
| `mirror`, `flip` | 0 / 1 | orientation |

`auto` hands control back to the sensor; `night` and `dark` raise the gain
ceiling and exposure for the yard after dark; `sunny` lowers them so a bright
afternoon does not wash the picture out. The panel keeps the last set of values
in `/config.json` (`cam.view`) so a new phone starts with the same picture, and
pushes them to the camera when it connects.

Measured on the board (2026-12-02, camera at −54 dBm): **18.2 fps** delivered to
the panel, 17.6 kB per frame, 26 ms per frame on the wire, first frame **43 ms**
after the panel asks (was 122 ms and 21 kB before the tuning); stills 15–22 kB
with no failures in 16 back-to-back requests during video + sound; sound at
real-time 32 kB/s. The link quality dominates everything above: the same code
measured 14.8 fps at −77 dBm and 18.2 fps at −54 dBm.
## Current limitations
- Motor outputs use the proposed TB6612FNG pin map from section 6 of the engineering notes;
  it has not been validated on the assembled rover. Nothing is connected yet,
  so the drive currently spins no wheels.
- No servo, lighting, ultrasonic or bump hardware is driven yet; related
  fields are placeholders in telemetry.
- No encoders, so no measured speed is reported.
- The camera is linked by the browser directly (its MJPEG stream is parsed by
  the panel and drawn to a canvas; stills and sound come from the camera's own
  endpoints); the rover never touches the video.
- Both boards have DHCP reservations on the home network: `arturion-x1.local` for the
  rover and `arturion-x1-cam01.local` for the camera. The panel still addresses the camera by
  name, so the numbers are only a fallback for a device without mDNS.
- Control is plain HTTP/WS on a trusted local network. Do not expose it to the
  internet.
