#include "drive.h"

#include <esp_arduino_version.h>

#include "config.h"

namespace {

const float kEpsilon = 0.004f;

void pwmSetup(uint8_t pin, uint8_t channel) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  (void)channel;
  ledcAttach(pin, PWM_FREQ_HZ, PWM_RESOLUTION_BITS);
#else
  ledcSetup(channel, PWM_FREQ_HZ, PWM_RESOLUTION_BITS);
  ledcAttachPin(pin, channel);
  ledcWrite(channel, 0);
#endif
}

void pwmWrite(uint8_t pin, uint8_t channel, uint32_t duty) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  (void)channel;
  ledcWrite(pin, duty);
#else
  (void)pin;
  ledcWrite(channel, duty);
#endif
}

}  // namespace

void Drive::begin() {
  pinMode(PIN_AIN1, OUTPUT);
  pinMode(PIN_AIN2, OUTPUT);
  pinMode(PIN_BIN1, OUTPUT);
  pinMode(PIN_BIN2, OUTPUT);
  pinMode(PIN_STBY, OUTPUT);
  // Standby first, before anything else can drive an output: the 10 k pull-down
  // on STBY holds it there too, so a boot with the pin still floating is safe.
  digitalWrite(PIN_STBY, LOW);
  digitalWrite(PIN_AIN1, LOW);
  digitalWrite(PIN_AIN2, LOW);
  digitalWrite(PIN_BIN1, LOW);
  digitalWrite(PIN_BIN2, LOW);

  pwmSetup(PIN_PWMA, 0);
  pwmSetup(PIN_PWMB, 1);
  pwmWrite(PIN_PWMA, 0, 0);
  pwmWrite(PIN_PWMB, 1, 0);

  left_ = Side();
  right_ = Side();
  mode_ = DriveMode::Standby;
  leftRaw_ = rightRaw_ = 0;
  lastUpdateMs_ = millis();
  applyOutputs();
}

void Drive::update() {
  const uint32_t now = millis();
  float dt = (now - lastUpdateMs_) / 1000.0f;
  lastUpdateMs_ = now;
  if (dt <= 0.0f) return;
  if (dt > 0.5f) dt = 0.5f;  // after a long stall, avoid a jump

  step(left_, invertLeft_, now, dt);
  step(right_, invertRight_, now, dt);
  applyOutputs();
}

void Drive::step(Side& side, bool inverted, uint32_t nowMs, float dt) {
  const float commanded = mode_ == DriveMode::Run
      ? constrain(side.target * (inverted ? -1.0f : 1.0f), -maxDuty_, maxDuty_)
      : 0.0f;
  const int8_t wanted = directionOf(commanded);
  const int8_t current = directionOf(side.duty);

  // Reversing: come to a full stop, hold there for DRIVE_ZERO_HOLD_MS, and only
  // then let the ramp head the other way.
  if (wanted != 0 && current != 0 && wanted != current) {
    side.waitingAtZero = true;
  }

  float goal = commanded;
  if (side.waitingAtZero) {
    goal = 0.0f;
    if (fabsf(side.duty) <= kEpsilon) {
      side.duty = 0.0f;
      if (side.zeroSinceMs == 0) {
        side.zeroSinceMs = nowMs;
        applyOutputs();
      }
      if (nowMs - side.zeroSinceMs < DRIVE_ZERO_HOLD_MS) return;
      side.waitingAtZero = false;
      side.zeroSinceMs = 0;
      goal = commanded;
    }
  }

  if (wanted == 0 && current == 0) side.waitingAtZero = false;

  // Soft start: while a side is still in the bottom of its range and heading up,
  // the ramp uses the gentle rate. The wheels get a push instead of a kick, and
  // a straight-line start no longer rocks the mast.
  const bool settingOff = fabsf(goal) > fabsf(side.duty)
      && fabsf(side.duty) < DRIVE_SOFT_START_UNTIL;
  // Never softer than the operator asked for in `drive_cfg`: the configured slew
  // is the ceiling, the soft-start rate only bites when it is the lower of the two.
  const float rate = settingOff ? fminf(softStartPerSec_, slewPerSec_) : slewPerSec_;
  const float maxStep = rate * dt;
  const float delta = goal - side.duty;
  if (fabsf(delta) <= maxStep) {
    side.duty = goal;
  } else {
    side.duty += (delta > 0 ? maxStep : -maxStep);
  }
}

void Drive::setTargets(float left, float right) {
  left_.target = constrain(left, -1.0f, 1.0f);
  right_.target = constrain(right, -1.0f, 1.0f);
}

void Drive::stop() {
  left_.target = right_.target = 0.0f;
}

void Drive::cut() {
  left_.duty = right_.duty = 0.0f;
  left_.waitingAtZero = right_.waitingAtZero = false;
  leftRaw_ = rightRaw_ = 0;
  applyOutputs();
}

void Drive::brake() { setMode(DriveMode::Brake); }

void Drive::emergencyStop() {
  left_ = Side();
  right_ = Side();
  mode_ = DriveMode::Standby;
  leftRaw_ = rightRaw_ = 0;
  applyOutputs();
}

void Drive::setMode(DriveMode mode) {
  if (mode == mode_) return;
  mode_ = mode;
  if (mode != DriveMode::Run) {
    // Leaving run: the duty is meaningless in coast, brake or standby.
    left_.duty = right_.duty = 0.0f;
    left_.waitingAtZero = right_.waitingAtZero = false;
    leftRaw_ = rightRaw_ = 0;
  }
  applyOutputs();
}

void Drive::enable(bool on) { setMode(on ? DriveMode::Run : DriveMode::Standby); }

const char* Drive::modeName() const {
  switch (mode_) {
    case DriveMode::Run: return "run";
    case DriveMode::Coast: return "coast";
    case DriveMode::Brake: return "brake";
    default: return "standby";
  }
}

void Drive::setInverted(bool left, bool right) {
  invertLeft_ = left;
  invertRight_ = right;
}

void Drive::setMaxDuty(float fraction) {
  maxDuty_ = constrain(fraction, 0.0f, DRIVE_MAX_DUTY);
}

void Drive::setSlewPerSec(float perSecond) {
  if (perSecond > 0.0f) slewPerSec_ = perSecond;
}

void Drive::setSoftStartPerSec(float perSecond) {
  if (perSecond > 0.0f) softStartPerSec_ = perSecond;
}

void Drive::applyOutputs() {
  const bool standby = mode_ == DriveMode::Standby;
  digitalWrite(PIN_STBY, standby ? LOW : HIGH);

  if (mode_ == DriveMode::Coast || standby) {
    digitalWrite(PIN_AIN1, LOW);
    digitalWrite(PIN_AIN2, LOW);
    digitalWrite(PIN_BIN1, LOW);
    digitalWrite(PIN_BIN2, LOW);
    pwmWrite(PIN_PWMA, 0, 0);
    pwmWrite(PIN_PWMB, 1, 0);
    return;
  }
  if (mode_ == DriveMode::Brake) {
    // Both inputs high is the chip's short brake: the windings are shorted
    // through the low-side FETs, which stops the rotor instead of letting it
    // coast.
    digitalWrite(PIN_AIN1, HIGH);
    digitalWrite(PIN_AIN2, HIGH);
    digitalWrite(PIN_BIN1, HIGH);
    digitalWrite(PIN_BIN2, HIGH);
    pwmWrite(PIN_PWMA, 0, 0);
    pwmWrite(PIN_PWMB, 1, 0);
    return;
  }

  // Channel A is the right wheel on this harness and channel B the left: that is
  // the way the motor leads reach the bridge. The mapping stops here — commands,
  // telemetry and the panel keep talking about the rover's own left and right.
  const int8_t aSign = directionOf(right_.duty);
  const int8_t bSign = directionOf(left_.duty);
  digitalWrite(PIN_AIN1, aSign > 0 ? HIGH : LOW);
  digitalWrite(PIN_AIN2, aSign < 0 ? HIGH : LOW);
  digitalWrite(PIN_BIN1, bSign > 0 ? HIGH : LOW);
  digitalWrite(PIN_BIN2, bSign < 0 ? HIGH : LOW);

  leftRaw_ = toDuty(fabsf(left_.duty));
  rightRaw_ = toDuty(fabsf(right_.duty));
  pwmWrite(PIN_PWMA, 0, rightRaw_);
  pwmWrite(PIN_PWMB, 1, leftRaw_);
}

int8_t Drive::directionOf(float value) {
  if (value > kEpsilon) return 1;
  if (value < -kEpsilon) return -1;
  return 0;
}

uint16_t Drive::toDuty(float magnitude) {
  return static_cast<uint16_t>(constrain(magnitude, 0.0f, 1.0f) * PWM_MAX_DUTY);
}

void driveShortBrake() {
  // A short brake is both inputs of a channel high, whatever the direction: the
  // chip pulls the windings down through its low-side FETs and the rotor stops
  // instead of rolling on. Wiring and the per-side inversion do not enter into
  // it, which is why this can be written without touching any Drive state.
  digitalWrite(PIN_STBY, HIGH);
  digitalWrite(PIN_AIN1, HIGH);
  digitalWrite(PIN_AIN2, HIGH);
  digitalWrite(PIN_BIN1, HIGH);
  digitalWrite(PIN_BIN2, HIGH);
  pwmWrite(PIN_PWMA, 0, 0);
  pwmWrite(PIN_PWMB, 1, 0);
}
