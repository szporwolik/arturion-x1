# Core firmware and mission control

`firmware/core` is the ARTURION-X1 core controller firmware. It joins the
2.4 GHz Wi-Fi network, serves the mission-control panel from LittleFS and owns
the WebSocket control link. `mission-control/` holds the browser sources; they
are copied into `firmware/core/data/` at build time, so edit the sources in
`mission-control/` and never the generated `data/` directory.

## Build and flash

```powershell
python -m pip install platformio
cd firmware/core

# one-time: create the local, gitignored secrets file
Copy-Item include\secrets.example.h include\secrets.h
# ...then edit SSID candidates, Wi-Fi password and fallback AP password

pio run -t uploadfs   # web assets -> LittleFS
pio run -t upload     # firmware
pio device monitor -b 115200
```

Some ESP32-WROOM-32D boards do not wire the USB-serial DTR/RTS lines to
IO0/EN. If the upload fails with `Wrong boot mode detected`, hold **BOOT**,
tap **RST**, release BOOT and retry the upload command.

Never commit `include/secrets.h`; it is listed in the repository `.gitignore`.

## Startup behaviour

1. Drive outputs are initialised safe: motor direction pins low, PWM duty 0,
   TB6612 `STBY` low (standby), no arming.
2. LittleFS is mounted and the panel is served on port 80.
3. The Wi-Fi station scans only 2.4 GHz channels and logs every visible SSID
   with RSSI and channel. It then tries the SSIDs listed in `secrets.h` in
   order, followed by any other SSID sharing the primary name prefix,
   strongest signal first (maximum four attempts, 15 s each).
4. If no candidate connects, the core starts the WPA2 access point defined by
   `AP_SSID` and `AP_PASSWORD` at 192.168.4.1.
5. `http://arturion-x1.local/` is advertised over mDNS in both modes.

The ESP32 cannot see 5 GHz networks. An SSID that only exists on the 5 GHz
radio never appears in the scan and is skipped.

## Control protocol

WebSocket endpoint: `ws://<rover>:81/`, JSON text frames.

Client to core:

| type | fields | meaning |
|---|---|---|
| `hello` | – | request firmware/host info |
| `claim` | – | become the single control owner |
| `release` | – | give up ownership (stops drive if armed) |
| `arm` | `armed` | explicit arm/disarm; arming clears a latched fault |
| `drive` | `t`, `s`, `seq` | throttle and steering in [-1, 1] |
| `stop` | – | immediate stop, disarm and latch a fault |
| `clear` | – | clear a latched fault without arming |
| `servo` | `id` (0–5), `value` (0–1) | servo target, stored only for now |
| `light` | `id` (`front`/`rear`/`beacon`), `on` | light state, stored only for now |
| `ping` | `t` | round-trip probe |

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
`ip`, `ssid`, `clients`, `control`, `heap`, `fw`, `distance`, `bump`,
`servos`, `lights`. Sensor values are `null`/`false` until the hardware exists.

## Failsafes

- Boot state is disarmed with the driver in standby.
- `drive` commands older than 300 ms stop the drive (`command timeout`).
- Losing the control client while armed stops the drive.
- Duty changes ramp at 3.0 per second instead of stepping.
- Every stop latches a fault that requires an explicit `arm` (or `clear`).
- The browser stops sending when the tab is hidden or loses focus; the rover
  stops on the command timeout regardless.

## Current limitations

- Motor outputs use the proposed TB6612FNG pin map from section 6 of the engineering notes;
  it has not been validated on the assembled rover. Nothing is connected yet,
  so the drive currently spins no wheels.
- No servo, lighting, ultrasonic or bump hardware is driven yet; related
  fields are placeholders in telemetry.
- No encoders, so no measured speed is reported.
- The camera is linked by the browser directly (MJPEG `<img>`); the core never
  proxies video.
- Control is plain HTTP/WS on a trusted local network. Do not expose it to the
  internet.
