#include "pca9685.h"

#include "i2c_bus.h"

namespace {

// Register map (PCA9685 datasheet, section 7.3).
const uint8_t REG_MODE1 = 0x00;
const uint8_t REG_MODE2 = 0x01;
const uint8_t REG_LED0_ON_L = 0x06;
const uint8_t REG_PRESCALE = 0xFE;

const uint8_t MODE1_RESTART = 0x80;
const uint8_t MODE1_AI = 0x20;      // register auto-increment
const uint8_t MODE1_SLEEP = 0x10;
const uint8_t MODE2_OUTDRV = 0x04;  // totem-pole outputs, not open drain

// The chip's own oscillator is 25 MHz and it counts 4096 steps per period:
// prescale = round(25e6 / (4096 * f)) - 1, so 50 Hz lands on 121.
const uint32_t OSCILLATOR_HZ = 25000000UL;
const uint16_t STEPS = 4096;

// A write that fails three times in a row means the module is gone rather than a
// glitch on the bus, and pretending otherwise would keep a stale pulse on a joint.
const uint8_t MAX_WRITE_FAILURES = 3;

// Per-joint mounting direction from config.h, laid out by *channel* because that is
// what the chip and setUnit() speak. The joints live on channels 8-13 since the servo
// leads moved, so the six flags are placed there and every other channel is neutral.
const uint8_t kJointInvert[SERVO_COUNT] = {SERVO_INVERT_0, SERVO_INVERT_1, SERVO_INVERT_2,
                                           SERVO_INVERT_3, SERVO_INVERT_4, SERVO_INVERT_5};

inline uint8_t invertFor(uint8_t channel) {
  return (channel >= SERVO_FIRST_CHANNEL && channel <= SERVO_LAST_CHANNEL)
             ? kJointInvert[channel - SERVO_FIRST_CHANNEL]
             : 0;
}

}  // namespace

Pca9685& pca9685() {
  static Pca9685 instance;
  return instance;
}

bool Pca9685::write8(uint8_t reg, uint8_t value) {
  return i2cBus().writeRegister(PCA9685_ADDR, reg, value);
}

bool Pca9685::writeChannel(uint8_t channel, uint16_t offCounts) {
  if (channel >= PCA9685_CHANNELS) return false;
  const uint8_t reg = static_cast<uint8_t>(REG_LED0_ON_L + 4 * channel);
  // ON = 0 always: the pulse starts at the beginning of the period and ends at
  // OFF. A pulse shorter than the period leaves the channel low for the rest of it,
  // which is what a servo wants; a lamp wants writeFull() instead, because 50 Hz at
  // a few percent duty is a flicker and not a light.
  const uint8_t data[4] = {0x00, 0x00,
                           static_cast<uint8_t>(offCounts & 0xFF),
                           static_cast<uint8_t>(offCounts >> 8)};
  if (i2cBus().writeRegisters(PCA9685_ADDR, reg, data, sizeof(data))) {
    failures_ = 0;
    return true;
  }
  if (++failures_ >= MAX_WRITE_FAILURES && present_) {
    present_ = false;
    Serial.printf("[pca] 0x%02X stopped answering (%u writes in a row) - servo outputs unavailable\n",
                  PCA9685_ADDR, static_cast<unsigned>(failures_));
  }
  return false;
}

void Pca9685::begin() {
  present_ = false;
  // The measured windows, joint by joint. A slider at 0.0 or 1.0 must not be able to
  // push a joint into its stop, which is what the per-joint window is for. They are
  // stored by channel because that is what a write needs, so each one is placed at
  // SERVO_CHANNEL(n) and every channel without a joint keeps the datasheet default.
  const uint16_t jointMin[SERVO_COUNT] = {SERVO_WINDOW_0_MIN, SERVO_WINDOW_1_MIN,
                                          SERVO_WINDOW_2_MIN, SERVO_WINDOW_3_MIN,
                                          SERVO_WINDOW_4_MIN, SERVO_WINDOW_5_MIN};
  const uint16_t jointMax[SERVO_COUNT] = {SERVO_WINDOW_0_MAX, SERVO_WINDOW_1_MAX,
                                          SERVO_WINDOW_2_MAX, SERVO_WINDOW_3_MAX,
                                          SERVO_WINDOW_4_MAX, SERVO_WINDOW_5_MAX};
  for (uint8_t i = 0; i < PCA9685_CHANNELS; ++i) {
    micros_[i] = 0;
    const bool joint = i >= SERVO_FIRST_CHANNEL && i <= SERVO_LAST_CHANNEL;
    minUs_[i] = joint ? jointMin[i - SERVO_FIRST_CHANNEL] : SERVO_MIN_US;
    maxUs_[i] = joint ? jointMax[i - SERVO_FIRST_CHANNEL] : SERVO_MAX_US;
  }

  if (!i2cBus().ping(PCA9685_ADDR)) {
    Serial.printf("[pca] no answer at 0x%02X, servo outputs unavailable\n", PCA9685_ADDR);
    return;
  }

  // Sleep first: PRESCALE only accepts a write while the oscillator is stopped.
  // prescale = 25 MHz / (4096 * 50 Hz) - 1 = 122 - 1 = 121.
  const uint16_t prescale = static_cast<uint16_t>(
      OSCILLATOR_HZ / (STEPS * static_cast<uint32_t>(PCA9685_PWM_HZ)) - 1);
  bool ok = write8(REG_MODE2, MODE2_OUTDRV);
  ok = ok && write8(REG_MODE1, MODE1_SLEEP);
  ok = ok && write8(REG_PRESCALE, static_cast<uint8_t>(prescale));
  ok = ok && write8(REG_MODE1, MODE1_AI);
  if (!ok) {
    Serial.printf("[pca] 0x%02X answered but did not accept its setup\n", PCA9685_ADDR);
    return;
  }
  present_ = true;
  allOff();
  generation_ = static_cast<uint16_t>(generation_ + 1);
  Serial.printf("[pca] 0x%02X ready: %u channels at %u Hz (prescale %u), all outputs off\n",
                PCA9685_ADDR, static_cast<unsigned>(PCA9685_CHANNELS),
                static_cast<unsigned>(PCA9685_PWM_HZ), static_cast<unsigned>(prescale));
}

bool Pca9685::recover() {
  // The chip lost its register file: measured on this rover on 2026-12-06, thirty
  // times in one session while six servos worked and the arm rail dipped to 4.71 V
  // with 1.44 A peaks. Writing the four lamp registers back is not enough after that -
  // the sleep bit, the prescaler and every servo channel went with it - so this
  // repeats the setup that begin() does and then leaves every output a steady low.
  // The modules that own channels re-assert on their next pass: the lamps within
  // their 250 ms beat, the servos on the panel's next frame.
  if (!i2cBus().ping(PCA9685_ADDR)) {
    present_ = false;
    Serial.printf("[pca] 0x%02X does not answer - cannot rebuild it\n", PCA9685_ADDR);
    return false;
  }
  const uint16_t prescale = static_cast<uint16_t>(
      OSCILLATOR_HZ / (STEPS * static_cast<uint32_t>(PCA9685_PWM_HZ)) - 1);
  bool ok = write8(REG_MODE2, MODE2_OUTDRV);
  ok = ok && write8(REG_MODE1, MODE1_SLEEP);
  ok = ok && write8(REG_PRESCALE, static_cast<uint8_t>(prescale));
  ok = ok && write8(REG_MODE1, MODE1_AI);
  present_ = ok;
  if (!ok) {
    Serial.printf("[pca] 0x%02X answered but refused its setup - outputs unknown\n",
                  PCA9685_ADDR);
    return false;
  }
  allOff();
  generation_ = static_cast<uint16_t>(generation_ + 1);
  Serial.println("[pca] rebuilt after losing its registers");
  return true;
}

void Pca9685::allOff() {
  // The chip's own full-OFF bit, not a zero pulse count. ON = 0 with OFF = 0 is the
  // one state this driver used to rely on and the one nobody should rely on: the
  // datasheet's "never switch off" reading of a zero OFF count is exactly how an
  // unwritten channel ends up sitting high, and that is how a lamp (or a servo that
  // nobody has commanded yet) can come up live between this call and the module that
  // owns the channel writing it. FULL_OFF is a steady low in every reading of the
  // datasheet, so this is the state a boot should leave behind.
  for (uint8_t i = 0; i < PCA9685_CHANNELS; ++i) {
    writeFull(i, false);
    micros_[i] = 0;
  }
}

bool Pca9685::off(uint8_t channel) {
  if (!present_) return false;
  if (channel >= PCA9685_CHANNELS) return false;
  if (!writeChannel(channel, 0)) return false;
  micros_[channel] = 0;
  return true;
}

// The chip's two special states live in the top bit of the ON and OFF registers:
// "full on" makes the output a steady high, "full off" a steady low. A Darlington
// input driven by a steady high is simply a lamp that is on, where a 50 Hz pulse
// from the servo path would only light it for a few percent of every period.
bool Pca9685::writeFull(uint8_t channel, bool on) {
  if (!present_) return false;
  if (channel >= PCA9685_CHANNELS) return false;
  const uint8_t reg = static_cast<uint8_t>(REG_LED0_ON_L + 4 * channel);
  const uint8_t data[4] = {0x00,
                           static_cast<uint8_t>(on ? 0x10 : 0x00),
                           0x00,
                           static_cast<uint8_t>(on ? 0x00 : 0x10)};
  if (i2cBus().writeRegisters(PCA9685_ADDR, reg, data, sizeof(data))) {
    failures_ = 0;
    micros_[channel] = 0;   // no pulse to report; the channel is a level now
    return true;
  }
  if (++failures_ >= MAX_WRITE_FAILURES && present_) {
    present_ = false;
    Serial.printf("[pca] 0x%02X stopped answering (%u writes in a row) - lights and servos unavailable\n",
                  PCA9685_ADDR, static_cast<unsigned>(failures_));
  }
  return false;
}

bool Pca9685::readChannelRegs(uint8_t channel, uint8_t* out4) {
  if (!present_ || channel >= PCA9685_CHANNELS) return false;
  return i2cBus().readRegisters(PCA9685_ADDR,
                                static_cast<uint8_t>(REG_LED0_ON_L + 4 * channel), out4, 4);
}

bool Pca9685::fullOn(uint8_t channel) { return writeFull(channel, true); }
bool Pca9685::fullOff(uint8_t channel) { return writeFull(channel, false); }

bool Pca9685::setPulse(uint8_t channel, uint16_t micros) {
  if (!present_) return false;
  if (channel >= PCA9685_CHANNELS) return false;
  // Every raw path - the console's `servo` line, `servo_us` from the panel, the
  // sweep tool - is bounded by this channel's calibrated window, and a pulse
  // outside it is refused instead of clamped: clamping would quietly drive a
  // joint to a limit nobody asked for and then report success. The window
  // itself is changed by `win` / servo_cfg, so a range can still be widened
  // while it is being found; that is the only way past this check.
  if (micros < minUs_[channel] || micros > maxUs_[channel]) return false;
  // Microseconds to counts, rounded: period is 1/50 Hz = 20000 us.
  const uint32_t periodUs = 1000000UL / PCA9685_PWM_HZ;
  const uint16_t counts = static_cast<uint16_t>((static_cast<uint32_t>(micros) * STEPS +
                                                 periodUs / 2) / periodUs);
  if (!writeChannel(channel, counts)) return false;
  micros_[channel] = micros;
  return true;
}

bool Pca9685::setUnit(uint8_t channel, float value) {
  if (channel >= PCA9685_CHANNELS) return false;
  float unit = constrain(value, 0.0f, 1.0f);
  if (invertFor(channel)) unit = 1.0f - unit;
  const uint16_t lo = minUs_[channel];
  const uint16_t hi = maxUs_[channel];
  const uint16_t us = static_cast<uint16_t>(lo + unit * (hi - lo));
  return setPulse(channel, us);
}

bool Pca9685::inverted(uint8_t channel) const {
  return channel < PCA9685_CHANNELS && invertFor(channel) != 0;
}

bool Pca9685::setRange(uint8_t channel, uint16_t minUs, uint16_t maxUs) {
  if (channel >= PCA9685_CHANNELS) return false;
  const uint16_t lo = constrain(minUs, static_cast<uint16_t>(SERVO_HARD_MIN_US),
                                static_cast<uint16_t>(SERVO_HARD_MAX_US));
  const uint16_t hi = constrain(maxUs, static_cast<uint16_t>(SERVO_HARD_MIN_US),
                                static_cast<uint16_t>(SERVO_HARD_MAX_US));
  // A window narrower than 100 us is a typo, not a calibration.
  if (hi < lo + 100) return false;
  minUs_[channel] = lo;
  maxUs_[channel] = hi;
  return true;
}

uint16_t Pca9685::minUs(uint8_t channel) const {
  return channel < PCA9685_CHANNELS ? minUs_[channel] : SERVO_MIN_US;
}

uint16_t Pca9685::maxUs(uint8_t channel) const {
  return channel < PCA9685_CHANNELS ? maxUs_[channel] : SERVO_MAX_US;
}

uint16_t Pca9685::lastMicros(uint8_t channel) const {  if (channel >= PCA9685_CHANNELS) return 0;
  return micros_[channel];
}

bool Pca9685::readBackUs(uint8_t channel, uint16_t* micros) const {
  if (!present_ || channel >= PCA9685_CHANNELS || micros == nullptr) return false;
  // ON is always zero here, so the pulse length is the OFF count alone.
  uint8_t data[4] = {0, 0, 0, 0};
  const uint8_t reg = static_cast<uint8_t>(REG_LED0_ON_L + 4 * channel);
  if (!i2cBus().readRegisters(PCA9685_ADDR, reg, data, sizeof(data))) return false;
  const uint16_t counts = static_cast<uint16_t>(data[2] | (data[3] << 8));
  const uint32_t periodUs = 1000000UL / PCA9685_PWM_HZ;
  *micros = static_cast<uint16_t>((static_cast<uint32_t>(counts) * periodUs) / STEPS);
  return true;
}
