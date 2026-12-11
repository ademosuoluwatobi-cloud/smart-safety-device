#pragma once
// Band runtime state shared by the logic (Band_S3.ino) and the watch UI (WatchUI.h).
#include <Arduino.h>
#include <time.h>
#include "Protocol.h"

struct Settings {                    // stored in flash, updated by the secondary unit (ConfigPacket)
  uint8_t  cfgVersion = 0;
  uint8_t  voiceThresholdDb = 18;    // dB above background noise that counts as voice
  uint8_t  vibMinPulses = 3;         // vibration pulses within 250 ms
  uint16_t windowMs = 5000;          // voice + vibration confirmation window
  uint16_t debounceMs = 30;
  uint16_t cooldownMs = 10000;       // automatic detection pause after an alert
  uint16_t dangerHoldMs = 30000;     // how long an alert stays active
  uint16_t faceHoldMs = 700;         // hold, then release = next watch face
  uint16_t sosHoldMs = 3000;         // hold this long = emergency
  uint8_t  face = 0;
};
Settings cfg;

// Watch faces, in button order. After the last face comes the POWER page (not a face, never saved).
const uint8_t FACE_COUNT = 6;
const char *const FACE_NAMES[FACE_COUNT] = {"DIGITAL", "BUDDY", "ANALOG", "GUARDIAN", "NAVIGATOR", "PROFILE"};
bool powerPage = false;              // POWER page shown: hold, then release = power off
uint16_t powerHoldMs();              // defined below cfg (between face hold and SOS hold)
char ownerName[20] = "";             // registered wearer, from the secondary unit (ConfigPacket)

// ---- danger state machine ----
BandState state = ST_IDLE;
uint8_t  trigger = TRIG_NONE;
bool     latchVoice = false, latchVib = false, latchButton = false;
uint16_t eventId = 0;
uint16_t ackedEventId = 0;           // from the hub status packet
unsigned long dangerAt = 0, cooldownAt = 0;

// ---- sensors ----
unsigned long voiceAt = 0, vibAt = 0;   // last voice / vibration event (0 = none)
bool voiceRecentForUi() { return voiceAt && millis() - voiceAt <= cfg.windowMs; }
bool vibRecentForUi()   { return vibAt && millis() - vibAt <= cfg.windowMs; }
bool  micOk = false, buttonOk = true, oledOk = false;
float micDb = -120, noiseFloor = -80;
uint8_t batteryPct = 100;            // estimated from on-time (Band_S3.ino, BATTERY)
bool batteryLow = false;              // from 25 min of on-time: "RECHARGE BATTERY"
unsigned long rechargeUntil = 0;      // warning card on screen until this time

uint16_t powerHoldMs() { return (cfg.faceHoldMs + cfg.sosHoldMs) / 2; }

// ---- secondary unit link (identifiers still say "hub") ----
HubStatusPacket hub = {};
bool     hubSeen = false;            // at least one valid status received since boot
unsigned long hubRxMs = 0;
uint8_t  channel = 1;                // current ESP-NOW channel (follows the hub)
bool hubLinked() { return hubSeen && millis() - hubRxMs < 4000; }

// ---- clock (from the hub) ----
uint32_t epochBase = 0;              // hub epoch at hubEpochAtMs
unsigned long hubEpochAtMs = 0;
int16_t  tzMin = 60;                 // West Africa Time default
bool clockKnown() { return epochBase > 1700000000UL; }
uint32_t nowEpoch() { return clockKnown() ? epochBase + (millis() - hubEpochAtMs) / 1000 : 0; }
bool localTm(struct tm &out, uint32_t epoch = 0) {
  if (!epoch) epoch = nowEpoch();
  if (!epoch) return false;
  time_t t = (time_t)epoch + (time_t)tzMin * 60;
  gmtime_r(&t, &out);
  return true;
}

// ---- UI state ----
uint8_t  holdPhase = 0;              // 0 none, 1 "release = next face", 2 SOS countdown shown
unsigned long holdStartMs = 0;
unsigned long faceToastUntil = 0;
uint32_t lastAlertEpoch = 0;         // for the Guardian face
unsigned long alertStartMs = 0;
