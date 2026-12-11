#pragma once
// Hub buzzer: non-blocking sound patterns. Works with an ACTIVE buzzer (on/off) or a
// PASSIVE buzzer / piezo (tones via LEDC). Never blocks the loop and never delays an SMS.
//
// WIRING (see README):  buzzer module S/I/O -> GPIO 25, VCC -> 3V3 or 5V (module rating), GND.
//   Bare 5 V buzzer (no module): NPN (S8050 / 2N2222) low side, 1k from GPIO 25 to the base,
//   flyback diode across a magnetic buzzer. Do not drive a bare buzzer straight from the pin.
#include <Arduino.h>
#include "HubState.h"

#ifndef BUZZER_PIN
#define BUZZER_PIN        25   // free on the hub, not a boot strapping pin
#endif
#ifndef BUZZER_PASSIVE
#define BUZZER_PASSIVE     0   // 0 = active buzzer (beeps by itself on DC), 1 = passive / piezo
#endif
#ifndef BUZZER_ACTIVE_LOW
#define BUZZER_ACTIVE_LOW  0   // 1 for "low level trigger" modules (PNP driver: LOW = sound)
#endif

enum BuzPattern : uint8_t {
  BZ_BOOT, BZ_ALERT, BZ_SIREN, BZ_SMS_SENT, BZ_SMS_FAILED, BZ_ACK, BZ_CANCELLED,
  BZ_BAND_LOST, BZ_BAND_BACK, BZ_FAULT, BZ_TEST, BZ_COUNT
};
static const char *BZ_NAMES[BZ_COUNT] = {"boot", "alert", "siren", "sms-sent", "sms-failed", "ack",
                                         "cancelled", "band-lost", "band-back", "fault", "test"};

struct BuzStep { uint16_t hz; uint16_t ms; };   // hz 0 = silence (active buzzer: any hz > 0 = on)

// Patterns are short and distinct by rhythm, so they also work on an active buzzer with one pitch.
static const BuzStep P_BOOT[]      = {{2400, 60}};
static const BuzStep P_ALERT[]     = {{2900, 90}, {0, 90}, {2900, 90}, {0, 90}, {2900, 90}};
static const BuzStep P_SIREN[]     = {{3100, 220}, {2300, 220}};                 // loops: hi-lo personal alarm
static const BuzStep P_SMS_SENT[]  = {{3000, 60}, {0, 70}, {3000, 60}};
static const BuzStep P_SMS_FAIL[]  = {{700, 600}, {0, 200}, {700, 600}};
static const BuzStep P_ACK[]       = {{2000, 350}};
static const BuzStep P_CANCELLED[] = {{2600, 110}, {1800, 110}, {1100, 160}};
static const BuzStep P_BAND_LOST[] = {{1200, 120}, {0, 100}, {1200, 120}, {0, 100}, {1200, 120}};
static const BuzStep P_BAND_BACK[] = {{1800, 70}, {2600, 90}};
static const BuzStep P_FAULT[]     = {{500, 900}};
static const BuzStep P_TEST[]      = {{2400, 120}, {0, 120}, {3100, 220}, {2300, 220}, {3100, 220}, {2300, 220}};

struct BuzDef { const BuzStep *s; uint8_t n; uint8_t prio; bool loop; };
#define BZ_DEF(a, p, l) {a, sizeof(a) / sizeof(a[0]), p, l}
static const BuzDef BZ_DEFS[BZ_COUNT] = {
  BZ_DEF(P_BOOT, 1, false),      BZ_DEF(P_ALERT, 3, false),     BZ_DEF(P_SIREN, 4, true),
  BZ_DEF(P_SMS_SENT, 2, false),  BZ_DEF(P_SMS_FAIL, 3, false),  BZ_DEF(P_ACK, 3, false),
  BZ_DEF(P_CANCELLED, 3, false), BZ_DEF(P_BAND_LOST, 2, false), BZ_DEF(P_BAND_BACK, 1, false),
  BZ_DEF(P_FAULT, 2, false),     BZ_DEF(P_TEST, 5, false)};

struct BuzzerState {
  bool     ready = false;
  int8_t   playing = -1;            // pattern index, -1 = silent
  uint8_t  step = 0;
  uint32_t stepAt = 0, startedAt = 0;      // 32-bit on purpose: wraps cleanly with millis()
  bool     muted = false;           // owner silenced the current siren
} buz;

static void buzOut(uint16_t hz) {
#if BUZZER_PASSIVE
  ledcWriteTone(BUZZER_PIN, hz);
#else
  digitalWrite(BUZZER_PIN, (hz > 0) != (bool)BUZZER_ACTIVE_LOW ? HIGH : LOW);
#endif
}

void buzzerBegin() {
#if BUZZER_PASSIVE
  buz.ready = ledcAttach(BUZZER_PIN, 2000, 8);
#else
  pinMode(BUZZER_PIN, OUTPUT);
  buz.ready = true;
#endif
  buzOut(0);
}

bool buzzerSirenOn() { return buz.playing == BZ_SIREN; }

void buzzerStop() { buz.playing = -1; buzOut(0); }

// Plays a pattern if the owner's mode allows it and nothing more important is sounding.
// BZ_TEST always plays (it is how the owner checks the wiring), even in mode OFF.
bool buzzerPlay(BuzPattern p) {
  if (!buz.ready || p >= BZ_COUNT) return false;
  if (p != BZ_TEST) {
    if (extra.buzzerMode == BUZ_OFF) return false;
    if (p == BZ_SIREN && extra.buzzerMode != BUZ_SIREN) return false;
  }
  if (buz.playing >= 0 && BZ_DEFS[buz.playing].prio > BZ_DEFS[p].prio) return false;
  if (p == BZ_SIREN) buz.muted = false;
  buz.playing = p;
  buz.step = 0;
  buz.stepAt = buz.startedAt = (uint32_t)millis();
  buzOut(BZ_DEFS[p].s[0].hz);
  return true;
}

// Owner pressed the hub button during a siren: silence it for this alert.
bool buzzerMute() {
  if (buz.playing != BZ_SIREN) return false;
  buz.muted = true;
  buzzerStop();
  return true;
}

void buzzerTask() {
  if (buz.playing < 0) return;
  const BuzDef &d = BZ_DEFS[buz.playing];
  uint32_t now = millis();
  if (buz.playing == BZ_SIREN && now - buz.startedAt >= (uint32_t)extra.sirenMaxS * 1000UL) { buzzerStop(); return; }
  if (now - buz.stepAt < d.s[buz.step].ms) return;
  buz.stepAt = now;
  if (++buz.step >= d.n) {
    if (!d.loop) { buzzerStop(); return; }
    buz.step = 0;
  }
  buzOut(d.s[buz.step].hz);
}
