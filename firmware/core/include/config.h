#pragma once

// Identity ------------------------------------------------------------------
#define FW_VERSION "0.1.20"
#define HOSTNAME "arturion-x1"  // mDNS: http://arturion-x1.local/
#define AP_SSID "ARTURION-X1"

// Network -------------------------------------------------------------------
#define HTTP_PORT 80
#define WS_PORT 81
#define WIFI_CONNECT_TIMEOUT_MS 15000UL
#define WIFI_RETRY_INTERVAL_MS 20000UL

// Over the air --------------------------------------------------------------
// ArduinoOTA listens on this UDP port; the password comes from secrets.h.
#define OTA_PORT 3232

// Control loop --------------------------------------------------------------
#define TELEMETRY_PERIOD_MS 100UL   // 10 Hz telemetry
#define DRIVE_UPDATE_PERIOD_MS 20UL // 50 Hz drive ramp
#define COMMAND_TIMEOUT_MS 300UL    // stop drive when commands go stale
#define CONTROL_OWNER_TIMEOUT_MS 8000UL  // owner heartbeat tolerance
// A client that has not said anything for this long is treated as gone: its
// socket may still be open but nothing is draining it, and a blocking write to
// it would stall the control loop.
#define TELEMETRY_CLIENT_TIMEOUT_MS 15000UL

// Drive: TB6612FNG, proposed pin map (engineering notes section 6, not yet validated)
#define PIN_PWMA 25
#define PIN_AIN1 26
#define PIN_AIN2 27
#define PIN_PWMB 32
#define PIN_BIN1 18
#define PIN_BIN2 19
#define PIN_STBY 23

#define PWM_FREQ_HZ 20000
#define PWM_RESOLUTION_BITS 8
#define PWM_MAX_DUTY ((1 << PWM_RESOLUTION_BITS) - 1)

// Normalized units per second; limits how fast duty can change
#define DRIVE_SLEW_PER_SEC 3.0f
