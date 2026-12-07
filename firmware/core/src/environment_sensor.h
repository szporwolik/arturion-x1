#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

// AHT20 + BMP280 combo module on the shared I2C bus: air temperature, relative
// humidity and barometric pressure.
//
// Detection is the whole point of this class. At boot it looks for the two chips
// by address and identity register, and everything it later reports is gated on
// what it found: a rover without the module sends `env.present = false` and the
// panel keeps the card out of the way instead of showing dashes forever. The
// same rule is meant for the next sensor the young engineer plugs in.
//
// Nothing here blocks: the AHT20 needs 80 ms between its trigger and its answer,
// so the poll is a two-step state machine driven from the main loop, and the
// BMP280 runs in normal mode and only has to be read.
class EnvironmentSensor {
 public:
  void begin();
  void poll(uint32_t nowMs);

  bool present() const { return aht20_ || bmp280_; }
  bool hasAht20() const { return aht20_; }
  bool hasBmp280() const { return bmp280_; }
  bool valid() const { return okCount_ > 0; }

  // The published values are already stripped of anything that has gone stale:
  // a chip that stopped answering reports NAN, so the panel draws a dash and a
  // gap in the chart instead of an old number looking like a new measurement.
  float temperatureC() const { return temperatureC_; }
  float humidityPct() const { return humidityPct_; }
  float pressureHpa() const { return pressureHpa_; }

  uint8_t bmpAddress() const { return bmpAddress_; }
  uint16_t okCount() const { return okCount_; }
  uint16_t errCount() const { return errCount_; }
  uint32_t ageMs(uint32_t nowMs) const;

  // What the panel draws. Altitude is not here on purpose: it needs the
  // reference pressure the operator chose, and that number lives in the panel.
  void fillJson(JsonObject out, uint32_t nowMs) const;

 private:
  void readBmp280(uint32_t nowMs);
  void startAht20(uint32_t nowMs);
  void finishAht20(uint32_t nowMs);
  bool bmp280Compensate(int32_t rawTemp, int32_t rawPress);
  void publishFresh(uint32_t nowMs);

  bool aht20_ = false;
  bool bmp280_ = false;
  uint8_t bmpAddress_ = 0;

  uint32_t lastPollMs_ = 0;
  uint32_t ahtReadyMs_ = 0;
  bool ahtPending_ = false;

  // Each chip keeps its own reading and its own timestamp. They are two chips on
  // one board with separate lives: a BMP280 that still answers must not make a
  // silent AHT20 look current, which is what a single shared timestamp did.
  float ahtTempC_ = NAN;
  float ahtHumPct_ = NAN;
  uint32_t ahtOkMs_ = 0;
  float bmpTempC_ = NAN;
  float bmpPressureHpa_ = NAN;
  uint32_t bmpOkMs_ = 0;

  // What the panel is told. NAN whenever the chip behind it has gone stale.
  float temperatureC_ = NAN;
  float humidityPct_ = NAN;
  float pressureHpa_ = NAN;
  uint32_t lastOkMs_ = 0;
  uint16_t okCount_ = 0;
  uint16_t errCount_ = 0;

  // BMP280 calibration, straight out of registers 0x88..0xA1.
  struct Calib {
    uint16_t t1 = 0;
    int16_t t2 = 0;
    int16_t t3 = 0;
    uint16_t p1 = 0;
    int16_t p2 = 0;
    int16_t p3 = 0;
    int16_t p4 = 0;
    int16_t p5 = 0;
    int16_t p6 = 0;
    int16_t p7 = 0;
    int16_t p8 = 0;
    int16_t p9 = 0;
  } calib_;

  // Outputs of the Bosch compensation, kept because pressure needs the fine
  // temperature the same call produced.
  float tempFine_ = 0.0f;
  float pressurePa_ = 0.0f;
};
