#pragma once

// Identity ------------------------------------------------------------------
#define FW_VERSION "0.4.12"
#define HOSTNAME "arturion-x1"  // mDNS: http://arturion-x1.local/

// Network -------------------------------------------------------------------
#define HTTP_PORT 80
#define WS_PORT 81
#define WIFI_CONNECT_TIMEOUT_MS 10000UL
#define WIFI_REMEMBERED_TIMEOUT_MS 8000UL   // the network that worked last time
#define WIFI_RECONNECT_TIMEOUT_MS 8000UL    // shorter: the rover may be driving
#define WIFI_RETRY_INTERVAL_MS 20000UL
// How often a rover with no link scans again, which is how it finds a hotspot
// that was switched on after it booted.
#define WIFI_SCAN_RETRY_MS 60000UL
// Nothing has reached the rover for this long (no WebSocket frame, no HTTP
// request) *while a panel is connected* and the driver still claims the link is
// up: rejoin. Two minutes, because that is already an outage a child notices,
// and the keep-alive below means an idle rover no longer provokes one.
#define WIFI_IDLE_REJOIN_MS 120000UL
// A 1-byte UDP packet to the gateway, which is what keeps the access point's
// inactivity timer from deauthenticating a rover that has no traffic to send.
// The router logged "Disassociated due to inactivity (4)" on 2026-12-04 and the
// driver kept reporting the link as up for ten minutes afterwards.
#define WIFI_KEEPALIVE_MS 30000UL
#define WIFI_KEEPALIVE_PORT 9      // discard: nobody listens, the frame is the point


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
// A frame that needed longer than this to be drained into the socket means the
// peer's window is closed and the link is the bottleneck: it is counted and
// reported, because a panel that falls into its "no rover" frame is usually
// this number and not a lost socket.
#define TELEMETRY_SLOW_SEND_MS 40UL
// The slowest the telemetry governor may fall back to: one frame in five, 2 Hz,
// which is still enough to watch a gauge move while a weak link recovers.
#define TELEMETRY_MAX_DIVIDER 5
// Outgoing frames are framed and written straight to the socket without waiting
// for it (see WebController::queueFrame). These are the two limits that keeps: a
// frame larger than the first is refused, and a frame the peer has not taken
// within the second is thrown away so the queue cannot grow without end.
#define WS_SEND_MAX_BYTES 4096
// A frame the peer has not taken at all for this long is lost, and if it was part
// way out the client is closed: half a frame on the wire cannot be repaired. It
// used to be 4 s, which turned a merely slow link into a disconnect loop (the
// panel reconnected every few seconds on 2026-12-04); a peer that is really gone
// stops talking long before this and is dropped by the quiet-client timeout.
#define WS_SEND_STUCK_MS 15000UL

// Drive: TB6612FNG, wired on the 90 x 150 mm board (2026-12-02).
// Channel A reaches the RIGHT wheel and channel B the LEFT, because the motor
// leads land on the bridge that way round; Drive::applyOutputs() does the
// mapping, so `left` and `right` in the protocol still mean the rover's own.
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
// Setting off is the one moment the gearboxes really complain: a N20 with a
// brass pinion going from standstill to a third of its duty in a few passes
// snatches the whole chassis. Below DRIVE_SOFT_START_UNTIL the ramp runs at this
// slower rate instead, so the first fraction of a second is a push rather than a
// kick; above it the normal slew takes over. Both are first guesses - the feel
// of the rover is the measurement that matters.
#define DRIVE_SOFT_START_PER_SEC 1.2f
#define DRIVE_SOFT_START_UNTIL 0.35f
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
// 0x41/0x44/0x45 are set by the breakout's solder jumpers; the PCA9685 keeps its
// factory address and answers twice: 0x40 for itself and 0x70 for its "all call"
// address. The MPU6050 is not read yet.
#define PCA9685_ADDR 0x40
#define PCA9685_CHANNELS 16
#define PCA9685_PWM_HZ 50
// The pulse window every servo value is clamped to. 1000-2000 us around 1500 is
// deliberately narrower than the 500-2500 us these servos claim: the firmware does
// not know where a joint's mechanical stop is, and a wide pulse can stall a servo
// against it. Widen only after measuring one.
#define SERVO_MIN_US 1000
#define SERVO_CENTER_US 1500
#define SERVO_MAX_US 2000
// Per-channel defaults, measured with tools/bench/servo-sweep.js on 2026-12-04.
// A window is where the joint actually moves: channel 0 hit a stop at 1000 us
// (845 mA peak) and stopped moving above ~1500, channel 1 sat at 600 mA against a
// stop from 1450 us upwards. Channels 2 and 3 are left wide until the mechanism
// is fixed - channel 2 drew 19 mA flat across the whole range (no movement at
// all) and channel 3 drew 126 mA everywhere (a permanent bind), so narrowing them
// would be a guess dressed up as a measurement.
#define SERVO_WINDOW_0_MIN 1050
#define SERVO_WINDOW_0_MAX 1500
#define SERVO_WINDOW_1_MIN 1000
#define SERVO_WINDOW_1_MAX 1400
#define SERVO_WINDOW_2_MIN 1000
#define SERVO_WINDOW_2_MAX 2000
#define SERVO_WINDOW_3_MIN 1000
#define SERVO_WINDOW_3_MAX 2000
// The hard window: no command, calibrated or not, may leave it. 500-2500 us is
// what these servos accept at all; the calibration above is what a joint may use.
#define SERVO_HARD_MIN_US 500
#define SERVO_HARD_MAX_US 2500
// A pulse write is a step: the joint is told to be somewhere else in one frame and
// pulls whatever current closing that error needs. Two joints stepping together is
// what lifts the ARM rail towards its trip, so every channel is walked to its
// target at this rate instead. Normalized units per second, and the budget is per
// channel - two joints may travel at the full rate at the same time, they do not
// take turns. 2.0/s is a full 1000-2000 us sweep in half a second, near what these
// servos can do unloaded, so the ramp stays out of the way of the operator.
#define SERVO_SLEW_PER_SEC 2.0f
// How often the ramp is allowed to write. A joint sees a new pulse every 20 ms at
// 50 Hz anyway, and six I2C transfers cost ~3 ms, so a finer tick would only spend
// bus time the servos cannot use.
#define SERVO_RAMP_MS 20UL
// One PCA count is 4.88 us at 50 Hz: a smaller change is not a different pulse,
// and writing it would be a transfer that moves nothing.
#define SERVO_WRITE_EPSILON 0.005f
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

// HC-SR04 ultrasonic rangefinder ---------------------------------------------
// VCC on the 5 V rail, TRIG on GPIO33, ECHO on GPIO34 through a 68k/100k
// divider: 5 V in, 5 * 100/168 = 2.98 V at the pin, which GPIO34 tolerates and
// which is above its 3.3 V logic threshold. GPIO34 is input-only, so nothing
// else may be assigned to it.
#define PIN_SONAR_TRIG 33
#define PIN_SONAR_ECHO 34
#define SONAR_COUNT 1
#define SONAR_TRIG_PIN PIN_SONAR_TRIG
#define SONAR_ECHO_PIN PIN_SONAR_ECHO
#define SONAR_TRIG_US 10
#define SONAR_PERIOD_MS 100UL    // about 10 Hz, as specified
#define SONAR_TIMEOUT_MS 30UL    // no echo by then = nothing in front of it
#define SONAR_MIN_CM 2.0f        // the sensor's own dead zone
#define SONAR_MAX_CM 400.0f      // nominal range; beyond this is "out of range"
#define SONAR_MEDIAN_N 5         // median of the last five valid measurements
#define SONAR_STALE_MS 1500UL    // older than this and the reading is STALE
// A ping that times out is re-sent inside the same slot, up to this many times:
// a missed echo is the common case on the bench and one retry costs 30 ms.
#define SONAR_RETRIES 1
// Quiet time after a measurement before the next sensor may ping: two HC-SR04s
// that talk at once hear each other's burst and report nonsense.
#define SONAR_GAP_MS 25UL

// Distance bands the panel paints, and the words under the number. They are a
// display scale, not a control: the sensor is measured and shown, and nothing in
// the drive path reads these or the distance at all.
#define SONAR_NEAR_CM 50.0f       // green above this
#define SONAR_CLOSE_CM 25.0f      // yellow above this
#define SONAR_COLLISION_CM 15.0f  // orange above this, red below

// KY-006 passive buzzer ------------------------------------------------------
// S on GPIO4, GND to the common ground, the middle pin unused. It is a passive
// element: it needs a square wave, not a level. The pin is a boot strapping pin,
// so the tone is attached (and left at zero duty) before anything else runs.
#define PIN_BUZZER 4
// Channel 8 sits in the second LEDC speed group, whose timers are separate from
// the ones the drive uses (channels 0 and 1, group 0). That is what makes a
// frequency change here unable to retune the 20 kHz motor PWM.
#define BUZZER_LEDC_CHANNEL 8
#define BUZZER_LEDC_BITS 10
// The reversing beep: 250 ms of tone, 750 ms of silence, once a second, which is
// the cadence of a lorry backing up rather than a metronome. Its pitch is the
// one this element plays quietly, and it is gated at a quarter duty as well.
#define BUZZER_WARNING_HZ 2800
#define BUZZER_WARNING_ON_MS 250
#define BUZZER_WARNING_OFF_MS 750
// The horn is a steady tone at the pitch the ear picked as the loud one, at half
// duty: it has to carry across a room, and it has to be tellable apart from the
// beep with the eyes on the rover and not on the panel.
#define BUZZER_HORN_HZ 2000
// A sound request that is not refreshed is dropped. The panel repeats it five
// times a second while a button is held, so a lost release cannot leave the horn
// howling.
#define BUZZER_COMMAND_TIMEOUT_MS 400UL

// Status LED ----------------------------------------------------------------
// The blue LED most of these boards carry on D2: it says whether anybody is
// driving this rover, which is the one thing you want to know while standing
// next to it with a gamepad. GPIO2 is a strapping pin, so it is left alone until
// setup() runs; if the LED on a particular board is wired the other way round
// (cathode to the pin), set STATUS_LED_ACTIVE_HIGH to 0 and nothing else changes.
#define PIN_STATUS_LED 2
#define STATUS_LED_ACTIVE_HIGH 1
// Half-periods, so a full blink is twice these: 1 Hz while a panel is connected,
// 4 Hz while the drive is armed.
#define STATUS_LED_SLOW_MS 500UL
#define STATUS_LED_FAST_MS 125UL
// The two "waiting" states blink short pulses inside this cycle: three for "no
// network at all", one for "on the network, no panel".
#define STATUS_LED_IDLE_PERIOD_MS 2000UL

// Peripheral map: the pins below are reserved for the next stages. The sonar
// and the buzzer above already use theirs; the rest is still unconnected.
#define PIN_BUMP_1 36
#define PIN_BUMP_2 39
#define PIN_BUMP_3 35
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
