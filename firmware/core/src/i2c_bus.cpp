#include "i2c_bus.h"

#include <Wire.h>

#include "config.h"

namespace {

I2cBus g_bus;

}  // namespace

I2cBus& i2cBus() { return g_bus; }

void I2cBus::begin() {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, I2C_CLOCK_HZ);
  // Without this a device that stretches the clock or holds the line low keeps
  // the transfer waiting for over a second, which is long enough to starve the
  // drive loop and trip the command watchdog.
  Wire.setTimeOut(I2C_TIMEOUT_MS);
}

bool I2cBus::readRegisters(uint8_t address, uint8_t reg, uint8_t* buffer,
                           size_t length) {
  transfers_ += 1;
  Wire.beginTransmission(address);
  Wire.write(reg);
  const uint8_t writeResult = Wire.endTransmission(false);
  if (writeResult != 0) {
    if (writeResult == 5) timeouts_ += 1;
    failures_ += 1;
    return false;
  }
  const size_t wanted = Wire.requestFrom(address, static_cast<size_t>(length));
  if (wanted != length) {
    failures_ += 1;
    return false;
  }
  size_t got = 0;
  while (Wire.available() && got < length) buffer[got++] = Wire.read();
  if (got != length) {
    failures_ += 1;
    return false;
  }
  return true;
}

bool I2cBus::readBytes(uint8_t address, uint8_t* buffer, size_t length) {
  transfers_ += 1;
  const size_t wanted = Wire.requestFrom(address, static_cast<size_t>(length));
  if (wanted != length) {
    failures_ += 1;
    return false;
  }
  size_t got = 0;
  while (Wire.available() && got < length) buffer[got++] = Wire.read();
  if (got != length) {
    failures_ += 1;
    return false;
  }
  return true;
}

bool I2cBus::writeRegister(uint8_t address, uint8_t reg, uint8_t value) {  transfers_ += 1;
  Wire.beginTransmission(address);
  Wire.write(reg);
  Wire.write(value);
  const uint8_t result = Wire.endTransmission(true);
  if (result != 0) {
    if (result == 5) timeouts_ += 1;
    failures_ += 1;
    return false;
  }
  return true;
}

bool I2cBus::writeRegisters(uint8_t address, uint8_t reg, const uint8_t* data,
                            size_t length) {
  transfers_ += 1;
  Wire.beginTransmission(address);
  Wire.write(reg);
  for (size_t i = 0; i < length; i += 1) Wire.write(data[i]);
  const uint8_t result = Wire.endTransmission(true);
  if (result != 0) {
    if (result == 5) timeouts_ += 1;
    failures_ += 1;
    return false;
  }
  return true;
}

bool I2cBus::ping(uint8_t address) {
  transfers_ += 1;
  Wire.beginTransmission(address);
  const uint8_t result = Wire.endTransmission(true);
  if (result != 0) {
    if (result == 5) timeouts_ += 1;
    failures_ += 1;
    return false;
  }
  return true;
}

uint8_t I2cBus::scan(uint8_t* out, uint8_t capacity) {
  uint8_t found = 0;
  for (uint8_t address = 1; address < 127 && found < capacity; address += 1) {
    // 0x00-0x07 and 0x78-0x7F are reserved; skipping them keeps a scan short
    // and avoids poking addresses that some devices use for special modes.
    if (address < 0x08 || address > 0x77) continue;
    if (ping(address)) out[found++] = address;
  }
  cachedCount_ = found < kMaxDevices ? found : kMaxDevices;
  for (uint8_t i = 0; i < cachedCount_; i += 1) cached_[i] = out[i];
  return found;
}

uint8_t I2cBus::cachedDevices(const uint8_t** list) const {
  *list = cached_;
  return cachedCount_;
}

String I2cBus::describe() const {
  if (cachedCount_ == 0) return String("none");
  String out;
  char item[8];
  for (uint8_t i = 0; i < cachedCount_; i += 1) {
    snprintf(item, sizeof(item), i ? " 0x%02X" : "0x%02X", cached_[i]);
    out += item;
  }
  return out;
}
