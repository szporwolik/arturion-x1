// ARTURION-X1 navcam — build configuration and wiring constants.
//
// This file and main.cpp are our own code; nothing here is copied from another
// project. The pin numbers come from Seeed's published pin table for the XIAO
// ESP32S3 Sense expansion board:
//   https://wiki.seeedstudio.com/xiao_esp32s3_camera_usage/
//   https://wiki.seeedstudio.com/xiao_esp32s3_sense_mic/

#pragma once

#define NAVCAM_FW_VERSION "0.2.0"

// --------------------------------------------------------------------- camera
// The OV2640/OV3660 on the Sense expansion board, wired to fixed GPIOs.
#define CAM_PWDN_GPIO  -1
#define CAM_RESET_GPIO -1
#define CAM_XCLK_GPIO  10
#define CAM_SIOD_GPIO  40
#define CAM_SIOC_GPIO  39

#define CAM_Y9_GPIO  48
#define CAM_Y8_GPIO  11
#define CAM_Y7_GPIO  12
#define CAM_Y6_GPIO  14
#define CAM_Y5_GPIO  16
#define CAM_Y4_GPIO  18
#define CAM_Y3_GPIO  17
#define CAM_Y2_GPIO  15

#define CAM_VSYNC_GPIO 38
#define CAM_HREF_GPIO  47
#define CAM_PCLK_GPIO  13

#define CAM_XCLK_HZ     20000000
#define CAM_JPEG_QUALITY 16

// ------------------------------------------------------------ image settings
// Everything the panel can play with. Values follow the sensor's own ranges:
// brightness, contrast, saturation and sharpness run from -2 to +2, the colour
// effect is one of seven, mirror and flip are 0 or 1.
#define CAM_VIEW_MIN     -2
#define CAM_VIEW_MAX      2
#define CAM_EFFECT_COUNT  7

// ---------------------------------------------------------------- microphone
// Two PDM microphones on the expansion board.
#define MIC_PDM_CLK_GPIO   42
#define MIC_PDM_DATA_GPIO  41
#define MIC_SAMPLE_RATE    16000   // Hz, one channel, 16-bit
#define MIC_BLOCK_SAMPLES  256     // 16 ms per block

// ------------------------------------------------------------------- network
// The name this camera answers to. It follows the rover's own name
// (arturion-x1) plus the camera number the panel shows in the HUD, so a router
// client list reads as one family: arturion-x1, arturion-x1-cam01.
#define NAVCAM_HOSTNAME "arturion-x1-cam01"

// Three tiny servers: pages, video and sound. The stream has its own port so a
// long-lived MJPEG response can never block a still or the status page.
#define PORT_PAGES   80
#define PORT_STREAM  81
#define PORT_AUDIO   82

// Video pacing. The sensor can do ~25 fps at 640x480, which is 500 kB/s over
// Wi-Fi shared with the rover's telemetry; 15 fps is plenty for driving.
#define STREAM_TARGET_FPS 18

// How long to wait for the router before starting over.
#define WIFI_RETRY_MS 5000

// How long to look for the home network before falling back to the rover's AP.
#define WIFI_HOME_TIMEOUT_MS 12000
