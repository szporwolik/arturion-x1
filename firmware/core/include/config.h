#pragma once

// Identity ------------------------------------------------------------------
// Both boards carry the same number, always: one build, one version, so a board
// left behind on the shelf is visible in the footer instead of hiding.
#define FW_VERSION "0.5.0"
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
// How often the drive watchdog task looks at that window. Ten milliseconds is
// a fifth of the period the drive ramp runs at, so the brake can never be more
// than one ramp step late, and the task costs microseconds per pass.
#define SAFETY_PERIOD_MS 10UL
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
// Per-channel windows. A window is where the joint travels without forcing anything.
// What the arm current says must be read with care: a servo pushing on a stop and a
// servo carrying weight both draw hundreds of milliamps, and a joint held by friction
// draws almost nothing either way. The reference kept below is therefore the pulse that
// the owner confirmed by eye, with the camera (tools/bench/servo-camera-sweep.py) used
// to check that the arm really moved between steps.
//
// Channel 0 (base), measured 2026-12-04 with tools/bench/servo-measure.py: settled
// 16 mA at 1000, 1050, 1100, 1900, 1950 and 2000 us, and still 16 mA while travelling
// 1000 -> 2000 -> 1000 in 10 us steps, so the whole 180 degrees is free. The earlier
// 1050-1500 window came from a sweep taken with a weak servo supply and it cut 18
// degrees off each end. Below ~1000 and above ~2000 us this servo simply stops moving
// (peak 17 mA, no strain), so 180 degrees fits inside 1000-2000 on the base only.
// CALIBRATION OF 2026-12-04 RESTORED 2026-12-05, by the operator's instruction. This
// file held a full night of by-eye calibration - base 600-2400, shoulder and elbow
// 400-2700, both with their inversions - and I replaced three of those values with
// 0.4.12 numbers that had been measured on servos which never positioned at all. The
// diff against the calibration commit is exactly three lines: the base window and the
// two inversion flags. Everything else here was never touched.
// The two flags are now BOTH set: the base was confirmed wrong by sliding its own
// slider (which bypasses the pad), and the shoulder was inverted in the calibration
// and should have kept its flag. Nothing else in this block is a guess.
#define SERVO_WINDOW_0_MIN 600
#define SERVO_WINDOW_0_MAX 2400
// Channel 1 (shoulder), calibrated by eye on 2026-12-04 with the owner watching and
// the console stepping the pulse: true 0 degrees at 400 us, true 180 degrees at 2700.
// Both ends were found by bracketing - 500 was short of zero, 340 overshot it, 380/400
// landed, and 2500 was 20 degrees short of full travel until the firmware ceiling was
// raised. That is 2300 us for 180 degrees, or 12.8 us per degree on this servo, which
// is far wider than the 500-2500 the listing quotes and wider than a 1000 us/180 degree
// servo would allow. The rail drew 11-18 mA at both ends, so neither stop is being
// forced: the pulse window is the servo's usable travel, not a mechanical limit.
// The lower end moved to 300 us on 2026-12-05, measured again with the arm free and
// three seconds to settle per step: 400 -> 13 mA, 360 -> 18, 320 -> 14, 300 -> 15, and
// then 280 -> 624 mA and 260 -> 600 mA, which is the stop.
// THAT READING WAS WRONG, and the owner's eye is what corrected it: below about 340 us
// this servo does not stop at an angle, it keeps turning ("ustaw 180 powoduje ze serwo
// sie kreci w prawo"). A position servo commanded past the end of its feedback pot has
// no error to reach, so the amplifier drives the motor continuously; on this joint it
// shows up as a steady 210-235 mA on the arm rail where a held pose is 17-18 mA, and as
// a horn that never stops. Measured on the free servo, arm rail current after 1.8 s of
// settle: 355 us -> 14 mA, 345 -> 17, 335 -> 18, 325 -> 18, 315 -> bursts of 216-222,
// 305 -> 103, 300 -> 24 with 220 mA bursts. 360 us is the lowest pulse that holds still
// (18-25 mA, no bursts), so 300 was not "the last free pose" - it was the servo already
// running away. The floor is 360 us, which costs about 4.5 degrees of the 180 and is the
// difference between a joint that holds and one that cooks itself.
#define SERVO_WINDOW_1_MIN 360
#define SERVO_WINDOW_1_MAX 2700
// Channel 2 (elbow), calibrated by eye the same way as the shoulder on 2026-12-04 and
// landing on the same numbers: 0 degrees at 400 us, 180 degrees at 2700. That is the
// same servo model and the same batch, so the 2300 us span carries over - only the horn
// could have shifted the zero, and it did not. An earlier attempt to narrow this channel
// to a "free zone" at 1950-2350 came from measuring against servo units that were not
// positioning at all, and it was wrong in both directions.
#define SERVO_WINDOW_2_MIN 400
#define SERVO_WINDOW_2_MAX 2700
// Channel 3 (gripper) is the same 9 g servo as the shoulder, so it starts from the
// shoulder's measured window instead of the untested 1000-2000 default that came with
// the datasheet-shaped guesses: the owner asked to borrow it ("to jest to samo serwo co
// bark, mozemy pozyczyc na poczatek wartosci kalibracji z barku"), 2026-12-05. What the
// jaws themselves allow is a different question - the servo travels, the mechanism does
// not - so this is a starting point to be narrowed against the stops, not a calibration.
#define SERVO_WINDOW_3_MIN 360
#define SERVO_WINDOW_3_MAX 2700
// Channels 4 and 5 (camera pan and tilt) are the same 9 g servos as the shoulder and the
// gripper, and the owner confirmed as much when he plugged them in on 2026-12-05: "serwo
// od kamery podpiete, to takie miniaki jak w robocie". So they start from the same
// borrowed window rather than from the untested 1000-2000 default. What the pan bracket
// and the tilt arm actually allow is a separate question and will be narrowed from the
// angles the operator dictates, exactly like the gripper was.
#define SERVO_WINDOW_4_MIN 360
#define SERVO_WINDOW_4_MAX 2700
#define SERVO_WINDOW_5_MIN 360
#define SERVO_WINDOW_5_MAX 2700
// Per-channel mounting direction, one flag per joint (channel = SERVO_CHANNEL(joint)).
// 1 means the joint turns the other way for a rising pulse, so the normalised value is
// mirrored inside the window before it becomes microseconds. Channel 1 needed this on 2026-12-04 - the owner confirmed that
// 2700 us drove the arm the opposite way from 180 degrees - and it is the right fix
// rather than moving the horn a tooth along the spline, which would shift the zero as
// well. Raw pulse commands (`servo <id> <us>` in the bench console, `servo_us` from the
// panel, the sweeps) are deliberately NOT mirrored: finding the calibration is their
// job. They ARE still bounded by these windows - a pulse outside one is refused and
// nothing moves - so the only way to reach further is to move the window itself with
// `win <id> <minUs> <maxUs>` (RAM only) or by editing the value here.
// Direction of travel, not of the mechanism: the base is mounted the other way
// round, so it is the one channel that has to be mirrored. An earlier calibration
// put this flag on channel 1, believing 1 was the base - which left the base
// unmirrored and inverted the shoulder that the operator actually drives as PWM 1.
// 2026-12-05: the base was set back to 0 for a camera reading of the turret, and the
// owner then reported left and right were the wrong way round with the arm mounted
// ("baza lewo prawo, musimy zrobic invert per default, nie ogarne tego mechanicznie").
// The flag is 1 again: a mirrored pulse is the right fix, because turning the servo or
// its horn round moves the zero with it and costs a re-calibration of the window.
#define SERVO_INVERT_0 1
#define SERVO_INVERT_1 1
#define SERVO_INVERT_2 0
#define SERVO_INVERT_3 0
// Camera pan (joint 4) drives the turret the wrong way round: measured on the
// machine 2026-12-06 by moving pan 45 % -> 55 % and cross-correlating two frames,
// the picture slid right, which means the camera turned *left*. Whoever is at the
// stick wants "right" to look right, and the panel's top-view drawing already
// assumes that, so the mirror belongs here and not in the panel. Operator:
// "pan kamery na panelu lewo/prawo trzeba jeszcze odwrocic".
#define SERVO_INVERT_4 1
#define SERVO_INVERT_5 0
// Which channel is which joint, as the owner sees the machine: watching the arm
// turn left and right, he is certain channel 0 is the base - so this is the one
// reading that matters. The photographs taken during the 2026-12-04 session
// suggested the opposite (channel 1 swinging the whole mast, channel 0 raising the
// arm); that reading is recorded only so nobody re-opens the question, and an
// evening of calibration once went into the base while it was being called the
// shoulder. Everything downstream reads these three names, so changing the
// mapping is one edit followed by a re-calibration of every window.
#define ARM_BASE_CHANNEL SERVO_CHANNEL(0)
#define ARM_SHOULDER_CHANNEL SERVO_CHANNEL(1)
#define ARM_ELBOW_CHANNEL SERVO_CHANNEL(2)
// The two arm servos turn 180 degrees across their own window, and the shoulders of that
// conversion are no longer shared: arm.cpp derives microseconds per degree from each
// channel's window (span / 180), because the shoulder window is 2400 us wide and the
// elbow's 2300 - one constant for both put the shoulder's solved poses up to 60 us
// outside its own travel. The base keeps its own conversion below, since its window is
// 1800 us wide and its angles come from pulseFor-style arithmetic of its own.
// The base is a different animal: its window and its conversion are per joint,
// never a shared assumption. These constants define 0 degrees at 600 us and 180
// at 2400 (600 + 180 * 10), and channel 0 is mirrored by SERVO_INVERT_0, because
// the base is mounted the other way round. The window itself is the by-eye
// calibration of 2026-12-04; the rail stayed around 13 mA across the travel.
#define ARM_BASE_ZERO_US 600.0f
#define ARM_BASE_US_PER_DEG 10.0f
#define ARM_BASE_DIR 1.0f
// Link lengths in millimetres, pivot to pivot. The reference EEZYbotARM MK1 uses 61 and
// 80; ours must be measured with a ruler because print scale and horn offsets are ours,
// not theirs. Until then these are the reference numbers and the reach will be off.
#define ARM_LINK_UPPER_MM 80.0f
#define ARM_LINK_FORE_MM 80.0f
// The four numbers that make the solved angles match the hardware:
//   zero = pulse at which the upper arm points straight forward (shoulder) or the
//          forearm is folded back on the upper arm (elbow)
//   dir  = +1 when more microseconds raise the joint, -1 when they lower it
// Shoulder: the window is 300-2700 us and the measured travel is 400 = arm down,
// 2700 = arm up, so horizontal - the zero of armSolve() - sits at the middle of the
// window, 1500 us, and dir is +1 (more microseconds raise the arm; the camera said
// 400 is lower than 680 before the inversion flag was moved onto this channel).
// Elbow: the zero is the folded end, and the folded end is taken to be the window
// minimum. That is INFERRED, not measured - the elbow was never photographed at both
// ends with the camera aimed at it - so if a solved pose bends the forearm the wrong
// way, this is the one line to change (400 becomes 2700 and ARM_ELBOW_DIR becomes -1).
#define ARM_SHOULDER_ZERO_US 1500.0f
#define ARM_SHOULDER_DIR 1.0f
#define ARM_ELBOW_ZERO_US 400.0f
#define ARM_ELBOW_DIR 1.0f
// The hard window: what `win` / servo_cfg may set a channel window to, and the one
// bound no window can exceed. These servos do not respect the 500-2500 us that the
// listing quotes: on channel 1 the true zero sits at 400 us (owner's eye, bracketed
// down from 500 in 20 us steps) and at 2500 us the arm is still 20 degrees short of the
// other end, with only 62-126 mA on the rail - so it is not against a stop, it simply
// needs a wider pulse. The floor was already found to be artificially high at 500 and
// then 400; the ceiling was too. Both ends of this window are now wide enough to find a
// joint's real stops, and the per-channel windows above are what keeps normal operation
// off them - a pulse outside a channel's window is refused rather than clamped, so
// nothing moves until the window itself is changed.
#define SERVO_HARD_MIN_US 200
#define SERVO_HARD_MAX_US 2700
// A pulse write is a step: the joint is told to be somewhere else in one frame and
// pulls whatever current closing that error needs. Two joints stepping together is
// what lifts the ARM rail towards its trip, so every channel is walked to its
// target at this rate instead. Normalized units per second, and the budget is per
// channel - two joints may travel at the full rate at the same time, they do not
// take turns. 2.0/s is a full 1000-2000 us sweep in half a second, near what these
// servos can do unloaded, so the ramp stays out of the way of the operator.
#define SERVO_SLEW_PER_SEC 2.0f
// The arm is powered only while a button is held. The panel repeats its servo frames at
// about 25 Hz while the operator holds; this is how long a channel may go unrefreshed
// before its pulse is taken away and the joint goes slack.
#define SERVO_HOLD_TIMEOUT_MS 400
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
// The strain alarm: three rising notes when the arm's own current says it is
// fighting something. The owner asked for "some sound" above an amp so a collision
// is something he hears while watching the arm instead of reading a number, and it
// has to be tellable apart from both the warning beep (one pitch, quarter duty,
// slow) and the horn (one pitch, half duty, steady). This one is a shape: 1.2 kHz,
// 1.6 kHz, 2 kHz, 90 ms each with 70 ms between them, then 900 ms of quiet before
// it repeats. Half duty, like the horn, because it is an alarm and not a reminder.
#define BUZZER_STRAIN_HZ_LOW 1200
#define BUZZER_STRAIN_HZ_MID 1600
#define BUZZER_STRAIN_HZ_HIGH 2000
#define BUZZER_STRAIN_ON_MS 90
#define BUZZER_STRAIN_GAP_MS 70
#define BUZZER_STRAIN_PAUSE_MS 900
// The current that counts as a collision, and the hysteresis around it: one amp for
// 300 ms is not a servo settling, and dropping back under 700 mA is not the same
// event ending and starting again. The arm rail feeds six servos, so a single joint
// fighting a stop shows up here as the whole rail rising.
#define ARM_STRAIN_MA 1000.0f
#define ARM_STRAIN_CONFIRM_MS 300UL
#define ARM_STRAIN_RELEASE_MA 700.0f

// Low battery ---------------------------------------------------------------
// The pack feeds the ESP32 through its own converter and the three rails through
// the step-downs, so what these thresholds watch is the worst of the three INA219
// readings: whichever rail is sagging first is the one telling the truth.
//
// 4.70 V is a guess with a reason, not a measured discharge curve: the bench runs
// on 2026-12-04 measured the drive rail at 4.94 V idle and 4.86-4.90 V at full
// duty, so 4.70 V is the first level that a healthy pack never reaches and a
// struggling one does. Clearing at 4.80 V keeps a rail sitting on the line from
// flickering, 2 s of confirmation keeps motor inrush out of it, and 4.50 V is the
// point where the panel stops being polite about it.
#define LOW_BATTERY_MV 4700
#define LOW_BATTERY_CLEAR_MV 4800
#define LOW_BATTERY_CRITICAL_MV 4500
#define LOW_BATTERY_CONFIRM_MS 2000UL
// One soft chirp every fifteen seconds while it stays low: often enough to notice,
// rare enough to live with for the rest of a mission.
#define LOW_BATTERY_CHIRP_MS 15000UL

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

// PCA9685 channels, 50 Hz. The six joints moved from 0-5 to 8-13 on 2026-12-05 -
// "baza pwm 0 bedzie teraz pwm 8 i wszystkie kolejne beda tak samo przesuniete,
// kolejnosci nie zmieniamy" - because the servo leads now land on the second half of
// the header. The order is unchanged, so nothing above this line had to change: every
// joint is still referred to by its index (0 base, 1 shoulder, 2 elbow, 3 gripper,
// 4 camera pan, 5 camera tilt) and SERVO_CHANNEL() is the one place that index becomes
// a channel. Windows and inversion flags above are per joint for the same reason; a
// channel number only exists at the chip.
#define SERVO_COUNT 6
#define SERVO_FIRST_CHANNEL 8
#define SERVO_CHANNEL(joint) (SERVO_FIRST_CHANNEL + (joint))
#define SERVO_LAST_CHANNEL (SERVO_FIRST_CHANNEL + SERVO_COUNT - 1)
// Channels 0-7 carry the eight ULN2803A lighting channels, one per light, and 14-15
// stay spare. The PCA9685 only ever drives a ULN input (its own output sinks ~25 mA,
// which is nowhere near a lamp), so these are on/off logic signals with the LED current
// flowing through the Darlington and its series resistor. The plan and the resistor
// arithmetic are in the README's channel map; nothing on 0-7 is written until the
// lights exist, because a channel number here that no code uses is a promise the
// firmware cannot keep.
#define LIGHT_COUNT 8
#define LIGHT_FIRST_CHANNEL 0
#define LIGHT_CHANNEL(light) (LIGHT_FIRST_CHANNEL + (light))

// The four driving lamps, as the owner wired them on 2026-12-06: "pwm 1 i pwm 3 do
// swiatla pozycyjne ... pwm 2 to maja byc swiatla stop ... pwm 4 to maja byc
// reflektory". These are PCA9685 channel numbers, not indices into the list above:
// PWM0 is the beacon, and the two modules never share a channel.
#define LIGHT_POSITION_A_CHANNEL 1
#define LIGHT_POSITION_B_CHANNEL 3
#define LIGHT_STOP_CHANNEL 2
#define LIGHT_HEAD_CHANNEL 4
// A Darlington input is on when the line is high, which is what the ULN2803A wants -
// the same measured sense as the beacon's own flag, and here for the same reason: if
// a lamp ever ends up wired the other way round, one number flips it instead of the
// wiring.
#define LIGHT_ACTIVE_LOW 0
// The stop lamp follows the wheels, and "moving" is the drive's own duty: below this
// the wheels are not turning and the lamp is lit. Above it they are, and it is dark.
#define LIGHT_MOVING_DUTY 0.02f
// How often the four lamp channels are read back and put back if the chip has lost
// them. A PCA9685 that browns out comes back with every output off; the beacon
// survives that only because it rewrites its own channel while it blinks. Once a
// second is fast enough that nobody sees a lamp drop, and cheap: four bus reads.
#define LIGHT_REFRESH_MS 250UL
// A wiring check blinks one channel at a time so a lamp can be matched to a channel
// by eye. Four lamps on four channels is exactly the case where "it does not light"
// is ambiguous, and a blinking lamp answers it from across the room.
#define LIGHT_CHECK_MS 30000UL
#define LIGHT_CHECK_BLINK_MS 250UL

// The yellow beacon on the roof. One ULN2803A input, driven from its PCA channel,
// lit while any joint is being driven - the visible twin of the warning beep, on
// the same rhythm, so a glance from across the yard says "the arm is live" without
// listening for the sound. Operator, 2026-12-06: "uln1 chcemy migac jak beep
// aktywnych servo, to bedzie nasz zolty kogut". An index here, not a channel: moving
// the beacon to another ULN input is this one number.
// Which ULN input and which PCA channel: the owner traced the yellow lamp to ULN
// input 1B, which is PWM0 on the PCA board - "1b pwm0" - so the beacon is channel
// 0, not 1. LIGHT_CHANNEL(0) is that channel; one number moves it again.
#define LIGHT_BEACON 0
#define LIGHT_BEACON_CHANNEL LIGHT_CHANNEL(LIGHT_BEACON)
// While a joint is being driven the lamp blinks fast, the way a beacon on a works
// vehicle does: 120 ms on, 130 ms off, about four flashes a second. It used to
// share the warning beep's slow 250/750 rhythm, and the owner asked for the faster
// one - "jak chce zeby czesciej migalo ... jak lb/rb jest wcisniety serwa aktywne". 
// The beep keeps its own timing: the lamp says "working", the tone says "you are
// holding the engines", and they no longer have to speak at the same speed.
#define BEACON_ON_MS 120
#define BEACON_OFF_MS 130
// With nothing being driven the lamp is not dark, it is a heartbeat: one short
// flash every five seconds says "the software is running" without the noise of
// the beep. Operator, 2026-12-06: "jak serwa nieaktywne ale soft dziala, mig raz
// na 5 sekund, a jak serwa LB lub RB aktywne to w syncu z sygnalem dzwiekowym".
// Two seconds, not five: the owner asked for it to be noticeable while the rover
// stands still - "do konca na postoju dioda by mogla czesciej migac, co 2 sekundy".
#define BEACON_IDLE_PERIOD_MS 2000
// 200 ms, not 80: a flash short enough to miss is not a heartbeat, and this one has
// to be caught by a glance across the yard, not by watching for it.
#define BEACON_IDLE_ON_MS 200
// A Darlington input is on when the line is high, which is what the ULN2803A wants.
// If a lamp ever ends up wired the other way round (lit when the channel is low),
// this one number flips the meaning instead of the wiring.
// The lamp: +5 V -> resistor -> LED -> ULN output 1C, whose input 1B is PWM0. A
// Darlington conducts when its input is high, so the lamp is lit when the channel
// is high - the normal, active-high sense. Measured rather than reasoned: with the
// previous build (which thought otherwise) the chip sat on its full-ON bit and the
// lamp stayed lit, so full ON is lit and this flag belongs at 0. The reason an
// untouched channel looks lit at all is the chip's own quirk: OFF count 0 means
// "never switch off", so an unwritten channel sits on for the whole period.
#define BEACON_ACTIVE_LOW 0
