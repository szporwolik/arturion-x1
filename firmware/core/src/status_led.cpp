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

void StatusLed::update(uint32_t nowMs, bool linkUp, bool linked, bool armed) {
  if (pin_ == 255) return;
  // 0 = no Wi-Fi link, 1 = link but nobody listening, 2 = a panel is connected,
  // 3 = armed. The state is compared rather than the blink phase, so a change
  // acts on the same pass instead of waiting for the current half-period.
  const uint8_t want = !linkUp ? 0 : (linked ? (armed ? 3 : 2) : 1);
  if (want != state_) {
    state_ = want;
    cycleStartMs_ = nowMs;
    lastToggleMs_ = nowMs;
    on_ = false;
    write(false);
    // One line per change: the light is the only status the rover shows without
    // a network, so the log has to say the same thing it is blinking.
    static const char* const names[] = {"no wifi link", "waiting for a panel",
                                        "panel connected", "armed"};
    Serial.printf("[led] %s\n", names[want]);
    return;
  }

  if (want >= 2) {
    const uint32_t period = want == 3 ? STATUS_LED_FAST_MS : STATUS_LED_SLOW_MS;
    if (nowMs - lastToggleMs_ < period) return;
    lastToggleMs_ = nowMs;
    on_ = !on_;
    write(on_);
    return;
  }

  // The two "waiting" states blink short pulses inside a two second cycle: three
  // of them mean the rover has no network at all, one means it is on the network
  // and only a panel is missing. Both are a heartbeat, so a rover that is simply
  // alone can no longer be mistaken for one that is not running.
  const uint32_t into = (nowMs - cycleStartMs_) % STATUS_LED_IDLE_PERIOD_MS;
  bool wantOn;
  if (want == 0) {
    wantOn = into < 80 || (into >= 200 && into < 280) || (into >= 400 && into < 480);
  } else {
    wantOn = into < 60;
  }
  if (wantOn != on_) {
    on_ = wantOn;
    write(on_);
  }
}

void StatusLed::write(bool on) {
  if (pin_ == 255) return;
  digitalWrite(pin_, (on == STATUS_LED_ACTIVE_HIGH) ? HIGH : LOW);
}
