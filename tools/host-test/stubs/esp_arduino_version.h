#pragma once

// The real core is Arduino-ESP32 3.x. The firmware branches on this macro in
// drive.cpp, so the host build has to answer the same thing the board does.
#define ESP_ARDUINO_VERSION_MAJOR 3
#define ESP_ARDUINO_VERSION_MINOR 3
#define ESP_ARDUINO_VERSION_PATCH 0
