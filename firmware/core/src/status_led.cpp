#include "status_led.h"

#include "config.h"

void StatusLed::begin(uint8_t pin) {
  if (pin == 255) return;
  pin_ = pin;
  pinMode(pin_, OUTPUT);
  write(false);
  Serial.printf("[led] status led on gpio=%u, %s, %u/%u ms\n", pin_,
                STATUS_LED_ACTIVE_HIGH ? "active high" : "active low",
                static_cast<unsigned>(STATUS_LED_SLOW_MS),
                static_cast<unsigned>(STATUS_LED_FAST_MS));
}

void StatusLed::update(uint32_t nowMs, bool linked, bool armed) {
  if (pin_ == 255) return;
  // 0 = off, 1 = a panel is connected, 2 = armed. The state is compared rather
  // than the blink phase, so a change acts on the same pass instead of waiting
  // for the current half-period to finish.
  const uint8_t want = linked ? (armed ? 2 : 1) : 0;
  if (want != state_) {
    state_ = want;
    lastToggleMs_ = nowMs;
    on_ = want != 0;
    write(on_);
    return;
  }
  if (want == 0) return;
  const uint32_t period = want == 2 ? STATUS_LED_FAST_MS : STATUS_LED_SLOW_MS;
  if (nowMs - lastToggleMs_ < period) return;
  lastToggleMs_ = nowMs;
  on_ = !on_;
  write(on_);
}

void StatusLed::write(bool on) {
  if (pin_ == 255) return;
  digitalWrite(pin_, (on == STATUS_LED_ACTIVE_HIGH) ? HIGH : LOW);
}
