#pragma once

#include "config.h"

#include <Arduino.h>
#include <ArduinoJson.h>

// HC-SR04 ultrasonic rangefinder.
//
// One echo line, measured by interrupt: the trigger pulse is 10 us of blocking
// (unavoidable, it is shorter than a loop iteration), and everything after it is
// a state machine driven by the main loop, so the drive, the failsafe, the
// WebSocket and the three INA219 never wait for a sound to come back.
enum class RangeStatus : uint8_t { Offline, Stale, Valid, Timeout, OutOfRange };

class RangeSensor {
 public:
  void begin(uint8_t trigPin, uint8_t echoPin, const char* name, uint8_t isrSlot);

  // Called from the main loop. `allowTrigger` is false while another sensor is
  // mid-measurement, which is what keeps two HC-SR04s from hearing each other.
  void poll(uint32_t nowMs, bool allowTrigger);

  bool busy() const { return state_ != State::Idle; }
  const char* name() const { return name_; }

  RangeStatus status(uint32_t nowMs) const;
  const char* statusText(uint32_t nowMs) const;

  // Median of the last valid measurements, NAN when there is none yet.
  float distanceCm() const { return medianCm_; }
  float rawCm() const { return rawCm_; }
  uint32_t lastValidMs() const { return lastValidMs_; }
  uint32_t ageMs(uint32_t nowMs) const;
  uint8_t medianCount() const { return medianCount_; }

  uint16_t okCount() const { return okCount_; }
  uint16_t timeoutCount() const { return timeoutCount_; }
  uint16_t rangeCount() const { return rangeCount_; }
  uint16_t retryCount() const { return retryCount_; }

  // The measurement as the panel sees it: distance and status, and a plain-word
  // verdict for the card's label. Nothing here decides anything about the drive.
  void fillJson(JsonObject out, uint32_t nowMs) const;
  // A bench self-test for a silent sensor: trigger read-back, echo edge count since
  // boot, and one blocking pulseIn(). Only ever called from an explicit command.
  void selftest(JsonObject out, uint32_t nowMs) const;

 private:
  enum class State : uint8_t { Idle, WaitRise, WaitFall };

  void startMeasurement(uint32_t nowMs);
  void finish(float cm, uint32_t nowMs);
  void reject(uint32_t nowMs, bool timeout);
  void pushMedian(float cm);

  uint8_t trigPin_ = 0;
  uint8_t echoPin_ = 0;
  uint8_t isrSlot_ = 0;
  const char* name_ = "";

  State state_ = State::Idle;
  uint32_t startedMs_ = 0;
  uint32_t lastTriggerMs_ = 0;

  float medianCm_ = NAN;
  float rawCm_ = NAN;
  float window_[SONAR_MEDIAN_N] = {0};  uint8_t windowCount_ = 0;
  uint8_t windowNext_ = 0;
  uint8_t medianCount_ = 0;
  uint32_t lastValidMs_ = 0;
  bool everValid_ = false;

  uint16_t okCount_ = 0;
  uint16_t timeoutCount_ = 0;
  uint16_t rangeCount_ = 0;
  // A ping that never came back is retried inside the same slot: the operator
  // sees this rover miss roughly every second ping on the bench (467 timeouts
  // against 402 readings in 104 s), and a silent slot costs the median a sample
  // it does not need to lose. A retry after the 30 ms window is acoustically
  // safe - the furthest echo of 400 cm arrives in 23 ms.
  uint8_t retries_ = 0;
  uint16_t retryCount_ = 0;
};

// One or more sensors, measured one at a time.
//
// A second HC-SR04 is added to config.h and shows up here with no other change:
// the monitor only ever lets one transducer ping, and leaves a quiet gap after
// each measurement so the next one cannot hear the previous echo.
class RangeMonitor {
 public:
  void begin();
  void poll(uint32_t nowMs);

  uint8_t count() const { return count_; }
  RangeSensor& sensor(uint8_t index) { return sensors_[index]; }
  const RangeSensor& sensor(uint8_t index) const { return sensors_[index]; }

  // The sensor the rover drives by: the first one configured.
  RangeSensor& front() { return sensors_[0]; }

 private:
  RangeSensor sensors_[SONAR_COUNT];
  uint8_t count_ = 0;
  uint32_t lastDoneMs_ = 0;
};

// The rover's own monitor, defined in main.cpp: the console and the web controller
// both read it, so the numbers on the cable and over the air cannot disagree.
extern RangeMonitor g_range;
