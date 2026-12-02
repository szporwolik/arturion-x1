#pragma once

// Identity ------------------------------------------------------------------
#define FW_VERSION "0.2.1"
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
// Power rides every second frame (5 Hz): three sections are ~900 bytes and the
// only thing that matters at that rate is a trend somebody is watching.
#define POWER_TELEMETRY_DIVIDER 2
#define DRIVE_UPDATE_PERIOD_MS 20UL // 50 Hz drive ramp
#define COMMAND_TIMEOUT_MS 300UL    // stop drive when commands go stale
#define CONTROL_OWNER_TIMEOUT_MS 8000UL  // owner heartbeat tolerance
// A client that has not said anything for this long is treated as gone: its
// socket may still be open but nothing is draining it, and a blocking write to
// it would stall the control loop.
#define TELEMETRY_CLIENT_TIMEOUT_MS 15000UL

// Drive: TB6612FNG, wired on the 90 x 150 mm board (2026-12-02)
#define PIN_PWMA 25
#define PIN_AIN1 26
#define PIN_AIN2 27
#define PIN_PWMB 32
#define PIN_BIN1 18
#define PIN_BIN2 19
#define PIN_STBY 23

#define PWM_FREQ_HZ 20000
// 10 bits at 20 kHz is what the LEDC peripheral can do from the 80 MHz APB
// clock (it needs up to 1024 * 20 kHz = 20.5 M ticks/s); anything finer would
// force a lower carrier.
#define PWM_RESOLUTION_BITS 10
#define PWM_MAX_DUTY ((1 << PWM_RESOLUTION_BITS) - 1)

// Normalized units per second; limits how fast duty can change.
#define DRIVE_SLEW_PER_SEC 3.0f
// When a side is told to turn the other way it stops, waits, then reverses: an
// H-bridge that flips its inputs at speed brakes hard and pulls a current spike.
#define DRIVE_ZERO_HOLD_MS 25UL
// Ceiling the operator may not exceed, whatever the panel asks for.
#define DRIVE_MAX_DUTY 1.0f

// I2C -----------------------------------------------------------------------
#define PIN_I2C_SDA 21
#define PIN_I2C_SCL 22
#define I2C_CLOCK_HZ 100000
// A stuck transfer must never stall the control loop; Wire gives up after this.
#define I2C_TIMEOUT_MS 12

// INA219 current monitors, one per load, all with the R100 (0.1 ohm) shunt.
#define INA219_ADDR_DRIVE 0x41
#define INA219_ADDR_ARM 0x44
#define INA219_ADDR_NAVCAM 0x45
#define INA219_SHUNT_MILLI_OHM 100
// 0x41/0x44/0x45 are set by the breakout's solder jumpers; PCA9685 and MPU6050
// keep their factory addresses and are not read yet.
#define PCA9685_ADDR 0x40
#define MPU6050_ADDR 0x68

// Power sampling ------------------------------------------------------------
// 20 Hz per device is well inside what the INA219 can convert (a 12-bit pair
// takes about 1.1 ms) and what a 100 kHz bus can carry for three devices.
#define POWER_SAMPLE_PERIOD_MS 50UL
#define POWER_RETRY_PERIOD_MS 3000UL
// A reading older than this is shown as STALE rather than as a live number.
#define POWER_STALE_MS 1500UL

// Overload protection -------------------------------------------------------
// These are starting points, not measurements: nothing here has been calibrated
// against the real motors or servos yet, and the chip's 3.2 A range is a
// measurement limit, not a rating. Sections switch protection on only when the
// device answers and the threshold is above zero.
#define POWER_TRIP_DRIVE_MA 2000
#define POWER_TRIP_ARM_MA 2500
#define POWER_TRIP_NAVCAM_MA 1500
#define POWER_WARN_FRACTION 0.80f
#define POWER_TRIP_MS 250UL      // continuous overload before the alarm latches
#define POWER_BLANK_MS 400UL     // inrush window ignored after arming
#define POWER_HYSTERESIS 0.10f   // release margin, as a fraction of the trip level

// Motor test mode -----------------------------------------------------------
// Hold-to-run: the panel streams its command and the 300 ms drive watchdog is
// what stops a forgotten slider. These are the extra guards.
#define TEST_MAX_PWM_DEFAULT 0.25f
#define TEST_MAX_PWM_LIMIT 0.60f
#define TEST_TIME_LIMIT_MS 10000UL

// Peripheral map reserved for the next stages (nothing is driven from these yet)
#define PIN_SONAR_TRIG 33
#define PIN_SONAR_ECHO 34
#define PIN_BUMP_1 36
#define PIN_BUMP_2 39
#define PIN_BUMP_3 35
#define PIN_BUZZER 4
#define PIN_SPI_SCK 14
#define PIN_SPI_MOSI 13
#define PIN_SPI_MISO 17
#define PIN_SPI_CS 5

// PCA9685 channels, 50 Hz, as agreed for the arm, camera and lighting.
#define PCA_ARM_BASE 0
#define PCA_ARM_SHOULDER 1
#define PCA_ARM_ELBOW 2
#define PCA_ARM_GRIPPER 3
#define PCA_CAM_PAN 4
#define PCA_CAM_TILT 5
#define PCA_LIGHT_FRONT_LEFT 6
#define PCA_LIGHT_FRONT_RIGHT 7
#define PCA_LIGHT_CAM 8
#define PCA_LIGHT_ARM 9
#define PCA_LIGHT_REAR 10
#define PCA_LIGHT_SIDE 11
#define PCA_LIGHT_SIGNAL 12
#define PCA_LIGHT_AUX 13
