#include <Arduino.h>
#include <LittleFS.h>

#include "config.h"
#include "beacon.h"
#include "buzzer.h"
#include "console.h"
#include "drive.h"
#include "environment_sensor.h"
#include "i2c_bus.h"
#include "lights.h"
#include "pca9685.h"
#include "net_wifi.h"
#include "ota.h"
#include "power_monitor.h"
#include "range_sensor.h"
#include "safety.h"
#include "status_led.h"
#include "web.h"

// Outside the anonymous namespace on purpose: power_monitor.h and range_sensor.h
// declare them, so the bench console can read the arm current while a servo is being
// moved and can ask the rangefinder whether its wire does anything at all.
PowerMonitor g_power;
RangeMonitor g_range;

namespace {

Drive g_drive;
Buzzer g_buzzer;
StatusLed g_led;
EnvironmentSensor g_env;
WebController g_web(g_drive, g_power, g_range, g_buzzer, g_env);
uint32_t g_lastStatMs = 0;
// Set once the ready chime has been played, so the loop announces the network
// exactly once per boot.
bool g_readyChimed = false;
uint32_t g_lastWifiMs = 0;

// The arm rail feeds six servos, so one joint fighting a stop shows up as the whole
// rail rising - there is no per-servo sensing to ask. Over an amp for 300 ms is a
// collision; under 700 mA ends it. A reading that is missing or stale never raises
// the alarm: a monitor that is offline is already said out loud by CHECK ENGINE, and
// inventing a collision from no data would be worse than silence.
uint32_t g_strainSinceMs = 0;
bool g_strain = false;

bool armStraining(uint32_t now) {
  const Ina219& arm = g_power.device(PowerMonitor::Section::Arm);
  if (!arm.valid()) {
    g_strainSinceMs = 0;
    g_strain = false;
    return false;
  }
  const float ma = arm.currentMa();
  if (!g_strain) {
    if (ma < ARM_STRAIN_MA) {
      g_strainSinceMs = 0;
      return false;
    }
    if (g_strainSinceMs == 0) {
      g_strainSinceMs = now == 0 ? 1 : now;
      return false;
    }
    if (now - g_strainSinceMs < ARM_STRAIN_CONFIRM_MS) return false;
    g_strain = true;
    Serial.printf("[buzzer] arm %.0f mA for %lu ms - strain alarm\n", ma,
                  static_cast<unsigned long>(now - g_strainSinceMs));
    return true;
  }
  if (ma < ARM_STRAIN_RELEASE_MA) {
    g_strain = false;
    g_strainSinceMs = 0;
    Serial.printf("[buzzer] arm back to %.0f mA - strain cleared\n", ma);
  }
  return g_strain;
}

void mountFilesystem() {
  // The custom partition table names the data partition "littlefs", so the
  // label has to be passed explicitly; "spiffs" stays as a fallback.
  bool mounted = LittleFS.begin(true, "/littlefs", 10, "littlefs");
  if (!mounted) mounted = LittleFS.begin(true);
  if (mounted) {
    Serial.printf("[fs] littlefs ok: %u of %u bytes used\n",
                  static_cast<unsigned>(LittleFS.usedBytes()),
                  static_cast<unsigned>(LittleFS.totalBytes()));
  } else {
    Serial.println("[fs] littlefs mount FAILED - panel will not load");
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(200);
  // Why the last boot ended matters after a power blip: a brownout looks
  // different from a panic or a watchdog reset in this line.
  Serial.printf("\n[boot] %s firmware %s (reset: %s)\n", HOSTNAME, FW_VERSION,
                resetReasonName());

  g_drive.begin();
  // The failsafe lives outside the loop on purpose: a socket can hold the loop
  // for seconds, and the command window must not depend on the network.
  driveWatchdog().begin();
  g_buzzer.begin();
  // "I am alive": two notes right after the buzzer exists, so the board announces
  // itself before the radio even tries. The ready chime comes from the loop, when the
  // network is really up.
  g_buzzer.jingle(false);
  g_range.begin();
  g_led.begin(PIN_STATUS_LED);
  mountFilesystem();

  // The bus comes up before anything that could want it, and says out loud what
  // it found: a module missing from this list is exactly what a dead power
  // section or a wrong solder-jumper address will look like later.
  i2cBus().begin();
  uint8_t devices[I2cBus::kMaxDevices];
  const uint8_t count = i2cBus().scan(devices, I2cBus::kMaxDevices);
  Serial.printf("[i2c] sda=%u scl=%u %u Hz, %u device(s):%s\n", PIN_I2C_SDA,
                PIN_I2C_SCL, I2C_CLOCK_HZ, count, i2cBus().describe().c_str());
  g_power.begin();
  Serial.printf("[ina219] drive=0x%02X arm=0x%02X navcam=0x%02X, shunt=%u mOhm\n",
                INA219_ADDR_DRIVE, INA219_ADDR_ARM, INA219_ADDR_NAVCAM,
                INA219_SHUNT_MILLI_OHM);
  if (g_power.missingMask() != 0) {
    // The three monitors are the only overload protection there is: a rover
    // without them is reported as unfit instead of being driven blind.
    Serial.printf("[ina219] MISSING %s - panel will show CHECK ENGINE, drive refused\n",
                  g_power.missingList().c_str());
  }
  // Optional sensors are looked for once, here: what is not on the bus at boot
  // is simply not reported, and the panel keeps its card out of the way.
  g_env.begin();
  // Same rule for the servo driver: found means the four arm joints and the two
  // camera axes can be commanded, missing means a servo command is refused
  // instead of being swallowed.
  pca9685().begin();
  // After the chip, not before: an unwritten PCA9685 channel sits at count zero,
  // which the chip reads as "never switch off", so a beacon started earlier would
  // leave the lamp glowing until the first pass of the loop.
  beacon().begin();
  // The two position lamps are lit here and stay lit for as long as the firmware
  // runs; the stop lamp starts lit because the rover is standing, and the
  // headlights start dark until somebody switches them on.
  lamps().begin();

  const bool station = wifiBegin(Serial);
  if (!station) {
    Serial.println("[wifi] no link yet - the rover keeps scanning for a known network");
  }

  // The cable is the bench: this line makes servo work possible even when the
  // radio is dead, which is exactly when somebody is holding a screwdriver.
  consoleBegin();

  g_web.begin();
  // Every output came up off, which is the rule that keeps the arm from jumping at
  // power-on. The camera head is the one exception the owner asked for - "po restarcie
  // chcemy byc na 90 na obu" - so pan and tilt are parked in the middle of their
  // windows instead of being left slack. There is nothing to jump: a bare gimbal with
  // no load on it, and it means the rover always powers up looking forward. The four
  // arm joints still stay off until somebody commands them.
  Serial.printf("[pca] camera head centred: %s\n",
                g_web.centreCameraAtBoot() ? "pan and tilt at 50 %" : "no driver");
  otaBegin(g_drive, Serial);

  if (station) {
    Serial.printf("[web] mission control: http://%s/  (or http://%s.local/)\n",
                  wifiStatus().ip.toString().c_str(), HOSTNAME);
  } else {
    Serial.println("[web] mission control: waiting for a network (see kSsidCandidates)");
  }
}

void loop() {
  const uint32_t now = millis();
  // "I am ready", once, the first time the radio is really on a network: the boot
  // chime in setup says the board is running, this one says a panel can connect. It
  // blocks for a third of a second, which is deliberate and happens once, before any
  // panel exists to be kept waiting.
  if (!g_readyChimed && wifiStatus().connected) {
    g_readyChimed = true;
    g_buzzer.jingle(true);
  }
  g_power.poll(now);
  // The sonar poll is a state machine over an interrupt, never a wait: the
  // drive loop below keeps its 50 Hz whether an echo comes back or not.
  g_range.poll(now);
  // Temperature and humidity come from a sensor that may not be plugged in at
  // all: absent means this does nothing.
  g_env.poll(now);
  // The buzzer pattern is a timestamp and two durations: no delay, no matter
  // which state it is in.
  g_buzzer.requestStrain(armStraining(now), now);
  // The pack's own verdict, asked once per loop pass and answered rarely: one soft
  // two-note chirp every fifteen seconds while the rail stays low.
  if (g_power.takeBatteryChirp(now)) g_buzzer.requestBattery();
  g_buzzer.loop(now);
  g_web.loop();
  // The yellow beacon blinks while any joint is being driven - the same
  // condition and the same rhythm as the warning beep.
  // Two sources, one question: a joint being driven, or LB/RB being held on the
  // pad. The second one is what the operator sees as "the servos are live": the
  // panel only sends servo frames when the stick moves, so without it the lamp
  // fell back to its slow heartbeat the moment the stick stopped.
  beacon().loop(now, g_web.servosActive() || g_buzzer.warningRequested());
  // The stop lamp follows the wheels: dark while either side is turning, lit the
  // moment they stop. Read from the drive's own duty, so the lamp cannot disagree
  // with the motors.
  lamps().loop(now,
               std::fabs(g_drive.leftDuty()) > LIGHT_MOVING_DUTY ||
                   std::fabs(g_drive.rightDuty()) > LIGHT_MOVING_DUTY);
  // Nothing but a keystroke over the cable: it never waits, so the control loop
  // keeps its timing whether anybody is typing or not.
  consoleLoop();
  // The one light on the board: knows whether the rover has a network, whether a
  // panel is listening and whether the drive is armed. A timestamp compare, no
  // waiting.
  g_led.update(now, wifiStatus().connected, g_web.panelConnected(), g_web.armed());
  otaLoop();

  if (now - g_lastWifiMs >= 1000UL) {
    g_lastWifiMs = now;
    wifiMaintain(Serial);
    wifiIdleRejoin(Serial, g_web.lastInboundMs());
  }
  if (now - g_lastStatMs >= 10000UL) {
    g_lastStatMs = now;
    g_web.logSummary(Serial);
  }
}
