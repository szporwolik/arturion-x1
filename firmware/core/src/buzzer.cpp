#include "buzzer.h"

#include "config.h"

namespace {

// After ledcWriteTone the channel runs at BUZZER_LEDC_BITS, so half duty is
// 2^(bits-1). Writing that duty gates the tone without retuning the timer.
const uint32_t kHalfDuty = 1UL << (BUZZER_LEDC_BITS - 1);
// A passive buzzer is loudest at half duty and at whatever frequency sits near
// its resonance, so loudness is bought with the pitch and the duty together: the
// horn gets the pitch the ear called loud at full duty, the reversing beep gets
// the other one at a quarter duty. Measured by the operator on 2026-12-04: with
// both at half duty and 2 kHz vs 2.8 kHz, the 2 kHz tone was the loud one.
const uint32_t kQuietDuty = 1UL << (BUZZER_LEDC_BITS - 2);

// "Wlazł kotek na płotek" - the eighteenth-century children's song, played while
// the D-pad's right key is held. Eight bars, an octave above the written melody
// because a passive buzzer is quiet at the low end and loudest up here. Each pair
// is (frequency in Hz, duration in ms) and 0 Hz is a rest. A note that sounds
// wrong is a one-line fix in this table and nothing else has to change.
//
// Written in C major, 3/4: G E E | F D D | C E G(2) || G E E | F D D | C E C(2)
const Buzzer::Note kTune[] = {
    {784, 380}, {659, 380}, {659, 380},   // G E E
    {698, 380}, {587, 380}, {587, 380},   // F D D
    {523, 380}, {659, 380}, {784, 760},   // C E G -
    {784, 380}, {659, 380}, {659, 380},   // G E E
    {698, 380}, {587, 380}, {587, 380},   // F D D
    {523, 380}, {659, 380}, {523, 760},   // C E C -
    {0, 600},
};

constexpr uint8_t kTuneNotes = sizeof(kTune) / sizeof(kTune[0]);

// Eight one-shot interjections, one per D-pad key on each shoulder: four that are
// glad and four that are not. They are shapes rather than tunes - everybody reads a
// rising arpeggio as "yes" and a drooping line as "no" without being taught - which
// is the only kind of familiar sound this repository can carry.
//
// The humour is in the shape: a bounce, a little run, a fanfare, a deflating note.
// Frequencies are equal temperament (C5 523, C6 1047, A4 440, F4 349, E4 330...).
const Buzzer::Note kHappyUp[] = {      // "ta-da!"
    {523, 90}, {659, 90}, {784, 90}, {1047, 300},
};
const Buzzer::Note kHappyDown[] = {    // "jip-jip!" - the same two notes, twice
    {880, 90}, {1047, 140}, {880, 90}, {1047, 260},
};
const Buzzer::Note kHappyLeft[] = {    // "yippee" - a run up to the roof
    {523, 70}, {587, 70}, {659, 70}, {784, 70}, {1047, 280},
};
const Buzzer::Note kHappyRight[] = {   // a fanfare: three shorts and a climb
    {392, 90}, {392, 90}, {523, 90}, {659, 90}, {784, 320},
};

const Buzzer::Note kSadUp[] = {        // the classic droop, four semitones down
    {440, 140}, {415, 140}, {392, 140}, {370, 420},
};
const Buzzer::Note kSadDown[] = {      // a deflating balloon
    {330, 240}, {262, 520},
};
const Buzzer::Note kSadLeft[] = {      // "nope" - short, then a long way down
    {349, 170}, {294, 460},
};
const Buzzer::Note kSadRight[] = {     // the long slide, five steps and a sigh
    {440, 110}, {415, 110}, {392, 110}, {370, 110}, {349, 110}, {330, 520},
};

struct Motif {
  const Buzzer::Note* notes;
  uint8_t count;
  const char* name;
};

const Motif kHappy[] = {
    {kHappyUp, sizeof(kHappyUp) / sizeof(kHappyUp[0]), "happy-up"},
    {kHappyDown, sizeof(kHappyDown) / sizeof(kHappyDown[0]), "happy-down"},
    {kHappyLeft, sizeof(kHappyLeft) / sizeof(kHappyLeft[0]), "happy-left"},
    {kHappyRight, sizeof(kHappyRight) / sizeof(kHappyRight[0]), "happy-right"},
};
const Motif kSad[] = {
    {kSadUp, sizeof(kSadUp) / sizeof(kSadUp[0]), "sad-up"},
    {kSadDown, sizeof(kSadDown) / sizeof(kSadDown[0]), "sad-down"},
    {kSadLeft, sizeof(kSadLeft) / sizeof(kSadLeft[0]), "sad-left"},
    {kSadRight, sizeof(kSadRight) / sizeof(kSadRight[0]), "sad-right"},
};

const Motif& motifFor(bool happy, uint8_t dir) {
  return happy ? kHappy[dir & 3] : kSad[dir & 3];
}

// The low-battery chirp: two soft notes falling, 110 ms and 170 ms. Quiet and
// short on purpose - this repeats every fifteen seconds for as long as the pack
// lasts, so it has to be something the operator can live with, and it must be
// recognisable without competing with the alarms above it.
const Buzzer::Note kBattery[] = {
    {660, 110}, {520, 170},
};

constexpr uint8_t kBatteryNotes = sizeof(kBattery) / sizeof(kBattery[0]);

}  // namespace

void Buzzer::begin() {
  // Attach first and leave the duty at zero: GPIO4 is a strapping pin, and a
  // buzzer that wakes up screaming would be the first thing the operator hears
  // after a power blip.
  attached_ = ledcAttachChannel(PIN_BUZZER, BUZZER_WARNING_HZ, BUZZER_LEDC_BITS,
                                BUZZER_LEDC_CHANNEL);
  if (attached_) {
    // If the requested channel was taken, the HAL refuses rather than picking
    // another one: a silent buzzer is better than one that steals the motor
    // timer.
    ledcWrite(PIN_BUZZER, 0);
  } else {
    Serial.printf("[buzzer] LEDC channel %u unavailable, buzzer disabled\n",
                  static_cast<unsigned>(BUZZER_LEDC_CHANNEL));
  }
  state_ = State::Silent;
  warning_ = horn_ = tune_ = toneOn_ = false;
  toneHz_ = 0;
  phaseMs_ = 0;
  beeps_ = 0;
  Serial.printf("[buzzer] gpio=%u channel=%u warning=%uHz %ums/%ums horn=%uHz\n",
                PIN_BUZZER, BUZZER_LEDC_CHANNEL,
                static_cast<unsigned>(BUZZER_WARNING_HZ),
                static_cast<unsigned>(BUZZER_WARNING_ON_MS),
                static_cast<unsigned>(BUZZER_WARNING_OFF_MS),
                static_cast<unsigned>(BUZZER_HORN_HZ));
}

const char* Buzzer::stateName(State state) {
  switch (state) {
    case State::WarningBeep: return "warning";
    case State::Strain: return "strain";
    case State::Battery: return "battery";
    case State::Tune: return "tune";
    case State::Happy: return "happy";
    case State::Sad: return "sad";
    case State::Horn: return "horn";
    default: return "silent";
  }
}

Buzzer::State Buzzer::wantedState() const {
  if (horn_) return State::Horn;
  if (strain_) return State::Strain;
  if (battery_) return State::Battery;
  if (say_ == 1) return State::Happy;
  if (say_ == 2) return State::Sad;
  if (tune_) return State::Tune;
  if (warning_) return State::WarningBeep;
  return State::Silent;
}

bool Buzzer::applyTone(uint16_t hz) {
  if (!attached_ || hz == 0) return false;
  if (toneHz_ == hz) return true;
  const uint32_t actual = ledcWriteTone(PIN_BUZZER, hz);
  if (actual == 0) return false;
  toneHz_ = hz;
  return true;
}

void Buzzer::gate(bool on) {
  if (!attached_) return;
  // The reversing beep is deliberately quieter than the horn: same element, so
  // the only lever is duty, and a quarter duty is roughly 6 dB down. The battery
  // chirp uses the same quiet duty for the same reason - it repeats all mission.
  const bool quiet = state_ == State::WarningBeep || state_ == State::Battery;
  ledcWrite(PIN_BUZZER, on ? (quiet ? kQuietDuty : kHalfDuty) : 0);
  toneOn_ = on;
}

void Buzzer::setState(State next, uint32_t nowMs) {
  if (state_ == next) return;
  state_ = next;
  phaseMs_ = nowMs;
  switch (next) {
    case State::Horn:
      // The horn wins outright, even mid-beep.
      if (applyTone(BUZZER_HORN_HZ)) gate(true);
      break;
    case State::WarningBeep:
      // Start a pattern on its sound, not on a silence: an operator pressing LB
      // should hear the rover answer immediately.
      if (applyTone(BUZZER_WARNING_HZ)) gate(true);
      break;
    case State::Strain:
      // Same rule: the alarm starts on its first note, not on a gap.
      strainStep_ = 0;
      if (applyTone(BUZZER_STRAIN_HZ_LOW)) gate(true);
      break;
    case State::Tune:
      // The song always starts from its first note, so a press is a beginning and
      // not a resume somewhere in the middle.
      tuneStep_ = 0;
      if (kTune[0].hz != 0 && applyTone(kTune[0].hz)) gate(true);
      break;
    case State::Battery:
      // Two soft notes, then the state falls back to whatever was standing.
      batteryStep_ = 0;
      if (applyTone(kBattery[0].hz)) {
        gate(true);
        beeps_ += 1;
      }
      break;
    case State::Happy:
    case State::Sad: {
      const Motif& motif = motifFor(next == State::Happy, sayDir_);
      sayStep_ = 0;
      if (motif.notes[0].hz != 0 && applyTone(motif.notes[0].hz)) gate(true);
      break;
    }
    default:
      gate(false);
      break;
  }
}

void Buzzer::requestWarning(bool on, uint32_t nowMs) {
  warning_ = on;
  warningSeenMs_ = nowMs;
  if (on) hornSeenMs_ = hornSeenMs_ == 0 ? nowMs : hornSeenMs_;
}

void Buzzer::requestHorn(bool on, uint32_t nowMs) {
  horn_ = on;
  hornSeenMs_ = nowMs;
}

void Buzzer::requestTune(bool on, uint32_t nowMs) {
  tune_ = on;
  tuneSeenMs_ = nowMs;
}

void Buzzer::requestSay(bool happy, uint8_t dir) {
  // One shot: the motif clears itself when its last note ends, so there is nothing
  // to time out and a lost panel cannot leave a sound hanging. `dir` is the D-pad
  // key that asked: up, down, left, right in that order.
  sayDir_ = static_cast<uint8_t>(dir & 3);
  say_ = happy ? 1 : 2;
}

void Buzzer::jingle(bool ready) {
  if (!attached_) return;
  // Two sounds, both short, both at half duty so they carry across a room: power-on
  // says "the board is running", ready says "the network is up, a panel can connect".
  // They are the only blocking tones in the firmware, and they only ever run from
  // setup or from the first pass of the loop, where nothing is waiting for the rover.
  static const uint16_t kPower[] = {659, 988};
  static const uint16_t kReady[] = {784, 1047, 1319};
  const uint16_t* notes = ready ? kReady : kPower;
  const uint8_t count = ready ? 3 : 2;
  for (uint8_t i = 0; i < count; ++i) {
    ledcWriteTone(PIN_BUZZER, notes[i]);
    ledcWrite(PIN_BUZZER, kHalfDuty);
    delay(90);
    ledcWrite(PIN_BUZZER, 0);
    delay(35);
  }
  state_ = State::Silent;
  toneOn_ = false;
  toneHz_ = 0;
  phaseMs_ = millis();
  Serial.printf("[buzzer] %s jingle\n", ready ? "ready" : "power-on");
}

void Buzzer::requestStrain(bool on, uint32_t nowMs) {
  if (on == strain_) return;
  strain_ = on;
  if (on) Serial.println("[buzzer] arm over an amp - strain alarm");
}

void Buzzer::requestBattery() {
  if (battery_) return;   // already playing; a second ask must not restart it
  battery_ = true;
  Serial.println("[buzzer] low battery - soft chirp");
}

void Buzzer::silence(const char* reason) {
  const bool wasLoud = toneOn_ || warning_ || horn_ || tune_ || strain_ || say_ != 0;
  warning_ = false;
  horn_ = false;
  tune_ = false;
  strain_ = false;
  battery_ = false;
  say_ = 0;
  state_ = State::Silent;
  gate(false);
  if (wasLoud && reason) Serial.printf("[buzzer] silent: %s\n", reason);
}

void Buzzer::loop(uint32_t nowMs) {
  // A request that stopped arriving is a request that no longer stands: this is
  // what turns the horn off if the panel dies between press and release.
  if (warning_ && nowMs - warningSeenMs_ > BUZZER_COMMAND_TIMEOUT_MS) {
    warning_ = false;
    Serial.println("[buzzer] warning expired");
  }
  if (horn_ && nowMs - hornSeenMs_ > BUZZER_COMMAND_TIMEOUT_MS) {
    horn_ = false;
    Serial.println("[buzzer] horn expired");
  }
  if (tune_ && nowMs - tuneSeenMs_ > BUZZER_COMMAND_TIMEOUT_MS) {
    tune_ = false;
    Serial.println("[buzzer] tune stopped: the request stopped arriving");
  }

  const State wanted = wantedState();
  if (wanted != state_) setState(wanted, nowMs);

  if (state_ == State::Happy || state_ == State::Sad) {
    // An interjection is a shape and not a pattern: it ends on its last note and the
    // state falls back to whatever was standing underneath it.
    const Motif& motif = motifFor(state_ == State::Happy, sayDir_);
    if (nowMs - phaseMs_ >= motif.notes[sayStep_].ms) {
      if (static_cast<uint8_t>(sayStep_ + 1) >= motif.count) {
        say_ = 0;
        setState(wantedState(), nowMs);
        return;
      }
      sayStep_ = static_cast<uint8_t>(sayStep_ + 1);
      phaseMs_ = nowMs;
      if (motif.notes[sayStep_].hz == 0) {
        gate(false);
      } else if (applyTone(motif.notes[sayStep_].hz)) {
        gate(true);
      }
    }
    return;
  }

  if (state_ == State::Battery) {
    // Two notes and done: the chirp is a shape, not a pattern, so it ends by itself
    // and the state falls back to whatever was standing underneath it. The battery
    // watch asks again in fifteen seconds if the pack is still low.
    if (nowMs - phaseMs_ >= kBattery[batteryStep_].ms) {
      if (static_cast<uint8_t>(batteryStep_ + 1) >= kBatteryNotes) {
        battery_ = false;
        setState(wantedState(), nowMs);
        return;
      }
      batteryStep_ = static_cast<uint8_t>(batteryStep_ + 1);
      phaseMs_ = nowMs;
      if (applyTone(kBattery[batteryStep_].hz)) gate(true);
    }
    return;
  }

  if (state_ == State::Tune) {
    // One note at a time, each one a timestamp: the melody loops for as long as the
    // key is held, and nothing here waits for a note to finish.
    if (nowMs - phaseMs_ >= kTune[tuneStep_].ms) {
      tuneStep_ = static_cast<uint8_t>((tuneStep_ + 1) % kTuneNotes);
      phaseMs_ = nowMs;
      const uint16_t hz = kTune[tuneStep_].hz;
      if (hz == 0) {
        gate(false);
      } else if (applyTone(hz)) {
        gate(true);
      }
    }
    return;
  }

  if (state_ == State::Strain) {
    // The sequence is a shape and not a metronome: two short notes, a longer third,
    // then a pause long enough that the ear hears separate alarms rather than one
    // continuous noise.
    static const uint16_t kHz[] = {BUZZER_STRAIN_HZ_LOW, 0, BUZZER_STRAIN_HZ_MID, 0,
                                   BUZZER_STRAIN_HZ_HIGH, 0};
    static const uint16_t kMs[] = {BUZZER_STRAIN_ON_MS, BUZZER_STRAIN_GAP_MS,
                                   BUZZER_STRAIN_ON_MS, BUZZER_STRAIN_GAP_MS,
                                   BUZZER_STRAIN_ON_MS, BUZZER_STRAIN_PAUSE_MS};
    const uint8_t count = sizeof(kHz) / sizeof(kHz[0]);
    if (nowMs - phaseMs_ >= kMs[strainStep_]) {
      strainStep_ = static_cast<uint8_t>((strainStep_ + 1) % count);
      phaseMs_ = nowMs;
      if (kHz[strainStep_] == 0) {
        gate(false);
      } else if (applyTone(kHz[strainStep_])) {
        gate(true);
        beeps_ += 1;
      }
    }
    return;
  }

  if (state_ != State::WarningBeep) return;

  const uint32_t elapsed = nowMs - phaseMs_;
  if (toneOn_) {
    if (elapsed >= BUZZER_WARNING_ON_MS) {
      gate(false);
      phaseMs_ = nowMs;
    }
  } else if (elapsed >= BUZZER_WARNING_OFF_MS) {
    gate(true);
    phaseMs_ = nowMs;
    beeps_ += 1;
  }
}

void Buzzer::fillJson(JsonObject out, uint32_t nowMs) const {
  out["state"] = stateName();
  out["sounding"] = toneOn_;
  out["warning"] = warning_;
  out["horn"] = horn_;
  out["tune"] = tune_;
  out["say"] = say_ == 0 ? "" : motifFor(say_ == 1, sayDir_).name;
  out["strain"] = strain_;
  out["battery"] = battery_;
  out["hz"] = toneHz_;
  out["beeps"] = beeps_;
  out["attached"] = attached_;
  out["warningHz"] = BUZZER_WARNING_HZ;
  out["hornHz"] = BUZZER_HORN_HZ;
  out["strainHz"] = BUZZER_STRAIN_HZ_LOW;
  out["strainMa"] = ARM_STRAIN_MA;
  out["onMs"] = BUZZER_WARNING_ON_MS;
  out["offMs"] = BUZZER_WARNING_OFF_MS;
  out["ageMs"] = state_ == State::Silent ? 0 : nowMs - phaseMs_;
}
