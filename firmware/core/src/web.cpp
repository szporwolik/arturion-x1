#include "beacon.h"
#include "web.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <WiFiClient.h>
#include <errno.h>
#include <esp_system.h>
#include <lwip/sockets.h>

#include "config.h"
#include "lights.h"
#include "net_wifi.h"
#include "pca9685.h"
#include "secrets.h"

const char* resetReasonName() {
  switch (esp_reset_reason()) {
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

namespace {

// Panel configuration lives in LittleFS so a new browser gets the gamepad
// mapping, camera address and language without any manual setup.
const char* const kConfigPath = "/config.json";
const size_t kConfigMaxBytes = 2048;

// The panel is a file in LittleFS, and ArduinoOTA only carries the application,
// so the picture-less case - a rover on its wheels with no cable - could not be
// given a new panel at all. POST /api/panel takes the gzipped bundle with the
// OTA password in a header, writes it beside the running one and swaps it in
// only after the whole file has arrived and starts with the gzip magic. A
// half-uploaded panel would otherwise be served to the next browser.
const char* const kPanelPath = "/index.html.gz";
const char* const kPanelTempPath = "/panel.new";
// The panel that was running before the swap. Only used as somewhere to put the old
// file during the one moment when both exist, and as what a restart in the middle of
// that moment recovers from - see panelRecoverSwap().
const char* const kPanelBackupPath = "/panel.old";
const char* const kPanelPlainPath = "/index.html";
const char* const kPanelPasswordHeader = "X-Ota-Password";
const size_t kPanelMinBytes = 8UL * 1024UL;
const size_t kPanelMaxBytes = 240UL * 1024UL;
const uint32_t kPanelRestartDelayMs = 800;

const char* modeName() {
  const WifiStatus& net = wifiStatus();
  return net.connected ? "sta" : "offline";
}

}  // namespace

WebController::WebController(Drive& drive, PowerMonitor& power, RangeMonitor& range,
                             Buzzer& buzzer, EnvironmentSensor& env)
    : drive_(drive), power_(power), range_(range), buzzer_(buzzer), env_(env) {}

bool WebController::centreCameraAtBoot() {
  if (!pca9685().present()) return false;
  // Pan and tilt are the two joints that start somewhere useful rather than off. The
  // pulse is written here and the controller is told about it, but the joint is left
  // undriven: a driven joint is one the operator has to keep asking for every 400 ms,
  // and a starting pose must not expire. The first panel command takes it over and
  // ramps from the middle, which is exactly where it already is.
  const uint8_t joints[] = {4, 5};
  for (uint8_t joint : joints) {
    const uint8_t channel = SERVO_CHANNEL(joint);
    if (!pca9685().setUnit(channel, 0.5f)) return false;
    servos_[joint] = 0.5f;
    servoOut_[joint] = 0.5f;
    servoApplied_[joint] = 0.5f;
    servoDriven_[joint] = false;
  }
  return true;
}

void WebController::begin() {
  // WebServer in Arduino-ESP32 3.x only collects the headers it is told about,
  // so Accept-Encoding has to be requested explicitly before we can honour it,
  // and the panel upload needs the password and the declared length.
  static const char* kCollectedHeaders[] = {
      "Accept-Encoding", kPanelPasswordHeader, "Content-Length"};
  http_.collectHeaders(kCollectedHeaders, 3);

  http_.on("/api/status", HTTP_GET, [this]() { handleStatus(); });
  http_.on("/api/config", HTTP_GET, [this]() { handleConfigGet(); });
  http_.on("/api/config", HTTP_POST, [this]() { handleConfigPost(); });
  http_.on("/api/panel", HTTP_POST, [this]() { handlePanelDone(); },
           [this]() { handlePanelUpload(); });
  http_.onNotFound([this]() { handleStatic(); });
  http_.begin();
  lastInboundMs_ = millis();
  // Before anything can ask for a panel: clean up an interrupted upload and put back
  // a panel that a restart caught halfway through a swap.
  panelRecoverSwap();

  ws_.begin();
  ws_.onEvent([this](uint8_t client, WStype_t type, uint8_t* payload, size_t length) {
    onWsEvent(client, type, payload, length);
  });

  Serial.printf("[web] http=%u ws=%u\n", HTTP_PORT, WS_PORT);
}

void WebController::loop() {
  const uint32_t entered = micros();
  const uint32_t nowMs = millis();
  // How long the previous pass took: a blocked socket write can hold this loop
  // for seconds, and telling that apart from "the operator let go" is what keeps
  // a radio hiccup from latching a fault nobody caused.
  const uint32_t loopGapMs = lastLoopMs_ == 0 ? 0 : nowMs - lastLoopMs_;
  lastLoopMs_ = nowMs;
  // The worst gap of the last second rides along in the telemetry: a panel that
  // froze for two seconds and a rover that froze for two seconds look identical
  // from the browser, and this is the number that tells them apart.
  if (loopGapMs > stallMaxMs_) stallMaxMs_ = loopGapMs > 65535 ? 65535 : loopGapMs;

  http_.handleClient();
  ws_.loop();
  // Whatever the sockets would not take on the previous pass: continue it here,
  // so a frame split by a full buffer still finishes at loop speed rather than at
  // telemetry speed.
  pumpSends();
  updateDrive();
  rampServos();

  // How long the sockets just held this pass. The gap between two passes cannot
  // see a block that happens *inside* one - the pass that waited five seconds in
  // http_.handleClient() entered on time and left late - so a timeout decision
  // taken here has to look at this number too, or it mistakes a frozen loop for a
  // quiet operator. Measured 2026-12-07: a partial POST held the loop 5.1 s and
  // the gap-based check saw none of it.
  const uint32_t blockedMs = millis() - nowMs;
  if (blockedMs > stallMaxMs_) stallMaxMs_ = blockedMs > 65535 ? 65535 : blockedMs;

  // A replaced panel is only picked up by a boot (LittleFS caches handles), and
  // the reply has to leave the socket first, so the restart is scheduled.
  if (panelRestartMs_ && millis() >= panelRestartMs_) {
    Serial.println("[panel] restarting for the new bundle");
    delay(50);
    ESP.restart();
  }

  const bool stalled = loopGapMs > COMMAND_TIMEOUT_MS || blockedMs > COMMAND_TIMEOUT_MS;
  if (armed_ && millis() - lastDriveMs_ > COMMAND_TIMEOUT_MS) {
    if (stalled) {
      // The loop was blocked, not the panel: the motors stop because nobody is
      // being heard, but a fault would be a lie and would need clearing by hand.
      // Cut instead of ramping down — while the loop was stuck nobody was
      // watching the rover, so the shortest stop wins.
      throttle_ = 0.0f;
      steer_ = 0.0f;
      drive_.setTargets(0.0f, 0.0f);
      drive_.cut();
      lastDriveMs_ = millis();
      // The window restarts from here, in both clocks: the loop has decided the
      // silence was its own fault and keeps the drive armed, so the failsafe
      // must not count that same block a second time and report a gap of five
      // seconds on a trip that really happened at three hundred milliseconds.
      driveWatchdog().feed(lastDriveMs_);
      loopStalls_ += 1;
      Serial.printf("[ctrl] loop stall %lu ms, drive zeroed\n",
                    static_cast<unsigned long>(blockedMs > loopGapMs ? blockedMs : loopGapMs));
    } else {
      // Silence from the panel, not a decision by the operator: the wheels stop
      // because nobody is heard, but latching a fault would mean a Wi-Fi gap of
      // a third of a second leaves the rover refusing to arm until somebody
      // presses "clear" (observed on the bench: one 572 ms telemetry gap in a
      // three minute run is enough). Holding the deadman again is all it takes.
      releaseDrive("command timeout");
    }
  }

  // A latched DRIVE overcurrent is a fault like any other: the bridge goes to
  // standby (STBY low) and nothing moves again until the operator clears it.
  if (power_.driveTripLatched() &&
      (armed_ || testArmed_ || drive_.mode() == DriveMode::Run)) {
    stopAll("drive overcurrent");
  }

  // Test mode is hold-to-run: the 300 ms window is the whole guarantee, and the
  // time limit stops a slider somebody walked away from. Silence zeroes the
  // motors without latching a fault, because a stopped test is not a failure.
  if (testArmed_) {
    if (millis() - testStartMs_ > TEST_TIME_LIMIT_MS) {
      stopTest("test time limit");
    } else if (millis() - lastDriveMs_ > COMMAND_TIMEOUT_MS) {
      testLeft_ = testRight_ = 0.0f;
      drive_.setTargets(0.0f, 0.0f);
      drive_.cut();
      if (stalled) lastDriveMs_ = millis();   // a blocked loop is not a release
    }
  }

  // A panel that stopped talking (Wi-Fi drop, sleeping laptop, frozen tab)
  // cannot keep the sticks even while its socket still looks open: the next
  // newest panel takes over, and if there is none the control is simply free.
  if (controlOwner_ != 255 && millis() - ownerSeenMs_ > CONTROL_OWNER_TIMEOUT_MS) {
    const uint8_t silent = controlOwner_;
    const uint8_t next = newestClient(silent);
    controlOwner_ = 255;
    // The operator is not there any more, so the rover has nothing to announce.
    buzzer_.silence("control link lost");
    if (armed_) releaseDrive("control link lost");
    Serial.printf("[ctrl] client %u went silent\n", silent);
    if (next != 255) grantControl(next, "silent owner");
    else tellOthersWhoHasControl(255);
  }

  const uint32_t now = millis();
  // Link governor: a frame that is not sent cannot stall the loop, and on a weak
  // radio every write waits. Two slow writes inside a second halve the telemetry
  // rate down to a fifth; one clean second gives a step back. The counters that
  // drive it ride along in the frame as `net`, so the panel can be explained.
  if (now - governorMs_ >= 1000) {
    const uint32_t slowNow = txSlow_ - governorSlow_;
    governorSlow_ = txSlow_;
    // A frame that had to be replaced is congestion just as much as one that took
    // a second to drain: while the queue was the only thing counting completions,
    // a saturated link kept its 10 Hz of 1.4 kB frames and never let go.
    const uint32_t skippedNow = txSkipped_ - governorSkipped_;
    governorSkipped_ = txSkipped_;
    governorMs_ = now;
    // One slow write or a handful of replaced frames a second is already a
    // saturated radio: a frame that is not sent is the only frame that cannot cost
    // the control loop a second.
    if ((slowNow >= 1 || skippedNow >= 3) && telemetryDivider_ < TELEMETRY_MAX_DIVIDER) {
      telemetryDivider_ += 1;
    } else if (slowNow == 0 && skippedNow < 3 && telemetryDivider_ > 1) {
      telemetryDivider_ -= 1;
    }
    stallWindowMs_ = stallMaxMs_;
    stallMaxMs_ = 0;
  }

  if (now - lastTelemetryMs_ >= TELEMETRY_PERIOD_MS) {
    lastTelemetryMs_ = now;
    telemetryTick_ = (telemetryTick_ + 1) % telemetryDivider_;
    if (telemetryTick_ == 0) broadcastTelemetry();
  }

  // Loop load: accumulate the time we spend working, publish it once a second.
  // The 1 ms sleep below is what makes the figure meaningful - without it the
  // loop runs back to back and "busy" would always read ~100%.
  busyUs_ += micros() - entered;
  const uint32_t stamp = micros();
  if (windowStartUs_ == 0) windowStartUs_ = stamp;
  const uint32_t window = stamp - windowStartUs_;
  if (window >= 1000000UL) {
    const uint32_t load = static_cast<uint32_t>(
        (static_cast<uint64_t>(busyUs_) * 100ULL) / window);
    cpuPercent_ = static_cast<uint8_t>(load > 100 ? 100 : load);
    busyUs_ = 0;
    windowStartUs_ = stamp;
  }

  // Hands the CPU to the idle task for one tick; every timing above is in the
  // tens of milliseconds, so this costs nothing but keeps the board cooler.
  delay(1);
}

void WebController::updateDrive() {
  const uint32_t now = millis();
  if (now - lastDriveUpdateMs_ < DRIVE_UPDATE_PERIOD_MS) return;
  lastDriveUpdateMs_ = now;
  drive_.update();
}

// The panel steps the joints, it does not slide them: a slider jump or a stick
// deflected is one new target, and handing that to the PCA9685 unchanged asks the
// servo for its stall current until the joint arrives. Two joints doing that in the
// same frame is what the ARM rail notices, so each channel walks towards its own
// target here at SERVO_SLEW_PER_SEC. Per channel on purpose - the operator may move
// two joints at the full rate at once, or the camera on top of the arm, without the
// second one waiting for the first to arrive.
void WebController::rampServos() {
  const uint32_t now = millis();
  if (now - lastServoRampMs_ < SERVO_RAMP_MS) return;
  float dt = (now - lastServoRampMs_) / 1000.0f;
  lastServoRampMs_ = now;
  if (dt <= 0.0f) return;
  if (dt > 0.5f) dt = 0.5f;   // after a stall, do not jump the whole way at once
  if (!pca9685().present()) return;

  // A rebuilt chip holds nothing: recover() leaves every output off, so the memory
  // of what was applied is no longer true. Believing it would skip the one write
  // that brings a held joint back - the operator keeps the same position, the value
  // "has not changed", and the channel stays dark. The generation counter makes that
  // impossible without re-applying anything to joints nobody is holding.
  const uint16_t generation = pca9685().generation();
  if (generation != servoGeneration_) {
    servoGeneration_ = generation;
    for (uint8_t id = 0; id < SERVO_COUNT; id += 1) servoApplied_[id] = -1.0f;
  }

  const float maxStep = servoSlewPerSec_ * dt;
  for (uint8_t id = 0; id < 6; id += 1) {
    if (!servoDriven_[id]) continue;
    // Nobody has refreshed this channel: let go of the joint instead of holding it.
    if (now - servoHoldMs_[id] > SERVO_HOLD_TIMEOUT_MS) {
      pca9685().off(SERVO_CHANNEL(id));
      servoDriven_[id] = false;
      servoApplied_[id] = -1.0f;
      continue;
    }
    const float target = servos_[id];
    float out = servoOut_[id];
    const float delta = target - out;
    if (fabsf(delta) <= maxStep) {
      out = target;
    } else {
      out += (delta > 0.0f ? maxStep : -maxStep);
    }
    servoOut_[id] = out;
    // A channel with no pulse yet has to be written whatever the ramp says, and
    // after that only a change the chip can actually express is worth a transfer.
    const bool never = servoApplied_[id] < 0.0f;
    if (!never && fabsf(out - servoApplied_[id]) < SERVO_WRITE_EPSILON) continue;
    if (pca9685().setUnit(SERVO_CHANNEL(id), out)) servoApplied_[id] = out;
  }
}

// Cancel an unfinished ramp at the position the chip is already generating. The
// target becomes the applied pulse, so rampServos() has nothing left to walk and
// a `clear` cannot resume the old journey: the joint stands where the stop found
// it. Release is untouched - a joint nobody refreshes is still let go after
// SERVO_HOLD_TIMEOUT_MS.
void WebController::freezeServos() {
  for (uint8_t id = 0; id < SERVO_COUNT; id += 1) {
    if (!servoDriven_[id]) continue;
    const float held = servoApplied_[id] >= 0.0f ? servoApplied_[id] : servoOut_[id];
    servoOut_[id] = held;
    servos_[id] = held;
  }
}

void WebController::stopAll(const char* reason) {
  stopTest("stop all");
  buzzer_.silence(reason);
  armed_ = false;
  driveWatchdog().disarm();
  fault_ = true;
  faultText_ = reason;
  throttle_ = 0.0f;
  steer_ = 0.0f;
  drive_.stop();
  // Brake, not standby: standby lets the wheels coast, and a rover that keeps
  // rolling after a stop is a rover nobody is controlling.
  drive_.brake();
  drive_.cut();
  // A ramp that was under way is cancelled at the position already on the wire:
  // an emergency stop that lets the arm finish its journey is not a stop. The
  // joints keep their torque and are released by the hold timeout as before -
  // hold-or-release after STOP is the owner's decision, not this function's.
  freezeServos();
  Serial.printf("[ctrl] STOP: %s\n", reason);

  JsonDocument doc;
  doc["type"] = "fault";
  doc["reason"] = reason;
  doc["armed"] = false;
  String out;
  serializeJson(doc, out);
  // A stop is exactly the wrong moment to block on a wedged socket — and just as
  // wrong a moment to be silent, so the frame is forced and the blocked time is
  // repaid to the command window.
  sendEveryone(out, true);
}

// The same stop, without the latch. A control link that dropped is not a fault
// the operator caused: the wheels stop and the drive is disarmed, and holding the
// deadman again is all it takes to go on. Latching instead meant a Wi-Fi hiccup
// left the rover refusing to arm until somebody cleared it - or, in the yard,
// until the power was cycled (frame log of 2026-12-04 23:52: two "control link
// lost" faults in two minutes).
void WebController::releaseDrive(const char* reason) {
  stopTest("release drive");
  buzzer_.silence(reason);
  armed_ = false;
  driveWatchdog().disarm();
  throttle_ = 0.0f;
  steer_ = 0.0f;
  drive_.stop();
  // The deadman is the operator's hand: letting go must stop the rover where it
  // is, not hand it to its own momentum.
  drive_.brake();
  drive_.cut();
  Serial.printf("[ctrl] drive released: %s\n", reason);

  JsonDocument doc;
  doc["type"] = "disarmed";
  doc["reason"] = reason;
  String out;
  serializeJson(doc, out);
  sendEveryone(out, true);
}

void WebController::handleStatus() {
  JsonDocument doc;
  doc["fw"] = FW_VERSION;
  doc["host"] = HOSTNAME;
  doc["ip"] = wifiStatus().ip.toString();
  doc["mode"] = modeName();
  doc["ssid"] = wifiStatus().ssid;
  doc["rssi"] = wifiStatus().rssi;
  doc["uptime"] = millis() / 1000UL;
  doc["reset"] = resetReasonName();
  doc["armed"] = armed_;
  doc["testArmed"] = testArmed_;
  doc["fault"] = fault_ ? faultText_ : "";
  doc["clients"] = static_cast<int>(ws_.connectedClients());
  doc["freeHeap"] = ESP.getFreeHeap();
  doc["wsPort"] = WS_PORT;

  // The servo driver is optional in the same way the air sensor is: absent means
  // the panel says so, not that the rover is broken.
  JsonObject servoStatus = doc["servo"].to<JsonObject>();
  servoStatus["present"] = pca9685().present();
  servoStatus["minUs"] = SERVO_MIN_US;
  servoStatus["maxUs"] = SERVO_MAX_US;
  servoStatus["slewPerSec"] = servoSlewPerSec_;

  // The three power monitors are the rover's only idea of how much current is
  // flowing. Missing one is not a degraded mode, it is a machine that must not
  // be driven: `health.ok = false` is what makes the panel show CHECK ENGINE and
  // what makes `arm` refuse.
  JsonObject health = doc["health"].to<JsonObject>();
  const bool powerOk = power_.missingMask() == 0;
  health["ok"] = powerOk;
  if (!powerOk) health["missing"] = power_.missingList();

  // What is actually on the bus, and whether the three monitors answered. A
  // scan pokes every address, so it only runs when asked for (?scan=1) or at
  // boot; the rest of the time this reports the cached list.
  if (http_.arg("scan") == "1") {
    uint8_t list[I2cBus::kMaxDevices];
    i2cBus().scan(list, I2cBus::kMaxDevices);
  }
  const uint8_t* cached = nullptr;
  const uint8_t count = i2cBus().cachedDevices(&cached);
  JsonObject bus = doc["i2c"].to<JsonObject>();
  JsonArray found = bus["found"].to<JsonArray>();
  for (uint8_t i = 0; i < count; i += 1) found.add(cached[i]);
  bus["list"] = i2cBus().describe();
  bus["errors"] = i2cBus().failures();
  bus["timeouts"] = i2cBus().timeouts();
  bus["drive"] = power_.device(PowerMonitor::Section::Drive).present();
  bus["arm"] = power_.device(PowerMonitor::Section::Arm).present();
  bus["navcam"] = power_.device(PowerMonitor::Section::Navcam).present();

  String out;
  serializeJson(doc, out);
  http_.sendHeader("Cache-Control", "no-store");
  http_.send(200, "application/json", out);
}

// Panel configuration lives in LittleFS so a new browser gets the gamepad
// mapping, camera address and language without any manual setup.

void WebController::handleConfigGet() {
  http_.sendHeader("Cache-Control", "no-store");
  if (!LittleFS.exists(kConfigPath)) {
    http_.send(200, "application/json", "{}");
    return;
  }
  File file = LittleFS.open(kConfigPath, "r");
  if (!file) {
    http_.send(500, "application/json", "{\"error\":\"read\"}");
    return;
  }
  http_.streamFile(file, "application/json");
  file.close();
}

void WebController::handleConfigPost() {
  const String body = http_.arg("plain");
  if (body.length() == 0) {
    http_.send(400, "application/json", "{\"error\":\"empty\"}");
    return;
  }
  if (body.length() > kConfigMaxBytes) {
    http_.send(413, "application/json", "{\"error\":\"too large\"}");
    return;
  }

  JsonDocument doc;
  if (deserializeJson(doc, body) != DeserializationError::Ok) {
    http_.send(400, "application/json", "{\"error\":\"invalid json\"}");
    return;
  }

  File file = LittleFS.open(kConfigPath, "w");
  if (!file) {
    http_.send(500, "application/json", "{\"error\":\"write\"}");
    return;
  }
  serializeJson(doc, file);
  file.close();

  Serial.printf("[cfg] stored %u bytes\n", static_cast<unsigned>(body.length()));
  http_.sendHeader("Cache-Control", "no-store");
  http_.send(200, "application/json", "{\"ok\":true}");
}

// One chunk of POST /api/panel. The password has to be right before a single
// byte is written, so a stranger cannot fill the filesystem by guessing.
//
// This WebServer calls a handler's upload function for a raw body as well as
// for multipart, and tells the two apart with hasRaw()/hasUpload(); the state
// enums differ, so both are folded into the same four steps here.
void WebController::handlePanelUpload() {
  enum class Step { Start, Write, End, Abort };

  Step step = Step::Abort;
  const uint8_t* chunk = nullptr;
  size_t chunkSize = 0;

  if (http_.hasRaw()) {
    HTTPRaw& raw = http_.raw();
    chunk = raw.buf;
    chunkSize = raw.currentSize;
    step = raw.status == RAW_START    ? Step::Start
           : raw.status == RAW_WRITE  ? Step::Write
           : raw.status == RAW_END    ? Step::End
                                      : Step::Abort;
  } else if (http_.hasUpload()) {
    HTTPUpload& up = http_.upload();
    chunk = up.buf;
    chunkSize = up.currentSize;
    step = up.status == UPLOAD_FILE_START   ? Step::Start
           : up.status == UPLOAD_FILE_WRITE ? Step::Write
           : up.status == UPLOAD_FILE_END   ? Step::End
                                            : Step::Abort;
  } else {
    return;
  }

  if (step == Step::Start) {
    panelUploadOk_ = false;
    panelReceived_ = 0;
    panelWritten_ = 0;
    panelError_ = "";
    panelDeclared_ = http_.header("Content-Length").toInt();
    if (strlen(OTA_PASSWORD) == 0 ||
        http_.header(kPanelPasswordHeader) != OTA_PASSWORD) {
      Serial.println("[panel] refused: bad password");
      panelError_ = "password";
      return;
    }
    // Refuse before touching the disk when there is no room for the new bundle
    // beside the running one: the plain, uncompressed copy is dropped for it if
    // that is what makes the difference.
    const size_t free = LittleFS.totalBytes() - LittleFS.usedBytes();
    const long declared = panelDeclared_;
    const size_t need =
        (declared > 0 ? static_cast<size_t>(declared) : kPanelMaxBytes) + 8UL * 1024UL;
    size_t plainSize = 0;
    if (LittleFS.exists(kPanelPlainPath)) {
      File plain = LittleFS.open(kPanelPlainPath, "r");
      if (plain) {
        plainSize = plain.size();
        plain.close();
      }
    }
    if (free < need && free + plainSize < need) {
      Serial.printf("[panel] refused: %u B free, %u B needed\n",
                    static_cast<unsigned>(free), static_cast<unsigned>(need));
      panelError_ = "no room";
      return;
    }
    if (free < need) {
      Serial.println("[panel] dropping the plain panel copy to make room");
      LittleFS.remove(kPanelPlainPath);
    }
    if (LittleFS.exists(kPanelTempPath)) LittleFS.remove(kPanelTempPath);
    panelFile_ = LittleFS.open(kPanelTempPath, "w");
    if (!panelFile_) {
      Serial.println("[panel] refused: cannot open the temporary file");
      panelError_ = "cannot write";
      return;
    }
    panelUploadOk_ = true;
    Serial.printf("[panel] upload started, %ld declared\n", declared);
  }

  if (!panelUploadOk_) return;

  if (step == Step::Write && chunkSize > 0) {
    if (panelReceived_ + chunkSize > kPanelMaxBytes) {
      Serial.println("[panel] aborted: bundle too large");
      panelUploadOk_ = false;
      panelError_ = "too large";
      panelFile_.close();
      LittleFS.remove(kPanelTempPath);
      return;
    }
    panelReceived_ += chunkSize;
    const size_t wrote = panelFile_.write(chunk, chunkSize);
    panelWritten_ += wrote;
    if (wrote != chunkSize) {
      // A short write is a full filesystem or a sick flash, never a client problem:
      // the bytes are gone, so this upload cannot become a panel. Failing here is
      // what keeps the running one in place.
      Serial.printf("[panel] aborted: wrote %u of %u bytes\n", static_cast<unsigned>(wrote),
                    static_cast<unsigned>(chunkSize));
      panelUploadOk_ = false;
      panelError_ = "short write";
      panelFile_.close();
      LittleFS.remove(kPanelTempPath);
    }
    return;
  }

  if (step == Step::End || step == Step::Abort) {
    if (panelFile_) panelFile_.close();
    if (step == Step::Abort) {
      panelUploadOk_ = false;
      panelError_ = "aborted";
      LittleFS.remove(kPanelTempPath);
    }
  }
}

// The upload is on disk; decide whether it is a panel, and swap it in.
//
// The swap is transactional, because a panel that is deleted before its replacement
// is in place leaves the rover with no interface at all - and the only way back would
// be a cable. The old file is renamed out of the way first, so at every instant at
// least one complete panel exists under one of the three names, and a restart in the
// middle of the swap is repaired by panelRecoverSwap() at boot.
void WebController::handlePanelDone() {
  if (!panelUploadOk_) {
    if (LittleFS.exists(kPanelTempPath)) LittleFS.remove(kPanelTempPath);
    char reply[96];
    snprintf(reply, sizeof(reply), "{\"ok\":false,\"error\":\"%s\"}",
             panelError_[0] ? panelError_ : "password or size");
    http_.send(403, "application/json", reply);
    return;
  }
  panelUploadOk_ = false;

  File file = LittleFS.open(kPanelTempPath, "r");
  const size_t size = file ? file.size() : 0;
  uint8_t head[4] = {0, 0, 0, 0};
  if (file) file.read(head, 4);
  if (file) file.close();

  // Three things have to line up before this file may become the panel: everything
  // the client sent arrived, everything that arrived reached the disk, and the file
  // on the disk is the size of what was written. The old check compared the file with
  // the number of bytes written, which a short write shrinks along with the file.
  const bool received = panelReceived_ > 0 && panelReceived_ == panelWritten_;
  const bool matches = panelDeclared_ > 0 ? panelReceived_ == static_cast<size_t>(panelDeclared_)
                                          : true;
  const bool onDisk = size == panelWritten_;
  // A gzip member starts 1f 8b 08 (deflate) and the flags byte must not have the
  // reserved bits set. That is not a CRC - checking the payload would need a inflater
  // on the board - but with the three size checks it rules out everything a broken
  // connection or a full filesystem produces.
  const bool gzip = head[0] == 0x1f && head[1] == 0x8b && head[2] == 0x08 && (head[3] & 0xe0) == 0;

  if (!received || !matches || !onDisk || size < kPanelMinBytes || !gzip) {
    LittleFS.remove(kPanelTempPath);
    Serial.printf("[panel] rejected: %u B on disk, %u received, %u written, declared %ld, "
                  "gzip %02x%02x%02x\n",
                  static_cast<unsigned>(size), static_cast<unsigned>(panelReceived_),
                  static_cast<unsigned>(panelWritten_), panelDeclared_, head[0], head[1],
                  head[2]);
    http_.send(400, "application/json",
               "{\"ok\":false,\"error\":\"not a complete gzipped panel\"}");
    return;
  }

  // --- the swap --------------------------------------------------------------
  // 1. the running panel becomes the backup (rename, so no data is copied and no
  //    space is needed for a second copy)
  if (LittleFS.exists(kPanelBackupPath)) LittleFS.remove(kPanelBackupPath);
  const bool hadPanel = LittleFS.exists(kPanelPath);
  if (hadPanel && !LittleFS.rename(kPanelPath, kPanelBackupPath)) {
    LittleFS.remove(kPanelTempPath);
    Serial.println("[panel] swap failed: cannot move the running panel aside");
    http_.send(500, "application/json", "{\"ok\":false,\"error\":\"backup\"}");
    return;
  }
  // 2. the new one takes its place
  if (!LittleFS.rename(kPanelTempPath, kPanelPath)) {
    // Put the old one back before answering: a failed update must change nothing.
    if (hadPanel && !LittleFS.exists(kPanelPath)) {
      LittleFS.rename(kPanelBackupPath, kPanelPath);
    }
    LittleFS.remove(kPanelTempPath);
    Serial.println("[panel] swap failed: cannot install the new panel, old one restored");
    http_.send(500, "application/json", "{\"ok\":false,\"error\":\"rename\"}");
    return;
  }
  // 3. the backup has done its job
  LittleFS.remove(kPanelBackupPath);
  // A stale plain copy would be served to any client without gzip, and it also
  // costs the space the next upload needs.
  if (LittleFS.exists(kPanelPlainPath)) LittleFS.remove(kPanelPlainPath);

  char reply[96];
  snprintf(reply, sizeof(reply),
           "{\"ok\":true,\"bytes\":%u,\"free\":%u}", static_cast<unsigned>(size),
           static_cast<unsigned>(LittleFS.totalBytes() - LittleFS.usedBytes()));
  http_.send(200, "application/json", reply);
  Serial.printf("[panel] replaced with %u B, restarting\n", static_cast<unsigned>(size));
  panelRestartMs_ = millis() + kPanelRestartDelayMs;
  if (!panelRestartMs_) panelRestartMs_ = 1;
}

// A restart in the middle of a swap is the one case the two renames cannot cover by
// themselves: the running panel is called panel.old and the new one is not in place
// yet. Fixing that is a rename, and it is done before anything can ask for the panel.
void WebController::panelRecoverSwap() {
  // An upload that never finished is not a panel and only costs space.
  if (LittleFS.exists(kPanelTempPath)) {
    LittleFS.remove(kPanelTempPath);
    Serial.println("[panel] dropped an unfinished upload from before the restart");
  }
  if (LittleFS.exists(kPanelPath) || !LittleFS.exists(kPanelBackupPath)) return;
  if (LittleFS.rename(kPanelBackupPath, kPanelPath)) {
    Serial.println("[panel] a swap was interrupted - the previous panel is back");
  } else {
    Serial.println("[panel] a swap was interrupted and the backup cannot be restored");
  }
}

String WebController::mimeFor(const String& path) const {
  if (path.endsWith(".html")) return "text/html";
  if (path.endsWith(".css")) return "text/css";
  if (path.endsWith(".js")) return "text/javascript";
  if (path.endsWith(".json")) return "application/json";
  if (path.endsWith(".svg")) return "image/svg+xml";
  if (path.endsWith(".png")) return "image/png";
  if (path.endsWith(".ico")) return "image/x-icon";
  if (path.endsWith(".woff2")) return "font/woff2";
  return "application/octet-stream";
}

void WebController::handleStatic() {
  String path = http_.uri();
  if (path.endsWith("/")) path += "index.html";

  if (path.indexOf("..") >= 0) {
    http_.sendHeader("Cache-Control", "no-store");
    http_.send(400, "text/plain", "bad path");
    return;
  }

  // Prefer the pre-compressed asset when the client accepts it.
  const bool acceptsGzip = http_.header("Accept-Encoding").indexOf("gzip") >= 0;
  String servePath = path;
  if (acceptsGzip && LittleFS.exists(path + ".gz")) servePath = path + ".gz";

  if (!LittleFS.exists(servePath)) {
    http_.sendHeader("Cache-Control", "no-store");
    http_.send(404, "text/plain", "not found");
    return;
  }

  File file = LittleFS.open(servePath, "r");
  if (!file) {
    http_.send(500, "text/plain", "read error");
    return;
  }

  const bool isHtml = path.endsWith(".html");
  http_.sendHeader("Cache-Control", isHtml ? "no-cache" : "public, max-age=300");
  http_.sendHeader("Vary", "Accept-Encoding");
  // Note: WebServer::_streamFileCore adds Content-Encoding: gzip itself when the
  // streamed file name ends with .gz. Adding it here as well would emit the
  // header twice and browsers reject that with ERR_CONTENT_DECODING_FAILED.
  http_.streamFile(file, mimeFor(path));
  file.close();
}

void WebController::onWsEvent(uint8_t client, WStype_t type, uint8_t* payload,
                              size_t length) {
  switch (type) {
    case WStype_CONNECTED: {
      const auto* ip = reinterpret_cast<const char*>(payload);
      Serial.printf("[ws] client %u connected from %s\n", client, ip ? ip : "?");
      if (client < WEBSOCKETS_SERVER_CLIENT_MAX) {
        clientSeenMs_[client] = millis();
        clientConnectMs_[client] = millis();
        clientIp_[client] = ip ? ip : "";
        clientName_[client] = "";
        // A new browser on a recycled slot must not inherit what the old one
        // never finished reading.
        resetSend(client);
        // From here on the socket is a WebSocket and frames may be written to it.
        clientReady_[client] = true;
      }
      JsonDocument doc;
      doc["type"] = "hello";
      doc["fw"] = FW_VERSION;
      doc["host"] = HOSTNAME;
      doc["wsPort"] = WS_PORT;
      doc["armed"] = armed_;
      // How the board last restarted, so a reboot in the middle of a drive can be
      // named instead of guessed: a brownout is power, a panic is firmware.
      doc["reset"] = resetReasonName();
      String out;
      serializeJson(doc, out);
      queueFrame(client, out, true);
      // The panel that just opened takes the sticks: the child holding the new
      // phone should not have to hunt for a button, and the panel that loses it
      // is told so, by name, instead of quietly doing nothing.
      grantControl(client, "new panel");
      break;
    }
    case WStype_DISCONNECTED:
      Serial.printf("[ws] client %u disconnected\n", client);
      if (client < WEBSOCKETS_SERVER_CLIENT_MAX) {
        clientReady_[client] = false;
        clientSeenMs_[client] = 0;
        clientConnectMs_[client] = 0;
        clientIp_[client] = "";
        clientName_[client] = "";
        resetSend(client);
      }
      if (client == controlOwner_) {
        controlOwner_ = 255;
        if (armed_) releaseDrive("control link lost");
        // Hand the sticks to the most recently opened panel that is still here.
        const uint8_t next = newestClient(255);
        if (next != 255) grantControl(next, "previous owner left");
        else tellOthersWhoHasControl(255);
      }
      break;
    case WStype_TEXT: {
      // Any frame proves the browser is still reading its socket, which is what
      // decides whether it is worth pushing telemetry to it. It also proves the
      // link carries packets in at least one direction, which is what the idle
      // rejoin in net_wifi looks at.
      lastInboundMs_ = millis();
      if (client < WEBSOCKETS_SERVER_CLIENT_MAX) {
        clientSeenMs_[client] = millis();
      }
      if (length > 1024) {
        sendError(client, "command too large");
        return;
      }
      JsonDocument doc;
      const DeserializationError err = deserializeJson(doc, payload, length);
      if (err) {
        sendError(client, "invalid json");
        return;
      }
      const char* cmd = doc["type"] | "";
      handleCommand(client, cmd, doc.as<JsonVariantConst>());
      break;
    }
    default:
      break;
  }
}

void WebController::handleTestArm(uint8_t client, JsonVariantConst doc) {
  const bool want = doc["armed"] | false;
  if (!want) {
    const bool was = testArmed_;
    stopTest("disarmed by operator");
    sendAck(client, was ? "test disarmed" : "test idle");
    return;
  }
  if (fault_) {
    sendError(client, "fault latched, clear first");
    return;
  }
  if (power_.missingMask() != 0) {
    sendError(client, "power monitors missing");
    return;
  }
  // Normal driving gives way rather than being refused: the diagnostic is what
  // an operator asks for, and one armed mode at a time is the point.
  if (armed_) {
    armed_ = false;
    driveWatchdog().disarm();
    drive_.stop();
    drive_.brake();
    drive_.cut();
  }
  float max = doc["max"] | testMax_;
  if (!(max > 0.0f)) max = TEST_MAX_PWM_DEFAULT;
  testMax_ = constrain(max, 0.05f, TEST_MAX_PWM_LIMIT);
  testArmed_ = true;
  testLeft_ = testRight_ = 0.0f;
  testStartMs_ = millis();
  lastDriveMs_ = millis();
  drive_.setTargets(0.0f, 0.0f);
  drive_.setMode(DriveMode::Run);
  power_.blank(PowerMonitor::Section::Drive, millis());
  Serial.printf("[test] armed, limit %.0f%%\n", testMax_ * 100.0f);
  sendAck(client, "test armed");
}

void WebController::handleTestDrive(uint8_t client, JsonVariantConst doc) {
  if (!testArmed_) {
    sendError(client, "test not armed");
    return;
  }
  if (millis() - testStartMs_ > TEST_TIME_LIMIT_MS) {
    stopTest("test time limit");
    sendError(client, "test time limit");
    return;
  }
  // The bench test is hold-to-run with the same 300 ms window, so it gets the same
  // failsafe: a blocked loop must not leave a test spinning either.
  const float left = constrain(doc["left"] | 0.0f, -1.0f, 1.0f);
  const float right = constrain(doc["right"] | 0.0f, -1.0f, 1.0f);
  testLeft_ = left;
  testRight_ = right;
  drive_.setTargets(left * testMax_, right * testMax_);
  lastDriveMs_ = millis();
  driveWatchdog().feed(lastDriveMs_);
  ++commands_;
}

void WebController::stopTest(const char* reason) {
  if (!testArmed_ && testLeft_ == 0.0f && testRight_ == 0.0f) return;
  const bool was = testArmed_;
  testArmed_ = false;
  testLeft_ = testRight_ = 0.0f;
  driveWatchdog().disarm();
  drive_.stop();
  drive_.brake();
  drive_.cut();
  Serial.printf("[test] %s\n", reason);
  if (!was) return;
  JsonDocument doc;
  doc["type"] = "test";
  doc["armed"] = false;
  doc["reason"] = reason;
  String out;
  serializeJson(doc, out);
  sendEveryone(out, true);
}

void WebController::handlePowerCommand(uint8_t client, JsonVariantConst doc) {
  const char* sectionName = doc["section"] | "all";
  const char* what = doc["what"] | "all";
  const bool allSections = strcmp(sectionName, "all") == 0;
  PowerMonitor::Section target = PowerMonitor::Section::Drive;
  if (!allSections) {
    if (strcmp(sectionName, "drive") == 0) target = PowerMonitor::Section::Drive;
    else if (strcmp(sectionName, "arm") == 0) target = PowerMonitor::Section::Arm;
    else if (strcmp(sectionName, "navcam") == 0) target = PowerMonitor::Section::Navcam;
    else {
      sendError(client, "unknown power section");
      return;
    }
  }

  const bool doPeak = strcmp(what, "peak") == 0 || strcmp(what, "all") == 0;
  const bool doEnergy = strcmp(what, "energy") == 0 || strcmp(what, "all") == 0;
  const bool doAlarm = strcmp(what, "alarm") == 0 || strcmp(what, "all") == 0;
  if (!doPeak && !doEnergy && !doAlarm) {
    sendError(client, "unknown power reset");
    return;
  }

  auto apply = [&](PowerMonitor::Section section) {
    if (doPeak) power_.resetPeak(section);
    if (doEnergy) power_.resetEnergy(section);
    if (doAlarm) power_.resetAlarm(section);
  };
  if (allSections) {
    for (uint8_t i = 0; i < 3; i += 1) {
      apply(static_cast<PowerMonitor::Section>(i));
    }
  } else {
    apply(target);
  }
  // Clearing a DRIVE alarm also clears the drive fault it latched, otherwise the
  // rover would stay blocked by a fault nobody can see any more.
  if (doAlarm && (allSections || target == PowerMonitor::Section::Drive)) {
    if (fault_ && faultText_ == "drive overcurrent") {
      fault_ = false;
      faultText_ = "";
    }
  }
  Serial.printf("[power] reset %s/%s\n", sectionName, what);
  sendAck(client, "power reset");
}

void WebController::handleDriveConfig(uint8_t client, JsonVariantConst doc) {
  if (doc["invertLeft"].is<bool>() || doc["invertRight"].is<bool>()) {
    drive_.setInverted(doc["invertLeft"] | drive_.leftInverted(),
                       doc["invertRight"] | drive_.rightInverted());
  }
  if (doc["slew"].is<float>()) {
    const float slew = constrain(doc["slew"] | drive_.slewPerSec(), 0.2f, 20.0f);
    drive_.setSlewPerSec(slew);
  }
  if (doc["max"].is<float>()) {
    const float max = constrain(doc["max"] | drive_.maxDuty(), 0.05f, DRIVE_MAX_DUTY);
    drive_.setMaxDuty(max);
  }
  // Coast and brake are bridge states the operator may want on purpose (chassis
  // on the bench, wheels free to turn). Run is never set from here: that is what
  // arming is for.
  const char* mode = doc["mode"] | "";
  if (mode[0]) {
    if (armed_ || testArmed_) {
      sendError(client, "disarm first");
      return;
    }
    if (strcmp(mode, "coast") == 0) drive_.setMode(DriveMode::Coast);
    else if (strcmp(mode, "brake") == 0) drive_.setMode(DriveMode::Brake);
    else if (strcmp(mode, "standby") == 0) drive_.setMode(DriveMode::Standby);
    else {
      sendError(client, "unknown bridge mode");
      return;
    }
  }
  Serial.printf("[drive] cfg invert=%d/%d slew=%.1f max=%.2f mode=%s\n",
                drive_.leftInverted() ? 1 : 0, drive_.rightInverted() ? 1 : 0,
                drive_.slewPerSec(), drive_.maxDuty(), drive_.modeName());
  sendAck(client, "drive config");
}

// Two things share this command: the ramp rate (the feel of the arm) and a
// channel's pulse window (the calibration). Both are tunable while the rover is
// on the bench so the numbers can be found by moving the joints rather than by
// reflashing, exactly like the drive slew above.
void WebController::handleServoConfig(uint8_t client, JsonVariantConst doc) {
  if (doc["slew"].is<float>()) {
    servoSlewPerSec_ = constrain(doc["slew"] | servoSlewPerSec_, 0.2f, 20.0f);
  }

  const int id = doc["id"] | -1;
  uint16_t minUs = 0;
  uint16_t maxUs = 0;
  if (id >= 0) {
    if (id >= SERVO_COUNT) {
      sendError(client, "servo id out of range");
      return;
    }
    // A window is only ever set as a complete pair: taking one end from the
    // command and the other from a default would silently narrow a joint.
    if (!doc["minUs"].is<int>() || !doc["maxUs"].is<int>()) {
      sendError(client, "servo window needs minUs and maxUs");
      return;
    }
    if (!pca9685().present()) {
      sendError(client, "servo driver missing");
      return;
    }
    // Narrowing a joint's window is always allowed; widening it is what a
    // calibration is for, so the answer says what was set rather than "ok".
    if (!pca9685().setRange(SERVO_CHANNEL(id),
                            static_cast<uint16_t>(doc["minUs"].as<int>()),
                            static_cast<uint16_t>(doc["maxUs"].as<int>()))) {
      sendError(client, "servo range rejected");
      return;
    }
    minUs = pca9685().minUs(SERVO_CHANNEL(id));
    maxUs = pca9685().maxUs(SERVO_CHANNEL(id));
    Serial.printf("[pca] joint %d (ch%u) window %u-%u us\n", id, SERVO_CHANNEL(id), minUs,
                  maxUs);
  }

  JsonDocument out;
  out["type"] = "ack";
  out["what"] = "servo config";
  out["slew"] = servoSlewPerSec_;
  if (id >= 0) {
    out["id"] = id;
    out["minUs"] = minUs;
    out["maxUs"] = maxUs;
  }
  String frame;
  serializeJson(out, frame);
  queueFrame(client, frame, true);
  pumpSends();
}

void WebController::handleSoundCommand(uint8_t client, JsonVariantConst doc) {
  // Hold-to-sound, like the drive: the panel repeats the request while a button
  // is down, and the buzzer drops it 400 ms after the last one. A press whose
  // release never arrives therefore cannot leave the horn on.
  (void)client;
  // A latched fault means the engines are dead, so there is nothing to announce:
  // requests that arrive while it stands are ignored rather than rejected,
  // because the panel keeps repeating them for as long as a button is held.
  if (fault_) return;
  buzzer_.requestWarning(doc["warning"] | false, millis());
  buzzer_.requestHorn(doc["horn"] | false, millis());
  buzzer_.requestTune(doc["tune"] | false, millis());
  // An interjection is a one-shot, so an absent field means "nothing to say"
  // rather than "stop saying it". The name carries the mood and the D-pad key, so
  // the eight motifs stay readable in the frame log: "happy-up", "sad-right"...
  const JsonVariantConst say = doc["say"];
  if (say.is<const char*>()) {
    const char* word = say.as<const char*>();
    const bool happy = strncmp(word, "happy-", 6) == 0;
    const bool sad = strncmp(word, "sad-", 4) == 0;
    if (happy || sad) {
      const char* key = word + (happy ? 6 : 4);
      uint8_t dir = 0;
      if (strcmp(key, "up") == 0) dir = 0;
      else if (strcmp(key, "down") == 0) dir = 1;
      else if (strcmp(key, "left") == 0) dir = 2;
      else if (strcmp(key, "right") == 0) dir = 3;
      else return;
      buzzer_.requestSay(happy, dir);
    }
  }
}

void WebController::handleCommand(uint8_t client, const char* type,
                                  JsonVariantConst doc) {
  const bool isOwner = (client == controlOwner_);
  if (isOwner) ownerSeenMs_ = millis();

  if (strcmp(type, "ping") == 0) {
    JsonDocument reply;
    reply["type"] = "pong";
    // The panel sends its own epoch milliseconds back, which is 41 bits wide: a
    // 32-bit read turns it into a zero, and a double prints as 1.79e12 in the
    // frame log. An integer type keeps the number the panel sent.
    reply["t"] = doc["t"].as<long long>();
    reply["ms"] = millis();
    String out;
    serializeJson(reply, out);
    // A pong is a courtesy and takes the same queue as everything else: a stalled
    // socket costs it a slot, never the control loop.
    queueFrame(client, out, false);
    return;
  }

  if (strcmp(type, "hello") == 0) {
    // A panel may introduce itself: the name is what the other panels show in
    // their hand-over notice, so it is worth accepting at any time.
    const char* name = doc["name"] | "";
    if (client < WEBSOCKETS_SERVER_CLIENT_MAX && name[0]) {
      clientName_[client] = String(name).substring(0, 32);
    }
    JsonDocument reply;
    reply["type"] = "hello";
    reply["fw"] = FW_VERSION;
    reply["host"] = HOSTNAME;
    reply["wsPort"] = WS_PORT;
    reply["armed"] = armed_;
    reply["reset"] = resetReasonName();
    String out;
    serializeJson(reply, out);
    queueFrame(client, out, true);
    return;
  }

  if (strcmp(type, "claim") == 0) {
    const char* name = doc["name"] | "";
    bool named = false;
    if (client < WEBSOCKETS_SERVER_CLIENT_MAX && name[0]) {
      const String wanted = String(name).substring(0, 32);
      named = clientName_[client] != wanted;
      clientName_[client] = wanted;
    }
    // Asking for the sticks always works: two children arguing over the rover
    // must be able to settle it, and the panel that lets go is told who took
    // over. The drive itself is stopped first, so nothing keeps moving under a
    // panel that no longer has control.
    grantControl(client, "claim");
    // A panel introduces itself in the same frame it claims, which arrives a
    // moment after the connect-time hand-over: announce again so the other
    // panels' notice shows the name and not just an address.
    if (named && client == controlOwner_) tellOthersWhoHasControl(client);
    return;
  }

  if (strcmp(type, "release") == 0) {
    if (isOwner) {
      controlOwner_ = 255;
      if (armed_) stopAll("control released");
      sendAck(client, "release");
      const uint8_t next = newestClient(client);
      if (next != 255) grantControl(next, "owner released");
      else tellOthersWhoHasControl(255);
    }
    return;
  }

  // Emergency stop belongs to everybody: a panel that is only watching must
  // still be able to stop the rover, and reaching it must not need control.
  if (strcmp(type, "stop") == 0) {
    stopAll("operator stop");
    sendAck(client, "stopped");
    return;
  }

  if (!isOwner) {
    sendError(client, "not the control owner");
    return;
  }

  if (strcmp(type, "arm") == 0) {
    const bool want = doc["armed"] | false;
    if (want) {
      // A latched fault (operator stop, timeout, lost link) must be cleared on
      // purpose; arming is not a back door out of it.
      if (fault_) {
        sendError(client, "fault latched, clear first");
        return;
      }
      // No power monitors, no drive: they are what notices a stalled motor or a
      // jammed servo, and a rover that cannot see its own current is a rover
      // that must not be handed to a child.
      if (power_.missingMask() != 0) {
        sendError(client, "power monitors missing");
        return;
      }
      if (testArmed_) stopTest("normal drive armed");
      armed_ = true;
      drive_.enable(true);
      lastDriveMs_ = millis();
      driveWatchdog().feed(lastDriveMs_);
      throttle_ = steer_ = 0.0f;
      drive_.setTargets(0, 0);
      // Starting a motor is not an overload: ignore the inrush for a moment.
      power_.blank(PowerMonitor::Section::Drive, millis());
      Serial.println("[ctrl] armed");
    } else {
      armed_ = false;
      driveWatchdog().disarm();
      drive_.stop();
      // Releasing the deadman brakes instead of coasting: the rover has to be
      // standing still by the time the operator's thumb is off the button, not
      // halfway down the garden.
      drive_.brake();
      drive_.cut();
      throttle_ = steer_ = 0.0f;
      Serial.println("[ctrl] disarmed");
    }
    sendAck(client, want ? "armed" : "disarmed");
    return;
  }

  if (strcmp(type, "drive") == 0) {
    if (testArmed_) {
      // One pair of wheels, one owner: the diagnostic and normal driving never
      // run at the same time.
      sendError(client, "test mode active");
      return;
    }
    if (!armed_) {
      sendError(client, "not armed");
      return;
    }
    const float t = constrain(doc["t"] | 0.0f, -1.0f, 1.0f);
    const float s = constrain(doc["s"] | 0.0f, -1.0f, 1.0f);
    throttle_ = t;
    steer_ = s;
    // The distance sensor is a gauge, not a brake: it is measured and shown, and
    // it never touches the motors. Operator commands go to the bridge unchanged.
    // left = throttle + steering, right = throttle - steering. When the pair
    // leaves [-1, 1] both are scaled by the same factor, so a hard turn keeps
    // the ratio between the wheels instead of clamping one and skewing the arc.
    float left = t + s;
    float right = t - s;
    const float peak = fmaxf(fabsf(left), fabsf(right));
    if (peak > 1.0f) {
      left /= peak;
      right /= peak;
    }
    drive_.setTargets(left, right);
    lastDriveMs_ = millis();
    driveWatchdog().feed(lastDriveMs_);
    lastSeq_ = doc["seq"] | lastSeq_;
    ++commands_;
    return;
  }

  if (strcmp(type, "clear") == 0) {
    fault_ = false;
    faultText_ = "";
    sendAck(client, "cleared");
    return;
  }

  if (strcmp(type, "test_arm") == 0) {
    handleTestArm(client, doc);
    return;
  }

  if (strcmp(type, "test_drive") == 0) {
    handleTestDrive(client, doc);
    return;
  }

  if (strcmp(type, "power") == 0) {
    handlePowerCommand(client, doc);
    return;
  }

  if (strcmp(type, "drive_cfg") == 0) {
    handleDriveConfig(client, doc);
    return;
  }

  if (strcmp(type, "servo_cfg") == 0) {
    handleServoConfig(client, doc);
    return;
  }

  if (strcmp(type, "sound") == 0) {
    handleSoundCommand(client, doc);
    return;
  }

  // Reboot the board into the ROM serial bootloader, so `pio run -t upload` works
  // over the cable without anyone holding BOOT and tapping EN. This board's
  // CH340 has no DTR/RTS wiring, so the dance is the only other way in; GPIO0 is
  // a strapping pin sampled at reset, so driving it low and resetting is exactly
  // the same thing the button does. The password is the same one OTA uses
  // because this hands control of the whole chip to whoever asks.
  if (strcmp(type, "boot") == 0) {
    const char* password = doc["password"] | "";
    if (strlen(OTA_PASSWORD) == 0 || strcmp(password, OTA_PASSWORD) != 0) {
      sendError(client, "bad password");
      return;
    }
    stopAll("bootloader");
    Serial.println("[boot] download mode requested, resetting into the ROM");
    sendAck(client, "bootloader");
    // The queue is non-blocking, so the ack needs a moment of pumping to leave
    // before the chip goes quiet rather than one delay() to block through.
    for (uint8_t pass = 0; pass < 15; pass += 1) {
      pumpSends();
      delay(10);
    }
    pinMode(0, OUTPUT);
    digitalWrite(0, LOW);
    delay(50);
    ESP.restart();
    return;
  }

  if (strcmp(type, "servo") == 0) {
    if (fault_) {
      // Servos stay where the emergency stop left them until the fault clears.
      sendError(client, "fault latched, clear first");
      return;
    }
    const int id = doc["id"] | -1;
    if (id < 0 || id >= SERVO_COUNT) {
      sendError(client, "servo id out of range");
      return;
    }
    servos_[id] = constrain(doc["value"] | 0.5f, 0.0f, 1.0f);
    // A frame without `hold` is a one-shot pose (the console, a test rig); a frame with
    // hold:false is the operator letting go and releases the joint at once. The joint
    // index is NOT the channel: it is 0..5 on a chip whose joints live on channels
    // 8..13, so a release has to go through SERVO_CHANNEL() like every other write.
    // It did not, and the bug was invisible for as long as channels 0..3 carried no
    // hardware - the day the four driving lamps were wired to 1, 2, 3 and 4, letting
    // go of RB switched the position lamps (channels 1 and 3), the stop lamp (2) and
    // the beacon (0) off, and they came back 250 ms later on the lamp re-assert beat:
    // the "single flash when RB is released" of 2026-12-06.
    if (doc["hold"].is<bool>() && !(doc["hold"] | true)) {
      pca9685().off(SERVO_CHANNEL(id));
      servoDriven_[id] = false;
      servoApplied_[id] = -1.0f;
      sendAck(client, "servo");
      return;
    }
    servoHoldMs_[id] = millis();
    // Joints 0..5 live on PCA channels 8..13 (SERVO_FIRST_CHANNEL), which is why every
    // write in this file goes through SERVO_CHANNEL() and none of them uses the id.
    if (!pca9685().present()) {
      sendError(client, "servo driver missing");
      return;
    }
    // The frame only sets the target; rampServos() walks the joint there, so a
    // single command is no longer a step. A joint nobody has asked anything of is
    // slack and has no position to ramp from, so the first command is also its
    // starting point.
    if (!servoDriven_[id]) {
      servoDriven_[id] = true;
      servoOut_[id] = servos_[id];
    }
    // A hold frame arrives 25 times a second per joint; acknowledging each one would
    // put four acks per tick on the same narrow link that carries the video. The
    // panel knows the frame landed because the next telemetry carries the value.
    const bool holdFrame = doc["hold"].is<bool>() && (doc["hold"] | false);
    if (!holdFrame) sendAck(client, "servo");
    return;
  }

  if (strcmp(type, "servo_us") == 0) {
    if (fault_) {
      // The same gate `servo` has: after a STOP the joints stay where the stop
      // found them, and a raw pulse is not a way round that.
      sendError(client, "fault latched, clear first");
      return;
    }
    const int id = doc["id"] | -1;
    if (id < 0 || id >= SERVO_COUNT) {
      sendError(client, "servo id out of range");
      return;
    }
    if (!pca9685().present()) {
      sendError(client, "servo driver missing");
      return;
    }
    // Raw microseconds, but only inside this channel's calibrated window: a
    // raw write may narrow what the panel can ask for, never widen what the
    // joint is allowed to do. The id is a joint; the channel is where that joint
    // sits on the chip.
    const uint8_t channel = SERVO_CHANNEL(id);
    const uint16_t lo = pca9685().minUs(channel);
    const uint16_t hi = pca9685().maxUs(channel);
    const int us = doc["us"] | SERVO_CENTER_US;
    if (us < lo || us > hi) {
      char message[72];
      snprintf(message, sizeof(message), "servo_us %d outside the window %u-%u us", us, lo, hi);
      sendError(client, message);
      return;
    }
    if (!pca9685().setPulse(channel, static_cast<uint16_t>(us))) {
      sendError(client, "servo write failed");
      return;
    }
    // The ramp model has to learn where the joint now is: a raw pulse moved it,
    // and the next freeze or the next ramp must start from the real position
    // rather than from whatever the last ramp believed. The joint is still not
    // "driven" - a bench sweep holds its pulse without a refresh loop, and the
    // hold timeout would let go of it.
    {
      float unit = (hi > lo) ? static_cast<float>(us - lo) / static_cast<float>(hi - lo) : 0.5f;
      if (pca9685().inverted(channel)) unit = 1.0f - unit;
      servos_[id] = unit;
      servoOut_[id] = unit;
      servoApplied_[id] = unit;
    }
    sendAck(client, "servo_us");
    return;
  }

  if (strcmp(type, "pca") == 0) {
    // A bench diagnostic, like `lamps check` and `sonar`: this chip losing its
    // register file is a real event on this rover - the lamps noticed it thirty
    // times in one session - and until now the only way to watch the recovery was to
    // wait for one to happen. Recovering switches every servo output off for a
    // moment, so it is refused while the drive is armed.
    if (armed_ || testArmed_) {
      sendError(client, "disarm first");
      return;
    }
    const char* what = doc["what"] | "recover";
    if (strcmp(what, "recover") != 0) {
      sendError(client, "unknown pca action");
      return;
    }
    if (!pca9685().present()) {
      sendError(client, "servo driver missing");
      return;
    }
    const bool ok = pca9685().recover();
    JsonDocument out;
    out["type"] = "ack";
    out["what"] = "pca recover";
    out["ok"] = ok;
    out["generation"] = pca9685().generation();
    String frame;
    serializeJson(out, frame);
    queueFrame(client, frame, true);
    pumpSends();
    return;
  }

  if (strcmp(type, "beacon") == 0) {
    // A wiring check: "on" and "off" hold the lamp, "auto" hands it back to the
    // servo logic. Nothing in the panel uses it; it is how a new light is proved
    // to switch at all.
    const char* mode = doc["mode"] | "auto";
    if (strcmp(mode, "on") == 0) beacon().force(1);
    else if (strcmp(mode, "off") == 0) beacon().force(0);
    else if (strcmp(mode, "auto") == 0) beacon().force(-1);
    else {
      sendError(client, "unknown beacon mode");
      return;
    }
    sendAck(client, "beacon");
    return;
  }

  if (strcmp(type, "lamps") == 0) {
    // A wiring check: "posA", "posB", "stop" or "head" blinks that one channel for
    // thirty seconds, "off" hands it back. Nothing in the panel uses it; it is how a
    // new lamp is proved to be on the channel it is supposed to be on.
    const char* which = doc["check"] | "";
    if (!lamps().check(which, millis())) {
      sendError(client, "unknown lamp");
      return;
    }
    sendAck(client, "lamps");
    return;
  }

  if (strcmp(type, "sonar") == 0) {
    // A bench self-test for a sensor that answers with nothing: trigger read-back,
    // every echo edge since boot, and one blocking pulseIn(). Refused while armed,
    // because pulseIn() waits up to the timeout and the drive must not wait for it.
    if (armed_) {
      sendError(client, "disarm first");
      return;
    }
    JsonDocument out;
    out["type"] = "sonar_selftest";
    JsonObject test = out["selftest"].to<JsonObject>();
    range_.front().selftest(test, millis());
    String frame;
    serializeJson(out, frame);
    queueFrame(client, frame, true);
    pumpSends();
    return;
  }

  if (strcmp(type, "light") == 0) {
    const char* id = doc["id"] | "";
    const bool on = doc["on"] | false;
    if (strcmp(id, "front") == 0) {
      lightFront_ = on;
      // The lamp itself follows the command: PWM4 is the headlights, and the panel
      // chip is the only thing that switches them.
      lamps().setHead(on);
    } else if (strcmp(id, "rear") == 0) {
      lightRear_ = on;
    } else if (strcmp(id, "beacon") == 0) {
      lightBeacon_ = on;
    } else {
      sendError(client, "unknown light");
      return;
    }
    sendAck(client, "light");
    return;
  }

  sendError(client, "unknown command");
}

void WebController::grantControl(uint8_t client, const char* why) {
  const bool changed = (controlOwner_ != client);
  controlOwner_ = client;
  ownerSeenMs_ = millis();

  if (changed) {
    // Whatever the previous panel had moving stops here: control changing hands
    // is not a reason for the wheels to keep turning.
    if (armed_) releaseDrive("control taken over");
    tellOthersWhoHasControl(client);
    Serial.printf("[ctrl] %s: client %u now owns control\n", why, client);
  }

  // Always confirm, so a panel that asks again is not left waiting.
  JsonDocument reply;
  reply["type"] = "claimed";
  reply["client"] = client;
  String out;
  serializeJson(reply, out);
  queueFrame(client, out, true);
}

// Tells every panel except the owner who holds the sticks. The name comes from
// the panel itself, the address from the socket, so the notice can say
// "Kitchen-laptop (192.168.1.20)" instead of "somebody".
void WebController::tellOthersWhoHasControl(uint8_t newOwner) {
  JsonDocument doc;
  doc["type"] = "owner";
  if (newOwner == 255) {
    doc["name"] = "";
    doc["ip"] = "";
    doc["client"] = -1;
  } else {
    doc["name"] = clientName_[newOwner];
    doc["ip"] = clientIp_[newOwner];
    doc["client"] = newOwner;
  }
  String out;
  serializeJson(doc, out);
  for (uint8_t i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i += 1) {
    if (i == newOwner || !canSend(i)) continue;
    queueFrame(i, out, true);
  }
  pumpSends();
}

uint8_t WebController::newestClient(uint8_t exceptClient) {
  uint8_t best = 255;
  uint32_t bestMs = 0;
  for (uint8_t i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i += 1) {
    if (i == exceptClient || !canSend(i)) continue;
    if (best == 255 || clientConnectMs_[i] >= bestMs) {
      bestMs = clientConnectMs_[i];
      best = i;
    }
  }
  return best;
}

void WebController::broadcastTelemetry() {
  // Reused across frames on purpose. Building this document from scratch ten
  // times a second meant a few dozen heap allocations and frees per second of
  // 1.4 kB and smaller blocks, and the ESP32's single heap does not coalesce well:
  // measured on 2026-12-04 the free heap slid by ~1.5 kB a minute with nobody even
  // connected, and once it fragmented nothing larger than a TCP segment could be
  // allocated any more - /api/status answered while a 74 kB panel download stalled
  // after 158 bytes. A member document keeps its pool, a member String keeps its
  // capacity.
  JsonDocument& doc = telemetryDoc_;
  doc.clear();
  doc["type"] = "telemetry";
  doc["ms"] = millis();
  doc["uptime"] = millis() / 1000UL;
  doc["armed"] = armed_;
  doc["fault"] = fault_ ? faultText_ : "";
  doc["throttle"] = throttle_;
  doc["steer"] = steer_;
  doc["left"] = drive_.leftDuty();
  doc["right"] = drive_.rightDuty();
  doc["seq"] = lastSeq_;
  doc["cmd"] = commands_;
  doc["rssi"] = wifiStatus().rssi;
  doc["mode"] = modeName();
  doc["ip"] = wifiStatus().ip.toString();
  doc["ssid"] = wifiStatus().ssid;
  doc["clients"] = static_cast<int>(ws_.connectedClients());
  // Every frame carries the verdict, so a panel that connects to a rover with a
  // missing monitor finds out in 100 ms instead of after a round of commands.
  JsonObject health = doc["health"].to<JsonObject>();
  const bool powerOk = power_.missingMask() == 0;
  health["ok"] = powerOk;
  if (!powerOk) health["missing"] = power_.missingList();
  doc["control"] = controlOwner_ == 255 ? -1 : static_cast<int>(controlOwner_);
  // Who that is, so a panel that is only watching can name the one that drives.
  doc["controlName"] = controlOwner_ == 255 ? "" : clientName_[controlOwner_];
  doc["controlIp"] = controlOwner_ == 255 ? "" : clientIp_[controlOwner_];
  doc["fw"] = FW_VERSION;

  JsonObject heap = doc["heap"].to<JsonObject>();
  heap["free"] = ESP.getFreeHeap();
  heap["total"] = ESP.getHeapSize();
  JsonObject fs = doc["fs"].to<JsonObject>();
  fs["used"] = LittleFS.usedBytes();
  fs["total"] = LittleFS.totalBytes();
  doc["cpu"] = cpuPercent_;
  // Die temperature from the internal sensor; it reads a few degrees above the
  // surrounding air and is not calibrated per chip.
  doc["temp"] = temperatureRead();

  // Not wired yet: reported as null so the UI shows "no reading" instead of 0
  // and never claims the bumpers are clear when nothing is connected. The panel
  // draws the sonar beam and the four bumper pads from these two fields, so they
  // stay in the frame even though the telemetry card no longer lists them.
  const uint32_t nowMs = millis();
  JsonObject sonar = doc["sonar"].to<JsonObject>();
  range_.front().fillJson(sonar, nowMs);
  sonar["periodMs"] = SONAR_PERIOD_MS;
  sonar["timeoutMs"] = SONAR_TIMEOUT_MS;
  sonar["sensors"] = range_.count();
  // The drawings read `distance`; keep it in step with the number the card shows,
  // and null (not 0) when there is nothing trustworthy to draw.
  if (sonar["cm"].is<float>()) doc["distance"] = sonar["cm"];
  else doc["distance"] = nullptr;

  // Four bumpers: front-left, front-right, rear-left, rear-right.
  doc["bump"] = nullptr;
  // Supply voltage needs a divider on an ADC pin; until one is fitted the panel
  // keeps the Voltage row hidden instead of showing a made-up number. The
  // per-rail voltages do come from the INA219 monitors once they answer.
  doc["volt"] = nullptr;

  JsonArray servos = doc["servos"].to<JsonArray>();
  // What the joints are being driven with, not what was asked for: mid-ramp those
  // differ, and a panel that reconnects should start from the truth.
  for (float value : servoOut_) servos.add(value);
  JsonObject servoDriver = doc["servo"].to<JsonObject>();
  servoDriver["present"] = pca9685().present();
  servoDriver["minUs"] = SERVO_MIN_US;
  servoDriver["maxUs"] = SERVO_MAX_US;
  servoDriver["slewPerSec"] = servoSlewPerSec_;
  // How many times the chip has been set up: a jump here means it lost its register
  // file and was rebuilt, which is exactly when "the value has not changed" stops
  // being a safe reason to skip a write.
  servoDriver["pcaGen"] = pca9685().generation();
  // Pulse widths read back from the chip itself for the six joints: this is the
  // only way to tell "the write was accepted" from "the chip is really
  // generating it" without a scope. The array is indexed by joint, not by channel,
  // so the panel keeps its 0..5 indices while the servos themselves sit on channels
  // 8-13.
  JsonArray readback = servoDriver["readbackUs"].to<JsonArray>();
  for (uint8_t joint = 0; joint < SERVO_COUNT; ++joint) {
    uint16_t us = 0;
    readback.add(pca9685().readBackUs(SERVO_CHANNEL(joint), &us) ? us : -1);
  }
  // Per-joint windows, so a calibration done from the bench can be seen (and
  // later stored) instead of living only in the session that set it.
  JsonArray lows = servoDriver["rangeMinUs"].to<JsonArray>();
  JsonArray highs = servoDriver["rangeMaxUs"].to<JsonArray>();
  for (uint8_t joint = 0; joint < SERVO_COUNT; ++joint) {
    lows.add(pca9685().minUs(SERVO_CHANNEL(joint)));
    highs.add(pca9685().maxUs(SERVO_CHANNEL(joint)));
  }
  // Which joints are mounted the other way round. The panel draws the arm from the
  // commanded 0..100 %, so it needs this table to draw it truthfully - and it must be
  // the firmware's table, not a copy, or the picture and the arm will disagree again.
  JsonArray invert = servoDriver["invert"].to<JsonArray>();
  for (uint8_t joint = 0; joint < SERVO_COUNT; ++joint) {
    invert.add(pca9685().inverted(SERVO_CHANNEL(joint)) ? 1 : 0);
  }

  JsonObject lights = doc["lights"].to<JsonObject>();
  lights["front"] = lightFront_;
  lights["rear"] = lightRear_;
  lights["beacon"] = lightBeacon_;

  // The four driving lamps: what the chip is really holding, not what was asked.
  JsonObject lampsJson = doc["lamps"].to<JsonObject>();
  lamps().fillJson(lampsJson);

  // The yellow beacon: what the rover is really doing with the lamp, not what
  // the panel asked for.
  JsonObject beaconJson = doc["beacon"].to<JsonObject>();
  beacon().fillJson(beaconJson);

  JsonObject buzzer = doc["buzzer"].to<JsonObject>();
  buzzer_.fillJson(buzzer, millis());

  // Bridge state, so the panel can show what the driver is really doing rather
  // than what was asked of it.
  JsonObject bridge = doc["bridge"].to<JsonObject>();
  bridge["mode"] = drive_.modeName();
  bridge["bits"] = PWM_RESOLUTION_BITS;
  bridge["hz"] = PWM_FREQ_HZ;
  bridge["max"] = drive_.maxDuty();
  bridge["slew"] = drive_.slewPerSec();
  bridge["soft"] = drive_.softStartPerSec();
  bridge["invertLeft"] = drive_.leftInverted();
  bridge["invertRight"] = drive_.rightInverted();
  bridge["rawLeft"] = drive_.leftRaw();
  bridge["rawRight"] = drive_.rightRaw();
  bridge["dirLeft"] = drive_.leftDirection();
  bridge["dirRight"] = drive_.rightDirection();

  JsonObject test = doc["test"].to<JsonObject>();
  test["armed"] = testArmed_;
  test["max"] = testMax_;
  test["limitMs"] = TEST_TIME_LIMIT_MS;
  test["left"] = testLeft_;
  test["right"] = testRight_;
  test["ms"] = testArmed_ ? static_cast<uint32_t>(millis() - testStartMs_) : 0;

  // Power at 5 Hz, not 10: three sections are about 900 bytes a frame, and
  // doubling that airtime on a weak link showed up as loop load (80 % against
  // 60 % measured before) because every WebSocket write competes with the
  // camera stream for the same radio. The requirement asks for 5-10 Hz.
  powerFrameTick_ = (powerFrameTick_ + 1) % POWER_TELEMETRY_DIVIDER;
  if (powerFrameTick_ == 0) {
    JsonObject power = doc["power"].to<JsonObject>();
    power_.fillJson(power, millis());
  }

  // The optional I2C sensor, if it was there at boot. `present: false` is the
  // signal the panel uses to keep the card hidden rather than showing dashes.
  JsonObject env = doc["env"].to<JsonObject>();
  env_.fillJson(env, millis());

  // What the socket layer had to swallow, so a panel dropping into its offline
  // frame can be explained instead of guessed at.
  JsonObject net = doc["net"].to<JsonObject>();
  net["skip"] = txSkipped_;
  net["slow"] = txSlow_;
  net["maxMs"] = txMaxMs_;
  net["room"] = socketRoom_;
  net["div"] = telemetryDivider_;   // 1 = 10 Hz, 5 = 2 Hz
  net["stall"] = loopStalls_;       // control passes that were blocked > 300 ms
  net["stallMs"] = stallWindowMs_;  // worst pass gap in the last second
  net["clients"] = static_cast<int>(ws_.connectedClients());

  // The failsafe outside the loop: how often it had to brake because the loop
  // itself was the thing that had stopped answering.
  JsonObject safety = doc["safety"].to<JsonObject>();
  driveWatchdog().fillJson(safety);

  telemetryOut_.remove(0);
  serializeJson(doc, telemetryOut_);
  sendEveryone(telemetryOut_);
}

// One frame to every client that is still listening. A client that has stopped
// talking (frozen tab, sleeping laptop) is also a client that has stopped
// reading: leave the quiet ones out, and let the queue drop what a congested one
// cannot take yet.
void WebController::sendEveryone(String& out, bool force) {
  const uint32_t now = millis();
  for (uint8_t i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i += 1) {
    if (!canSend(i)) continue;
    const bool quiet = clientSeenMs_[i] != 0
        && now - clientSeenMs_[i] > TELEMETRY_CLIENT_TIMEOUT_MS;
    if (quiet) continue;
    queueFrame(i, out, force);
  }
  pumpSends();
}

// Wraps a payload in a WebSocket text frame and puts it in the client's waiting
// slot. No bytes move here: a status frame that arrives while the previous one is
// still half way down a congested socket replaces it, and a critical frame
// queues behind nothing that could be more important than it.
bool WebController::queueFrame(uint8_t client, const String& payload, bool critical) {
  if (client >= WEBSOCKETS_SERVER_CLIENT_MAX) return false;
  // A socket that is still negotiating its upgrade owns the wire: anything
  // written now would arrive before the HTTP 101 and break the connection.
  if (!clientReady_[client]) return false;
  if (payload.length() > WS_SEND_MAX_BYTES - 10) return false;

  const bool waiting = sendNext_[client].length() > 0;
  if (!critical) {
    if (waiting && sendNextCritical_[client]) {
      // Something the panel must see is queued: a reading can wait for the next
      // tick, which will be truer than this one anyway.
      txSkipped_ += 1;
      return false;
    }
    // A reading that replaced another reading is congestion: the link did not
    // drain the previous frame before the next one was ready. Counting the
    // replacement is what lets the governor see a link that is merely too full
    // rather than one that is taking a long time per write.
    if (waiting) txSkipped_ += 1;
    sendNext_[client].remove(0);   // replaced below: the newest reading wins
  } else if (waiting && !sendNextCritical_[client]) {
    txSkipped_ += 1;               // a fault pushed a reading out
    sendNext_[client].remove(0);   // a fault is worth more than a status
  } else if (waiting && sendNext_[client].length() + payload.length() + 10
                        > WS_SEND_MAX_BYTES) {
    txSkipped_ += 1;
    sendNext_[client].remove(0);   // no room to keep both: the newer one goes
  }
  if (critical) sendNextCritical_[client] = true;

  String& slot = sendNext_[client];
  const size_t length = payload.length();
  slot.reserve(length + 10);
  slot += static_cast<char>(0x81);            // FIN + text
  if (length < 126) {
    slot += static_cast<char>(length);
  } else if (length < 65536) {
    slot += static_cast<char>(126);
    slot += static_cast<char>((length >> 8) & 0xFF);
    slot += static_cast<char>(length & 0xFF);
  } else {
    slot += static_cast<char>(127);
    for (int shift = 56; shift >= 0; shift -= 8) {
      slot += static_cast<char>((static_cast<uint64_t>(length) >> shift) & 0xFF);
    }
  }
  slot += payload;
  return true;
}

// Hands as much of the queue to the sockets as they will take right now. A
// partial write is legal and expected: the offset is remembered and the next pass
// continues exactly where this one stopped, which is what makes the whole thing
// non-blocking.
void WebController::pumpSends() {
  // A disconnect inside a flush re-enters this through the library's event
  // callback (the DISCONNECTED handler sends a frame), and two passes over the
  // same client slots is how a use-after-free is born. One pump at a time; the
  // closes it discovers are done after the pass, not inside it.
  if (pumping_) return;
  pumping_ = true;
  const uint32_t now = millis();
  for (uint8_t i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i += 1) {
    if (!canSend(i)) {
      if (sendHead_[i].length() || sendNext_[i].length()) resetSend(i);
      continue;
    }
    if (sendHead_[i].length() || sendNext_[i].length()) flushClient(i, now);
  }
  pumping_ = false;

  for (uint8_t i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i += 1) {
    if (!closePending_[i]) continue;
    closePending_[i] = false;
    Serial.printf("[ws] closing client %u\n", i);
    ws_.disconnect(i);
  }
}

// Drops whatever this slot still owes the socket. Called when a client leaves
// and when a new one takes its index: bytes from one browser must never be the
// header of another.
void WebController::resetSend(uint8_t client) {
  if (client >= WEBSOCKETS_SERVER_CLIENT_MAX) return;
  sendHead_[client].remove(0);
  sendNext_[client].remove(0);
  sendNextCritical_[client] = false;
  sendOff_[client] = 0;
  sendStartMs_[client] = 0;
  sendSinceMs_[client] = 0;
}

bool WebController::flushClient(uint8_t client, uint32_t nowMs) {
  if (sendHead_[client].length() == 0) {
    if (sendNext_[client].length() == 0) return true;
    sendHead_[client] = sendNext_[client];
    sendNext_[client].remove(0);
    sendNextCritical_[client] = false;
    sendOff_[client] = 0;
    // Two clocks, two questions. sendStartMs_ is when this frame began to go on
    // the wire, and its age is how long the whole frame took - that is the
    // number the governor needs. sendSinceMs_ is when the socket last took a
    // byte, and its age answers "has this client stopped reading". One clock
    // cannot answer both: refreshing it on progress is right for the second
    // question and, if it is also used for the first, makes every frame look
    // instantaneous.
    sendStartMs_[client] = nowMs;
    sendSinceMs_[client] = nowMs;
  }

  WEBSOCKETS_NETWORK_CLASS* socket = ws_.socketOf(client);
  const int fd = socket == nullptr ? -1 : socket->fd();
  if (fd < 0) {
    // Already gone: the library reached the same conclusion first.
    socketRoom_ = -2;
    resetSend(client);
    return false;
  }

  const size_t total = sendHead_[client].length();
  const char* base = sendHead_[client].c_str();
  while (sendOff_[client] < total) {
    const int wrote = ::send(fd, base + sendOff_[client], total - sendOff_[client],
                             MSG_DONTWAIT);
    if (wrote > 0) {
      sendOff_[client] += static_cast<size_t>(wrote);
      // The four second budget is for the socket making *no* progress: a link
      // that trickles a frame down slowly is slow, not dead.
      sendSinceMs_[client] = nowMs;
      continue;
    }
    if (wrote < 0 && (errno == EWOULDBLOCK || errno == EAGAIN)) break;  // full buffer
    if (wrote < 0 && errno == EINTR) continue;
    // A closed or broken socket, half way through a frame: nothing after this
    // point could be parsed, so close and let the panel open a new one.
    Serial.printf("[ws] client %u send failed (%d), closing\n", client, errno);
    txSkipped_ += 1;
    resetSend(client);
    closePending_[client] = true;
    return false;
  }

  if (sendOff_[client] < total) {
    socketRoom_ = 0;
    const uint32_t waited = nowMs - sendSinceMs_[client];
    if (waited > WS_SEND_STUCK_MS) {
      // Part of this frame is already on the wire, so its tail cannot simply be
      // dropped: everything after it would be read as the rest of this one. A
      // peer that has taken nothing for four seconds is gone anyway - close it
      // and let the panel reconnect, which is the only clean state left.
      Serial.printf("[ws] client %u took no data for %lu ms, closing\n", client,
                    static_cast<unsigned long>(waited));
      txSkipped_ += 1;
      resetSend(client);
      closePending_[client] = true;
      return false;
    }
    return false;
  }

  socketRoom_ = 1;
  const uint32_t took = nowMs - sendStartMs_[client];
  if (took > txMaxMs_) txMaxMs_ = took > 65535 ? 65535 : took;
  if (took >= TELEMETRY_SLOW_SEND_MS) txSlow_ += 1;
  sendHead_[client].remove(0);
  sendOff_[client] = 0;
  sendStartMs_[client] = 0;
  return true;
}

void WebController::sendAck(uint8_t client, const char* what) {
  JsonDocument doc;
  doc["type"] = "ack";
  doc["what"] = what;
  String out;
  serializeJson(doc, out);
  queueFrame(client, out, true);
  pumpSends();
}

void WebController::sendError(uint8_t client, const char* message) {
  // Refused frames arrive in bursts: after a blocked second the panel has a
  // queue of them, and answering each one is another blocking write. One
  // "not armed" every 250 ms says exactly the same thing; anything else (a
  // control hand-over, a range error) is rare and always goes out.
  const bool repeatable = strcmp(message, "not armed") == 0
      || strcmp(message, "test not armed") == 0;
  const uint32_t now = millis();
  if (repeatable && clientErrMs_[client] != 0 && now - clientErrMs_[client] < 250) return;
  if (repeatable) clientErrMs_[client] = now;
  JsonDocument doc;
  doc["type"] = "error";
  doc["message"] = message;
  String out;
  serializeJson(doc, out);
  queueFrame(client, out, true);
  pumpSends();
}

void WebController::logSummary(Stream& log) {
  log.printf("[stat] mode=%s ssid=%s ip=%s rssi=%d clients=%u armed=%d fault=%s heap=%u\n",
             modeName(), wifiStatus().ssid.c_str(),
             wifiStatus().ip.toString().c_str(), static_cast<int>(wifiStatus().rssi),
             static_cast<unsigned>(ws_.connectedClients()), armed_ ? 1 : 0,
             fault_ ? faultText_.c_str() : "-",
             static_cast<unsigned>(ESP.getFreeHeap()));
  // The watchdog only speaks when it acts; this line says whether it ever has.
  log.printf("[stat] safety trips=%u lastGap=%lu ms loopStalls=%u txSlow=%u txSkip=%u\n",
             static_cast<unsigned>(driveWatchdog().trips()),
             static_cast<unsigned long>(driveWatchdog().lastGapMs()),
             static_cast<unsigned>(loopStalls_), static_cast<unsigned>(txSlow_),
             static_cast<unsigned>(txSkipped_));
}
