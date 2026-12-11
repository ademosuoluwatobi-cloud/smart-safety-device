#pragma once
// OLED watch UI for the band: boot, 4 watch faces, hold hints, emergency screens.
// 128x64 monochrome. One typeface family (Helvetica) + Logisoso numerals for time.
#include <U8g2lib.h>
#include <math.h>
#include "BandState.h"
#include "Logo.h"

#define OLED_IS_SH1106 1          // 1.3" = SH1106. Set 0 for an SSD1306 panel.
const int PIN_OLED_SDA = 9, PIN_OLED_SCL = 10;
#if OLED_IS_SH1106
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
void statusIcons(int rightX, int y) {
  int x = rightX + 2;
  if (batteryPct <= 100) { x -= 14; iconBattery(x, y, batteryPct); }   // no icon when not measured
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
  if (!hubLinked()) { snprintf(out, n, hubSeen ? "HUB OUT OF RANGE" : "FINDING HUB"); return; }
  if (hub.city[0]) { snprintf(out, n, "%s%s", hub.locSource == LOC_CELL ? "APPROX " : "NEAR ", hub.city); return; }
  if (hub.locSource == LOC_NONE) { snprintf(out, n, "LOCATING..."); return; }
  snprintf(out, n, "%.3f, %.3f", hub.latE6 / 1e6, hub.lonE6 / 1e6);
}

const char *armedWord() {
  if (!hubLinked()) return "NO HUB";
  if (state == ST_COOLDOWN) return "COOLDOWN";
  if (state == ST_VOICE_WAIT_VIB || state == ST_VIB_WAIT_VOICE) return "CHECKING";
  return "ARMED";
}

// ---------------- face 1: DIGITAL ----------------
void faceDigital() {
  char hm[8], ap[3], date[16], place[24];
  timeStrings(hm, ap, date);
  placeLine(place, sizeof(place));
  oled.setFont(u8g2_font_5x7_tr);
  oled.drawStr(0, 7, place);
  statusIcons(127, 0);
  oled.setFont(u8g2_font_logisoso32_tn);
  int w = textW(hm);
  int x = (128 - w - 16) / 2;
  oled.drawStr(x, 46, hm);
  oled.setFont(u8g2_font_helvB08_tr);
  oled.drawStr(x + w + 3, 23, ap);
  oled.drawHLine(0, 52, 128);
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
    oled.drawStr(0, 30, "NO HUB LINK");
    oled.setFont(u8g2_font_5x7_tr);
    oled.drawStr(0, 42, "LOCATION COMES FROM THE HUB");
    oled.drawStr(0, 52, "KEEP THE HUB WITHIN RANGE");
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
    if (hub.locAgeMin == 0) strcpy(age, "NOW"); else snprintf(age, sizeof(age), "%u MIN AGO", hub.locAgeMin);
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
  if (state == ST_DANGER) {                      // alert not yet confirmed by the hub
    main = hubLinked() ? "SENDING ALERT" : "FINDING HUB";
    snprintf(sub, sizeof(sub), hubLinked() ? "WAITING FOR HUB" : "RETRYING ON CH %u", channel);
    oled.drawStr(0, 32, main);
    if (flash) oled.drawFrame(0, 19, 128, 26);           // pulses while unconfirmed; the words never blink
  } else {
    switch (hub.alertStage) {
      case AS_SMS_SENT:    main = "SMS SENT";      snprintf(sub, sizeof(sub), "%u OF %u CONTACTS", hub.smsOk, hub.smsTotal); break;
      case AS_SMS_SENDING: main = "SENDING SMS";   snprintf(sub, sizeof(sub), "HUB LOGGED THE ALERT"); break;
      case AS_SMS_UNKNOWN: main = "SMS UNCERTAIN"; snprintf(sub, sizeof(sub), "CHECK RECIPIENT PHONE"); break;
      case AS_SMS_FAILED:  main = "SMS FAILED";    snprintf(sub, sizeof(sub), "ALERT LOGGED ON HUB"); break;
      case AS_SMS_OFF:     main = "ALERT LOGGED";  snprintf(sub, sizeof(sub), "SMS IS SWITCHED OFF"); break;
      default:             main = "HUB RECEIVED";  snprintf(sub, sizeof(sub), "ALERT CONFIRMED"); break;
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
  oled.drawStr(4, 49, "RELEASE: NEXT FACE");
  oled.drawStr(4, 59, "KEEP HOLDING: SOS");
  int span = cfg.sosHoldMs - cfg.faceHoldMs;
  int p = constrain((int)((held - cfg.faceHoldMs) * 30 / max(span, 1)), 0, 30);
  oled.drawFrame(94, 52, 31, 8);
  oled.drawBox(94, 52, p + 1, 8);
}

void faceToast() {
  if (millis() >= faceToastUntil) return;
  char s[20];
  snprintf(s, sizeof(s), "%u/%u %s", cfg.face + 1, FACE_COUNT, FACE_NAMES[cfg.face]);
  oled.setFont(u8g2_font_helvB08_tr);
  int w = textW(s) + 10;
  oled.setDrawColor(0); oled.drawRBox((128 - w) / 2, 24, w, 15, 3); oled.setDrawColor(1);
  oled.drawRFrame((128 - w) / 2, 24, w, 15, 3);
  centerAt(64, 35, s);
}

void drawWatch() {
  oled.clearBuffer();
  if (state == ST_DANGER || state == ST_ALERT_SENT) emergencyScreen();
  else {
    switch (cfg.face) {
      case 1: faceAnalog(); break;
      case 2: faceGuardian(); break;
      case 3: faceNavigator(); break;
      default: faceDigital(); break;
    }
    faceToast();
  }
  holdOverlay();
  oled.sendBuffer();
}

// ---------------- boot sequence ----------------
void bootRow(int y, const char *label, int st) {        // st: 0 pending, 1 ok, 2 not ok
  oled.setFont(u8g2_font_5x7_tr);
  if (st == 1) oled.drawDisc(48, y - 3, 2); else oled.drawCircle(48, y - 3, 2);
  oled.drawStr(55, y, label);
  if (st == 2) oled.drawStr(110, y, "--");
}
void bootScreen(int mic, int sensors, int hubSt, const char *line) {
  oled.clearBuffer();
  oled.drawXBMP(6, 8, LOGO_W, LOGO_H, LOGO_BITS);
  oled.setFont(u8g2_font_helvB08_tr);
  oled.drawStr(46, 10, "SMART SAFETY");
  oled.setFont(u8g2_font_5x7_tr);
  oled.drawStr(46, 19, line);
  bootRow(34, "MICROPHONE", mic);
  bootRow(45, "SENSORS", sensors);
  bootRow(56, "HUB LINK", hubSt);
  oled.sendBuffer();
}
void bootLogoReveal() {
  for (int h = 2; h <= LOGO_H; h += 3) {
    oled.clearBuffer();
    oled.setClipWindow(0, 0, 127, 16 + h);
    oled.drawXBMP(48, 16, LOGO_W, LOGO_H, LOGO_BITS);
    oled.setMaxClipWindow();
    oled.sendBuffer();
    delay(20);
  }
  oled.setFont(u8g2_font_helvB08_tr);
  centerAt(64, 62, "SMART SAFETY");
  oled.sendBuffer();
  delay(450);
}
