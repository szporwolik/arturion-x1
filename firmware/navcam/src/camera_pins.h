// Camera pin map for the Seeed Studio XIAO ESP32S3 Sense.
//
// Reduced from the upstream file `camera_pins.h` in the Arduino ESP32 core 4.0.0
// (Apache-2.0, (c) Espressif Systems), which carries the pin maps of about twenty
// boards. Only the XIAO ESP32S3 block is kept here -- it is the only board this
// project uses, and the file stays readable for someone learning the pinout.
//
// Upstream: https://github.com/espressif/arduino-esp32/blob/4.0.0/libraries/ESP32/examples/Camera/CameraWebServer/camera_pins.h
// Seeed pin table: https://wiki.seeedstudio.com/xiao_esp32s3_camera_usage/

#pragma once

#if defined(CAMERA_MODEL_XIAO_ESP32S3)
#define PWDN_GPIO_NUM  -1
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM  10
#define SIOD_GPIO_NUM  40
#define SIOC_GPIO_NUM  39

#define Y9_GPIO_NUM    48
#define Y8_GPIO_NUM    11
#define Y7_GPIO_NUM    12
#define Y6_GPIO_NUM    14
#define Y5_GPIO_NUM    16
#define Y4_GPIO_NUM    18
#define Y3_GPIO_NUM    17
#define Y2_GPIO_NUM    15
#define VSYNC_GPIO_NUM 38
#define HREF_GPIO_NUM  47
#define PCLK_GPIO_NUM  13

// The PDM microphones on the Sense expansion board, for later audio work.
#define MIC_PDM_CLK_GPIO_NUM   42
#define MIC_PDM_DATA_GPIO_NUM  41

#else
#error "This firmware only knows the Seeed Studio XIAO ESP32S3 Sense pin map."
#endif