#include "ota.h"

#include <ArduinoOTA.h>

#include "config.h"
#include "drive.h"
#include "secrets.h"

namespace {

Drive* g_drive = nullptr;
bool g_enabled = false;
bool g_active = false;

}  // namespace

void otaBegin(Drive &drive, Print &log) {
  g_drive = &drive;

#ifdef OTA_PASSWORD
  if (strlen(OTA_PASSWORD) == 0) {
    log.println("[ota] disabled: OTA_PASSWORD is empty in include/secrets.h");
    return;
  }

  ArduinoOTA.setHostname(HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.setPort(OTA_PORT);

  ArduinoOTA.onStart([]() {
    g_active = true;
    // Nothing may move while the flash is being rewritten: the loop stops
    // answering the panel during the write, so the command watchdog fires
    // anyway - cutting the motors here makes that explicit and instant.
    if (g_drive) {
      g_drive->stop();
      g_drive->enable(false);
    }
    Serial.println("\n[ota] upload started, drive off");
  });

  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    static uint32_t lastLog = 0;
    if (millis() - lastLog < 500) return;
    lastLog = millis();
    Serial.printf("[ota] %u%%\n", total ? progress * 100U / total : 0U);
  });

  ArduinoOTA.onEnd([]() { Serial.println("\n[ota] done, restarting"); });

  ArduinoOTA.onError([](ota_error_t error) {
    g_active = false;
    Serial.printf("[ota] error %u\n", static_cast<unsigned>(error));
  });

  ArduinoOTA.begin();
  g_enabled = true;
  log.printf("[ota] ready: espota on udp %u, password required\n", OTA_PORT);
#else
  log.println("[ota] disabled: set OTA_PASSWORD in include/secrets.h");
#endif
}
void otaLoop() {
  if (g_enabled) {
    ArduinoOTA.handle();
  }
}

bool otaActive() { return g_active; }
