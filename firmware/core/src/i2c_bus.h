#pragma once

#include <Arduino.h>

// The one I2C bus, with a bound on every transfer.
//
// Everything optional hangs off it (three INA219 for now, PCA9685 and MPU6050
// later), so no call here may block the control loop for long: Wire's own
// timeout is set, every failure is counted, and a device that does not answer
// is simply reported as absent instead of being waited for.
class I2cBus {
 public:
  static const uint8_t kMaxDevices = 16;

  void begin();

  bool readRegisters(uint8_t address, uint8_t reg, uint8_t* buffer, size_t length);
  bool readBytes(uint8_t address, uint8_t* buffer, size_t length);
  bool writeRegister(uint8_t address, uint8_t reg, uint8_t value);
  bool writeRegisters(uint8_t address, uint8_t reg, const uint8_t* data, size_t length);
  bool ping(uint8_t address);

  // Fills `out` with every address that acknowledged, returns how many. This is
  // the boot-time self check: it says what is really on the bus, which is what
  // a missing module in the log has to be compared against. The result is also
  // cached, so a status request does not have to poke 120 addresses.
  uint8_t scan(uint8_t* out, uint8_t capacity);
  uint8_t cachedDevices(const uint8_t** list) const;

  uint32_t transfers() const { return transfers_; }
  uint32_t failures() const { return failures_; }
  uint32_t timeouts() const { return timeouts_; }

  // Human readable list for the UART log, e.g. "0x41 0x44 0x45".
  String describe() const;

 private:
  uint32_t transfers_ = 0;
  uint32_t failures_ = 0;
  uint32_t timeouts_ = 0;
  uint8_t cached_[kMaxDevices] = {0};
  uint8_t cachedCount_ = 0;
};

I2cBus& i2cBus();
