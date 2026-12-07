// Copy this file to secrets.h and fill in the Wi-Fi network.
// secrets.h is git-ignored: passwords never reach the repository.
//
// The camera is a plain client of the same network as the rover: the home
// router at home, a phone hotspot in the yard. The rover has no access point of
// its own any more, so there is nothing to fall back to - put the hotspot's SSID
// and password here for a session away from home (the same WIFI_PASS the rover
// uses, because a hotspot has one password for everything that joins it).

#pragma once

#define NAVCAM_HOME_SSID "twoja-siec-domowa"
#define NAVCAM_HOME_PASSWORD "haslo-domowe"
// Firmware updates over Wi-Fi (ArduinoOTA / espota, UDP 3232). Leave this out
// and the OTA listener stays off. The upload needs the same value in the
// OTA_PASSWORD environment variable:
//   $env:OTA_PASSWORD = "..."        (PowerShell)
//   export OTA_PASSWORD="..."        (bash)
#define NAVCAM_OTA_PASSWORD "zmien-mnie"