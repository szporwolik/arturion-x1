#pragma once

#include <cstdint>

// The frame-grab watchdog's rule, in one place so it can be tested on a host
// (tools/host-test/grab_test.cpp). It answers one question: has this grab been in
// flight for longer than the limit?
//
// Two things are easy to get wrong here, and both were (2026-12-07):
//
//  - a timestamp is not a flag. The old code stored "in flight" by forcing the low
//    bit of millis() to 1, which for an even millisecond moved the start one
//    millisecond into the future; a watchdog reading it in that same millisecond
//    computed an age of ~4.29e9 ms and restarted a perfectly healthy camera. The
//    flag is separate now, and the timestamp is the real one.
//  - unsigned subtraction across the millis() wrap is correct, but only if the
//    result is read as a signed difference: now - since with a wrapped counter is a
//    huge unsigned number, and huge is not "stuck".
inline bool grabLooksStuck(bool active, uint32_t sinceMs, uint32_t nowMs, uint32_t limitMs) {
  if (!active) return false;
  return static_cast<int32_t>(nowMs - sinceMs) > static_cast<int32_t>(limitMs);
}
