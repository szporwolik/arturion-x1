#pragma once

// Template for firmware/core/include/secrets.h (which is gitignored).
// Copy this file to secrets.h and fill in your own values. Never commit
// real credentials to the repository.

// Wi-Fi password shared by the candidate networks below.
#define WIFI_PASS "replace-me"

// Candidate 2.4 GHz SSIDs, tried in the listed order after a scan. The
// ESP32-WROOM-32D cannot see 5 GHz networks, so a 5 GHz-only SSID will be
// skipped automatically. Any scanned SSID that starts with the same prefix as
// the first candidate is also tried, strongest signal first - that is what finds
// a phone hotspot whose name follows the router's.
//
// The rover has no access point of its own: away from home it joins a hotspot
// from a phone, so that hotspot's SSID and its password belong in these two
// defines. WIFI_PASS is shared by every candidate, so use the same password for
// the home router and the hotspot, or add a second build for the yard.
static const char* const kSsidCandidates[] = {"home-network", "home-network-2"};

// Firmware updates over Wi-Fi (ArduinoOTA / espota, UDP 3232). Leave this out
// and the OTA listener stays off, so nobody on the network can replace the
// rover's firmware. Use the same value as the OTA_PASSWORD environment
// variable when uploading:
//   $env:OTA_PASSWORD = "..."        (PowerShell)
//   export OTA_PASSWORD="..."        (bash)
#define OTA_PASSWORD "replace-me-three"
