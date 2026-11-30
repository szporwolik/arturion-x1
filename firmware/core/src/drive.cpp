#include "drive.h"

#include <esp_arduino_version.h>

#include "config.h"

namespace {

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
  digitalWrite(PIN_STBY, LOW);  // standby until an explicit arm
  digitalWrite(PIN_AIN1, LOW);
  digitalWrite(PIN_AIN2, LOW);
  digitalWrite(PIN_BIN1, LOW);
  digitalWrite(PIN_BIN2, LOW);

  pwmSetup(PIN_PWMA, 0);
  pwmSetup(PIN_PWMB, 1);
  pwmWrite(PIN_PWMA, 0, 0);
  pwmWrite(PIN_PWMB, 1, 0);

  targetLeft_ = targetRight_ = 0.0f;
  dutyLeft_ = dutyRight_ = 0.0f;
  enabled_ = false;
  lastUpdateMs_ = millis();
  applyOutputs();
}

void Drive::update() {
  const uint32_t now = millis();
  float dt = (now - lastUpdateMs_) / 1000.0f;
  lastUpdateMs_ = now;
  if (dt <= 0.0f) return;
  if (dt > 0.5f) dt = 0.5f;  // after a long stall, avoid a jump

  const float maxStep = DRIVE_SLEW_PER_SEC * dt;
  auto ramp = [maxStep](float current, float target) {
    const float delta = target - current;
    if (fabsf(delta) <= maxStep) return target;
    return current + (delta > 0 ? maxStep : -maxStep);
  };

  dutyLeft_ = ramp(dutyLeft_, enabled_ ? targetLeft_ : 0.0f);
  dutyRight_ = ramp(dutyRight_, enabled_ ? targetRight_ : 0.0f);
  applyOutputs();
}

void Drive::setTargets(float left, float right) {
  targetLeft_ = constrain(left, -1.0f, 1.0f);
  targetRight_ = constrain(right, -1.0f, 1.0f);
}

void Drive::stop() {
  targetLeft_ = targetRight_ = 0.0f;
  dutyLeft_ = dutyRight_ = 0.0f;
  applyOutputs();
}

void Drive::enable(bool on) {
  enabled_ = on;
  if (!on) stop();
  digitalWrite(PIN_STBY, on ? HIGH : LOW);
}

void Drive::applyOutputs() {
  const uint8_t leftDuty = toDuty(fabsf(dutyLeft_));
  const uint8_t rightDuty = toDuty(fabsf(dutyRight_));
  const int8_t leftSign = signOf(dutyLeft_);
  const int8_t rightSign = signOf(dutyRight_);

  digitalWrite(PIN_AIN1, leftSign > 0 ? HIGH : LOW);
  digitalWrite(PIN_AIN2, leftSign < 0 ? HIGH : LOW);
  digitalWrite(PIN_BIN1, rightSign > 0 ? HIGH : LOW);
  digitalWrite(PIN_BIN2, rightSign < 0 ? HIGH : LOW);

  pwmWrite(PIN_PWMA, 0, enabled_ ? leftDuty : 0);
  pwmWrite(PIN_PWMB, 1, enabled_ ? rightDuty : 0);
}

int8_t Drive::signOf(float value) {
  if (value > 0.02f) return 1;
  if (value < -0.02f) return -1;
  return 0;
}

uint8_t Drive::toDuty(float magnitude) {
  return static_cast<uint8_t>(constrain(magnitude, 0.0f, 1.0f) * PWM_MAX_DUTY);
}
