#pragma once

#include <Arduino.h>

class Drive;

// Firmware updates over Wi-Fi (ArduinoOTA / espota, UDP 3232).
//
// The first firmware always goes in through the cable; from then on only
// `pio run -e core-ota -t upload` is needed, with no BOOT/RST dance.
//
// OTA stays disabled unless OTA_PASSWORD is set in secrets.h: an unauthenticated
// update port would let anyone on the network replace the rover's firmware.
// Starts the OTA listener and prints how to reach it.
void otaBegin(Drive &drive, Print &log);

// Services a pending upload. Call from loop().
void otaLoop();

// True from the moment an upload starts until it ends or fails. The control
// loop keeps running during the write, but nothing should be listening to a
// stale operator while the flash is being rewritten.
bool otaActive();
