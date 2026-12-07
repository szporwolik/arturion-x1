// A host test for the camera's frame-grab watchdog rule
// (firmware/navcam/src/grab_watch.h).
//
// The rule decides when a grab that has not returned should cost the board a
// reboot, so getting it wrong in either direction matters: too eager and a healthy
// camera restarts, too shy and a wedged driver holds the sensor for ever.
//
// The old code encoded "a grab is in flight" by forcing the low bit of millis():
// `g_grabSince = millis() | 1`. For an even millisecond that pointed one millisecond
// into the future, and a watchdog reading it in that same millisecond computed an age
// of about 4.29e9 ms - which is over any timeout. That arithmetic is reproduced here
// so the case cannot quietly come back.

#include <cstdint>
#include <cstdio>

#include "grab_watch.h"

static int g_failures = 0;

static void check(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "  ok  " : "FAIL  ", what);
  if (!ok) g_failures += 1;
}

// The rule as it was written before 2026-12-07, for the record.
static uint32_t oldAge(uint32_t nowMs, uint32_t sinceMsStored) {
  return nowMs - sinceMsStored;
}

int main() {
  const uint32_t limit = 3000;

  // 1. Nothing in flight: never stuck, whatever the timestamp says.
  check(!grabLooksStuck(false, 0, 999999, limit), "an idle camera is never stuck");
  check(!grabLooksStuck(false, 1234, 5000, limit), "an idle camera with an old stamp is not stuck");

  // 2. The bug: `millis() | 1` at an even millisecond stamps one millisecond ahead.
  const uint32_t now = 1000;
  const uint32_t futureStamp = now | 1;          // what the old code stored
  const uint32_t oldResult = oldAge(now, futureStamp);
  std::printf("       old encoding: now=%u, stored=%u -> age %u ms\n", now, futureStamp,
              oldResult);
  check(oldResult > limit, "the old `| 1` stamp really did look stuck (this is the bug)");
  check(!grabLooksStuck(true, now, now, limit),
        "a grab that has just started is not stuck (0 ms old)");
  // A stamp a millisecond ahead of the reader must not wrap into a huge age either.
  check(!grabLooksStuck(true, now + 1, now, limit),
        "a stamp slightly ahead reads as 'not stuck', not as 49 days");

  // 3. The timeout itself, on both sides of the edge.
  check(!grabLooksStuck(true, 0, limit, limit), "exactly at the limit is not yet stuck");
  check(grabLooksStuck(true, 0, limit + 1, limit), "one millisecond past it is");
  check(grabLooksStuck(true, 5000, 5000 + limit + 250, limit),
        "a real wedge is reported (3250 ms in flight)");

  // 4. Across the millis() wrap.
  check(!grabLooksStuck(true, 0xFFFFFF00UL, 0x00000100UL, limit),
        "wrap: 256 ms in flight is not stuck");
  check(grabLooksStuck(true, 0xFFFFF000UL, 0x00001000UL, limit),
        "wrap: 8192 ms in flight is stuck");
  check(!grabLooksStuck(true, 0xFFFFFFFEUL, 0x00000002UL, limit),
        "wrap: 4 ms in flight is not stuck");

  // 5. A grab that finished while the watchdog was waking up: the caller re-checks
  //    the flag itself, and the rule must not have decided anything on its own.
  check(!grabLooksStuck(false, 100, 9000, limit), "a finished grab is not stuck");

  std::printf("\n%s (%d failure%s)\n", g_failures == 0 ? "PASS" : "FAILED", g_failures,
              g_failures == 1 ? "" : "s");
  return g_failures == 0 ? 0 : 1;
}
