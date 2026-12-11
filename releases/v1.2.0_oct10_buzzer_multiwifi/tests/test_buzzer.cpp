// Host test for Hub_WROOM32/Buzzer.h (pattern engine, modes, priorities, mute, siren limit, pin polarity).
#include "Arduino.h"
uint32_t fakeMillis = 0;
#define OUTPUT 1
int pinLevel = -1, pinWrites = 0; uint32_t lastTone = 0;
void pinMode(int, int) {}
void digitalWrite(int, int v) { pinLevel = v; pinWrites++; }
bool ledcAttach(int, int, int) { return true; }
uint32_t ledcWriteTone(int, uint32_t f) { lastTone = f; pinWrites++; return f; }
#include "Buzzer.h"
static int fails = 0;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL %s\n", m); fails++; } } while (0)
static bool sounding() {
#if BUZZER_PASSIVE
  return lastTone > 0;
#else
  return pinLevel == (BUZZER_ACTIVE_LOW ? LOW : HIGH);
#endif
}
static void run(uint32_t ms, int *onEdges = nullptr) {   // advance time in 5 ms steps
  bool was = sounding();
  for (uint32_t t = 0; t < ms; t += 5) { fakeMillis += 5; buzzerTask(); bool now = sounding(); if (onEdges && now && !was) (*onEdges)++; was = now; }
}
int main() {
  buzzerBegin();
  CHECK(!sounding(), "silent after begin (correct idle polarity)");
  extra.buzzerMode = BUZ_DISCREET;
  CHECK(!buzzerPlay(BZ_SIREN), "discreet mode never starts a siren");
  int beeps = 1; CHECK(buzzerPlay(BZ_ALERT) && sounding(), "alert pattern starts at once");
  run(1000, &beeps); CHECK(beeps == 3 && !sounding() && buz.playing < 0, "alert = exactly 3 beeps then silence");
  CHECK(buzzerPlay(BZ_BAND_LOST), "band lost plays");
  CHECK(buzzerPlay(BZ_ALERT) && buz.playing == BZ_ALERT, "alert interrupts lower-priority band-lost");
  CHECK(!buzzerPlay(BZ_BAND_BACK), "low priority cannot interrupt an alert");
  run(1000);
  extra.buzzerMode = BUZ_SIREN; extra.sirenMaxS = 10;
  CHECK(buzzerPlay(BZ_SIREN), "siren mode starts siren");
  run(3000); CHECK(buzzerSirenOn() && sounding(), "siren keeps looping");
  CHECK(!buzzerPlay(BZ_SMS_SENT) && buzzerSirenOn(), "SMS beeps never cut the siren");
  run(7100); CHECK(!buzzerSirenOn() && !sounding(), "siren stops at the owner's time limit");
  buzzerPlay(BZ_SIREN); run(500);
  CHECK(buzzerMute() && !sounding() && buz.muted, "hub button mutes the siren");
  CHECK(!buzzerMute(), "mute with no siren does nothing");
  buzzerPlay(BZ_SIREN); CHECK(!buz.muted, "a new siren clears the mute");
  buzzerStop(); buzzerPlay(BZ_ACK); run(400); CHECK(!sounding(), "ack is one beep");
  extra.buzzerMode = BUZ_OFF;
  CHECK(!buzzerPlay(BZ_ALERT) && !buzzerPlay(BZ_SIREN) && !buzzerPlay(BZ_BOOT), "off mode is silent");
  CHECK(buzzerPlay(BZ_TEST), "test always plays so wiring can be checked");
  run(2000); CHECK(!sounding(), "test ends");
  fakeMillis = 0xFFFFFF00u; extra.buzzerMode = BUZ_SIREN; extra.sirenMaxS = 10;   // millis() rollover mid-siren
  buzzerPlay(BZ_SIREN); run(2000); CHECK(buzzerSirenOn(), "siren survives millis rollover"); run(9000); CHECK(!buzzerSirenOn(), "and still stops on time");
  const char *variant =
#if BUZZER_PASSIVE
      "passive";
#elif BUZZER_ACTIVE_LOW
      "active-low";
#else
      "active-high";
#endif
  if (fails) printf("BUZZER TESTS FAILED (%d, %s)\n", fails, variant);
  else printf("PASS buzzer patterns, modes, priority, mute, siren limit, rollover [%s]\n", variant);
  return fails != 0;
}
