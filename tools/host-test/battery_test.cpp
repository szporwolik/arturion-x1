// A host test for the low-battery verdict (firmware/core/src/battery_watch.h).
//
// The rule has three parts and each of them has bitten a rover somewhere: a sag is
// not a flat pack, coming back must be harder than going down, and a reading that
// does not exist is not evidence. Time is simulated here, so the fifteen-second
// chirp cadence can be checked without waiting a minute for it.

#include <cmath>
#include <cstdint>
#include <cstdio>

#include "battery_watch.h"

static int g_failures = 0;

static void check(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "  ok  " : "FAIL  ", what);
  if (!ok) g_failures += 1;
}

int main() {
  BatteryWatch watch;

  // ---------------------------------------------------------------- a healthy rail
  for (uint32_t t = 0; t <= 5000; t += 100) watch.update(t, 4950.0f, true);
  check(!watch.low(), "a healthy 4.95 V rail is not a low battery");
  check(!watch.takeChirp(5000), "and nothing asks for a beep");

  // ------------------------------------------------------------- a sag is not a flat
  // One motor starting pulls the rail down for a few hundred milliseconds.
  watch.update(6000, 4550.0f, true);
  watch.update(6300, 4520.0f, true);
  watch.update(6600, 4950.0f, true);
  check(!watch.low(), "a 600 ms sag does not latch the verdict");

  // ------------------------------------------------------------- a low pack does latch
  watch.update(8000, 4650.0f, true);
  watch.update(9999, 4640.0f, true);
  check(!watch.low(), "just under two seconds is not enough yet");
  watch.update(10001, 4640.0f, true);
  check(watch.low(), "two seconds under the threshold latches it");

  // ...and it is heard at once, not up to fifteen seconds later.
  check(watch.takeChirp(10001), "the first chirp comes with the verdict");
  check(watch.chirps() == 1, "and is counted once");
  check(!watch.takeChirp(12000), "nothing more for the next fifteen seconds");
  check(watch.takeChirp(25001), "then one more, once the interval has passed");
  check(watch.chirps() == 2, "counted again");

  // -------------------------------------------------------------------- hysteresis
  // 4.75 V is above the threshold but under the clear level: the verdict must hold,
  // or a rail sitting on the line flickers between fine and BAT.
  for (uint32_t t = 26000; t <= 40000; t += 500) watch.update(t, 4750.0f, true);
  check(watch.low(), "4.75 V does not clear a low battery");
  check(watch.takeChirp(40001), "the chirp cadence carries on while it is low");

  // Two seconds over the clear level does clear it.
  watch.update(41000, 4850.0f, true);
  watch.update(42999, 4850.0f, true);
  check(watch.low(), "just over the clear level is not enough yet");
  watch.update(43001, 4850.0f, true);
  check(!watch.low(), "two seconds over the clear level clears it");
  check(!watch.takeChirp(60000), "and the chirps stop");
  check(watch.chirps() == 3, "with the count where it was");

  // ------------------------------------------------------ a missing reading is silence
  BatteryWatch quiet;
  quiet.update(0, 4600.0f, true);
  quiet.update(2500, 4600.0f, true);
  check(quiet.low(), "a pack under the threshold is low");
  for (uint32_t t = 3000; t <= 60000; t += 1000) quiet.update(t, 0.0f, false);
  check(quiet.low(), "an INA219 that stopped answering changes nothing");
  quiet.update(61000, 4950.0f, true);
  check(quiet.low(), "one good reading is not the two seconds needed to clear");

  // ------------------------------------------------------------------------ critical
  BatteryWatch dying;
  dying.update(0, 4400.0f, true);
  dying.update(2500, 4400.0f, true);
  check(dying.low() && dying.critical(), "4.40 V is low and critical");
  dying.update(3000, 4600.0f, true);
  check(dying.low() && !dying.critical(), "and stops being critical above 4.50 V");

  std::printf("\n%s (%d failure%s)\n", g_failures == 0 ? "PASS" : "FAILED", g_failures,
              g_failures == 1 ? "" : "s");
  return g_failures == 0 ? 0 : 1;
}
