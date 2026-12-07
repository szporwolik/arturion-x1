// A host test for the drive failsafe (firmware/core/src/safety.cpp), compiled
// against the real firmware source and a stub Arduino API.
//
// The point of the failsafe is a promise about time: when the control loop is
// held by a socket, the wheels must stop at the command window (300 ms), not
// whenever the loop happens to come back. A test that has to wait 300 ms per case
// would be slow and flaky, so time is simulated: the test calls one pass with
// made-up timestamps and looks at the pins the pass wrote.
//
// What it proves: the rule, the brake levels, that the brake is held on every
// pass, that a fresh command takes it back, and that a disarmed drive is not
// touched. What it cannot prove: that the task really runs while a socket blocks
// - that is the on-board test in docs/review-2026-12-07.md.

#include <cstdio>

#include "Arduino.h"
#include "config.h"
#include "drive.h"
#include "safety.h"

// ------------------------------------------------------------------- Arduino

static unsigned long g_now = 0;
static PinLog g_pins;
StubSerial Serial;

PinLog& pinLog() { return g_pins; }
void pinLogClear() { g_pins.clear(); }
unsigned long millis() { return g_now; }
void setMillis(unsigned long value) { g_now = value; }
void delay(unsigned long ms) { g_now += ms; }

void pinMode(uint8_t, uint8_t) {}

void digitalWrite(uint8_t pin, uint8_t level) {
  if (g_pins.count < static_cast<int>(sizeof(g_pins.writes) / sizeof(g_pins.writes[0]))) {
    g_pins.writes[g_pins.count].pin = pin;
    g_pins.writes[g_pins.count].level = level;
    g_pins.count += 1;
  }
}

int digitalRead(uint8_t) { return LOW; }
bool ledcAttach(uint8_t, uint32_t, uint8_t) { return true; }
bool ledcWrite(uint8_t pin, uint32_t duty) {
  if (pin < 64) g_pins.pwmLedc[pin] = static_cast<int>(duty);
  return true;
}

int xTaskCreatePinnedToCore(void (*)(void*), const char*, uint32_t, void*, int,
                            TaskHandle_t*, int) {
  return 1;   // the task exists; the test drives tick() itself
}
void vTaskDelay(TickType_t) {}

// ----------------------------------------------------------------------- test

static int g_failures = 0;

static void check(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "  ok  " : "FAIL  ", what);
  if (!ok) g_failures += 1;
}

// The last level written to a pin in this pass, or -1 when it was not touched.
static int lastLevel(int pin) {
  for (int i = g_pins.count - 1; i >= 0; --i) {
    if (g_pins.writes[i].pin == pin) return g_pins.writes[i].level;
  }
  return -1;
}

static bool braked() {
  return lastLevel(PIN_AIN1) == HIGH && lastLevel(PIN_AIN2) == HIGH
      && lastLevel(PIN_BIN1) == HIGH && lastLevel(PIN_BIN2) == HIGH
      && g_pins.pwmLedc[PIN_PWMA] == 0 && g_pins.pwmLedc[PIN_PWMB] == 0;
}

int main() {
  DriveWatchdog& dog = driveWatchdog();

  // 1. Nothing armed: the failsafe must not touch the bridge at all.
  pinLogClear();
  setMillis(1000);
  dog.tick(1000);
  check(g_pins.count == 0 && dog.trips() == 0, "disarmed drive is left alone");

  // 2. Armed and being fed: still nothing.
  dog.feed(2000);
  setMillis(2200);
  pinLogClear();
  dog.tick(2200);
  check(g_pins.count == 0, "a fresh command keeps the brake off (200 ms)");

  // 3. The window boundary: exactly 300 ms is not yet expired, 301 is.
  setMillis(2300);
  pinLogClear();
  dog.tick(2300);
  check(g_pins.count == 0, "300 ms exactly is still inside the window");
  setMillis(2301);
  pinLogClear();
  dog.tick(2301);
  check(braked() && dog.tripped(), "301 ms brakes: four inputs high, both PWMs zero");

  // 4. The brake is held, not pulsed once: a loop that is only half blocked could
  //    otherwise sneak a duty out between two passes.
  pinLogClear();
  setMillis(2350);
  dog.tick(2350);
  check(braked(), "the brake is re-written on the next pass");
  check(dog.trips() == 1, "one trip per stall, not one per pass");
  check(dog.lastGapMs() == 301, "the trip reports how late it was (301 ms)");

  // 5. A command that arrives afterwards takes the brake back at once.
  dog.feed(2400);
  check(!dog.tripped(), "a fresh feed clears the trip");
  pinLogClear();
  setMillis(2450);
  dog.tick(2450);
  check(g_pins.count == 0, "no brake once commands are flowing again");

  // 6. Disarming (deadman released, STOP, lost link) stops the watching.
  dog.disarm();
  setMillis(9000);
  pinLogClear();
  dog.tick(9000);
  check(g_pins.count == 0 && !dog.tripped(), "a disarmed drive is not braked");

  // 7. A second stall is counted separately.
  dog.feed(10000);
  setMillis(10500);
  pinLogClear();
  dog.tick(10500);
  check(braked() && dog.trips() == 2, "a second stall trips again");

  // 8. The rule on its own, including the wrap of millis().
  check(!DriveWatchdog::expired(true, 1000, 1300), "expired(): 300 ms is not expired");
  check(DriveWatchdog::expired(true, 1000, 1301), "expired(): 301 ms is");
  check(!DriveWatchdog::expired(false, 0, 100000), "expired(): never when disarmed");
  check(DriveWatchdog::expired(true, 0xFFFFFF00UL, 0x00000100UL),
        "expired(): survives the millis() wrap");

  // 9. The one that was found on 2026-12-07: a loop that comes back a few
  //    milliseconds after the failsafe fires must not be able to put its duty back.
  //    The old code braked the pins and left Drive believing it was still running,
  //    so the next update() wrote its old PWM with the brake already "applied".
  dog.disarm();   // the previous case left the brake held - that is its job
  Drive drive;
  drive.begin();
  drive.setMode(DriveMode::Run);
  drive.setTargets(0.8f, 0.8f);
  for (uint32_t t = 20000; t <= 20600; t += 20) {
    setMillis(t);
    drive.update();
  }
  check(drive.leftRaw() > 100 && drive.rightRaw() > 100,
        "the drive is running before the stall (both sides above 10 %)");

  dog.feed(20600);
  setMillis(20901);
  pinLogClear();
  dog.tick(20901);
  check(dog.tripped() && braked(), "the failsafe brakes at 301 ms");

  // The interrupted loop now does exactly what it used to: update() with its old
  // target still in place.
  setMillis(20921);
  pinLogClear();
  drive.update();
  check(drive.leftRaw() == 0 && drive.rightRaw() == 0,
        "Drive::update() cannot restore a duty while the brake is held");
  check(braked(), "and the pins still carry the short brake");

  // Neither can a mode change or a cut.
  pinLogClear();
  drive.setMode(DriveMode::Run);
  drive.cut();
  check(braked(), "setMode()/cut() stay braked while it is held");

  // Only an accepted command releases it, and then the wheels follow the sticks
  // again.
  dog.feed(21000);
  check(!driveBrakeHeld(), "a fresh command releases the brake");
  setMillis(21020);
  drive.update();
  check(drive.leftRaw() > 0 && drive.rightRaw() > 0,
        "and the drive follows the command again");

  std::printf("\n%s (%d failure%s)\n", g_failures == 0 ? "PASS" : "FAILED", g_failures,
              g_failures == 1 ? "" : "s");
  return g_failures == 0 ? 0 : 1;
}
