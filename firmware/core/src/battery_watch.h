#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

#include "config.h"

// Watches the 5 V rail and decides when the battery pack is in trouble.
//
// Three things matter here, and each of them is a lesson from this rover:
//
//  - A sag is not a flat battery. A motor starting pulls the rail down for tens of
//    milliseconds, so a reading has to stay bad for LOW_BATTERY_CONFIRM_MS before
//    the verdict changes, exactly like the overload alarms next door.
//  - Coming back is easier than going down. Clearing needs a higher voltage
//    (LOW_BATTERY_CLEAR_MV), so a rail hovering on the threshold does not flicker
//    between "fine" and "BAT" on every telemetry frame.
//  - A missing reading changes nothing. An INA219 that stopped answering is not
//    evidence about the battery, and a warning that appears because a sensor died
//    teaches the operator to ignore warnings.
//
// It also owns the chirp cadence: while the battery stays low it asks for one soft
// beep every LOW_BATTERY_CHIRP_MS, and the buzzer plays a two-note shape rather
// than a pitch, so it cannot be confused with the horn or the warning beep.
//
// Nothing here blocks and nothing allocates: it is a few timestamps.
class BatteryWatch {
 public:
  // The voltage actually seen, and whether it means anything.
  void update(uint32_t nowMs, float mv, bool valid) {
    if (!valid || isnan(mv)) return;   // silence is not evidence
    mv_ = mv;
    critical_ = low_ && mv < LOW_BATTERY_CRITICAL_MV;

    if (low_) {
      if (mv >= LOW_BATTERY_CLEAR_MV) {
        // The flag and the timestamp are two separate things on purpose: millis()
        // really can be 0 (a test, or a board that booted within a millisecond), so
        // "since == 0" would mean "not started yet" and lose the first second of
        // every measurement. That exact confusion is the trap blank_window.h exists
        // for, in its other form.
        if (!above_) {
          above_ = true;
          aboveSinceMs_ = nowMs;
        }
        if (nowMs - aboveSinceMs_ >= LOW_BATTERY_CONFIRM_MS) {
          low_ = false;
          critical_ = false;
          above_ = false;
          chirpDueMs_ = 0;
        }
      } else {
        above_ = false;
      }
      return;
    }

    if (mv < LOW_BATTERY_MV) {
      if (!below_) {
        below_ = true;
        belowSinceMs_ = nowMs;
      }
      if (nowMs - belowSinceMs_ >= LOW_BATTERY_CONFIRM_MS) {
        low_ = true;
        critical_ = mv < LOW_BATTERY_CRITICAL_MV;
        lowSinceMs_ = nowMs;
        below_ = false;
        chirpDueMs_ = nowMs;   // heard when it happens, not fifteen seconds later
      }
    } else {
      below_ = false;
    }
  }

  bool low() const { return low_; }
  bool critical() const { return critical_; }
  float mv() const { return mv_; }
  uint32_t sinceLowMs() const { return lowSinceMs_; }
  uint16_t chirps() const { return chirps_; }

  // True once per interval while the battery is low: the caller plays one beep and
  // forgets about it.
  bool takeChirp(uint32_t nowMs) {
    if (!low_ || chirpDueMs_ == 0) return false;
    // The deadline is never more than one interval old while the loop keeps asking,
    // so the signed difference here cannot read a spent deadline as "in the future".
    if (static_cast<int32_t>(nowMs - chirpDueMs_) < 0) return false;
    chirpDueMs_ = nowMs + LOW_BATTERY_CHIRP_MS;
    chirps_ += 1;
    return true;
  }

  void fillJson(JsonObject out, uint32_t nowMs) const {
    out["low"] = low_;
    out["critical"] = critical_;
    if (isnan(mv_)) out["mv"] = nullptr;
    else out["mv"] = lroundf(mv_);
    out["warnMv"] = LOW_BATTERY_MV;
    out["clearMv"] = LOW_BATTERY_CLEAR_MV;
    out["chirpMs"] = static_cast<uint32_t>(LOW_BATTERY_CHIRP_MS);
    out["sinceMs"] = low_ ? static_cast<uint32_t>(nowMs - lowSinceMs_) : 0;
    out["chirps"] = chirps_;
  }

 private:
  bool low_ = false;
  bool critical_ = false;
  bool below_ = false;          // "the timer below is running", not "since != 0"
  bool above_ = false;
  float mv_ = NAN;
  uint32_t belowSinceMs_ = 0;   // when the rail first went under the threshold
  uint32_t aboveSinceMs_ = 0;   // when it first came back over the clear level
  uint32_t lowSinceMs_ = 0;
  uint32_t chirpDueMs_ = 0;     // 0 = no beep outstanding
  uint16_t chirps_ = 0;
};
