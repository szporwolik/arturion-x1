#include "range_sensor.h"

#include "config.h"

namespace {

// The ISR only ever touches these: a timestamp and a flag per edge. Everything
// else (median, validation, telemetry) happens in the main loop.
struct EchoCapture {
  volatile uint32_t riseUs = 0;
  volatile uint32_t fallUs = 0;
  volatile uint8_t edges = 0;   // bit 0 = rising seen, bit 1 = falling seen
  // Every edge, valid or not: the difference between "the sensor answers and we
  // reject it" and "nothing ever arrives on this wire", which is the first question
  // a silent rangefinder asks.
  volatile uint16_t edgeCount = 0;
};

const uint8_t kMaxSensors = 2;
EchoCapture g_capture[kMaxSensors];
uint8_t g_echoPin[kMaxSensors] = {0, 0};

void IRAM_ATTR captureIsr(uint8_t slot) {
  if (slot >= kMaxSensors) return;
  EchoCapture& capture = g_capture[slot];
  capture.edgeCount = static_cast<uint16_t>(capture.edgeCount + 1);
  if (digitalRead(g_echoPin[slot])) {
    if (!(capture.edges & 0x01)) {
      capture.riseUs = micros();
      capture.edges = (capture.edges & 0x02) | 0x01;
    }
  } else if (capture.edges & 0x01) {
    capture.fallUs = micros();
    capture.edges |= 0x02;
  }
}

void IRAM_ATTR captureIsr0() { captureIsr(0); }
void IRAM_ATTR captureIsr1() { captureIsr(1); }

// 343 m/s at 20 C, and the sound travels there and back: 58 us per centimetre.
const float kMicrosPerCm = 58.0f;

}  // namespace

void RangeSensor::begin(uint8_t trigPin, uint8_t echoPin, const char* name,
                        uint8_t isrSlot) {
  trigPin_ = trigPin;
  echoPin_ = echoPin;
  name_ = name;
  isrSlot_ = isrSlot < kMaxSensors ? isrSlot : 0;

  pinMode(trigPin_, OUTPUT);
  digitalWrite(trigPin_, LOW);
  pinMode(echoPin_, INPUT);   // GPIO34: input only, no pull-up available

  g_echoPin[isrSlot_] = echoPin;
  g_capture[isrSlot_].edges = 0;
  if (isrSlot_ == 0) {
    attachInterrupt(digitalPinToInterrupt(echoPin_), captureIsr0, CHANGE);
  } else {
    attachInterrupt(digitalPinToInterrupt(echoPin_), captureIsr1, CHANGE);
  }

  state_ = State::Idle;
  lastTriggerMs_ = 0;
}

void RangeSensor::poll(uint32_t nowMs, bool allowTrigger) {
  EchoCapture& capture = g_capture[isrSlot_];

  if (state_ == State::Idle) {
    if (!allowTrigger) return;
    if (lastTriggerMs_ != 0 && nowMs - lastTriggerMs_ < SONAR_PERIOD_MS) return;
    retries_ = 0;
    startMeasurement(nowMs);
    return;
  }

  // Nothing came back: the sensor saw no echo, or never raised the line at all.
  if (nowMs - startedMs_ >= SONAR_TIMEOUT_MS) {
    // Try once more before giving the slot up. The previous burst is long gone
    // (a 400 cm echo needs 23 ms), so the second ping cannot hear the first.
    if (retries_ < SONAR_RETRIES) {
      retries_ += 1;
      retryCount_ += 1;
      startMeasurement(nowMs);
      return;
    }
    reject(nowMs, true);
    return;
  }

  if (state_ == State::WaitRise && (capture.edges & 0x01)) {
    state_ = State::WaitFall;
  }
  if (state_ == State::WaitFall && (capture.edges & 0x02)) {
    const uint32_t width = capture.fallUs - capture.riseUs;
    // A pulse far wider than the range would allow is noise, not an echo.
    const float cm = static_cast<float>(width) / kMicrosPerCm;
    if (cm > SONAR_MAX_CM * 1.5f) {
      reject(nowMs, false);
      return;
    }
    finish(cm, nowMs);
  }
}

void RangeSensor::startMeasurement(uint32_t nowMs) {
  EchoCapture& capture = g_capture[isrSlot_];
  capture.edges = 0;
  capture.riseUs = 0;
  capture.fallUs = 0;

  digitalWrite(trigPin_, HIGH);
  delayMicroseconds(SONAR_TRIG_US);
  digitalWrite(trigPin_, LOW);

  startedMs_ = nowMs;
  lastTriggerMs_ = nowMs;
  state_ = State::WaitRise;
}

void RangeSensor::finish(float cm, uint32_t nowMs) {
  state_ = State::Idle;
  retries_ = 0;
  rawCm_ = cm;

  if (cm < SONAR_MIN_CM || cm > SONAR_MAX_CM) {
    // A real echo, but not a distance this sensor can be trusted about: too
    // close is its own dead zone, too far is beyond its range. Neither is an
    // obstacle report, and neither is "clear either" - the status says why.
    rangeCount_ += 1;
    return;
  }
  okCount_ += 1;
  pushMedian(cm);
  lastValidMs_ = nowMs;
  everValid_ = true;
}

void RangeSensor::reject(uint32_t nowMs, bool timeout) {
  state_ = State::Idle;
  if (timeout) timeoutCount_ += 1;
  else rangeCount_ += 1;
  (void)nowMs;
}

void RangeSensor::pushMedian(float cm) {
  window_[windowNext_] = cm;
  windowNext_ = (windowNext_ + 1) % SONAR_MEDIAN_N;
  if (windowCount_ < SONAR_MEDIAN_N) windowCount_ += 1;
  medianCount_ = windowCount_;

  // Five samples sorted by hand: cheaper than a sort call and no allocation.
  float sorted[SONAR_MEDIAN_N];
  for (uint8_t i = 0; i < windowCount_; i += 1) {
    float value = window_[i];
    uint8_t j = i;
    while (j > 0 && sorted[j - 1] > value) {
      sorted[j] = sorted[j - 1];
      j -= 1;
    }
    sorted[j] = value;
  }
  medianCm_ = sorted[windowCount_ / 2];
}

RangeStatus RangeSensor::status(uint32_t nowMs) const {
  if (!everValid_) {
    // Never a valid reading in this boot: the sensor is either unwired or the
    // first attempts are still failing. Timeout is the honest label.
    return timeoutCount_ + rangeCount_ > 0 ? RangeStatus::Timeout
                                           : RangeStatus::Offline;
  }
  if (state_ != State::Idle && nowMs - startedMs_ >= SONAR_TIMEOUT_MS) {
    return RangeStatus::Stale;
  }
  if (nowMs - lastValidMs_ > SONAR_STALE_MS) return RangeStatus::Stale;
  if (!isnan(rawCm_) && (rawCm_ < SONAR_MIN_CM || rawCm_ > SONAR_MAX_CM)) {
    return RangeStatus::OutOfRange;
  }
  return RangeStatus::Valid;
}

const char* RangeSensor::statusText(uint32_t nowMs) const {
  switch (status(nowMs)) {
    case RangeStatus::Valid: return "valid";
    case RangeStatus::OutOfRange: return "outOfRange";
    case RangeStatus::Timeout: return "timeout";
    case RangeStatus::Stale: return "stale";
    default: return "offline";
  }
}

uint32_t RangeSensor::ageMs(uint32_t nowMs) const {
  if (!everValid_) return UINT32_MAX;
  return nowMs - lastValidMs_;
}

void RangeSensor::fillJson(JsonObject out, uint32_t nowMs) const {
  out["status"] = statusText(nowMs);
  const float cm = distanceCm();
  const bool usable = status(nowMs) == RangeStatus::Valid && !isnan(cm);
  if (usable) out["cm"] = roundf(cm * 10.0f) / 10.0f;
  else out["cm"] = nullptr;
  if (isnan(rawCm_)) out["raw"] = nullptr;
  else out["raw"] = roundf(rawCm_ * 10.0f) / 10.0f;
  out["median"] = medianCount_;
  const uint32_t age = ageMs(nowMs);
  out["ageMs"] = age == UINT32_MAX ? 0 : static_cast<uint32_t>(age);
  out["ok"] = okCount_;
  out["timeout"] = timeoutCount_;
  out["range"] = rangeCount_;
  out["retry"] = retryCount_;
  // The word a child reads under the number. It describes the picture, it does
  // not decide anything: the drive never looks at it.
  const char* verdict = "unknown";
  if (usable) {
    if (cm <= SONAR_COLLISION_CM) verdict = "collision";
    else if (cm <= SONAR_CLOSE_CM) verdict = "close";
    else if (cm <= SONAR_NEAR_CM) verdict = "near";
    else verdict = "clear";
  }
  out["verdict"] = verdict;
}

// A bench self-test, asked for over the cable: does this wire do anything at all?
// Three questions in one answer, because a silent rangefinder has three common
// causes and they look identical from the telemetry:
//   1. trigHigh / trigLow - the trigger pin read back after being driven. A pin
//      shorted to ground reads 0 in both, which no amount of pinging fixes.
//   2. edges - every transition the echo line has made since boot. Zero means
//      nothing arrives on that wire (unplugged, sensor unpowered, divider open).
//   3. pulseUs - one blocking pulseIn() right now, the oldest measurement there is.
//      A valid echo is 58 us per centimetre there and back; -1 means the line never
//      went high inside the window.
void RangeSensor::selftest(JsonObject out, uint32_t nowMs) const {
  out["name"] = name_;
  out["trigPin"] = trigPin_;
  out["echoPin"] = echoPin_;

  digitalWrite(trigPin_, HIGH);
  delayMicroseconds(5);
  const int high = digitalRead(trigPin_);
  digitalWrite(trigPin_, LOW);
  delayMicroseconds(5);
  const int low = digitalRead(trigPin_);
  out["trigHigh"] = high;
  out["trigLow"] = low;

  out["echoLevel"] = digitalRead(echoPin_);
  out["edges"] = g_capture[isrSlot_].edgeCount;
  // GPIO34 is an ADC channel: millivolts say whether the line is held at zero or
  // floating, which is the difference between a silent sensor and a broken divider.
  out["echoMv"] = analogReadMilliVolts(echoPin_);
  out["echoRaw"] = analogRead(echoPin_);

  // One honest ping, measured without the interrupt in the way. This blocks for up
  // to the timeout, which is why it only ever runs from an explicit command.
  digitalWrite(trigPin_, HIGH);
  delayMicroseconds(SONAR_TRIG_US);
  digitalWrite(trigPin_, LOW);
  const uint32_t widthUs = pulseIn(echoPin_, HIGH, static_cast<uint32_t>(SONAR_TIMEOUT_MS) * 1000UL);
  const long pulse = static_cast<long>(widthUs);
  out["pulseUs"] = pulse;
  if (widthUs > 0) out["pulseCm"] = roundf((static_cast<float>(widthUs) / kMicrosPerCm) * 10.0f) / 10.0f;
  else out["pulseCm"] = nullptr;
  out["status"] = statusText(nowMs);
  out["ok"] = okCount_;
  out["timeout"] = timeoutCount_;
}

// ----------------------------------------------------------------- monitor --

void RangeMonitor::begin() {
  sensors_[0].begin(SONAR_TRIG_PIN, SONAR_ECHO_PIN, "front", 0);
  count_ = SONAR_COUNT < 2 ? SONAR_COUNT : 2;
  Serial.printf("[sonar] %u sensor(s), trig=%u echo=%u, %u cm median of %u, %lu ms period\n",
                static_cast<unsigned>(count_), SONAR_TRIG_PIN, SONAR_ECHO_PIN,
                static_cast<unsigned>(SONAR_MEDIAN_N), static_cast<unsigned>(SONAR_MEDIAN_N),
                static_cast<unsigned long>(SONAR_PERIOD_MS));
  // A second HC-SR04 would be added here with its own pins and slot 1; the
  // sequencing below already handles it.
}

void RangeMonitor::poll(uint32_t nowMs) {
  // Only one transducer may be pinging at a time, and there is a quiet gap after
  // each measurement: two sensors that talk together hear each other.
  for (uint8_t i = 0; i < count_; i += 1) {
    bool otherBusy = false;
    for (uint8_t j = 0; j < count_; j += 1) {
      if (j != i && sensors_[j].busy()) {
        otherBusy = true;
        break;
      }
    }
    const bool wasBusy = sensors_[i].busy();
    const bool gapElapsed = lastDoneMs_ == 0 || nowMs - lastDoneMs_ >= SONAR_GAP_MS;
    sensors_[i].poll(nowMs, !otherBusy && gapElapsed);
    if (wasBusy && !sensors_[i].busy()) lastDoneMs_ = nowMs;
  }
}
