// ARTURION-X1 navcam — build configuration and wiring constants.
//
// This file and main.cpp are our own code; nothing here is copied from another
// project. The pin numbers come from Seeed's published pin table for the XIAO
// ESP32S3 Sense expansion board:
//   https://wiki.seeedstudio.com/xiao_esp32s3_camera_usage/
//   https://wiki.seeedstudio.com/xiao_esp32s3_sense_mic/

#pragma once

// Both boards carry the same number, always: the rover's config.h says the same
// thing, and the footer prints both so a mismatch cannot go unnoticed.
#define NAVCAM_FW_VERSION "0.5.0"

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

#define CAM_XCLK_HZ     10000000
// JPEG quality, lower is better and bigger. 22 rather than 16: the picture is a
// driving aid, not a photograph, and on a shared 2.4 GHz channel every kilobyte
// of video is airtime the rover's control channel does not get.
#define CAM_JPEG_QUALITY 22

// ------------------------------------------------------------------- thermals
// This board runs hot inside a small printed case: 82.5 C on the die while
// streaming 12 fps with the sound on (measured 2026-12-06). Nothing in the frame
// path needs 240 MHz - the sensor hands over finished JPEGs and the ESP only
// copies them to the socket - so the clock is the cheapest heat to remove. The
// figure is a measurement, not a guess: it is only lowered after the frame rate
// and the picture have been re-measured at the new speed.
#define CAM_CPU_MHZ 80
// Transmit power. The default is about 19.5 dBm, which is more than this link
// ever needs (the router answers at -60 dBm from the same desk) and the power
// amplifier is one of the two hot parts of the board.
#define CAM_TX_POWER_DBM 11

// ------------------------------------------------------------ image settings
// Everything the panel can play with. Values follow the sensor's own ranges:
// brightness, contrast, saturation and sharpness run from -2 to +2, the colour
// effect is one of seven, mirror and flip are 0 or 1.
#define CAM_VIEW_MIN     -2
#define CAM_VIEW_MAX      2
#define CAM_EFFECT_COUNT  7

// ------------------------------------------------------------- stream format
// How many pixels the panel lets through the air. The number the panel sends is
// the index into this list: 0 Niska (QVGA), 1 Średnia (VGA), 2 Wysoka (SVGA).
// Every size is the sensor's own 4:3 window, so switching never changes what is
// in the picture, only how much detail travels.
#define CAM_SIZE_COUNT 3

// Digital zoom levels the panel offers. Zooming is done inside the sensor: a
// smaller readout window, the same number of output pixels, so it costs neither
// bandwidth nor processor time here.
#define CAM_ZOOM_MAX 3

// Whether the sensor survives that crop. On the OV3660 in the XIAO Sense
// expansion board it does not: set_res_raw() accepts the window, the stream runs
// for a couple of seconds and then esp_camera_fb_get() blocks inside the driver
// for ever — the picture freezes while /status still answers. Recovering needs
// esp_camera_deinit() while a task is blocked in it, which trips a FreeRTOS
// assert (xTaskRemoveFromEventList) and reboots the board. Measured on the
// hardware, 2026-12-02. So the crop stays off and the panel is told zoomOk:false;
// the chips grey out and say why instead of freezing the video.
#define CAM_ZOOM_ALLOWED 0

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
// Wi-Fi shared with the rover's telemetry; 12 fps is the compromise measured on
// this link - 18 fps of 800x600 (about 330 kB/s) took the rover's telemetry down
// from 10 Hz to 1.5 Hz and its socket writes from 6 ms to seconds.
#define STREAM_TARGET_FPS 12

// Dropping a viewer is the last resort, not the third option. This threshold used to
// be 2000 ms inline, which meant one congested frame - entirely normal at -75 dBm -
// ended the stream and the panel had to relink: that is the "rwanie polaczenia" the
// owner reported on 2026-12-05. A frame that takes seconds is a slow link; a socket
// that takes this long has stopped being a socket.
#define STREAM_FRAME_WRITE_LIMIT_MS 6000

// Adaptive quality. When a frame's write passes STREAM_CONGESTED_MS the link is short
// of air, so the next frames are encoded at a coarser quality instead of letting the
// queue grow until the connection breaks; after STREAM_CALM_FRAMES fast frames in a
// row it steps back towards CAM_JPEG_QUALITY. Quality numbers are inverted in this
// driver: higher is coarser.
#define STREAM_CONGESTED_MS 400
#define STREAM_QUALITY_MIN 10
#define STREAM_QUALITY_MAX 30
#define STREAM_CALM_FRAMES 20

// A socket that opens the stream port and then says nothing used to keep the port
// for ever: the picture belongs to whoever asks for /stream, but a silent newcomer
// blocked the next viewer from asking at all. It is closed after this long, and its
// request line is only read up to this many bytes, because a request that never
// ends is as useless as no request.
#define STREAM_REQUEST_TIMEOUT_MS 3000
#define STREAM_REQUEST_MAX 256

// How long a single join attempt waits before the loop tries again. The camera
// serves its ports either way; only the network is missing while this runs.
#define WIFI_RETRY_MS 5000

// How long the one join attempt in setup() waits for the router or the phone
// hotspot. There is no rover access point to fall back to, so a failure simply
// means "try again from the loop".
#define WIFI_HOME_TIMEOUT_MS 12000

// Camera health. A sensor that returns no frame for a short run of tries is
// presumed wedged: the driver is restarted, and if that happens repeatedly the
// board reboots rather than sit there blind.
#define CAM_FAILS_BEFORE_RECOVER   40   // ~ half a second of failed frames
#define CAM_RECOVERIES_BEFORE_REBOOT 3
// How long a frame grab may stay in flight before the watchdog decides the
// driver is wedged. A healthy grab at QVGA takes a few milliseconds; the number
// is generous so a slow full-resolution still is never mistaken for a freeze.
#define CAM_GRAB_TIMEOUT_MS        3000
