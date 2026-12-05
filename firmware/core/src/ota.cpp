#include "ota.h"

#include <ArduinoOTA.h>
#include <esp_ota_ops.h>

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
    // Which slot this write is going into, so a refused or failing update can be
    // explained instead of guessed at from the far end of a Wi-Fi link.
    const esp_partition_t* running = esp_ota_get_running_partition();
    const esp_partition_t* target = esp_ota_get_next_update_partition(nullptr);
    Serial.printf("\n[ota] upload started, drive off (running %s @0x%06x, target %s @0x%06x)\n",
                  running ? running->label : "?",
                  running ? static_cast<unsigned>(running->address) : 0U,
                  target ? target->label : "none",
                  target ? static_cast<unsigned>(target->address) : 0U);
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
    static const char* const names[] = {"auth", "begin", "connect", "receive", "end"};
    const unsigned index = static_cast<unsigned>(error);
    Serial.printf("[ota] error %u (%s)%s%s\n", index,
                  index < 5 ? names[index] : "?", Update.hasError() ? ": " : "",
                  Update.hasError() ? Update.errorString() : "");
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
