// ARTURION-X1 navcam — the camera and microphone head of the rover.
//
// This firmware is written for this project. It exposes four things on the
// local network, all of them plain HTTP on purpose, so a browser can read them
// without any library:
//
//   GET  :80/          a small page with the picture and the two addresses
//   GET  :80/status    one line of JSON: version, address, frame rate, mic level
//   GET  :80/capture   one JPEG still (the panel's snapshot and its plots)
//   GET  :81/stream    MJPEG, the live picture in the panel
//   GET  :82/audio.wav endless WAV of the microphone, 16 kHz mono
//
// Video and sound live on their own ports: an MJPEG response or a WAV stream
// never finishes, and a single-threaded server would then stop answering the
// still and the status page. Each server runs in its own task for the same
// reason.
//
// Everything here is 16-bit mono PCM straight from the PDM microphones. The
// microphones carry a constant offset (about 1630 counts on our board), so the
// mean of every block is subtracted before the samples are sent; without it the
// spectrum shows a huge spike at 0 Hz and the level meter reads the offset, not
// the room.

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <ESP_I2S.h>
#include <ArduinoOTA.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <lwip/sockets.h>

#include "esp_camera.h"

#include "config.h"
#include "grab_watch.h"

// Wi-Fi credentials live in src/secrets.h, which is git-ignored. Copy
// secrets.h.example and fill it in. The camera is a client of the same network
// the rover joins - the home router, or a phone hotspot with that SSID.
#if __has_include("secrets.h")
#include "secrets.h"
#endif
#ifndef NAVCAM_HOME_SSID
#define NAVCAM_HOME_SSID ""
#define NAVCAM_HOME_PASSWORD ""
#endif
#ifndef NAVCAM_OTA_PASSWORD
#define NAVCAM_OTA_PASSWORD ""
#endif

// ------------------------------------------------------------------- globals

static WebServer pagesServer(PORT_PAGES);
// A raw socket rather than a WebServer, deliberately: WebServer runs one handler
// to completion, so while a viewer streamed, every later request waited in the
// listen queue and a page reload could sit there for ever. This one accepts at
// will, which is what lets a new viewer take the port from an old one.
static WiFiServer streamServer(PORT_STREAM);
static WebServer audioServer(PORT_AUDIO);
static I2SClass I2S;

static volatile float g_micRms = 0;         // last block, 16-bit counts
static volatile uint32_t g_streamFps = 0;   // frames per second, video clients
static volatile uint32_t g_frames = 0;      // frames sent since boot
static volatile float g_captureMs = 0;      // average camera call
static volatile float g_writeMs = 0;        // average socket write
static volatile uint32_t g_frameBytes = 0;  // average JPEG size
static volatile bool g_viewer = false;      // someone is watching the stream
static volatile bool g_audioViewer = false; // someone is hearing the sound
static volatile uint32_t g_lastStatusMs = 0;// last time anybody asked how it is
static esp_reset_reason_t g_bootReason = ESP_RST_UNKNOWN;  // why this board last started
// Defined further down, next to the boot log that prints it; /status needs it
// too, so it is declared here.
static const char *resetReasonName(esp_reset_reason_t reason);

// The network we ended up on. Declared up here because /status reports it and
// it also drives the reconnect loop.
static String g_ssid;

// Set while an over-the-air update is running: the video task stops sending so
// the update gets the radio, and the picture simply freezes in the panel until
// the camera restarts on the new firmware.
static volatile bool g_otaActive = false;

// ------------------------------------------------------------ image settings

// The picture settings a child can reach from the panel. They are plain sensor
// values, so an explicit address such as
//   http://camera/settings?preset=night
// or
//   http://camera/settings?brightness=2&effect=1
// does the same thing the buttons do — useful when something needs checking.
struct ViewSettings {
  int brightness = 0;
  int contrast = 0;
  int saturation = 0;
  int sharpness = 0;
  int effect = 0;   // 0 none, 1 negative, 2 grayscale, 3 reddish, 4 greenish, 5 bluish, 6 sepia
  int mirror = 1;   // the raw picture is mirrored; this one reversal puts it right
  int flip = 0;     // measured by the operator 2026-12-05: mirror alone is the correct pair
  char preset[12] = "auto";
  // The exposure side of a preset. These live in sensor registers that a driver
  // rebuild puts back to their factory values, so they have to be remembered
  // here to survive a still, a size change or a recovery.
  int gainceiling = 3;   // GAINCEILING_16X, what "auto" asks for
  int ae_level = 0;
  int aec2 = 1;
  // False until a preset or an explicit setting has chosen them. A fresh boot
  // therefore leaves the sensor's own exposure defaults alone, exactly as before
  // these fields existed.
  bool exposureSet = false;
};

static ViewSettings g_view;

// ------------------------------------------------------------- stream format

// Two more numbers from the panel: how many pixels travel over Wi-Fi, and how
// much of the sensor the picture looks at. Both are handled by the sensor
// itself, so nothing is scaled or re-encoded on the ESP32.
struct StreamSettings {
  int size = 0;   // 0 low, 1 medium, 2 high - see CAM_SIZE_COUNT
  int zoom = 1;   // 1..CAM_ZOOM_MAX
};

static StreamSettings g_stream;
static bool g_zoomOk = true;    // the sensor accepted a cropped window
// Set once a crop has wedged the driver: from then on the panel is told the
// zoom is unavailable instead of being offered a button that freezes the picture.
static volatile bool g_zoomBroken = false;
static volatile uint16_t g_streamW = 0;   // what the last frame really measured
static volatile uint16_t g_streamH = 0;
// How much of the sensor width the running window covers, measured from the
// registers rather than assumed from the zoom number. The panel turns it into
// an angle: field of view = 2*atan(tan(full/2) * crop).
static volatile float g_windowCrop = 1.0f;
static volatile uint16_t g_windowW = 0;

static framesize_t streamFramesize() {
  switch (g_stream.size) {
    case 1: return FRAMESIZE_VGA;
    case 2: return FRAMESIZE_SVGA;
    default: return FRAMESIZE_QVGA;
  }
}

// One lock for everything that talks to the sensor. A frame is taken and given
// back inside it, so a rebuild can never free a buffer the stream still holds;
// a rebuild holds it while the camera is closed, which freezes the picture for
// a fraction of a second instead of tearing it.
//
// Every sensor call belongs to this contract. `esp_camera_sensor_get()` hands out
// a pointer into driver state that `esp_camera_deinit()` frees, so an unguarded
// set_* from the page server can land in a driver that another task is closing -
// which is why the settings path and the stream's quality restore take it too.
// Callers that already hold it use the `...Locked()` variants; the mutex is not
// recursive, and taking it twice in one call path is a deadlock.
static SemaphoreHandle_t g_camGate = nullptr;

static bool sensorLock(uint32_t timeoutMs) {
  if (g_camGate == nullptr) return false;
  return xSemaphoreTake(g_camGate, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
}

static void sensorUnlock() { xSemaphoreGive(g_camGate); }

// Everything a preset or a slider changes, applied to whichever sensor is open
// right now. The caller holds the gate.
static void applyViewLocked() {
  sensor_t *s = esp_camera_sensor_get();
  if (s == nullptr) return;
  s->set_brightness(s, g_view.brightness);
  s->set_contrast(s, g_view.contrast);
  s->set_saturation(s, g_view.saturation);
  s->set_sharpness(s, g_view.sharpness);
  s->set_special_effect(s, g_view.effect);
  s->set_hmirror(s, g_view.mirror);
  s->set_vflip(s, g_view.flip);
  // The exposure side only once somebody has chosen it: a driver rebuild puts
  // these registers back to their factory values, and a rover nobody has touched
  // must come up exactly as it did before these fields existed.
  if (g_view.exposureSet) {
    s->set_gainceiling(s, static_cast<gainceiling_t>(g_view.gainceiling));
    s->set_ae_level(s, g_view.ae_level);
    s->set_aec2(s, g_view.aec2);
  }
}

// The same, taking the gate itself: for the page server, which knows nothing
// about frames. It can wait: the stream holds the gate across one socket write,
// and a settings request that arrives at that instant is read a few milliseconds
// later rather than being dropped.
static bool applyView() {
  if (!sensorLock(5000)) {
    Serial.println("settings: the camera gate is held by a wedged frame - not applied");
    return false;
  }
  applyViewLocked();
  sensorUnlock();
  return true;
}

// Presets are bundles a seven-year-old can understand: "night" opens the gain
// and the exposure, "sunny" closes them, "auto" hands everything back to the
// sensor. They set the sliders too, so the panel always shows what is on. The
// values are stored first and applied second, so a driver rebuild later can put
// the same picture back.
static void applyViewPreset(const char *name) {
  strncpy(g_view.preset, name, sizeof(g_view.preset) - 1);
  g_view.preset[sizeof(g_view.preset) - 1] = 0;
  if (strcmp(name, "night") == 0) {
    g_view.brightness = 1;
    g_view.contrast = 0;
    g_view.saturation = 0;
    g_view.sharpness = 1;
    g_view.effect = 0;
    g_view.gainceiling = GAINCEILING_128X;
    g_view.ae_level = 2;
    g_view.aec2 = 1;
  } else if (strcmp(name, "dark") == 0) {
    g_view.brightness = 2;
    g_view.contrast = 1;
    g_view.saturation = 0;
    g_view.sharpness = 0;
    g_view.effect = 0;
    g_view.gainceiling = GAINCEILING_64X;
    g_view.ae_level = 1;
    g_view.aec2 = 0;
  } else if (strcmp(name, "sunny") == 0) {
    g_view.brightness = -1;
    g_view.contrast = 1;
    g_view.saturation = 0;
    g_view.sharpness = 0;
    g_view.effect = 0;
    g_view.gainceiling = GAINCEILING_8X;
    g_view.ae_level = -1;
    g_view.aec2 = 0;
  } else {
    // "auto": the sensor decides, the sliders sit in the middle.
    strncpy(g_view.preset, "auto", sizeof(g_view.preset));
    g_view.brightness = 0;
    g_view.contrast = 0;
    g_view.saturation = 0;
    g_view.sharpness = 0;
    g_view.effect = 0;
    g_view.gainceiling = GAINCEILING_16X;
    g_view.ae_level = 0;
    g_view.aec2 = 1;
  }
  g_view.exposureSet = true;
  applyView();
}

// -------------------------------------------------------------------- camera

// Rows and columns of the sensor window have to land on whole sensor steps,
// otherwise the picture tears along the edges.
#define CAM_X_ALIGN 8
#define CAM_Y_ALIGN 4

#if CAM_ZOOM_ALLOWED
static int alignDown(int value, int step) { return value - (value % step); }

// One 16-bit sensor register, read back through the driver's own accessor.
static bool sensorReg16(sensor_t *s, uint16_t reg, int &out) {
  if (s->get_reg == nullptr) return false;
  const int hi = s->get_reg(s, reg, 0xff);
  const int lo = s->get_reg(s, reg + 1, 0xff);
  if (hi < 0 || lo < 0) return false;
  out = (hi << 8) | lo;
  return true;
}

// Digital zoom done where it costs nothing: the sensor keeps reading at the
// resolution the driver just programmed and simply stops at new corners. A
// smaller window with the same number of output pixels means the JPEG is no
// bigger than before, so the viewer gets a genuinely closer look instead of an
// enlarged blur. The window registers are read back rather than assumed,
// because they differ between sensors and between binned and unbinned modes.
static bool applyZoomWindow(int zoom) {
  sensor_t *s = esp_camera_sensor_get();
  if (s == nullptr || s->set_res_raw == nullptr || s->get_reg == nullptr) return false;

  int sx, sy, ex, ey, ox, oy, hts, vts, outW, outH;
  if (!sensorReg16(s, 0x3800, sx) || !sensorReg16(s, 0x3802, sy)
      || !sensorReg16(s, 0x3804, ex) || !sensorReg16(s, 0x3806, ey)
      || !sensorReg16(s, 0x3808, outW) || !sensorReg16(s, 0x380A, outH)
      || !sensorReg16(s, 0x380C, hts) || !sensorReg16(s, 0x380E, vts)
      || !sensorReg16(s, 0x3810, ox) || !sensorReg16(s, 0x3812, oy)) {
    return false;
  }

  const int fullW = ex - sx + 1;
  const int fullH = ey - sy + 1;
  const int winW = alignDown(fullW / zoom, CAM_X_ALIGN);
  const int winH = alignDown(fullH / zoom, CAM_Y_ALIGN);
  if (winW < 32 || winH < 16) return false;

  const int nsx = sx + alignDown((fullW - winW) / 2, CAM_X_ALIGN);
  const int nsy = sy + alignDown((fullH - winH) / 2, CAM_Y_ALIGN);
  // Never ask the sensor to invent pixels: the output may shrink, not grow.
  int outX = alignDown(outW < winW ? outW : winW, 4);
  int outY = alignDown(outH < winH ? outH : winH, 4);
  if (outX < 32 || outY < 16) return false;

  const bool scale = (outX != winW) || (outY != winH);
  if (s->set_res_raw(s, nsx, nsy, nsx + winW - 1, nsy + winH - 1, ox, oy, hts, vts,
                     outX, outY, scale, false) != 0) {
    return false;
  }
  g_windowCrop = static_cast<float>(winW) / static_cast<float>(fullW);
  g_windowW = static_cast<uint16_t>(winW);
  Serial.printf("Zoom %dx: okno %dx%d, wyjscie %dx%d\n", zoom, winW, winH, outX, outY);
  return true;
}
#endif

// Opens the camera at one picture size. The driver sizes its frame buffers for
// whatever is asked here, so a new size — or a full-resolution still — means
// closing and opening the camera rather than turning a register.
//
// Every caller holds g_camGate, including setup(), so this function and
// applyViewLocked() below it are "locked" by contract.
static bool g_sensorDefaultsDone = false;   // per-boot defaults applied once

static bool startCamera(framesize_t fs, int zoom) {
  camera_config_t c = {};
  c.ledc_channel = LEDC_CHANNEL_0;
  c.ledc_timer = LEDC_TIMER_0;
  c.pin_pwdn = CAM_PWDN_GPIO;
  c.pin_reset = CAM_RESET_GPIO;
  c.pin_xclk = CAM_XCLK_GPIO;
  c.pin_sccb_sda = CAM_SIOD_GPIO;
  c.pin_sccb_scl = CAM_SIOC_GPIO;
  c.pin_d0 = CAM_Y2_GPIO;
  c.pin_d1 = CAM_Y3_GPIO;
  c.pin_d2 = CAM_Y4_GPIO;
  c.pin_d3 = CAM_Y5_GPIO;
  c.pin_d4 = CAM_Y6_GPIO;
  c.pin_d5 = CAM_Y7_GPIO;
  c.pin_d6 = CAM_Y8_GPIO;
  c.pin_d7 = CAM_Y9_GPIO;
  c.pin_vsync = CAM_VSYNC_GPIO;
  c.pin_href = CAM_HREF_GPIO;
  c.pin_pclk = CAM_PCLK_GPIO;
  c.xclk_freq_hz = CAM_XCLK_HZ;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = fs;
  c.jpeg_quality = CAM_JPEG_QUALITY;
  c.fb_count = psramFound() ? 2 : 1;
  c.fb_location = psramFound() ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;
  // Room for the whole JPEG. A buffer that is too small truncates the picture
  // instead of reporting an error, and a detailed 2 MP frame is a few hundred
  // kilobytes, so the slot is sized from the picture, not from a fixed guess.
  c.jpeg_buffer_size = static_cast<size_t>(resolution[fs].width) * resolution[fs].height / 2;

  if (esp_camera_init(&c) != ESP_OK) return false;

  sensor_t *s = esp_camera_sensor_get();
  if (s == nullptr) return false;

  // The OV3660 on this board is colour-heavy. Its mounting is handled by the
  // defaults in g_view: this used to force a vertical flip here on the assumption
  // that the module sat upside down, which fought the panel and turned a correct
  // picture upside down at every boot.
  //
  // The colour default is applied once, at the first init of this boot - not on
  // every rebuild. It used to be re-applied here, which meant a still (two
  // rebuilds) or a size change quietly threw away whatever saturation the
  // operator had chosen.
  if (!g_sensorDefaultsDone) {
    g_sensorDefaultsDone = true;
    if (s->id.PID == OV3660_PID) {
      g_view.saturation = -2;
    }
  }
  s->set_framesize(s, fs);
  // The caller holds the gate (setup takes it too): this is the same state a
  // rebuild is about to replace, so it must not take the lock again.
  applyViewLocked();

  g_zoomOk = true;
  g_windowCrop = 1.0f;
  g_windowW = 0;
#if !CAM_ZOOM_ALLOWED
  // The crop is refused by configuration, not by the sensor: see the note next
  // to CAM_ZOOM_ALLOWED. The panel is told at once — zoomOk:false in the very
  // first /status — so the chips are greyed before anyone clicks one.
  (void)zoom;
  g_zoomOk = false;
#else
  if (zoom > 1 && !applyZoomWindow(zoom)) {
    // A sensor that refuses the crop still shows a picture; the panel is told
    // (zoomOk) and greys the zoom buttons out instead of pretending.
    g_zoomOk = false;
    g_windowCrop = 1.0f;
    s->set_framesize(s, fs);   // put the full window back after a half-written crop
  }
#endif
  // A crop that already wedged the driver stays unavailable for the rest of the
  // session: every rebuild passes through here, and believing in itself again
  // would send the panel a second attempt at the same freeze.
  if (g_zoomBroken) g_zoomOk = false;
  return true;
}

// ---------------------------------------------------------------- camera health

// A sensor can stop answering without the board noticing: a brownout on the
// 3.3 V rail, a ribbon that moved, the ESP-IDF driver wedging after a long run.
// esp_camera then returns NULL frames for ever, which from the panel looks like
// a camera that is simply gone. So failures are counted, and after a short run
// of them the driver is torn down and started again; if that does not help
// either, the board restarts, because a camera that cannot see is no camera.
static volatile int g_captureFails = 0;
static volatile bool g_cameraOk = false;
static volatile uint32_t g_cameraRecoveries = 0;

// A grab that never returns is worse than a failed one: it holds g_camGate, and
// with it the whole camera — the stream port then answers with headers and says
// nothing for ever, while /capture and /preview report "camera busy". That is
// exactly what the digital zoom did on this board: the sensor accepted the
// window written into its registers and then left esp_camera_fb_get() waiting
// inside the driver. So every grab is stamped here and a watchdog tears the
// driver down when one has been in flight for too long.
//
// The "in flight" mark is a flag of its own, not a bit smuggled into the timestamp.
// It used to be `millis() | 1`, which for an even millisecond pointed one
// millisecond into the future: a watchdog reading it in that same millisecond got an
// age of about 4.29e9 ms and restarted a camera that was working perfectly well.
static volatile uint32_t g_grabSince = 0;    // millis() at the start of the grab
static volatile bool g_grabActive = false;   // a grab is inside the driver right now

static camera_fb_t *camGrab() {
  // Timestamp first, flag second: a reader that sees the flag set knows the stamp
  // already belongs to this grab.
  g_grabSince = millis();
  g_grabActive = true;
  camera_fb_t *fb = esp_camera_fb_get();
  g_grabActive = false;
  return fb;
}

static bool cameraUnhealthy() { return g_captureFails >= CAM_FAILS_BEFORE_RECOVER; }

static void cameraNoteResult(bool ok) {
  if (ok) {
    g_captureFails = 0;
    return;
  }
  g_captureFails += 1;
}

// Called from the streaming task, which is the only place that asks for frames
// continuously. Runs the recovery itself and never reboots while an update is
// being written. The caller must not hold the gate: the recovery needs it for
// the whole teardown, and a frame in flight would otherwise outlive it.
static void cameraRecoverIfNeeded() {
  if (!cameraUnhealthy() || g_otaActive) return;
  if (g_camGate == nullptr || xSemaphoreTake(g_camGate, pdMS_TO_TICKS(3000)) != pdTRUE) return;
  g_captureFails = 0;
  g_cameraRecoveries += 1;
  Serial.printf("camera is not delivering frames - restarting the driver (attempt %u)\n",
                static_cast<unsigned>(g_cameraRecoveries));
  esp_camera_deinit();
  delay(50);
  g_cameraOk = startCamera(streamFramesize(), g_stream.zoom);
  const bool gaveUp = !g_cameraOk && g_cameraRecoveries >= CAM_RECOVERIES_BEFORE_REBOOT;
  xSemaphoreGive(g_camGate);
  if (!g_cameraOk) {
    Serial.println("the camera did not come back after a driver restart");
    if (gaveUp) {
      Serial.println("restarting the board to start over");
      delay(200);
      ESP.restart();
    }
  }
}

// Rebuilds the camera for the current size and zoom. Called from the page
// server, so it may wait for the stream to finish the frame it is writing.
static bool applyStreamGeometry() {
  if (g_camGate == nullptr || xSemaphoreTake(g_camGate, pdMS_TO_TICKS(5000)) != pdTRUE) return false;
  esp_camera_deinit();
  delay(20);
  g_cameraOk = startCamera(streamFramesize(), g_stream.zoom);
  xSemaphoreGive(g_camGate);
  Serial.printf("stream: %ux%u, zoom %dx%s\n", resolution[streamFramesize()].width,
                resolution[streamFramesize()].height, g_stream.zoom,
                g_zoomOk ? "" : " (zoom unavailable)");
  return g_cameraOk;
}

// The watchdog for a grab that never comes back. A blocked grab holds g_camGate
// and with it the whole camera, so this is the last line of defence: it cannot
// free the driver without tripping a kernel assert, so it restarts the board,
// which brings the camera back with the crop switched off.
static void cameraWatchdogTask(void *) {
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(500));
    const uint32_t since = g_grabSince;
    const bool active = g_grabActive;
    if (g_otaActive || !grabLooksStuck(active, since, millis(), CAM_GRAB_TIMEOUT_MS)) continue;
    // Confirm it is the *same* grab still in flight before restarting: a grab that
    // finished while this task was waking up, or a new one that has just started,
    // must not cost the board a reboot.
    delay(50);
    if (!g_grabActive || g_grabSince != since) continue;
    // esp_camera_deinit() here would trip a FreeRTOS assert: a task is blocked
    // inside the driver, and removing a task from an event list in that state is
    // exactly what the kernel refuses to do (xTaskRemoveFromEventList). A reboot
    // is the only recovery that is known to bring the camera back.
    Serial.printf("camera: the frame grab has been in flight for %lu ms - restarting the board\n",
                  static_cast<unsigned long>(millis() - since));
    g_zoomBroken = true;
    delay(100);
    ESP.restart();
  }
}

// ---------------------------------------------------------------- microphone

static bool startMic() {
  I2S.setPinsPdmRx(MIC_PDM_CLK_GPIO, MIC_PDM_DATA_GPIO);
  return I2S.begin(I2S_MODE_PDM_RX, MIC_SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO);
}

// --------------------------------------------------------------- HTTP helpers

// A write to a socket whose peer stopped reading blocks for as long as lwIP
// likes, and a blocked handler holds its port forever (that is how the stream
// port died once and never came back). A send timeout turns the block into a
// short write, which every loop below already treats as "client gone".
template <typename ClientT>
static void limitSendTimeout(ClientT &client, uint32_t ms) {
  const int fd = client.fd();
  if (fd < 0) return;
  struct timeval tv;
  tv.tv_sec = ms / 1000;
  tv.tv_usec = (ms % 1000) * 1000;
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
}

// Every answer carries this header: it is what lets the panel read pixels and
// samples straight from the camera instead of asking the rover to relay them.
static void sendCorsHeader(WebServer &srv) {
  srv.sendHeader("Access-Control-Allow-Origin", "*");
}

static void sendText(WebServer &srv, int code, const char *type, const String &body) {
  sendCorsHeader(srv);
  srv.sendHeader("Cache-Control", "no-store");
  srv.send(code, type, body);
}

// --------------------------------------------------------------- HTTP routes

static void handleIndex() {
  String h;
  h += F("<!doctype html><meta charset=utf-8><title>ARTURION-X1 ");
  h += NAVCAM_HOSTNAME;
  h += F("</title>");
  h += F("<style>body{background:#070a0f;color:#e6edf6;font:14px/1.6 system-ui,sans-serif;margin:0;padding:18px}");
  h += F("code{color:#f0a96e}img{display:block;width:100%;max-width:960px;margin:14px 0;");
  h += F("border:1px solid #1d2a3a;border-radius:8px}#lvl{font-weight:700}</style>");
  h += F("<h1>ARTURION-X1 ");
  h += NAVCAM_HOSTNAME;
  h += F("</h1><p>");
  h += F("<b>Name</b>: <code>http://");
  h += NAVCAM_HOSTNAME;
  h += F(".local</code><br><b>Stream</b>: <code>http://");
  h += WiFi.localIP().toString();
  h += F(":");
  h += String(PORT_STREAM);
  h += F("/stream</code><br><b>Still</b>: <code>http://");
  h += WiFi.localIP().toString();
  h += F("/capture</code><br><b>Sound</b>: <code>http://");
  h += WiFi.localIP().toString();
  h += F(":");
  h += String(PORT_AUDIO);
  h += F("/audio.wav</code></p><img src=\"http://");
  h += WiFi.localIP().toString();
  h += F(":");
  h += String(PORT_STREAM);
  h += F("/stream\" alt=\"stream\"><p>Microphone level: <span id=lvl>---</span></p>");
  h += F("<script>setInterval(function(){fetch('/status').then(function(r){return r.json()})");
  h += F(".then(function(d){document.getElementById('lvl').textContent=d.micRms+' / 32767'})},500)</script>");
  sendText(pagesServer, 200, "text/html; charset=utf-8", h);
}

static void handleStatus() {
  g_lastStatusMs = millis();
  String j = F("{\"fw\":\"");
  j += NAVCAM_FW_VERSION;
  j += F("\",\"host\":\"");
  j += NAVCAM_HOSTNAME;
  j += F("\",\"ota\":\"");
  const esp_partition_t *running = esp_ota_get_running_partition();
  j += running ? running->label : "?";
  j += F("\",\"ip\":\"");
  j += WiFi.localIP().toString();
  j += F("\",\"rssi\":");
  j += String(WiFi.RSSI());
  j += F(",\"uptime\":");
  j += String(millis() / 1000UL);
  j += F(",\"fps\":");
  j += String((uint32_t)g_streamFps);
  j += F(",\"frames\":");
  j += String((uint32_t)g_frames);
  j += F(",\"captureMs\":");
  j += String((int)g_captureMs);
  j += F(",\"writeMs\":");
  j += String((int)g_writeMs);
  j += F(",\"micRms\":");
  j += String((int)g_micRms);
  j += F(",\"heap\":");
  j += String(ESP.getFreeHeap());
  j += F(",\"heapTotal\":");
  j += String(ESP.getHeapSize());
  j += F(",\"heapMin\":");
  j += String(ESP.getMinFreeHeap());
  j += F(",\"psramFree\":");
  j += String(ESP.getFreePsram());
  j += F(",\"psramTotal\":");
  j += String(ESP.getPsramSize());
  j += F(",\"ssid\":\"");
  j += g_ssid;
  j += F("\",\"viewer\":");
  j += g_viewer ? F("true") : F("false");
  j += F(",\"frameBytes\":");
  j += String((uint32_t)g_frameBytes);
  j += F(",\"quality\":");
  j += String(CAM_JPEG_QUALITY);
  j += F(",\"targetFps\":");
  j += String(STREAM_TARGET_FPS);
  j += F(",\"size\":");
  j += String(g_stream.size);
  j += F(",\"zoom\":");
  j += String(g_stream.zoom);
  j += F(",\"zoomOk\":");
  j += g_zoomOk ? F("true") : F("false");
  j += F(",\"crop\":");
  j += String((double)g_windowCrop, 3);
  j += F(",\"winW\":");
  j += String((unsigned)g_windowW);
  j += F(",\"w\":");
  j += String((unsigned)g_streamW);
  j += F(",\"h\":");
  j += String((unsigned)g_streamH);
  j += F(",\"tempC\":");
  j += String(temperatureRead(), 1);
  j += F(",\"reset\":\"");
  j += resetReasonName(g_bootReason);
  j += F("\"");
  j += F(",\"cpuMhz\":");
  j += String(getCpuFrequencyMhz());
  j += F("}");
  sendText(pagesServer, 200, "application/json", j);
}

// Reads and changes the picture settings. With no arguments it reports what is
// on right now, with arguments it applies them, so the panel needs one URL:
//   /settings
//   /settings?preset=night
//   /settings?brightness=1&sharpness=2&effect=2
static void handleSettings() {
  bool touched = false;
  // What the state was, so a change that cannot be applied can be undone instead of
  // being reported as if it had happened. The panel repeats nothing, so an answer
  // that says "sure" for a setting the sensor never took is a lie the operator only
  // notices as a picture that does not match the sliders.
  const ViewSettings viewBefore = g_view;
  const StreamSettings streamBefore = g_stream;

  if (pagesServer.hasArg("preset")) {
    applyViewPreset(pagesServer.arg("preset").c_str());
    touched = true;
  }
  const struct {
    const char *name;
    int *value;
    int lo;
    int hi;
    // Does setting this field by hand leave the named presets behind? The five
    // picture sliders and the colour filter do - they are the picture. Mirror and
    // flip are orientation, which no preset touches, so turning the camera
    // upside down must not quietly drop a running "night" or "auto".
    bool demotes;
  } fields[] = {
    {"brightness", &g_view.brightness, CAM_VIEW_MIN, CAM_VIEW_MAX, true},
    {"contrast", &g_view.contrast, CAM_VIEW_MIN, CAM_VIEW_MAX, true},
    {"saturation", &g_view.saturation, CAM_VIEW_MIN, CAM_VIEW_MAX, true},
    {"sharpness", &g_view.sharpness, CAM_VIEW_MIN, CAM_VIEW_MAX, true},
    {"effect", &g_view.effect, 0, CAM_EFFECT_COUNT - 1, true},
    {"mirror", &g_view.mirror, 0, 1, false},
    {"flip", &g_view.flip, 0, 1, false},
  };
  for (const auto &f : fields) {
    if (!pagesServer.hasArg(f.name)) continue;
    int value = pagesServer.arg(f.name).toInt();
    if (value < f.lo) value = f.lo;
    if (value > f.hi) value = f.hi;
    *f.value = value;
    // Anything set by hand that presets own is no longer one of the named presets.
    if (f.demotes && strcmp(g_view.preset, "manual") != 0) {
      strncpy(g_view.preset, "manual", sizeof(g_view.preset));
    }
    touched = true;
  }

  // Picture size and zoom change how the sensor is opened, so they get their
  // own request once the values are in: a rebuild costs a fraction of a second
  // and should not happen for a slider.
  bool geometry = false;
  if (pagesServer.hasArg("size")) {
    const int value = constrain(pagesServer.arg("size").toInt(), 0, CAM_SIZE_COUNT - 1);
    if (value != g_stream.size) {
      g_stream.size = value;
      geometry = true;
    }
  }
  if (pagesServer.hasArg("zoom")) {
    int value = constrain(pagesServer.arg("zoom").toInt(), 1, CAM_ZOOM_MAX);
    // The crop once wedged this sensor (or is switched off for it), so the only
    // honest answer is 1x: the panel greys the buttons and says why instead of
    // freezing the picture.
    if (value > 1 && (!CAM_ZOOM_ALLOWED || g_zoomBroken)) value = 1;
    if (value != g_stream.zoom) {
      g_stream.zoom = value;
      geometry = true;
    }
  }

  bool applied = true;
  if (touched) applied = applyView() && applied;
  if (geometry) applied = applyStreamGeometry() && applied;
  if (!applied) {
    // Put the stored state back the way it was: an unapplied setting that stays in
    // the struct is one the panel shows, believes and cannot repeat, because the
    // next request that carries the same value finds "nothing changed".
    g_view = viewBefore;
    g_stream = streamBefore;
    Serial.println("settings: not applied (camera busy) - kept the previous values");
  }

  String j = F("{\"preset\":\"");
  j += g_view.preset;
  j += F("\",\"brightness\":");
  j += String(g_view.brightness);
  j += F(",\"contrast\":");
  j += String(g_view.contrast);
  j += F(",\"saturation\":");
  j += String(g_view.saturation);
  j += F(",\"sharpness\":");
  j += String(g_view.sharpness);
  j += F(",\"effect\":");
  j += String(g_view.effect);
  j += F(",\"mirror\":");
  j += String(g_view.mirror);
  j += F(",\"flip\":");
  j += String(g_view.flip);
  j += F(",\"size\":");
  j += String(g_stream.size);
  j += F(",\"zoom\":");
  j += String(g_stream.zoom);
  j += F(",\"zoomOk\":");
  j += g_zoomOk ? F("true") : F("false");
  j += F(",\"applied\":");
  j += applied ? F("true") : F("false");
  j += F("}");
  sendText(pagesServer, 200, "application/json", j);
}

// One frame at whatever size the stream is running, with no rebuild and no
// wait: this is what the panel's brightness and motion plots read when they
// cannot take pixels from the live canvas. `/capture` is the opposite — it
// opens the camera at full resolution for a photograph — and using that for
// plots would freeze the video once a second.
static void handlePreview() {
  bool served = false;
  if (g_camGate != nullptr && xSemaphoreTake(g_camGate, pdMS_TO_TICKS(3000)) == pdTRUE) {
    camera_fb_t *fb = camGrab();
    if (fb != nullptr) {
      auto client = pagesServer.client();
      client.setNoDelay(true);
      limitSendTimeout(client, 3000);
      client.printf(
        "HTTP/1.1 200 OK\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n"
        "Cache-Control: no-store\r\nAccess-Control-Allow-Origin: *\r\nConnection: close\r\n\r\n",
        static_cast<unsigned>(fb->len));
      client.write(fb->buf, fb->len);
      esp_camera_fb_return(fb);
      served = true;
    }
    xSemaphoreGive(g_camGate);
  }
  cameraNoteResult(served);
  if (!served) sendText(pagesServer, 503, "text/plain; charset=utf-8", "camera busy");
}

// A still is worth a short freeze of the stream: the camera is opened at its
// full resolution, given a few frames to settle its exposure, and then put back
// to the size the panel is watching. The JPEG is copied out before the camera
// is closed again, so the copy can be sent slowly without holding the sensor.
static void handleCapture() {
  uint8_t *jpeg = nullptr;
  size_t jpegLen = 0;

  if (g_camGate != nullptr && xSemaphoreTake(g_camGate, pdMS_TO_TICKS(5000)) == pdTRUE) {
    framesize_t maxFs = FRAMESIZE_UXGA;
    sensor_t *s = esp_camera_sensor_get();
    if (s != nullptr) {
      const camera_sensor_info_t *info = esp_camera_sensor_get_info(&s->id);
      if (info != nullptr) maxFs = info->max_size;
    }
    // Above UXGA the sensor interpolates; a still that is only bigger on paper
    // is not worth the memory.
    if (maxFs > FRAMESIZE_UXGA) maxFs = FRAMESIZE_UXGA;

    esp_camera_deinit();
    delay(20);
    if (startCamera(maxFs, g_stream.zoom)) {
      camera_fb_t *fb = nullptr;
      for (int i = 0; i < 3; i++) {           // let the auto-exposure catch up
        fb = camGrab();
        if (fb != nullptr) esp_camera_fb_return(fb);
      }
      fb = camGrab();
      if (fb != nullptr) {
        jpeg = static_cast<uint8_t *>(heap_caps_malloc(fb->len, MALLOC_CAP_SPIRAM));
        if (jpeg == nullptr) jpeg = static_cast<uint8_t *>(malloc(fb->len));
        if (jpeg != nullptr) {
          memcpy(jpeg, fb->buf, fb->len);
          jpegLen = fb->len;
        }
        esp_camera_fb_return(fb);
      }
      esp_camera_deinit();
      delay(20);
    }
    g_cameraOk = startCamera(streamFramesize(), g_stream.zoom);
    xSemaphoreGive(g_camGate);
    Serial.printf("still: %u B at %ux%u\n", (unsigned)jpegLen,
                  resolution[maxFs].width, resolution[maxFs].height);
  }

  if (jpeg == nullptr) {
    sendText(pagesServer, 503, "text/plain; charset=utf-8", "camera busy");
    return;
  }

  auto client = pagesServer.client();
  client.setNoDelay(true);
  limitSendTimeout(client, 8000);
  client.printf(
    "HTTP/1.1 200 OK\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n"
    "Cache-Control: no-store\r\nAccess-Control-Allow-Origin: *\r\nConnection: close\r\n\r\n",
    static_cast<unsigned>(jpegLen));
  client.write(jpeg, jpegLen);
  free(jpeg);
}

// ------------------------------------------------------------------- streaming

// The real size of a JPEG, straight from its frame header. The driver fills
// camera_fb_t::width/height from the framesize it was asked for, which is what
// the sensor was told, not what a cropped window actually produced.
static bool jpegSize(const uint8_t *buf, size_t len, uint16_t &width, uint16_t &height) {
  if (len < 16 || buf[0] != 0xFF || buf[1] != 0xD8) return false;
  size_t i = 2;
  while (i + 9 < len) {
    if (buf[i] != 0xFF) {
      i++;
      continue;
    }
    const uint8_t marker = buf[i + 1];
    // Standalone markers carry no length; the scan itself has no more headers.
    if (marker == 0x01 || marker == 0xD8 || (marker >= 0xD0 && marker <= 0xD7)) {
      i += 2;
      continue;
    }
    if (marker == 0xDA || marker == 0xD9) return false;
    const size_t segLen = (static_cast<size_t>(buf[i + 2]) << 8) | buf[i + 3];
    // SOF0–SOF15, minus the three markers that are not frame headers.
    if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
      const uint16_t h = static_cast<uint16_t>((buf[i + 5] << 8) | buf[i + 6]);
      const uint16_t w = static_cast<uint16_t>((buf[i + 7] << 8) | buf[i + 8]);
      if (w == 0 || h == 0) return false;
      width = w;
      height = h;
      return true;
    }
    if (segLen < 2) return false;
    i += 2 + segLen;
  }
  return false;
}

// The path out of a request line: "GET /stream HTTP/1.1" -> "/stream". Empty when
// the line is not a request at all.
static String requestPath(const String &line) {
  String clean = line;
  while (clean.length() > 0 && (clean.endsWith("\r") || clean.endsWith("\n"))) {
    clean.remove(clean.length() - 1);
  }
  const int firstSpace = clean.indexOf(' ');
  const int secondSpace = firstSpace < 0 ? -1 : clean.indexOf(' ', firstSpace + 1);
  return (firstSpace > 0 && secondSpace > firstSpace)
             ? clean.substring(firstSpace + 1, secondSpace)
             : String();
}

// Reads the request line and throws the headers away. The stream lives on a raw
// socket, so the path has to be read by hand - a browser always sends the full
// request, and reading it keeps the socket honest before the first frame.
static bool readStreamRequest(WiFiClient &client, String &path) {
  if (!client.connected()) return false;
  path = requestPath(client.readStringUntil('\n'));
  const uint32_t deadline = millis() + 2000;
  while (millis() < deadline) {
    String header = client.readStringUntil('\n');
    if (header.length() == 0 || header == "\r") break;
  }
  return path.length() > 0;
}

// One frame held in PSRAM, reused for every frame of a session. It is what lets
// the sensor gate go before the socket write: a viewer that reads slowly used to
// keep the camera for the whole send, and /settings and /capture queued behind it
// for no reason that has anything to do with the camera.
static uint8_t *g_frameCopy = nullptr;
static size_t g_frameCopySize = 0;

static bool ensureFrameCopy(size_t bytes) {
  if (g_frameCopy != nullptr && g_frameCopySize >= bytes) return true;
  uint8_t *bigger = static_cast<uint8_t *>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM));
  if (bigger == nullptr) bigger = static_cast<uint8_t *>(malloc(bytes));
  if (bigger == nullptr) {
    Serial.printf("stream: no room for a %u byte frame copy\n", static_cast<unsigned>(bytes));
    return false;
  }
  if (g_frameCopy != nullptr) free(g_frameCopy);
  g_frameCopy = bigger;
  g_frameCopySize = bytes;
  return true;
}

// A response that never ends cannot go through WebServer::send(), which would
// want a length first, so the status line and headers are written by hand.
static void serveStream(WiFiClient &client, WiFiClient &newcomer, String &carried) {
  String path;
  if (carried.length() > 0) {
    // The request line was already read while looking for a takeover, so it must
    // not be read again: the socket has moved past it.
    path = requestPath(carried);
    carried = String();
    const uint32_t deadline = millis() + 2000;
    while (millis() < deadline) {
      String header = client.readStringUntil('\n');
      if (header.length() == 0 || header == "\r") break;
    }
  } else if (!readStreamRequest(client, path)) {
    client.stop();
    return;
  }
  if (path != "/stream") {
    const String body = "only /stream here";
    String head = "HTTP/1.1 404 Not Found\r\nContent-Type: text/plain; charset=utf-8\r\n"
                  "Access-Control-Allow-Origin: *\r\nCache-Control: no-store\r\n"
                  "Connection: close\r\nContent-Length: " + String(body.length()) + "\r\n\r\n" + body;
    client.write(reinterpret_cast<const uint8_t *>(head.c_str()), head.length());
    client.stop();
    return;
  }
  // Without this, Nagle holds every small header write for ~40 ms and the
  // frame rate collapses regardless of the target.
  client.setNoDelay(true);
  limitSendTimeout(client, 3000);

  client.printf(
    "HTTP/1.1 200 OK\r\nContent-Type: multipart/x-mixed-replace; boundary=frame\r\n"
    "Cache-Control: no-store\r\nAccess-Control-Allow-Origin: *\r\nConnection: close\r\n\r\n");

  const uint32_t minIntervalMs = 1000 / STREAM_TARGET_FPS;
  uint32_t windowStart = millis();
  uint32_t windowFrames = 0;
  bool firstPart = true;
  g_viewer = true;
  // Why this session ended, printed once: a stream that dies every few seconds and a
  // stream that was closed by the panel look identical from the outside otherwise.
  const char *endReason = "client closed the socket";
  uint8_t streamQuality = CAM_JPEG_QUALITY;
  uint16_t calmFrames = 0;
  uint32_t lastBodyMs = 0;   // the previous frame's write time, for the quality step
  // A connection that has not spoken yet. The panel probes more than one address
  // before it settles on one, and a probe is a socket that connects and is dropped
  // without a request: taking over on the bare connection would let a probe kill
  // the stream that is actually on screen, which is how the panel spent a minute
  // bouncing between two addresses. A newcomer is only believed once it has asked
  // for /stream, and one that says nothing, says something else, or hangs up is
  // turned away without the running session noticing.
  WiFiClient pending;
  String pendingLine;
  uint32_t pendingSinceMs = 0;

  while (client.connected()) {
    // A viewer that wants the port takes it, and it has to happen from inside the
    // loop: this function owns the task for the whole session, so a reload could
    // never be accepted while an old socket was still being served.
    if (!pending) {
      pending = streamServer.accept();
      if (pending) {
        pendingSinceMs = millis();
        pendingLine = String();
      }
    }
    if (pending) {
      // Gather at most one request line, and only what has already arrived: the
      // read must never wait, because the frame loop is what keeps the picture on
      // the screen of whoever is watching now.
      while (pending.available() > 0 && (size_t)pendingLine.length() < STREAM_REQUEST_MAX) {
        const int c = pending.read();
        if (c < 0) break;
        pendingLine += static_cast<char>(c);
        if (c == '\n') break;
      }
      if (pendingLine.indexOf('\n') >= 0) {
        if (requestPath(pendingLine) == "/stream") {
          newcomer = pending;
          pending = WiFiClient();
          carried = pendingLine;   // the new session continues where this one stopped
          pendingLine = String();
          endReason = "a new viewer took over";
          break;
        }
        // Anything else on the stream port is a probe or a mistake; it is answered
        // here so it costs the session on screen nothing at all.
        const String body = "only /stream here";
        const String head = "HTTP/1.1 404 Not Found\r\nContent-Type: text/plain; charset=utf-8\r\n"
                            "Access-Control-Allow-Origin: *\r\nCache-Control: no-store\r\n"
                            "Connection: close\r\nContent-Length: " + String(body.length()) + "\r\n\r\n" + body;
        pending.write(reinterpret_cast<const uint8_t *>(head.c_str()), head.length());
        pending.stop();
        pending = WiFiClient();
        pendingLine = String();
      } else if (!pending.connected()
                 || (size_t)pendingLine.length() >= STREAM_REQUEST_MAX
                 || millis() - pendingSinceMs >= STREAM_REQUEST_TIMEOUT_MS) {
        // A socket that opened the port and then went quiet is closed before it can
        // hold the port hostage; the stream on screen never learns about it.
        Serial.printf("stream: newcomer closed (%u bytes, %u ms)\n",
                      (unsigned)pendingLine.length(), (unsigned)(millis() - pendingSinceMs));
        pending.stop();
        pending = WiFiClient();
        pendingLine = String();
      }
    }
    // During an over-the-air update the radio belongs to the update: the panel
    // keeps the last picture on screen until the camera restarts.
    if (g_otaActive) {
      endReason = "OTA update";
      break;
    }

    // The gate stays held from taking a frame to giving it back, so a rebuild
    // (a new size, a zoom, a full-resolution still) can never close the camera
    // under a buffer the socket is still writing from.
    if (xSemaphoreTake(g_camGate, pdMS_TO_TICKS(3000)) != pdTRUE) {
      delay(5);
      continue;
    }

    const uint32_t cycleStart = millis();

    // Capture first, wait afterwards. Waiting before the capture would mean
    // handing the viewer a frame up to one interval old before the shutter even
    // opened; this way the picture is as fresh as the link allows.
    const uint32_t capStart = micros();
    camera_fb_t *fb = camGrab();
    const uint32_t capEnd = micros();
    if (fb == nullptr) {
      xSemaphoreGive(g_camGate);
      cameraNoteResult(false);
      // A wedged sensor is not going to heal by waiting: tear the driver down
      // and start it again, right here in the loop that needs it.
      cameraRecoverIfNeeded();
      delay(5);
      continue;
    }
    cameraNoteResult(true);

    // The driver reports the size it was asked for, which is not the size a
    // cropped window produces, so the numbers behind the frame come from the
    // JPEG itself.
    uint16_t frameW = 0, frameH = 0;
    const size_t frameBytes = fb->len;
    if (jpegSize(fb->buf, frameBytes, frameW, frameH)) {
      g_streamW = frameW;
      g_streamH = frameH;
    }

    // Copy the frame out of the driver buffer before letting go of it. The socket
    // write below takes as long as the viewer's link takes, and holding the sensor
    // for that long made a slow viewer block /settings and /capture for seconds -
    // the gate is for the camera, not for the network.
    const bool copied = ensureFrameCopy(frameBytes);
    if (copied) memcpy(g_frameCopy, fb->buf, frameBytes);
    esp_camera_fb_return(fb);

    // The quality step happens while the gate is still held: set_quality() goes into
    // the same driver state that a size change rebuilds, and touching it from this
    // task without the gate is how a stream and a rebuild collide. It is decided
    // from the previous frame's write time, because this frame has not been written
    // yet - one frame of lag on a slow-moving adjustment, and the write is what the
    // adjustment is about.
    if (lastBodyMs > STREAM_CONGESTED_MS) {
      calmFrames = 0;
      if (streamQuality < STREAM_QUALITY_MAX) {
        streamQuality += 2;
        if (streamQuality > STREAM_QUALITY_MAX) streamQuality = STREAM_QUALITY_MAX;
        sensor_t *sensor = esp_camera_sensor_get();
        if (sensor != nullptr) sensor->set_quality(sensor, streamQuality);
        Serial.printf("stream: %u ms per frame, quality -> %u\n", (unsigned)lastBodyMs,
                      (unsigned)streamQuality);
      }
    } else if (streamQuality > CAM_JPEG_QUALITY) {
      calmFrames += 1;
      if (calmFrames >= STREAM_CALM_FRAMES) {
        calmFrames = 0;
        streamQuality -= 1;
        if (streamQuality < CAM_JPEG_QUALITY) streamQuality = CAM_JPEG_QUALITY;
        sensor_t *sensor = esp_camera_sensor_get();
        if (sensor != nullptr) sensor->set_quality(sensor, streamQuality);
        Serial.printf("stream: calm again, quality -> %u\n", (unsigned)streamQuality);
      }
    }
    xSemaphoreGive(g_camGate);

    if (!copied) {
      // No buffer to hand the socket: dropping the frame is the honest answer, and
      // the sensor is already back in other people's hands.
      endReason = "no room to copy a frame";
      break;
    }

    // One write for the boundary and the headers, one for the JPEG. The
    // trailing CRLF belongs to the next boundary, so a frame costs two writes
    // instead of three.
    char header[128];
    const int headerLen = snprintf(header, sizeof(header),
                                   "%s--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",
                                   firstPart ? "" : "\r\n", static_cast<unsigned>(frameBytes));
    firstPart = false;
    client.write(reinterpret_cast<const uint8_t *>(header), headerLen);

    const uint32_t bodyStart = micros();
    const size_t bodyWritten = client.write(g_frameCopy, frameBytes);
    const uint32_t bodyMs = (micros() - bodyStart) / 1000;
    lastBodyMs = bodyMs;
    if (bodyWritten != frameBytes) {
      endReason = "client left mid-frame";
      break;
    }
    if (bodyMs > STREAM_FRAME_WRITE_LIMIT_MS) {
      // Only a socket that has stopped moving is dropped. A slow frame at a weak
      // signal is what the adaptive quality above is for.
      endReason = "socket stopped moving";
      break;
    }
    const uint32_t writeEnd = micros();

    g_captureMs = g_captureMs * 0.8f + (capEnd - capStart) / 1000.0f * 0.2f;
    g_writeMs = g_writeMs * 0.8f + (writeEnd - capEnd) / 1000.0f * 0.2f;
    g_frameBytes = (uint32_t)((float)g_frameBytes * 0.8f + (float)bodyWritten * 0.2f);

    windowFrames++;
    g_frames = g_frames + 1;

    if (millis() - windowStart >= 1000) {
      g_streamFps = windowFrames * 1000UL / (millis() - windowStart);
      windowStart = millis();
      windowFrames = 0;
    }

    const uint32_t spent = millis() - cycleStart;
    if (spent < minIntervalMs) delay(minIntervalMs - spent);
  }
  client.stop();
  g_streamFps = 0;
  g_viewer = false;
  // The quality is a shared sensor setting, so hand it back the way it was found -
  // otherwise one congested session leaves the next viewer with a coarser picture.
  // Under the gate like every other sensor write: a rebuild in the page task may
  // be closing the driver at this instant, and set_quality() reaches into it.
  if (streamQuality != CAM_JPEG_QUALITY && sensorLock(3000)) {
    sensor_t *sensor = esp_camera_sensor_get();
    if (sensor != nullptr) sensor->set_quality(sensor, CAM_JPEG_QUALITY);
    sensorUnlock();
  }
  Serial.printf("stream: closed (%s), %u frames, last quality %u\n", endReason,
                (unsigned)g_frames, (unsigned)streamQuality);
}

static void handleAudio() {
  auto client = audioServer.client();
  if (!client) return;
  client.setNoDelay(true);
  limitSendTimeout(client, 3000);
  Serial.println("audio: new client");
  g_audioViewer = true;

  // Chunked on purpose: the stream has no end, and a browser that is given a
  // Content-Length (or a WAV header claiming a size) waits for it or gives up.
  client.printf(
    "HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\nTransfer-Encoding: chunked\r\n"
    "Accept-Ranges: none\r\nCache-Control: no-store\r\n"
    "Access-Control-Allow-Origin: *\r\nConnection: close\r\n\r\n");

  // WAV header, sent as the first chunk. Both sizes say "unknown" — they cannot
  // be known in advance, and the header has to be exactly 44 bytes.
  const uint32_t dataBytes = 0xFFFFFFFFu;
  const uint32_t riffBytes = 0xFFFFFFFFu;
  const uint16_t channels = 1, bits = 16;
  const uint32_t rate = MIC_SAMPLE_RATE, byteRate = MIC_SAMPLE_RATE * 2;
  const uint32_t blockAlign = 2;
  const uint32_t fmtLen = 16;
  const uint16_t pcm = 1;

  uint8_t header[44];
  memcpy(header + 0, "RIFF", 4);
  memcpy(header + 4, &riffBytes, 4);
  memcpy(header + 8, "WAVEfmt ", 8);
  memcpy(header + 16, &fmtLen, 4);
  memcpy(header + 20, &pcm, 2);
  memcpy(header + 22, &channels, 2);
  memcpy(header + 24, &rate, 4);
  memcpy(header + 28, &byteRate, 4);
  memcpy(header + 32, &blockAlign, 2);
  memcpy(header + 34, &bits, 2);
  memcpy(header + 36, "data", 4);
  memcpy(header + 40, &dataBytes, 4);

  client.printf("%X\r\n", static_cast<unsigned>(sizeof(header)));
  client.write(header, sizeof(header));
  client.print("\r\n");

  int16_t block[MIC_BLOCK_SAMPLES];
  uint32_t lastProgress = millis();
  const uint32_t sessionStart = millis();
  uint32_t sentBytes = 0;
  const char *endReason = "client closed";
  while (client.connected()) {
    if (g_otaActive) {
      endReason = "OTA update";
      break;
    }
    const size_t got = I2S.readBytes(reinterpret_cast<char *>(block), sizeof(block));
    const size_t count = got / sizeof(int16_t);
    if (count == 0) {
      delay(1);
      if (millis() - lastProgress > 5000) {
        endReason = "no samples";
        break;
      }
      continue;
    }
    // Remove the microphone's DC offset, then send what is left.
    int32_t sum = 0;
    for (size_t i = 0; i < count; i++) sum += block[i];
    const int16_t mean = static_cast<int16_t>(sum / static_cast<int32_t>(count));
    int32_t energy = 0;
    for (size_t i = 0; i < count; i++) {
      block[i] = static_cast<int16_t>(block[i] - mean);
      energy += static_cast<int32_t>(block[i]) * block[i];
    }
    g_micRms = sqrtf(static_cast<float>(energy) / count);

    const size_t bytes = count * sizeof(int16_t);
    client.printf("%X\r\n", static_cast<unsigned>(bytes));
    const uint32_t writeStart = micros();
    const size_t written = client.write(reinterpret_cast<const uint8_t *>(block), bytes);
    const uint32_t writeMs = (micros() - writeStart) / 1000;
    // A failed or wedged write means the listener is gone: stop, or this port
    // would stay blocked by a socket nobody reads (a closed tab looks the same).
    if (written != bytes) {
      endReason = "write failed";
      break;
    }
    if (writeMs > 2000) {
      endReason = "client stopped reading";
      break;
    }
    client.print("\r\n");
    sentBytes += bytes;
    lastProgress = millis();
  }
  Serial.printf("audio: closed (%s), %u B in %u ms\n", endReason, (unsigned)sentBytes,
                (unsigned)(millis() - sessionStart));
  g_audioViewer = false;
  client.stop();
}

// ----------------------------------------------------------------------- tasks

// Keeps the level in /status honest even when nobody is listening to the sound.
// Only the audio task ever touches the microphone, so reads never interleave.
// The microphone itself is only drained when somebody can see or hear the result:
// the I2S clock and the drive to the PDM microphones are part of what keeps this
// board warm, and a camera nobody is watching does not need to listen. A running
// stream does not count - the level belongs to the sound card, not to the video.
static void sampleMicWhenIdle() {
  if (!g_audioViewer && millis() - g_lastStatusMs > 5000) return;
  static uint32_t last = 0;
  if (millis() - last < 50) return;
  last = millis();

  int16_t block[64];
  const size_t got = I2S.readBytes(reinterpret_cast<char *>(block), sizeof(block));
  const size_t count = got / sizeof(int16_t);
  if (count == 0) return;

  int32_t sum = 0;
  for (size_t i = 0; i < count; i++) sum += block[i];
  const int32_t mean = sum / static_cast<int32_t>(count);
  int32_t energy = 0;
  for (size_t i = 0; i < count; i++) {
    const int32_t d = block[i] - mean;
    energy += d * d;
  }
  g_micRms = sqrtf(static_cast<float>(energy) / count);
}

static void pagesTask(void *) {
  pagesServer.handleClient();
  delay(1);
}

// Newest viewer wins. A hard refresh leaves the previous socket open for a
// moment, and waiting for it to die is why the picture appeared only every other
// refresh: the old session held the port and the new request was never accepted
// while the stream handler was busy with it. The accept happens inside the frame
// loop, so a takeover costs one frame at most.
static void streamTask(void *) {
  WiFiClient viewer;
  // A request line read from a socket that took the port over: the session it is
  // handed to must continue from there instead of waiting for a line that is gone.
  String carried;
  for (;;) {
    if (!viewer) {
      viewer = streamServer.accept();
      if (!viewer) {
        delay(1);
        continue;
      }
    }
    WiFiClient newcomer;
    serveStream(viewer, newcomer, carried);
    viewer.stop();
    viewer = newcomer;
    if (!viewer) carried = String();
  }
}

static void audioTask(void *) {
  for (;;) {
    audioServer.handleClient();  // returns at once when nobody listens
    sampleMicWhenIdle();
    delay(1);
  }
}

// ------------------------------------------------------------------ lifecycle

// Firmware updates from the computer, no cable and no BOOT/RST: espota speaks
// UDP 3232 with the password from secrets.h. Two reasons it gets its own task
// at priority 3: the video task would otherwise outlive it on this core, and a
// stalled stream handler must never block the update.
static void otaTask(void *) {
  for (;;) {
    ArduinoOTA.handle();
    delay(20);
  }
}

static void startOta() {
  if (strlen(NAVCAM_OTA_PASSWORD) == 0) {
    Serial.println("OTA: disabled (no NAVCAM_OTA_PASSWORD in secrets.h)");
    return;
  }
  ArduinoOTA.setHostname(NAVCAM_HOSTNAME);
  ArduinoOTA.setPassword(NAVCAM_OTA_PASSWORD);
  ArduinoOTA.onStart([]() {
    g_otaActive = true;
    Serial.println("\nOTA: receiving new firmware, stream paused");
  });
  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    static uint32_t lastLog = 0;
    if (millis() - lastLog < 500) return;
    lastLog = millis();
    Serial.printf("OTA: %u%%\n", total ? progress * 100U / total : 0U);
  });
  ArduinoOTA.onEnd([]() { Serial.println("\nOTA: gotowe, restart"); });
  ArduinoOTA.onError([](ota_error_t error) {
    g_otaActive = false;
    Serial.printf("OTA: error %u\n", static_cast<unsigned>(error));
  });
  ArduinoOTA.begin();
  xTaskCreatePinnedToCore(otaTask, "ota", 4096, nullptr, 3, nullptr, 1);
  Serial.println("OTA: espota on port 3232, password required");
}

// The amplifier takes one of the driver's fixed steps, not a number, so the
// figure in config.h is mapped here once.
static wifi_power_t txPowerFor(int dbm) {
  switch (dbm) {
    case 2: return WIFI_POWER_2dBm;
    case 5: return WIFI_POWER_5dBm;
    case 8: return WIFI_POWER_8_5dBm;
    case 11: return WIFI_POWER_11dBm;
    case 13: return WIFI_POWER_13dBm;
    case 15: return WIFI_POWER_15dBm;
    case 17: return WIFI_POWER_17dBm;
    case 20: return WIFI_POWER_19_5dBm;
    default: return WIFI_POWER_11dBm;
  }
}

// The camera is a plain client of whatever network the rover is on: the home
// router at home, the phone hotspot in the yard. There is no rover access point
// to fall back to any more (the core dropped it on 2026-12-03), so the hotspot's
// SSID belongs in NAVCAM_HOME_SSID - the one name this camera is compiled with.
// Returns false instead of blocking: the servers and OTA are already running by
// then, and the caller retries from loop().
static bool joinNetwork(uint32_t timeoutMs) {
  if (strlen(NAVCAM_HOME_SSID) == 0) return false;

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  // Every reconnect re-applies it: a driver reset puts the amplifier back at its
  // default, and the default is the hot one. The link is measured after every
  // change - if the picture starts dropping frames at a lower power, this is the
  // line to raise.
  WiFi.setTxPower(txPowerFor(CAM_TX_POWER_DBM));
  // The DHCP client announces this name, so the camera shows up in a router's
  // client list as arturion-x1-cam01 next to the rover's own arturion-x1.
  WiFi.setHostname(NAVCAM_HOSTNAME);

  Serial.printf("trying Wi-Fi \"%s\"", NAVCAM_HOME_SSID);
  WiFi.begin(NAVCAM_HOME_SSID, NAVCAM_HOME_PASSWORD);
  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) {
    delay(250);
    Serial.print(".");
  }
  Serial.println();
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(" - no network, will retry from the loop");
    WiFi.disconnect();
    return false;
  }
  g_ssid = NAVCAM_HOME_SSID;
  Serial.printf(" — jest (DHCP): %s\n", WiFi.localIP().toString().c_str());
  return true;
}

// mDNS is advertised once, on the first successful join: the name has to be
// resolvable for the panel at home and on the hotspot alike.
static void startMdns() {
  static bool started = false;
  if (started) return;
  if (MDNS.begin(NAVCAM_HOSTNAME)) {
    started = true;
    Serial.printf("mDNS: http://%s.local\n", NAVCAM_HOSTNAME);
  } else {
    Serial.println("mDNS: did not start, will try again on the next connect");
  }
}

// Why the last boot ended is the first thing to know when a rover behaves badly
// after a power blip: a brownout reads differently from a panic or a watchdog.
static const char *resetReasonName(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_POWERON: return "power-on";
    case ESP_RST_EXT: return "external pin";
    case ESP_RST_SW: return "software";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT: return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT: return "other watchdog";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_SDIO: return "sdio";
    default: return "unknown";
  }
}

void setup() {
  Serial.begin(115200);
  // Before anything else: the clock decides how much heat the board makes, and
  // every peripheral configured below is timed from it.
  setCpuFrequencyMhz(CAM_CPU_MHZ);
  delay(1200);
  Serial.println();
  g_bootReason = esp_reset_reason();
  Serial.printf("Reset: %s\n", resetReasonName(g_bootReason));
  Serial.println("ARTURION-X1 " NAVCAM_HOSTNAME " " NAVCAM_FW_VERSION);
  Serial.printf("CPU %u MHz, transmit %d dBm\n", (unsigned)getCpuFrequencyMhz(), CAM_TX_POWER_DBM);

  // The network stack has to exist before any server opens a listening socket. This
  // line is the reason the camera that was flashed on 2026-12-05 came up and then
  // panicked: NetworkServer::begin() went into lwIP with a NULL core mutex -
  // "assert failed: xQueueSemaphoreTake" - because the three servers were started
  // before anything had touched Wi-Fi. WiFi.mode() initialises lwIP in station mode
  // without joining a network and without waiting, so "servers and camera first, the
  // link later" still holds; only the stack is brought up early.
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);

  g_camGate = xSemaphoreCreateMutex();
  if (g_camGate == nullptr) Serial.println("no camera mutex - the stream runs unprotected");

  // The gate is taken even here: startCamera() and applyViewLocked() are written
  // to the rule that their caller holds it, and a rule with an exception is the
  // kind that gets forgotten. Nothing else exists yet, so this never waits.
  if (sensorLock(1000)) {
    g_cameraOk = startCamera(streamFramesize(), g_stream.zoom);
    sensorUnlock();
  }
  if (!g_cameraOk) {
    Serial.println("the camera did not start - will retry shortly.");
  } else {
    Serial.printf("Camera ready: %ux%u JPEG, zoom %dx.\n",
                  resolution[streamFramesize()].width, resolution[streamFramesize()].height,
                  g_stream.zoom);
  }
  if (!startMic()) {
    Serial.println("the microphone did not start - check the expansion board.");
  } else {
    Serial.println("Microphone ready: 16 kHz mono.");
  }

  // Servers, routes, tasks and OTA come up before the network does: without a
  // link nothing is reachable anyway, and a camera that waits for Wi-Fi before
  // serving /status can never be asked what is wrong.
  pagesServer.on("/", handleIndex);
  pagesServer.on("/status", handleStatus);
  pagesServer.on("/settings", handleSettings);
  pagesServer.on("/capture", handleCapture);
  pagesServer.on("/preview", handlePreview);
  pagesServer.onNotFound([]() {
    sendText(pagesServer, 404, "text/plain; charset=utf-8", "no such page");
  });
  pagesServer.begin();

  streamServer.begin();
  streamServer.setNoDelay(true);

  audioServer.on("/audio.wav", handleAudio);
  audioServer.on("/audio", handleAudio);
  audioServer.onNotFound([]() {
    sendText(audioServer, 404, "text/plain; charset=utf-8", "only /audio.wav here");
  });
  audioServer.begin();

  xTaskCreatePinnedToCore(streamTask, "stream", 8192, nullptr, 2, nullptr, 1);
  xTaskCreatePinnedToCore(audioTask, "audio", 6144, nullptr, 2, nullptr, 0);
  // A camera whose grab hangs takes the whole picture with it, so one task only
  // watches the clock on the current grab.
  xTaskCreatePinnedToCore(cameraWatchdogTask, "camdog", 3072, nullptr, 1, nullptr, 0);
  startOta();

  // One attempt now so the address is in the boot log; if there is no network at
  // this moment the camera keeps serving locally and loop() retries for ever.
  if (joinNetwork(WIFI_HOME_TIMEOUT_MS)) {
    startMdns();
    Serial.printf("Address: http://%s\n", WiFi.localIP().toString().c_str());
    Serial.printf("DHCP hostname: %s\n", WiFi.getHostname());
  } else {
    Serial.println("no network yet - servers are up, the loop keeps trying");
  }

  Serial.println("Ready: / , /status , /capture on port 80, /stream on 81, /audio.wav on 82");
}

void loop() {
  pagesTask(nullptr);

  // The router or the phone hotspot may come up after us, or restart: keep
  // trying from the loop instead of waiting for Wi-Fi during boot.
  static uint32_t lastWifiCheck = 0;
  if (millis() - lastWifiCheck > WIFI_RETRY_MS) {
    lastWifiCheck = millis();
    if (WiFi.status() != WL_CONNECTED) {
      if (joinNetwork(WIFI_RETRY_MS)) startMdns();
    }
  }

  // A camera that never started at boot gets another chance: the ribbon can be
  // reseated, the rail can recover. Ten seconds between tries keeps the log
  // readable and the radio free.
  static uint32_t lastCamRetry = 0;
  if (!g_cameraOk && millis() - lastCamRetry > 10000) {
    lastCamRetry = millis();
    Serial.println("camera not running - trying to start it again");
    if (g_camGate != nullptr && xSemaphoreTake(g_camGate, pdMS_TO_TICKS(3000)) == pdTRUE) {
      esp_camera_deinit();
      g_cameraOk = startCamera(streamFramesize(), g_stream.zoom);
      xSemaphoreGive(g_camGate);
    }
    if (g_cameraOk) Serial.println("the camera started on the retry");
  }

  static uint32_t lastBeat = 0;
  if (millis() - lastBeat > 10000) {
    lastBeat = millis();
    Serial.printf("fps=%u  mic=%d  wifi=%d dBm  heap=%u  kamera=%s\n", (unsigned)g_streamFps,
                  (int)g_micRms, WiFi.RSSI(), (unsigned)ESP.getFreeHeap(),
                  g_cameraOk ? "ok" : "brak");
  }
}
