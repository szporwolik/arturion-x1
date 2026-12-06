#pragma once

#include <Arduino.h>

// One INA219 on the shared bus, read at a fixed rate without ever waiting.
//
// The chip converts continuously on its own; this class only asks for the last
// result when it is due, so a slow or absent device costs one bounded transfer
// and nothing else. Peaks, charge and energy are integrated here because the
// chip's own energy registers need a calibration that assumes a fixed bus
// voltage, and the rover's 5 V rail moves.
class Ina219 {
 public:
  enum class Status : uint8_t { Offline, Stale, Ok };

  void begin(uint8_t address, const char* name);

  // Called from the main loop; reads only when POWER_SAMPLE_PERIOD_MS has
  // passed, and re-probes a missing device every POWER_RETRY_PERIOD_MS.
  // Returns true when a new, valid sample arrived.
  bool poll(uint32_t nowMs);

  const char* name() const { return name_; }
  uint8_t address() const { return address_; }
  bool present() const { return present_; }
  bool valid() const { return valid_; }

  float busVoltage() const { return busV_; }
  float shuntMillivolts() const { return shuntMv_; }
  float currentMa() const { return currentMa_; }
  float powerMw() const { return powerMw_; }

  uint32_t lastGoodMs() const { return lastGoodMs_; }
  uint32_t ageMs(uint32_t nowMs) const;
  Status status(uint32_t nowMs, uint32_t staleMs) const;

  float peakMa() const { return peakMa_; }
  // The lowest bus voltage measured since boot (or since resetMin), NAN until the
  // first conversion.
  float minV() const { return hasMin_ ? minV_ : NAN; }
  void resetMin() { hasMin_ = false; }
  float chargeMah() const { return chargeMah_; }
  float energyWh() const { return energyWh_; }
  void resetPeak() { peakMa_ = 0.0f; }
  void resetEnergy();
  void forget() { valid_ = false; }

  uint16_t errors() const { return errors_; }
  uint16_t invalidReads() const { return invalidReads_; }
  uint16_t overflows() const { return overflows_; }

  // The largest current this shunt and gain can measure; anything above it
  // reads as a full-scale value and is treated as invalid, not as a measurement.
  static float fullScaleMa();

 private:
  bool configure(uint32_t nowMs);
  bool readSample(uint32_t nowMs);
  bool writeWord(uint8_t reg, uint16_t value);
  bool readWord(uint8_t reg, uint16_t* value);

  uint8_t address_ = 0;
  const char* name_ = "";
  bool present_ = false;
  bool valid_ = false;
  bool configured_ = false;
  uint32_t nextPollMs_ = 0;
  uint32_t nextProbeMs_ = 0;
  uint32_t lastGoodMs_ = 0;
  uint32_t lastSampleMs_ = 0;

  float busV_ = 0.0f;
  float shuntMv_ = 0.0f;
  float currentMa_ = 0.0f;
  float powerMw_ = 0.0f;

  float peakMa_ = 0.0f;
  float minV_ = 0.0f;
  bool hasMin_ = false;
  float chargeMah_ = 0.0f;
  float energyWh_ = 0.0f;

  uint16_t errors_ = 0;
  uint16_t invalidReads_ = 0;
  uint16_t overflows_ = 0;
  uint8_t consecutiveFailures_ = 0;
};
