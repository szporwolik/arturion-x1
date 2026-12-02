#pragma once

// Template for firmware/core/include/secrets.h (which is gitignored).
// Copy this file to secrets.h and fill in your own values. Never commit
// real credentials to the repository.

// Wi-Fi password shared by the candidate networks below.
#define WIFI_PASS "replace-me"

// Candidate 2.4 GHz SSIDs, tried in the listed order after a scan. The
// ESP32-WROOM-32D cannot see 5 GHz networks, so a 5 GHz-only SSID will be
// skipped automatically. Any scanned SSID starting with "home-network" is also tried
// as a fallback, strongest signal first.
static const char* const kSsidCandidates[] = {"home-network", "home-network-2", "home-network-5g"};

// Fallback access point password (WPA2 requires at least 8 characters).
#define AP_PASSWORD "replace-me-too"

// Firmware updates over Wi-Fi (ArduinoOTA / espota, UDP 3232). Leave this out
// and the OTA listener stays off, so nobody on the network can replace the
// rover's firmware. Use the same value as the OTA_PASSWORD environment
// variable when uploading:
//   $env:OTA_PASSWORD = "..."        (PowerShell)
//   export OTA_PASSWORD="..."        (bash)
#define OTA_PASSWORD "replace-me-three"
