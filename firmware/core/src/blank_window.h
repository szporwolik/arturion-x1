#pragma once

#include <cstdint>

// A window during which something is deliberately ignored - on this rover, the
// inrush of a motor starting, which is not an overload.
//
// It is a piece of state, not a deadline kept in a variable. That distinction is the
// whole file: comparing a *stored* deadline with a signed difference is correct only
// while the two are close together. A deadline left in memory is read again and again
// for the life of the board, and once `nowMs - untilMs` passes 2^31 ms - about
// 24.855 days - the difference becomes negative again and the window silently comes
// back. On this rover that would mean "overload detection is off for ever", which is
// exactly the kind of fault a 24-hour test cannot see.
//
// So the window clears itself the moment it expires, and there is no deadline left to
// be misread.
struct BlankWindow {
  uint32_t untilMs = 0;
  bool active = false;

  void start(uint32_t nowMs, uint32_t durationMs) {
    untilMs = nowMs + durationMs;
    active = true;
  }

  // True while the window still has time left, and false for ever after it expires.
  bool running(uint32_t nowMs) {
    if (!active) return false;
    // Inside the window the signed difference is the right test: the window is
    // milliseconds long, so a wrapped value cannot be mistaken for "inside".
    if (static_cast<int32_t>(nowMs - untilMs) < 0) return true;
    active = false;
    return false;
  }
};
