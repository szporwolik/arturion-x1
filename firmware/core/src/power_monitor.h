#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

#include "battery_watch.h"
#include "blank_window.h"
#include "config.h"
#include "ina219.h"

// Three current monitors and the overload decisions that follow from them.
//
// DRIVE is the two N20 motors, ARM the four manipulator servos, NAVCAM the two
// camera servos. Each one is an independent circuit behind its own INA219, so
// each gets its own thresholds, its own alarm and its own reset. Nothing here
// guesses a safe current: the defaults in config.h are starting points to be
// calibrated on the bench, and a section only reports protection as active when
// its device answers and its threshold is above zero.
class PowerMonitor {
 public:
  enum class Section : uint8_t { Drive = 0, Arm = 1, Navcam = 2, Count = 3 };

  struct Limits {
    uint16_t warnMa = 0;
    uint16_t tripMa = 0;
    uint32_t tripMs = POWER_TRIP_MS;
    uint32_t blankMs = POWER_BLANK_MS;
  };

  struct Alarm {
    bool active = false;
    uint16_t peakMa = 0;
    uint32_t ms = 0;
    char reason[40] = "";
  };

  void begin();

  // Polls whichever device is due. Called from the main loop every iteration.
  void poll(uint32_t nowMs);

  // Called when the drive is armed or a test run starts: the inrush of a motor
  // starting is not an overload, so the detector ignores this window.
  void blank(Section section, uint32_t nowMs);

  Ina219& device(Section section);
  const Ina219& device(Section section) const;
  Limits& limits(Section section);
  const Limits& limits(Section section) const;
  const Alarm& alarm(Section section) const;

  // Feeds the values, evaluates the thresholds and latches alarms. `nowMs` is
  // the same millis() the readings were taken with.
  void evaluate(uint32_t nowMs);

  bool protectionActive(Section section, uint32_t nowMs) const;
  // True while the inrush window still has time left, false for ever after it
  // expires. Exposed so telemetry can say *why* a threshold is not being judged.
  bool blanked(Section section, uint32_t nowMs) const;
  bool driveTripLatched() const { return alarms_[0].active; }

  // The battery verdict rides on the same readings: the worst of the sections that
  // are actually answering. `evaluate()` feeds it, so nothing else has to poll.
  bool batteryLow() const { return battery_.low(); }
  // One soft beep per interval while it stays low; true once, then the buzzer
  // plays it and forgets about it.
  bool takeBatteryChirp(uint32_t nowMs) { return battery_.takeChirp(nowMs); }
  const BatteryWatch& battery() const { return battery_; }

  // The three monitors are not optional: they are the only thing that knows how
  // much current the motors and servos are pulling, so a rover without them has
  // no overload protection at all. `missingMask()` says which ones are absent
  // (bit 0 drive, bit 1 arm, bit 2 navcam); zero means the rover is fit to run.
  uint8_t missingMask() const;
  String missingList() const;

  // Manual resets; false when the section has no device to reset.
  bool resetAlarm(Section section);
  bool resetPeak(Section section);
  bool resetEnergy(Section section);
  void resetAllPeaks();
  void resetAllEnergy();
  void resetAllAlarms();

  static const char* name(Section section);
  static const char* statusText(const Ina219& device, uint32_t nowMs);

  // Section object for the telemetry frame.
  void fillJson(JsonObject root, uint32_t nowMs) const;

 private:
  Ina219 devices_[3];
  Limits limits_[3];
  Alarm alarms_[3];
  uint32_t overSinceMs_[3] = {0, 0, 0};
  // The inrush windows, as state rather than as deadlines: see blank_window.h for
  // why a stored deadline is a fault that only shows up after 24.9 days.
  // `mutable` because asking "is it still running" is also the moment it forgets, and
  // telemetry asks from a const method.
  mutable BlankWindow blanks_[3];
  // The battery verdict, fed from the same readings: the worst rail wins.
  BatteryWatch battery_;
};

// The one instance, defined in main.cpp. WebController gets it by reference;
// the bench console needs it too, because a joint's current is the only honest
// way to find where a servo hits its stop.
extern PowerMonitor g_power;
