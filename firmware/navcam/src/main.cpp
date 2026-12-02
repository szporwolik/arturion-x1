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
#include <esp_ota_ops.h>
#include <lwip/sockets.h>

#include "esp_camera.h"

#include "config.h"

// Wi-Fi credentials live in src/secrets.h, which is git-ignored. Copy
// secrets.h.example and fill it in. The camera prefers the home network and
// falls back to the rover's own access point, so one card works in the house
// and in the yard.
#if __has_include("secrets.h")
#include "secrets.h"
#endif
#ifndef NAVCAM_HOME_SSID
#define NAVCAM_HOME_SSID ""
#define NAVCAM_HOME_PASSWORD ""
#endif
#ifndef NAVCAM_AP_SSID
#define NAVCAM_AP_SSID ""
#define NAVCAM_AP_PASSWORD ""
#define NAVCAM_AP_IP ""
#endif
#ifndef NAVCAM_OTA_PASSWORD
#define NAVCAM_OTA_PASSWORD ""
#endif

// ------------------------------------------------------------------- globals

static WebServer pagesServer(PORT_PAGES);
static WebServer streamServer(PORT_STREAM);
static WebServer audioServer(PORT_AUDIO);
static I2SClass I2S;

static volatile float g_micRms = 0;         // last block, 16-bit counts
static volatile uint32_t g_streamFps = 0;   // frames per second, video clients
static volatile uint32_t g_frames = 0;      // frames sent since boot
static volatile float g_captureMs = 0;      // average camera call
static volatile float g_writeMs = 0;        // average socket write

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
  int mirror = 0;
  int flip = 1;     // the OV3660 sits upside down on this board
  char preset[12] = "auto";
};

static ViewSettings g_view;

static void applyView() {
  sensor_t *s = esp_camera_sensor_get();
  if (s == nullptr) return;
  s->set_brightness(s, g_view.brightness);
  s->set_contrast(s, g_view.contrast);
  s->set_saturation(s, g_view.saturation);
  s->set_sharpness(s, g_view.sharpness);
  s->set_special_effect(s, g_view.effect);
  s->set_hmirror(s, g_view.mirror);
  s->set_vflip(s, g_view.flip);
}

// Presets are bundles a seven-year-old can understand: "night" opens the gain
// and the exposure, "sunny" closes them, "auto" hands everything back to the
// sensor. They set the sliders too, so the panel always shows what is on.
static void applyViewPreset(const char *name) {
  sensor_t *s = esp_camera_sensor_get();
  if (s == nullptr) return;

  strncpy(g_view.preset, name, sizeof(g_view.preset) - 1);
  g_view.preset[sizeof(g_view.preset) - 1] = 0;
  if (strcmp(name, "night") == 0) {
    g_view.brightness = 1;
    g_view.contrast = 0;
    g_view.saturation = 0;
    g_view.sharpness = 1;
    g_view.effect = 0;
    s->set_gainceiling(s, GAINCEILING_128X);
    s->set_ae_level(s, 2);
    s->set_aec2(s, 1);
  } else if (strcmp(name, "dark") == 0) {
    g_view.brightness = 2;
    g_view.contrast = 1;
    g_view.saturation = 0;
    g_view.sharpness = 0;
    g_view.effect = 0;
    s->set_gainceiling(s, GAINCEILING_64X);
    s->set_ae_level(s, 1);
    s->set_aec2(s, 0);
  } else if (strcmp(name, "sunny") == 0) {
    g_view.brightness = -1;
    g_view.contrast = 1;
    g_view.saturation = 0;
    g_view.sharpness = 0;
    g_view.effect = 0;
    s->set_gainceiling(s, GAINCEILING_8X);
    s->set_ae_level(s, -1);
    s->set_aec2(s, 0);
  } else {
    // "auto": the sensor decides, the sliders sit in the middle.
    strncpy(g_view.preset, "auto", sizeof(g_view.preset));
    g_view.brightness = 0;
    g_view.contrast = 0;
    g_view.saturation = 0;
    g_view.sharpness = 0;
    g_view.effect = 0;
    s->set_gainceiling(s, GAINCEILING_16X);
    s->set_ae_level(s, 0);
    s->set_aec2(s, 1);
  }
  applyView();
}

// -------------------------------------------------------------------- camera

static bool startCamera() {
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
  c.frame_size = FRAMESIZE_VGA;
  c.jpeg_quality = CAM_JPEG_QUALITY;
  c.fb_count = psramFound() ? 2 : 1;
  c.fb_location = psramFound() ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;

  if (esp_camera_init(&c) != ESP_OK) return false;

  sensor_t *s = esp_camera_sensor_get();
  if (s == nullptr) return false;

  // The OV3660 on this board sits upside down and its colours are heavy.
  if (s->id.PID == OV3660_PID) {
    s->set_vflip(s, 1);
    g_view.flip = 1;
    g_view.saturation = -2;
  }
  s->set_framesize(s, FRAMESIZE_VGA);
  applyView();
  return true;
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
  h += F("<b>Nazwa w sieci / name</b>: <code>http://");
  h += NAVCAM_HOSTNAME;
  h += F(".local</code><br><b>Strumie&nacute; / stream</b>: <code>http://");
  h += WiFi.localIP().toString();
  h += F(":");
  h += String(PORT_STREAM);
  h += F("/stream</code><br><b>Zdj&eogon;cie / still</b>: <code>http://");
  h += WiFi.localIP().toString();
  h += F("/capture</code><br><b>D&zacute;wi&eogon;k / sound</b>: <code>http://");
  h += WiFi.localIP().toString();
  h += F(":");
  h += String(PORT_AUDIO);
  h += F("/audio.wav</code></p><img src=\"http://");
  h += WiFi.localIP().toString();
  h += F(":");
  h += String(PORT_STREAM);
  h += F("/stream\" alt=\"stream\"><p>Poziom mikrofonu / mic level: <span id=lvl>---</span></p>");
  h += F("<script>setInterval(function(){fetch('/status').then(function(r){return r.json()})");
  h += F(".then(function(d){document.getElementById('lvl').textContent=d.micRms+' / 32767'})},500)</script>");
  sendText(pagesServer, 200, "text/html; charset=utf-8", h);
}

static void handleStatus() {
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

  if (pagesServer.hasArg("preset")) {
    applyViewPreset(pagesServer.arg("preset").c_str());
    touched = true;
  }
  const struct {
    const char *name;
    int *value;
    int lo;
    int hi;
  } fields[] = {
    {"brightness", &g_view.brightness, CAM_VIEW_MIN, CAM_VIEW_MAX},
    {"contrast", &g_view.contrast, CAM_VIEW_MIN, CAM_VIEW_MAX},
    {"saturation", &g_view.saturation, CAM_VIEW_MIN, CAM_VIEW_MAX},
    {"sharpness", &g_view.sharpness, CAM_VIEW_MIN, CAM_VIEW_MAX},
    {"effect", &g_view.effect, 0, CAM_EFFECT_COUNT - 1},
    {"mirror", &g_view.mirror, 0, 1},
    {"flip", &g_view.flip, 0, 1},
  };
  for (const auto &f : fields) {
    if (!pagesServer.hasArg(f.name)) continue;
    int value = pagesServer.arg(f.name).toInt();
    if (value < f.lo) value = f.lo;
    if (value > f.hi) value = f.hi;
    *f.value = value;
    // Anything set by hand is no longer one of the named presets.
    if (strcmp(g_view.preset, "manual") != 0) strncpy(g_view.preset, "manual", sizeof(g_view.preset));
    touched = true;
  }
  if (touched) applyView();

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
  j += F("}");
  sendText(pagesServer, 200, "application/json", j);
}

static void handleCapture() {  camera_fb_t *fb = esp_camera_fb_get();
  auto client = pagesServer.client();
  if (fb == nullptr) {
    sendText(pagesServer, 503, "text/plain; charset=utf-8", "camera busy");
    return;
  }
  client.setNoDelay(true);
  limitSendTimeout(client, 3000);
  client.printf(
    "HTTP/1.1 200 OK\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n"
    "Cache-Control: no-store\r\nAccess-Control-Allow-Origin: *\r\nConnection: close\r\n\r\n",
    static_cast<unsigned>(fb->len));
  client.write(fb->buf, fb->len);
  esp_camera_fb_return(fb);
}

// ------------------------------------------------------------------- streaming

// A response that never ends cannot go through WebServer::send(), which would
// want a length first, so the status line and headers are written by hand.
static void handleStream() {
  auto client = streamServer.client();
  if (!client) return;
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

  while (client.connected()) {
    // During an over-the-air update the radio belongs to the update: the panel
    // keeps the last picture on screen until the camera restarts.
    if (g_otaActive) break;

    const uint32_t cycleStart = millis();

    // Capture first, wait afterwards. Waiting before the capture would mean
    // handing the viewer a frame up to one interval old before the shutter even
    // opened; this way the picture is as fresh as the link allows.
    const uint32_t capStart = micros();
    camera_fb_t *fb = esp_camera_fb_get();
    const uint32_t capEnd = micros();
    if (fb == nullptr) {
      delay(5);
      continue;
    }

    // One write for the boundary and the headers, one for the JPEG. The
    // trailing CRLF belongs to the next boundary, so a frame costs two writes
    // instead of three.
    char header[128];
    const int headerLen = snprintf(header, sizeof(header),
                                   "%s--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",
                                   firstPart ? "" : "\r\n", static_cast<unsigned>(fb->len));
    firstPart = false;
    client.write(reinterpret_cast<const uint8_t *>(header), headerLen);

    const uint32_t bodyStart = micros();
    const size_t bodyWritten = client.write(fb->buf, fb->len);
    const uint32_t bodyMs = (micros() - bodyStart) / 1000;
    esp_camera_fb_return(fb);
    if (bodyWritten != fb->len) break;      // the viewer went away mid-frame
    if (bodyMs > 2000) break;               // wedged socket, stop holding the port
    const uint32_t writeEnd = micros();

    g_captureMs = g_captureMs * 0.8f + (capEnd - capStart) / 1000.0f * 0.2f;
    g_writeMs = g_writeMs * 0.8f + (writeEnd - capEnd) / 1000.0f * 0.2f;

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
}

static void handleAudio() {
  auto client = audioServer.client();
  if (!client) return;
  client.setNoDelay(true);
  limitSendTimeout(client, 3000);
  Serial.println("audio: nowe połączenie");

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
  const char *endReason = "klient rozłączony";
  while (client.connected()) {
    if (g_otaActive) {
      endReason = "aktualizacja OTA";
      break;
    }
    const size_t got = I2S.readBytes(reinterpret_cast<char *>(block), sizeof(block));
    const size_t count = got / sizeof(int16_t);
    if (count == 0) {
      delay(1);
      if (millis() - lastProgress > 5000) {
        endReason = "brak próbek";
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
      endReason = "zapis nieudany";
      break;
    }
    if (writeMs > 2000) {
      endReason = "klient nie czyta";
      break;
    }
    client.print("\r\n");
    sentBytes += bytes;
    lastProgress = millis();
  }
  Serial.printf("audio: koniec (%s), %u B w %u ms\n", endReason, (unsigned)sentBytes,
                (unsigned)(millis() - sessionStart));
  client.stop();
}

// ----------------------------------------------------------------------- tasks

// Keeps the level in /status honest even when nobody is listening to the sound.
// Only the audio task ever touches the microphone, so reads never interleave.
static void sampleMicWhenIdle() {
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

static void streamTask(void *) {
  for (;;) {
    streamServer.handleClient();
    delay(1);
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

static String g_ssid;   // the network we ended up on, for reconnects
static String g_pass;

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
    Serial.println("OTA: wyłączone (brak NAVCAM_OTA_PASSWORD w secrets.h)");
    return;
  }
  ArduinoOTA.setHostname(NAVCAM_HOSTNAME);
  ArduinoOTA.setPassword(NAVCAM_OTA_PASSWORD);
  ArduinoOTA.onStart([]() {
    g_otaActive = true;
    Serial.println("\nOTA: odbieram nowy firmware, strumień wstrzymany");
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
    Serial.printf("OTA: błąd %u\n", static_cast<unsigned>(error));
  });
  ArduinoOTA.begin();
  xTaskCreatePinnedToCore(otaTask, "ota", 4096, nullptr, 3, nullptr, 1);
  Serial.println("OTA: espota na porcie 3232, hasło wymagane");
}

// Tries the home router first and only falls back to the rover's access point:
// at home the camera is then reached directly over the home network at full
// speed, and in the yard it is the only device on 192.168.4.2.
static bool joinNetwork() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  // The DHCP client announces this name, so the camera shows up in a router's
  // client list as arturion-x1-cam01 next to the rover's own arturion-x1.
  WiFi.setHostname(NAVCAM_HOSTNAME);

  if (strlen(NAVCAM_HOME_SSID) > 0) {
    Serial.printf("Próbuję domowe Wi-Fi \"%s\"", NAVCAM_HOME_SSID);
    WiFi.begin(NAVCAM_HOME_SSID, NAVCAM_HOME_PASSWORD);
    const uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_HOME_TIMEOUT_MS) {
      delay(250);
      Serial.print(".");
    }
    if (WiFi.status() == WL_CONNECTED) {
      Serial.println(" — jest (DHCP)");
      g_ssid = NAVCAM_HOME_SSID;
      g_pass = NAVCAM_HOME_PASSWORD;
      return true;
    }
    Serial.println(" — brak, przechodzę na AP łazika");
    WiFi.disconnect();
    delay(200);
  }

  if (strlen(NAVCAM_AP_SSID) == 0) {
    Serial.println("Brak danych Wi-Fi: skopiuj src/secrets.h.example do src/secrets.h");
    return false;
  }

  Serial.printf("Łączę z AP łazika \"%s\"", NAVCAM_AP_SSID);
  IPAddress ip, gateway, mask, dns;
  if (ip.fromString(NAVCAM_AP_IP) && gateway.fromString("192.168.4.1") &&
      mask.fromString("255.255.255.0") && dns.fromString("192.168.4.1")) {
    WiFi.config(ip, gateway, mask, dns);
    Serial.printf(" (stały adres %s)", NAVCAM_AP_IP);
  }
  WiFi.begin(NAVCAM_AP_SSID, NAVCAM_AP_PASSWORD);

  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - start > WIFI_RETRY_MS) {
      Serial.println("\nAP łazika nie odpowiada, próbuję dalej.");
      return false;
    }
    delay(250);
    Serial.print(".");
  }
  Serial.println();
  g_ssid = NAVCAM_AP_SSID;
  g_pass = NAVCAM_AP_PASSWORD;
  return true;
}

void setup() {
  Serial.begin(115200);
  delay(1200);
  Serial.println();
  Serial.println("ARTURION-X1 " NAVCAM_HOSTNAME " " NAVCAM_FW_VERSION);

  if (!startCamera()) {
    Serial.println("Kamera nie wystartowała — sprawdź taśmę i złącze B2B.");
  } else {
    Serial.println("Kamera gotowa: 640x480 JPEG.");
  }
  if (!startMic()) {
    Serial.println("Mikrofon nie wystartował — sprawdź płytkę rozszerzeń.");
  } else {
    Serial.println("Mikrofon gotowy: 16 kHz mono.");
  }

  while (!joinNetwork()) {
    delay(1000);
  }
  Serial.print("Adres: http://");
  Serial.println(WiFi.localIP());
  Serial.print("Nazwa w sieci (DHCP): ");
  Serial.println(WiFi.getHostname());

  if (MDNS.begin(NAVCAM_HOSTNAME)) {
    Serial.printf("mDNS: http://%s.local\n", NAVCAM_HOSTNAME);
  }

  pagesServer.on("/", handleIndex);
  pagesServer.on("/status", handleStatus);
  pagesServer.on("/settings", handleSettings);
  pagesServer.on("/capture", handleCapture);
  pagesServer.onNotFound([]() {
    sendText(pagesServer, 404, "text/plain; charset=utf-8", "nie ma takiej strony");
  });
  pagesServer.begin();

  streamServer.on("/stream", handleStream);
  streamServer.onNotFound([]() {
    sendText(streamServer, 404, "text/plain; charset=utf-8", "tylko /stream");
  });
  streamServer.begin();

  audioServer.on("/audio.wav", handleAudio);
  audioServer.on("/audio", handleAudio);
  audioServer.onNotFound([]() {
    sendText(audioServer, 404, "text/plain; charset=utf-8", "tylko /audio.wav");
  });
  audioServer.begin();

  xTaskCreatePinnedToCore(streamTask, "stream", 8192, nullptr, 2, nullptr, 1);
  xTaskCreatePinnedToCore(audioTask, "audio", 6144, nullptr, 2, nullptr, 0);
  startOta();

  Serial.println("Gotowe: / , /status , /capture na porcie 80, /stream na 81, /audio.wav na 82");}

void loop() {
  pagesTask(nullptr);

  // The access point of the rover can restart (a flash, a power cycle), and the
  // station link does not always come back by itself: reconnect on our own.
  static uint32_t lastWifiCheck = 0;
  if (millis() - lastWifiCheck > 5000) {
    lastWifiCheck = millis();
    if (WiFi.status() != WL_CONNECTED && g_ssid.length()) {
      Serial.printf("Wi-Fi: brak łącza, łączę ponownie z \"%s\"\n", g_ssid.c_str());
      WiFi.disconnect();
      WiFi.begin(g_ssid.c_str(), g_pass.c_str());
    }
  }

  static uint32_t lastBeat = 0;
  if (millis() - lastBeat > 10000) {
    lastBeat = millis();
    Serial.printf("fps=%u  mic=%d  wifi=%d dBm  heap=%u\n", (unsigned)g_streamFps,
                  (int)g_micRms, WiFi.RSSI(), (unsigned)ESP.getFreeHeap());
  }
}
