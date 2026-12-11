#pragma once
// OLED watch UI for the band: boot sequence, 6 watch faces with slide transitions, the BUDDY eyes,
// POWER page, hold hints, emergency screens. 128x64 monochrome, Helvetica + Logisoso numerals.
#include <U8g2lib.h>
#include <math.h>
#include "BandState.h"
#include "Logo.h"

#define OLED_IS_SH1106 1          // 1.3" = SH1106. Set 0 for an SSD1306 panel.
const int PIN_OLED_SDA = 9, PIN_OLED_SCL = 10;
#if defined(HOST_PREVIEW)
U8G2_HOST oled;                    // tools/preview: renders the real UI into a bitmap on a PC
#elif OLED_IS_SH1106
U8G2_SH1106_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE, PIN_OLED_SCL, PIN_OLED_SDA);
#else
U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE, PIN_OLED_SCL, PIN_OLED_SDA);
#endif

static const char *const DOW[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
static const char *const MON[12] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};

// ---------------- primitives ----------------
int textW(const char *s) { return oled.getStrWidth(s); }
void centerAt(int cx, int y, const char *s) { oled.drawStr(cx - textW(s) / 2, y, s); }

void iconBars(int x, int y, uint8_t bars) {           // 4 signal bars, 9x7
  for (int i = 0; i < 4; i++) {
    int h = 2 + i * 2;
    if (i < bars) oled.drawBox(x + i * 2, y + 7 - h, 1, h);
    else oled.drawPixel(x + i * 2, y + 6);                 // empty bar = one dot
  }
}
void iconPin(int x, int y, bool fix, bool approx) {    // location pin, 7x8
  oled.drawCircle(x + 3, y + 3, 3);
  oled.drawLine(x + 1, y + 5, x + 3, y + 8);
  oled.drawLine(x + 5, y + 5, x + 3, y + 8);
  if (fix) oled.drawDisc(x + 3, y + 3, 1);
  if (approx) oled.drawPixel(x + 3, y + 3);
}
void iconLink(int x, int y, bool up) {                 // two linked nodes, 9x7
  oled.drawFrame(x, y + 2, 3, 3);
  oled.drawFrame(x + 6, y + 2, 3, 3);
  if (up) oled.drawHLine(x + 3, y + 3, 3);
  else { oled.drawPixel(x + 4, y + 2); oled.drawPixel(x + 4, y + 4); }
}
void iconBattery(int x, int y, uint8_t pct) {          // 12x7
  oled.drawFrame(x, y, 11, 7);
  oled.drawBox(x + 11, y + 2, 1, 3);
  if (pct <= 100) oled.drawBox(x + 2, y + 2, (uint8_t)(7 * pct / 100), 3);
  else { oled.drawPixel(x + 5, y + 3); }               // unknown: single dot
}
void iconShield(int x, int y, bool ok) {               // 13x15
  oled.drawLine(x + 6, y, x, y + 2); oled.drawLine(x + 6, y, x + 12, y + 2);
  oled.drawVLine(x, y + 2, 6); oled.drawVLine(x + 12, y + 2, 6);
  oled.drawLine(x, y + 8, x + 6, y + 14); oled.drawLine(x + 12, y + 8, x + 6, y + 14);
  if (ok) { oled.drawLine(x + 3, y + 7, x + 5, y + 9); oled.drawLine(x + 5, y + 9, x + 9, y + 4); }
  else { oled.drawVLine(x + 6, y + 4, 5); oled.drawPixel(x + 6, y + 11); }
}
void iconWarn(int x, int y) {                          // filled triangle, 13 px
  oled.drawTriangle(x + 6, y, x, y + 12, x + 12, y + 12);
  oled.setDrawColor(oled.getDrawColor() ? 0 : 1);
  oled.drawBox(x + 6, y + 4, 1, 5);
  oled.drawPixel(x + 6, y + 10);
  oled.setDrawColor(oled.getDrawColor() ? 0 : 1);
}
void dotState(int x, int y, bool on) { if (on) oled.drawDisc(x, y, 3); else oled.drawCircle(x, y, 3); }

// status cluster at the top right: link, location, GSM, battery
int statusWidth() {                                    // pixels the cluster takes (for text on the same row)
  char b[6]; snprintf(b, sizeof(b), "%u%%", batteryPct);
  oled.setFont(u8g2_font_4x6_tr);
  return textW(b) + 2 + 11 + 9 + 12;
}
void statusIcons(int rightX, int y) {
  int x = rightX + 2;
  {                                                    // battery as a number ("72%"), flashing when low
    char b[6]; snprintf(b, sizeof(b), "%u%%", batteryPct);
    oled.setFont(u8g2_font_4x6_tr);
    int w = textW(b);
    int total = w + 2 + 11 + 9 + 12;
    oled.setDrawColor(0); oled.drawBox(x - total - 2, y - 1, total + 2, 9); oled.setDrawColor(1);   // long place names stop cleanly
    x -= w + 2;
    if (batteryLow && (millis() / 500) % 2) { oled.drawBox(x - 1, y - 1, w + 2, 8); oled.setDrawColor(0); oled.drawStr(x, y + 6, b); oled.setDrawColor(1); }
    else oled.drawStr(x, y + 6, b);
  }
  x -= 11; iconBars(x, y, hubLinked() ? hub.gsmBars : 0);
  x -= 9;  iconPin(x, y - 1, hubLinked() && hub.locSource == LOC_GPS && hub.locFresh, hub.locSource == LOC_CELL);
  x -= 12; iconLink(x, y, hubLinked());
}

void timeStrings(char *hm, char *ampm, char *date) {   // "9:41", "AM", "WED 01 OCT"
  struct tm t;
  if (!localTm(t)) { strcpy(hm, "--:--"); strcpy(ampm, ""); strcpy(date, "SYNCING TIME"); return; }
  int h12 = t.tm_hour % 12 == 0 ? 12 : t.tm_hour % 12;
  sprintf(hm, "%d:%02d", h12, t.tm_min);
  strcpy(ampm, t.tm_hour < 12 ? "AM" : "PM");
  sprintf(date, "%s %02d %s", DOW[t.tm_wday], t.tm_mday, MON[t.tm_mon]);
}

void placeLine(char *out, size_t n) {                  // "NEAR ABUJA" / "GPS SEARCHING" / "NO HUB"
  if (!hubLinked()) { snprintf(out, n, hubSeen ? "UNIT OUT OF RANGE" : "FINDING UNIT"); return; }
  if (hub.city[0]) { snprintf(out, n, "%s%s", hub.locSource == LOC_CELL ? "APPROX " : "NEAR ", hub.city); return; }
  if (hub.locSource == LOC_NONE) { snprintf(out, n, "LOCATING..."); return; }
  snprintf(out, n, "%.3f, %.3f", hub.latE6 / 1e6, hub.lonE6 / 1e6);
}

const char *armedWord() {
  if (!hubLinked()) return "NO UNIT";
  if (state == ST_COOLDOWN) return "COOLDOWN";
  if (state == ST_VOICE_WAIT_VIB || state == ST_VIB_WAIT_VOICE) return "CHECKING";
  return "ARMED";
}

// ---------------- face 1: DIGITAL ----------------
void faceDigital() {
  char hm[8], ap[3], date[16], place[24];
  timeStrings(hm, ap, date);
  placeLine(place, sizeof(place));
  int room = (128 - statusWidth() - 4) / 5;            // whole characters only (5x7 font)
  if (room >= 0 && room < (int)sizeof(place)) place[room] = 0;
  oled.setFont(u8g2_font_5x7_tr);
  oled.drawStr(0, 7, place);
  statusIcons(127, 0);
  oled.setFont(u8g2_font_logisoso32_tn);
  int w = textW(hm);
  int x = (128 - w - 16) / 2;
  oled.drawStr(x, 46, hm);
  oled.setFont(u8g2_font_helvB08_tr);
  oled.drawStr(x + w + 3, 23, ap);
  struct tm st;                                         // seconds: a thin bar that fills each minute
  int secW = localTm(st) ? (st.tm_sec * 128) / 59 : 0;
  oled.drawHLine(0, 52, 128);
  if (secW) oled.drawBox(0, 51, secW, 3);
  oled.setFont(u8g2_font_helvB08_tr);
  oled.drawStr(0, 63, date);
  const char *a = armedWord();
  oled.drawStr(128 - textW(a), 63, a);
}

// ---------------- face 2: ANALOG ----------------
void hand(int cx, int cy, float angDeg, int len, int width) {
  float a = (angDeg - 90) * DEG_TO_RAD;
  int x = cx + cosf(a) * len, y = cy + sinf(a) * len;
  oled.drawLine(cx, cy, x, y);
  if (width > 1) { oled.drawLine(cx + 1, cy, x + 1, y); oled.drawLine(cx, cy + 1, x, y + 1); }
}
void faceAnalog() {
  const int cx = 31, cy = 32, r = 30;
  oled.drawCircle(cx, cy, r);
  for (int i = 0; i < 12; i++) {
    float a = (i * 30 - 90) * DEG_TO_RAD;
    int inner = (i % 3 == 0) ? r - 6 : r - 3;
    oled.drawLine(cx + cosf(a) * inner, cy + sinf(a) * inner, cx + cosf(a) * (r - 1), cy + sinf(a) * (r - 1));
  }
  struct tm t;
  if (localTm(t)) {
    hand(cx, cy, (t.tm_hour % 12) * 30 + t.tm_min * 0.5f, 15, 2);
    hand(cx, cy, t.tm_min * 6 + t.tm_sec * 0.1f, 24, 1);
    float s = (t.tm_sec * 6 - 90) * DEG_TO_RAD;
    oled.drawDisc(cx + cosf(s) * (r - 4), cy + sinf(s) * (r - 4), 1);
  }
  oled.drawDisc(cx, cy, 2);
  char hm[8], ap[3], date[16];
  timeStrings(hm, ap, date);
  oled.setFont(u8g2_font_helvB12_tr);
  oled.drawStr(70, 16, localTm(t) ? DOW[t.tm_wday] : "---");
  oled.setFont(u8g2_font_helvB08_tr);
  char d2[12];
  if (localTm(t)) snprintf(d2, sizeof(d2), "%02d %s", t.tm_mday, MON[t.tm_mon]); else strcpy(d2, "--");
  oled.drawStr(70, 29, d2);
  char dig[12];
  snprintf(dig, sizeof(dig), "%s %s", hm, ap);
  oled.setFont(u8g2_font_6x10_tr);
  oled.drawStr(70, 43, dig);
  statusIcons(127, 55);
}

// ---------------- face 3: GUARDIAN (safety status) ----------------
void faceGuardian() {
  char hm[8], ap[3], date[16];
  timeStrings(hm, ap, date);
  char top[14];
  snprintf(top, sizeof(top), "%s %s", hm, ap);
  oled.setFont(u8g2_font_helvB08_tr);
  oled.drawStr(0, 8, top);
  statusIcons(127, 1);
  bool ok = hubLinked() && micOk && buttonOk;
  iconShield(2, 15, ok);
  oled.setFont(u8g2_font_helvB12_tr);
  oled.drawStr(21, 28, armedWord());
  oled.setFont(u8g2_font_5x7_tr);
  oled.drawStr(21, 36, ok ? "BOTH PATHWAYS READY" : !hubLinked() ? "ALERTS WILL RETRY" : "CHECK SENSORS");
  oled.drawHLine(0, 40, 128);
  bool v = voiceRecentForUi(), b = vibRecentForUi();
  oled.drawStr(0, 50, "A VOICE");   dotState(42, 47, v);
  oled.drawStr(52, 50, "VIBRATION"); dotState(102, 47, b);
  oled.drawStr(0, 61, "B BUTTON");  oled.drawStr(52, 61, buttonOk ? "READY" : "CHECK");
  char last[14];
  if (lastAlertEpoch && clockKnown()) {
    uint32_t ago = (nowEpoch() - lastAlertEpoch) / 60;
    if (ago < 60) snprintf(last, sizeof(last), "%luM AGO", (unsigned long)ago);
    else if (ago < 1440) snprintf(last, sizeof(last), "%luH AGO", (unsigned long)(ago / 60));
    else snprintf(last, sizeof(last), "%luD AGO", (unsigned long)(ago / 1440));
  } else strcpy(last, "NO ALERTS");
  oled.drawStr(128 - textW(last), 61, last);
}

// ---------------- face 4: NAVIGATOR (location) ----------------
void faceNavigator() {
  char hm[8], ap[3], date[16];
  timeStrings(hm, ap, date);
  oled.setFont(u8g2_font_helvB08_tr);
  oled.drawStr(0, 8, "LOCATION");
  char top[12];
  snprintf(top, sizeof(top), "%s%s", hm, ap);
  oled.drawStr(128 - textW(top), 8, top);
  oled.drawHLine(0, 11, 128);
  if (!hubLinked()) {
    oled.setFont(u8g2_font_helvB10_tr);
    oled.drawStr(0, 30, "NO UNIT LINK");
    oled.setFont(u8g2_font_5x7_tr);
    oled.drawStr(0, 42, "LOCATION COMES FROM THE");
    oled.drawStr(0, 52, "SECONDARY UNIT (GPS)");
    return;
  }
  const char *src = hub.locSource == LOC_GPS ? (hub.locFresh ? "GPS FIX" : "GPS LAST KNOWN")
                  : hub.locSource == LOC_CELL ? "CELL AREA" : "NO FIX YET";
  oled.setFont(u8g2_font_helvB10_tr);
  oled.drawStr(0, 26, src);
  if (hub.locSource != LOC_NONE && hub.accM) {           // accuracy, right aligned
    char acc[12];
    if (hub.accM < 1000) snprintf(acc, sizeof(acc), "~%u M", hub.accM);
    else snprintf(acc, sizeof(acc), "~%u KM", (hub.accM + 500) / 1000);
    oled.setFont(u8g2_font_6x10_tr);
    oled.drawStr(128 - textW(acc), 25, acc);
  }
  oled.setFont(u8g2_font_6x10_tr);
  if (hub.locSource != LOC_NONE) {
    char la[20], lo[20];
    snprintf(la, sizeof(la), "%c %.5f", hub.latE6 >= 0 ? 'N' : 'S', fabs(hub.latE6 / 1e6));
    snprintf(lo, sizeof(lo), "%c %.5f", hub.lonE6 >= 0 ? 'E' : 'W', fabs(hub.lonE6 / 1e6));
    oled.drawStr(0, 38, la);
    oled.drawStr(0, 49, lo);
  } else {
    oled.drawStr(0, 38, "SEARCHING SATELLITES");
    oled.drawStr(0, 49, "AND CELL TOWERS");
  }
  oled.setFont(u8g2_font_5x7_tr);
  char place[24], age[20];
  if (hub.city[0]) snprintf(place, sizeof(place), "NEAR %s", hub.city); else place[0] = 0;
  oled.drawStr(0, 62, place);
  if (hub.locSource != LOC_NONE) {
    if (hub.locAgeMin == 0) strcpy(age, "NOW");
    else if (hub.locAgeMin == 65535) strcpy(age, "OLD FIX");   // saved before power-off, clock not set yet
    else if (hub.locAgeMin >= 120) snprintf(age, sizeof(age), "%u H AGO", hub.locAgeMin / 60);
    else snprintf(age, sizeof(age), "%u MIN AGO", hub.locAgeMin);
    oled.drawStr(128 - textW(age), 62, age);
  }
}

// ---------------- emergency screens (take priority over every face) ----------------
void emergencyScreen() {
  bool flash = (millis() / 400) % 2;
  oled.drawBox(0, 0, 128, 17);
  oled.setDrawColor(0);
  iconWarn(3, 2);
  oled.setFont(u8g2_font_helvB12_tr);
  oled.drawStr(22, 14, "EMERGENCY");
  oled.setDrawColor(1);

  oled.setFont(u8g2_font_helvB10_tr);
  const char *main;
  char sub[28] = "";
  if (state == ST_DANGER) {                      // alert not yet confirmed by the secondary unit
    main = hubLinked() ? "SENDING ALERT" : "FINDING UNIT";
    snprintf(sub, sizeof(sub), hubLinked() ? "WAITING FOR UNIT" : "RETRYING ON CH %u", channel);
    oled.drawStr(0, 32, main);
    if (flash) oled.drawFrame(0, 19, 128, 26);           // pulses while unconfirmed; the words never blink
  } else {
    switch (hub.alertStage) {
      case AS_SMS_SENT:    main = "SMS SENT";      snprintf(sub, sizeof(sub), "%u OF %u CONTACTS", hub.smsOk, hub.smsTotal); break;
      case AS_SMS_SENDING: main = "SENDING SMS";   snprintf(sub, sizeof(sub), "UNIT LOGGED THE ALERT"); break;
      case AS_SMS_FAILED:  main = "SMS FAILED";    snprintf(sub, sizeof(sub), "ALERT LOGGED ON UNIT"); break;
      case AS_SMS_OFF:     main = "ALERT LOGGED";  snprintf(sub, sizeof(sub), "SMS IS SWITCHED OFF"); break;
      default:             main = "UNIT RECEIVED"; snprintf(sub, sizeof(sub), "ALERT CONFIRMED"); break;
    }
    oled.drawStr(0, 32, main);
  }
  oled.setFont(u8g2_font_5x7_tr);
  oled.drawStr(0, 42, sub);
  oled.drawHLine(0, 46, 128);
  char trig[24];
  snprintf(trig, sizeof(trig), "TRIGGER %s", triggerShort(trigger));
  oled.drawStr(0, 55, trig);
  struct tm t;
  char when[16];
  if (lastAlertEpoch && localTm(t, lastAlertEpoch))
    snprintf(when, sizeof(when), "%d:%02d:%02d %s", t.tm_hour % 12 == 0 ? 12 : t.tm_hour % 12, t.tm_min, t.tm_sec, t.tm_hour < 12 ? "AM" : "PM");
  else snprintf(when, sizeof(when), "+%lus", (millis() - alertStartMs) / 1000);
  oled.drawStr(0, 63, when);
  char evs[10];
  snprintf(evs, sizeof(evs), "#%u", eventId);
  oled.drawStr(128 - textW(evs), 63, evs);
}

// hold feedback: tells the user what releasing will do, and shows the SOS countdown
void holdOverlay() {
  if (!holdPhase) return;
  unsigned long held = millis() - holdStartMs;
  oled.setDrawColor(0); oled.drawBox(0, 40, 128, 24); oled.setDrawColor(1);
  oled.drawFrame(0, 40, 128, 24);
  oled.setFont(u8g2_font_5x7_tr);
  oled.drawStr(4, 49, holdPhase == 3 ? "RELEASE: POWER OFF" : "RELEASE: NEXT FACE");
  oled.drawStr(4, 59, "KEEP HOLDING: SOS");
  int span = cfg.sosHoldMs - cfg.faceHoldMs;
  int p = constrain((int)((held - cfg.faceHoldMs) * 30 / max(span, 1)), 0, 30);
  oled.drawFrame(94, 52, 31, 8);
  oled.drawBox(94, 52, p + 1, 8);
}

// "RECHARGE BATTERY": shown from 25 min of on-time, then every minute (alerts always take priority)
void rechargeCard() {
  oled.setDrawColor(0); oled.drawRBox(6, 10, 116, 44, 4); oled.setDrawColor(1);
  oled.drawRFrame(6, 10, 116, 44, 4);
  oled.drawFrame(14, 22, 22, 12); oled.drawBox(36, 25, 2, 6);          // battery outline
  if ((millis() / 400) % 2) oled.drawBox(16, 24, 3, 8);                 // last bar blinking
  oled.setFont(u8g2_font_helvB08_tr);
  oled.drawStr(44, 26, "RECHARGE");
  oled.drawStr(44, 37, "BATTERY");
  char b[24]; snprintf(b, sizeof(b), batteryPct ? "ABOUT %u%% LEFT" : "BATTERY EMPTY", batteryPct);
  oled.setFont(u8g2_font_5x7_tr);
  centerAt(64, 50, b);
}

void faceToast() {
  if (millis() >= faceToastUntil) return;
  char s[20];
  if (powerPage) snprintf(s, sizeof(s), "POWER");
  else snprintf(s, sizeof(s), "%u/%u %s", cfg.face + 1, FACE_COUNT, FACE_NAMES[cfg.face]);
  oled.setFont(u8g2_font_helvB08_tr);
  int w = textW(s) + 10;
  oled.setDrawColor(0); oled.drawRBox((128 - w) / 2, 24, w, 15, 3); oled.setDrawColor(1);
  oled.drawRFrame((128 - w) / 2, 24, w, 15, 3);
  centerAt(64, 35, s);
}

// ---------------- slide transitions ----------------
// The new frame slides in from the right over the old one. Works on whole frames (U8g2 page buffer:
// 8 pages x 128 columns, one byte = 8 vertical pixels), so no face needs to know about it.
static uint8_t fxPrev[1024], fxNext[1024];
static bool fxActive = false;
static unsigned long fxStart = 0;
const uint16_t FX_MS = 280;
void fxBegin() { memcpy(fxPrev, oled.getBufferPtr(), 1024); fxActive = true; fxStart = millis(); }
bool fxRunning() { return fxActive; }
void fxCompose() {                                     // call after drawing the new frame, before sendBuffer
  if (!fxActive) return;
  float t = (millis() - fxStart) / (float)FX_MS;
  if (t >= 1) { fxActive = false; return; }
  float e = 1 - (1 - t) * (1 - t) * (1 - t);           // ease-out cubic
  int off = (int)(e * 128);
  uint8_t *b = oled.getBufferPtr();
  memcpy(fxNext, b, 1024);
  for (int p = 0; p < 8; p++)
    for (int x = 0; x < 128; x++) {
      int src = x + off;
      b[p * 128 + x] = src < 128 ? fxPrev[p * 128 + src] : fxNext[p * 128 + src - 128];
    }
  if (off > 0 && off < 128) oled.drawVLine(127 - off, 0, 64);   // a thin edge on the incoming frame
}
// Blocking slide used by the boot sequence and power screens
void slideTo(void (*drawFn)()) {
  fxBegin();
  while (fxActive) { oled.clearBuffer(); drawFn(); fxCompose(); oled.sendBuffer(); delay(8); }
  oled.clearBuffer(); drawFn(); oled.sendBuffer();
}

// ---------------- face: BUDDY (eyes that react to the sensors) ----------------
// Mood comes from the same signals the danger logic uses: microphone level, vibration pulses,
// band state and the link to the secondary unit. Every eye parameter eases toward its target,
// so changes of mood are smooth.
enum Mood : uint8_t { M_CALM, M_LISTEN, M_STARTLED, M_CHECKING, M_RELIEVED, M_LOST, M_SLEEPY, M_HAPPY };
static const char *const MOOD_TEXT[] = {"ALL CALM", "LISTENING", "FELT A KNOCK", "CHECKING...", "STAY SAFE",
                                        "FINDING UNIT", "ALL QUIET", "LINKED"};
struct EyeAnim { float w = 28, h = 28, ox = 0, oy = 0, lid = 0, slant = 0, happy = 0; } eye;
static unsigned long nextBlinkAt = 0, blinkUntil = 0, nextGlanceAt = 0, happyUntil = 0;
static float glanceX = 0, glanceY = 0;
static bool wasLinked = false;
Mood currentMood(unsigned long now) {
  bool linked = hubLinked();
  if (linked && !wasLinked && hubSeen) happyUntil = now + 2000;
  wasLinked = linked;
  if (vibAt && now - vibAt < 1200) return M_STARTLED;
  if (state == ST_VOICE_WAIT_VIB || state == ST_VIB_WAIT_VOICE) return M_CHECKING;
  if (micDb > noiseFloor + cfg.voiceThresholdDb * 0.6f && micDb > -70) return M_LISTEN;
  if (state == ST_COOLDOWN) return M_RELIEVED;
  if (now < happyUntil) return M_HAPPY;
  if (!linked) return M_LOST;
  unsigned long quiet = now - max(voiceAt, vibAt);
  if (now > 120000 && quiet > 120000) return M_SLEEPY;
  return M_CALM;
}
static inline void ease(float &v, float target, float k) { v += (target - v) * k; }
void drawEye(int cx, int cy, bool right) {
  int w = (int)eye.w, h = max(2, (int)eye.h);
  int x = cx + (int)eye.ox - w / 2, y = cy + (int)eye.oy - h / 2;
  int r = min(7, h / 2);
  oled.drawRBox(x, y, w, h, r);
  oled.setDrawColor(0);
  if (eye.lid > 0.02f) oled.drawBox(x - 1, y - 1, w + 2, (int)(h * eye.lid) + 1);        // upper lid
  if (fabsf(eye.slant) > 0.05f) {                                                        // slanted brow
    int d = (int)(eye.slant * 10), inner = right ? x : x + w;
    oled.drawTriangle(x - 1, y - 1, x + w + 1, y - 1, inner, y - 1 + d);
  }
  if (eye.happy > 0.05f) {                                                               // ^ ^ : hollow out an arch
    int ry = (int)(h * 0.75f * eye.happy), rx = w / 2 - 4;
    oled.drawFilledEllipse(x + w / 2, y + h + 1, rx, ry);
    oled.drawBox(x - 1, y + h - 2, w + 2, 4);
  }
  oled.setDrawColor(1);
}
void faceBuddy() {
  unsigned long now = millis();
  Mood m = currentMood(now);
  // targets for this mood
  float tw = 28, th = 28, tlid = 0, tslant = 0, thappy = 0, tox = glanceX, toy = glanceY;
  switch (m) {
    case M_LISTEN: {
      float lvl = constrain((micDb - noiseFloor) / max(1.0f, (float)cfg.voiceThresholdDb), 0.0f, 1.5f);
      tw = 30; th = 30 + lvl * 8; tox = 0; toy = -2; break;
    }
    case M_STARTLED: tw = 32; th = 36; tox = sinf(now * 0.06f) * 3; toy = -2; break;
    case M_CHECKING: th = 16; tlid = 0.25f; tox = ((now / 700) % 2) ? 8 : -8; break;
    case M_RELIEVED: case M_HAPPY: thappy = 1; th = 26; toy = 2; break;
    case M_LOST: th = 24; tox = sinf(now * 0.002f) * 10; break;
    case M_SLEEPY: tlid = 0.55f; toy = 4; break;
    default: break;
  }
  // blinking (not while startled or listening) and idle glances
  if (!nextBlinkAt) nextBlinkAt = now + 2500;
  if (now >= nextBlinkAt && m != M_STARTLED && m != M_LISTEN) { blinkUntil = now + 120; nextBlinkAt = now + 2500 + (esp_random() % 3500); }
  if (now < blinkUntil) th = 2;
  if (m == M_CALM && now >= nextGlanceAt) {
    nextGlanceAt = now + 1800 + (esp_random() % 2600);
    int r = esp_random() % 5;
    glanceX = r == 0 ? -9 : r == 1 ? 9 : 0;
    glanceY = (esp_random() % 3 == 0) ? -3 : 0;
  }
  float k = now < blinkUntil ? 0.6f : 0.3f;
  ease(eye.w, tw, k); ease(eye.h, th, k); ease(eye.ox, tox, 0.25f); ease(eye.oy, toy, 0.25f);
  ease(eye.lid, tlid, 0.2f); ease(eye.slant, tslant, 0.2f); ease(eye.happy, thappy, 0.2f);
  // top: time and status, bottom: what the band is sensing
  char hm[8], ap[3], date[16];
  timeStrings(hm, ap, date);
  oled.setFont(u8g2_font_5x7_tr);
  char top[12]; snprintf(top, sizeof(top), "%s%s", hm, ap);
  oled.drawStr(0, 7, top);
  statusIcons(127, 0);
  drawEye(40, 32, false);
  drawEye(88, 32, true);
  if (m == M_LISTEN) {                                   // sound waves beside the eyes
    int a = 2 + (int)((micDb - noiseFloor) / 4);
    for (int i = 0; i < min(a, 3); i++) { oled.drawVLine(10 - i * 4, 30 - i * 3, 5 + i * 6); oled.drawVLine(117 + i * 4, 30 - i * 3, 5 + i * 6); }
  }
  if (m == M_SLEEPY) {                                   // z Z drifting up beside the right eye
    oled.setFont(u8g2_font_5x7_tr);
    int zy = 34 - (int)((now / 150) % 12);
    oled.drawStr(108, zy, "z"); oled.drawStr(115, zy - 7, "Z");
  }
  oled.setFont(u8g2_font_5x7_tr);
  centerAt(64, 63, MOOD_TEXT[m]);
}

// ---------------- face: PROFILE (registered wearer) ----------------
void faceProfile() {
  oled.setFont(u8g2_font_5x7_tr);
  oled.drawStr(0, 7, "WEARER");
  statusIcons(127, 0);
  oled.setFont(u8g2_font_helvB12_tr);
  const char *nm = ownerName[0] ? ownerName : "NOT REGISTERED";
  if (textW(nm) > 128) oled.setFont(u8g2_font_helvB08_tr);
  centerAt(64, 27, nm);
  oled.drawHLine(0, 33, 128);
  oled.setFont(u8g2_font_5x7_tr);
  char z[28];
  if (!hubLinked()) snprintf(z, sizeof(z), "ZONE: NO UNIT LINK");
  else if (!(hub.zoneFlags & 1)) snprintf(z, sizeof(z), "ZONE: NONE SET");
  else if (hub.zoneFlags & 2) snprintf(z, sizeof(z), "IN %s", hub.zone);
  else snprintf(z, sizeof(z), "OUTSIDE SAFE ZONES");
  oled.drawStr(0, 44, z);
  char u[24], b[24];
  if (hubLinked() && hub.unitBattery <= 100) snprintf(u, sizeof(u), "UNIT BATT %u%%", hub.unitBattery); else snprintf(u, sizeof(u), "UNIT BATT --");
  snprintf(b, sizeof(b), "BAND %u%%", batteryPct);
  oled.drawStr(0, 54, u);
  oled.drawStr(128 - textW(b), 54, b);
  centerAt(64, 63, "UI COMPUTER SCIENCE & AI");
}

// ---------------- POWER page ----------------
void facePower() {
  oled.drawCircle(64, 22, 13);
  oled.setDrawColor(0); oled.drawBox(59, 7, 11, 10); oled.setDrawColor(1);
  oled.drawBox(63, 6, 3, 15);
  oled.setFont(u8g2_font_helvB08_tr);
  centerAt(64, 48, "HOLD 2 S, THEN RELEASE");
  oled.setFont(u8g2_font_5x7_tr);
  centerAt(64, 57, "TO TURN THE BAND OFF");
  centerAt(64, 64, "SHORT PRESS = PANIC");
}

void drawWatch() {
  oled.clearBuffer();
  if (state == ST_DANGER || state == ST_ALERT_SENT) { fxActive = false; emergencyScreen(); }
  else {
    if (powerPage) facePower();
    else switch (cfg.face) {
      case 1: faceBuddy(); break;
      case 2: faceAnalog(); break;
      case 3: faceGuardian(); break;
      case 4: faceNavigator(); break;
      case 5: faceProfile(); break;
      default: faceDigital(); break;
    }
    if (!fxActive) faceToast();
    if (!fxActive && millis() < rechargeUntil) rechargeCard();
  }
  holdOverlay();
  fxCompose();
  oled.sendBuffer();
}
bool watchNeedsFastFrames() { return fxActive || (!powerPage && cfg.face == 1); }

// ---------------- boot sequence ----------------
// 1) University of Ibadan crest (left) and Faculty of Computing seal (right), university and department
// 2) project title and the registered wearer   3) self-check (microphone, sensors, unit link)
void drawInstitution(int crestX, int sealX, int lines) {
  oled.drawXBMP(crestX, 0, UI_CREST_W, UI_CREST_H, UI_CREST_BITS);
  oled.drawXBMP(sealX, 3, FACULTY_SEAL_W, FACULTY_SEAL_H, FACULTY_SEAL_BITS);
  oled.setFont(u8g2_font_t0_11b_tr);                    // bold; "UNIVERSITY" is 60 px, the gap is 62
  if (lines > 0) centerAt(63, 12, "UNIVERSITY");
  if (lines > 1) centerAt(63, 24, "OF");
  if (lines > 2) centerAt(63, 36, "IBADAN");
  oled.setFont(u8g2_font_5x7_tr);
  if (lines > 3) centerAt(64, 49, "DEPT. OF COMPUTER SCIENCE");
  if (lines > 4) centerAt(64, 56, "& ARTIFICIAL INTELLIGENCE");
  if (lines > 5) centerAt(64, 63, "FACULTY OF COMPUTING");
}
void drawInstitutionFull() { drawInstitution(0, 94, 6); }
int wrapLines(const char *text, int maxW, char out[][32], int maxLines) {   // word wrap with the current font
  int n = 0; char line[32] = "";
  char buf[120]; strlcpy(buf, text, sizeof(buf));
  for (char *w = strtok(buf, " "); w && n < maxLines; w = strtok(nullptr, " ")) {
    char test[64];
    snprintf(test, sizeof(test), "%s%s%s", line, line[0] ? " " : "", w);
    if (textW(test) <= maxW) strlcpy(line, test, sizeof(line));
    else { strlcpy(out[n++], line, 32); strlcpy(line, w, sizeof(line)); }
  }
  if (line[0] && n < maxLines) strlcpy(out[n++], line, 32);
  return n;
}
void drawTitle() {
  oled.setFont(u8g2_font_5x7_tr);
  oled.drawStr(0, 7, "PROJECT");
  oled.drawHLine(0, 9, 128);
  oled.setFont(u8g2_font_5x7_tr);                       // 25 characters per line
  char lines[5][32];
  int n = wrapLines(PROJECT_TITLE, 127, lines, 5);
  for (int i = 0; i < n; i++) centerAt(64, 19 + i * 9, lines[i]);
  oled.drawHLine(16, 52, 96);
  const char *who = ownerName[0] ? ownerName : "WEARER NOT REGISTERED";
  oled.setFont(u8g2_font_helvB08_tr);
  if (textW(who) > 128) oled.setFont(u8g2_font_5x7_tr);
  centerAt(64, 63, who);
}
void bootSequence() {
  // logos slide in from the edges, then the names appear line by line
  for (int f = 0; f <= 12; f++) {
    float e = 1 - powf(1 - f / 12.0f, 3);
    oled.clearBuffer();
    drawInstitution((int)(-32 + 32 * e), (int)(128 - 34 * e), 0);
    oled.sendBuffer();
    delay(16);
  }
  for (int l = 1; l <= 6; l++) { oled.clearBuffer(); drawInstitution(0, 94, l); oled.sendBuffer(); delay(140); }
  delay(1800);
  slideTo(drawTitle);
  delay(2600);
}

void bootRow(int y, const char *label, int st) {        // st: 0 pending, 1 ok, 2 not ok
  oled.setFont(u8g2_font_5x7_tr);
  if (st == 1) oled.drawDisc(48, y - 3, 2); else oled.drawCircle(48, y - 3, 2);
  oled.drawStr(55, y, label);
  if (st == 2) oled.drawStr(110, y, "--");
}
static int bootMic = 0, bootSensors = 0, bootUnit = 0;
static const char *bootLine = "";
void drawBootCheck() {
  oled.drawXBMP(6, 8, LOGO_W, LOGO_H, LOGO_BITS);
  oled.setFont(u8g2_font_helvB08_tr);
  oled.drawStr(46, 10, "SMART SAFETY");
  oled.setFont(u8g2_font_5x7_tr);
  oled.drawStr(46, 19, bootLine);
  bootRow(34, "MICROPHONE", bootMic);
  bootRow(45, "SENSORS", bootSensors);
  bootRow(56, "UNIT LINK", bootUnit);
}
void bootScreen(int mic, int sensors, int hubSt, const char *line) {
  bootMic = mic; bootSensors = sensors; bootUnit = hubSt; bootLine = line;
  oled.clearBuffer(); drawBootCheck(); oled.sendBuffer();
}
void bootCheckSlideIn() { bootLine = "BAND STARTING"; slideTo(drawBootCheck); }

// ---------------- power screens ----------------
void powerOffScreen() {
  for (int h = 28; h >= 2; h -= 4) {                    // the eyes close
    oled.clearBuffer();
    oled.drawRBox(26, 32 - h / 2, 28, h, min(7, h / 2));
    oled.drawRBox(74, 32 - h / 2, 28, h, min(7, h / 2));
    oled.sendBuffer();
    delay(30);
  }
  oled.clearBuffer();
  oled.setFont(u8g2_font_helvB08_tr);
  centerAt(64, 30, "BAND OFF");
  oled.setFont(u8g2_font_5x7_tr);
  centerAt(64, 44, "HOLD BUTTON 1.5 S TO TURN ON");
  oled.sendBuffer();
  delay(1200);
}
void powerOnHoldScreen(float progress) {               // shown while the button is held after a wake
  oled.clearBuffer();
  oled.setFont(u8g2_font_helvB08_tr);
  centerAt(64, 24, "TURNING ON");
  oled.drawRFrame(14, 34, 100, 10, 3);
  oled.drawRBox(16, 36, (int)(96 * constrain(progress, 0.0f, 1.0f)), 6, 2);
  oled.setFont(u8g2_font_5x7_tr);
  centerAt(64, 58, "KEEP HOLDING");
  oled.sendBuffer();
}
