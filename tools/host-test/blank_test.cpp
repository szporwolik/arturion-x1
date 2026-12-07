// A host test for the inrush window (firmware/core/src/blank_window.h).
//
// The window says "ignore the current for 400 ms after arming, that is a motor
// starting, not an overload". It is also the piece of state that decides whether
// overload detection is running at all, so a window that comes back to life is a
// rover whose protection has silently switched itself off.
//
// The bug this replaces (found 2026-12-07): the deadline stayed in a variable for the
// life of the board, and was compared with a signed difference. Correct for the
// milliseconds after arming, and wrong again 2^31 ms later - about 24.9 days - when
// the difference turns negative once more. A 24-hour test cannot see that; a
// simulated clock can.

#include <cstdint>
#include <cstdio>

#include "blank_window.h"

static int g_failures = 0;

static void check(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "  ok  " : "FAIL  ", what);
  if (!ok) g_failures += 1;
}

// The old test, for the record: a deadline in a variable, compared with a signed
// difference, never cleared.
static bool oldRule(bool everStarted, uint32_t untilMs, uint32_t nowMs) {
  if (!everStarted) return false;
  return static_cast<int32_t>(nowMs - untilMs) < 0;
}

int main() {
  const uint32_t window = 400;
  const uint32_t start = 1000;

  // 1. The window itself.
  BlankWindow blank;
  check(!blank.running(start), "a window that was never started is not running");
  blank.start(start, window);
  check(blank.running(start), "it is running at the instant it starts");
  check(blank.running(start + 1), "and a millisecond later");
  check(blank.running(start + window - 1), "and one millisecond before its end");
  check(!blank.running(start + window), "it ends exactly at its deadline");
  check(!blank.running(start + window + 1), "and stays ended");

  // 2. The 24.9-day bug. The old rule re-arms itself; the state-based one cannot.
  const uint32_t milestone = start + 0x80000000u;   // 2^31 ms after the deadline
  check(oldRule(true, start + window, milestone + window),
        "the old rule says 'still blanked' again 24.9 days later (this is the bug)");
  check(!blank.running(milestone + window),
        "the state-based window is still ended 24.9 days later");

  // 3. Across the millis() wrap, 49.7 days after the start.
  BlankWindow wrapped;
  const uint32_t nearWrap = 0xFFFFFF00u;
  wrapped.start(nearWrap, window);
  check(wrapped.running(nearWrap + 10), "a window that straddles the wrap is running");
  check(!wrapped.running(nearWrap + window), "and ends on time across the wrap");
  check(!wrapped.running(0x00000100u), "and is still over after the counter wrapped");

  // 4. A second window after an expired one starts from scratch.
  BlankWindow again;
  again.start(5000, window);
  check(!again.running(5400), "the first window expired");
  again.start(6000, window);
  check(again.running(6100), "a new window runs again");
  check(!again.running(6400), "and expires on its own deadline");

  // 5. The reported case end to end: the arming at a known point, then a full month
  //    of simulated time. Detection must be possible at every point after 400 ms.
  BlankWindow month;
  month.start(0, window);
  bool everRunning = false;
  for (uint32_t day = 1; day <= 31; day += 1) {
    const uint32_t now = day * 86400000u;
    if (month.running(now)) everRunning = true;
  }
  check(!everRunning, "over a simulated month the window never comes back");

  std::printf("\n%s (%d failure%s)\n", g_failures == 0 ? "PASS" : "FAILED", g_failures,
              g_failures == 1 ? "" : "s");
  return g_failures == 0 ? 0 : 1;
}
