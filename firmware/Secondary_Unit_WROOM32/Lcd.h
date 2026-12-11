#pragma once
// I2C character LCD (HD44780 + PCF8574 backpack) with its own small driver:
// - no extra library to install
// - only changed characters are sent, so the screen never flickers and I2C time stays tiny
// - custom icons for signal, location, band, cloud, warning, tick and cross
// Designed for 16x2. A 20x4 panel also works (set LCD_COLS / LCD_ROWS); rows 3-4 then show extra detail.
#include <Wire.h>
#include "HubState.h"
#include "Cities.h"
#include "Places.h"
extern char tgToken[64], tgChats[72];          // Telegram.h

#define LCD_COLS 16
#define LCD_ROWS 2
uint8_t lcdAddr = 0;
bool lcdOk = false;
uint8_t lcdBacklight = 0x08;
char lcdShadow[4][21], lcdWant[4][21];

enum Glyph : uint8_t { G_ANT = 0, G_PIN, G_BAND, G_CLOUD, G_WARN, G_TICK, G_CROSS, G_WIFI };
static const uint8_t GLYPHS[8][8] = {
  {0x15, 0x15, 0x0E, 0x04, 0x04, 0x04, 0x04, 0x00},  // antenna
  {0x0E, 0x11, 0x15, 0x11, 0x0A, 0x04, 0x00, 0x00},  // location pin
  {0x0E, 0x0E, 0x11, 0x15, 0x11, 0x0E, 0x0E, 0x00},  // band (watch)
  {0x00, 0x0C, 0x12, 0x11, 0x1F, 0x00, 0x00, 0x00},  // cloud
  {0x04, 0x0E, 0x0A, 0x15, 0x11, 0x15, 0x1F, 0x00},  // warning triangle with "!"
  {0x00, 0x01, 0x02, 0x14, 0x08, 0x00, 0x00, 0x00},  // tick
  {0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x00, 0x00},  // cross
  {0x00, 0x0E, 0x11, 0x04, 0x0A, 0x00, 0x04, 0x00},  // Wi-Fi (arcs and dot)
};

static void lcdNibbles(uint8_t value, uint8_t rs) {   // one byte = 2 nibbles, each pulsed on EN (bit 2)
  uint8_t hi = (value & 0xF0) | rs | lcdBacklight, lo = ((value << 4) & 0xF0) | rs | lcdBacklight;
  Wire.beginTransmission(lcdAddr);
  Wire.write(hi | 0x04); Wire.write(hi);
  Wire.write(lo | 0x04); Wire.write(lo);
  Wire.endTransmission();
}
static void lcdCmd(uint8_t c) { lcdNibbles(c, 0); if (c < 4) delay(2); }
static void lcdData(uint8_t d) { lcdNibbles(d, 1); }

bool lcdBegin() {
  for (uint8_t a : {0x27, 0x3F, 0x26, 0x25, 0x24, 0x23, 0x22, 0x21, 0x20, 0x3E, 0x3D, 0x3B, 0x3A, 0x39, 0x38}) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0 && a != 0x3C) { lcdAddr = a; break; }   // 0x3C would be an OLED, not this LCD
  }
  if (!lcdAddr) return false;
  delay(50);
  auto raw4 = [](uint8_t nib) {                         // 4-bit wake-up sequence (datasheet init by instruction)
    uint8_t d = (nib << 4) | lcdBacklight;
    Wire.beginTransmission(lcdAddr); Wire.write(d | 0x04); Wire.write(d); Wire.endTransmission();
  };
  raw4(0x03); delay(5); raw4(0x03); delayMicroseconds(150); raw4(0x03); raw4(0x02);
  lcdCmd(0x28);                                         // 4-bit, 2 lines, 5x8 font
  lcdCmd(0x0C);                                         // display on, no cursor
  lcdCmd(0x06);                                         // left to right
  lcdCmd(0x01);                                         // clear
  for (uint8_t g = 0; g < 8; g++) { lcdCmd(0x40 | (g << 3)); for (uint8_t r = 0; r < 8; r++) lcdData(GLYPHS[g][r]); }
  memset(lcdShadow, ' ', sizeof(lcdShadow));
  memset(lcdWant, ' ', sizeof(lcdWant));
  lcdOk = true;
  return true;
}

void lcdSetBacklight(bool on) {
  uint8_t v = on ? 0x08 : 0;
  if (v == lcdBacklight || !lcdOk) return;
  lcdBacklight = v;
  Wire.beginTransmission(lcdAddr); Wire.write(lcdBacklight); Wire.endTransmission();
}

// Compose a row: printf-style text, padded/cut to the panel width. Glyphs are written as \x01..\x07 (0 via G_ANT slot 8).
void lcdRow(uint8_t row, const char *fmt, ...) {
  if (row >= LCD_ROWS) return;
  char buf[48];
  va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof(buf), fmt, ap); va_end(ap);
  size_t n = strlen(buf);
  for (int c = 0; c < LCD_COLS; c++) lcdWant[row][c] = c < (int)n ? buf[c] : ' ';
}
void lcdPut(uint8_t row, uint8_t col, char ch) { if (row < LCD_ROWS && col < LCD_COLS) lcdWant[row][col] = ch; }

void lcdFlush() {                                      // send only what changed
  if (!lcdOk) return;
  static const uint8_t ROWADDR[4] = {0x00, 0x40, 0x14, 0x54};
  for (int r = 0; r < LCD_ROWS; r++) {
    int c = 0;
    while (c < LCD_COLS) {
      if (lcdWant[r][c] == lcdShadow[r][c]) { c++; continue; }
      lcdCmd(0x80 | (ROWADDR[r] + c));
      while (c < LCD_COLS && lcdWant[r][c] != lcdShadow[r][c]) {
        char ch = lcdWant[r][c];
        lcdData(ch == (char)8 ? 0 : (uint8_t)ch);       // char 8 = glyph slot 0 (antenna), avoids a 0 byte in strings
        lcdShadow[r][c] = ch;
        c++;
      }
    }
  }
}

// ---------------------------------------------------------------- pages
enum LcdPage : uint8_t { PG_HOME, PG_LOCATION, PG_WEARER, PG_NETWORK, PG_BAND, PG_CLOUD, PG_APP, PG_COUNT };
const char ANT = 8, PIN = 1, BANDG = 2, CLOUDG = 3, WARN = 4, TICK = 5, CROSS = 6, WIFIG = 7;

static void dateParts(char *hm, char *day) {   // hm >= 12 bytes, day >= 12 bytes
  uint32_t e = nowEpoch();
  if (!e) { strcpy(hm, "--:--"); strcpy(day, "NO TIME"); return; }
  static const char *D[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  time_t t = (time_t)e + settings.tzMin * 60;
  struct tm m; gmtime_r(&t, &m);
  snprintf(hm, 12, "%d:%02d %s", m.tm_hour % 12 == 0 ? 12 : m.tm_hour % 12, m.tm_min, m.tm_hour < 12 ? "AM" : "PM");
  snprintf(day, 12, "%s %02d", D[m.tm_wday], m.tm_mday);
}

void drawLcdPage(uint8_t page) {
  char hm[12], day[12];
  Location loc = bestLocation();
  switch (page) {
    case PG_HOME: {
      dateParts(hm, day);
      lcdRow(0, "%-8s%8s", hm, day);
      char g = loc.src == LOC_GPS && loc.fresh ? TICK : loc.src == LOC_CELL ? '~' : loc.src ? '?' : CROSS;
      char b = band.up ? TICK : CROSS;
      // Wi-Fi: tick = connected to the Wi-Fi set in the app, '.' = trying, '-' = no Wi-Fi set. (Telegram is on the TELEGRAM page.)
      char w = cloud.wifiUp ? TICK : settings.wifiSsid[0] ? '.' : '-';
      // GSM: signal bars 0-4 when registered, '-' while the A9 has never answered (not fitted), X for a real fault
      char m = gsm.state == GSM_REGISTERED ? '0' + gsm.bars : (gsm.state == GSM_ERROR && !gsm.sim) || gsm.state == GSM_OFF ? '-' : CROSS;
      const char *word = !band.up ? "----" : band.last.state == ST_VOICE_WAIT_VIB || band.last.state == ST_VIB_WAIT_VOICE ? "WAIT" : "SAFE";
      lcdRow(1, "%c%c %c%c %c%c %c%c %s", ANT, m, PIN, g, BANDG, b, WIFIG, w, word);
      break;
    }
    case PG_LOCATION: {
      if (loc.src == LOC_GPS && loc.fresh) lcdRow(0, "GPS FIX %2u SATS", gpsLoc.sats);
      else if (loc.src == LOC_CELL) lcdRow(0, "CELL APPROX.");
      else if (loc.src == LOC_GPS) lcdRow(0, "LAST GPS %lum AGO", (unsigned long)locAgeMin(loc));
      else lcdRow(0, gpsWired() ? "SEARCHING SKY..." : "GPS NOT FOUND");
      if (!loc.src) { lcdRow(1, "NO LOCATION YET"); break; }
      const char *town = placeShort(loc.lat, loc.lon);
      if ((millis() / 3000) % 2 || !town[0]) lcdRow(1, "%.5f,%.5f", loc.lat, loc.lon);
      else if (loc.accM) lcdRow(1, "NEAR %s %um", town, loc.accM);
      else lcdRow(1, "NEAR %s", town);
      break;
    }
    case PG_WEARER: {                            // registered wearer, safe zone
      lcdRow(0, "%s", ownerName[0] ? ownerName : "WEARER NOT SET");
      if (!zoneCount()) lcdRow(1, "NO SAFE ZONES");
      else if (insideAnyZone) lcdRow(1, "IN %s", lastZone);
      else if (lastZone[0]) lcdRow(1, "LEFT %s", lastZone);
      else lcdRow(1, "ZONE: WAITING GPS");
      break;
    }
    case PG_NETWORK:
      if (gsm.state == GSM_REGISTERED) lcdRow(0, "%-10.10s CSQ%2u", gsm.op[0] ? gsm.op : "GSM", gsm.csq == 99 ? 0 : gsm.csq);
      else lcdRow(0, "GSM %s", gsmStateName(gsm.state));
      if (gsm.state == GSM_ERROR) lcdRow(1, "A9 NOT ANSWERING");
      else if (gsm.state == GSM_NO_SIM) lcdRow(1, "INSERT SIM CARD");
      else if (!settings.smsEnabled) lcdRow(1, "SMS ALERTS OFF");
      else if (!contactCount()) lcdRow(1, "ADD CONTACTS");
      else lcdRow(1, "SMS READY %u CONT", contactCount());
      break;
    case PG_BAND:
      if (band.up) lcdRow(0, "%c BAND %4ddBm", BANDG, band.rssi);
      else lcdRow(0, "%c BAND %s", BANDG, band.everSeen ? "LOST" : "NOT FOUND");
      if (!band.up) lcdRow(1, "KEEP WITHIN 30M");
      else lcdRow(1, "%s", band.last.state == ST_COOLDOWN ? "COOLDOWN" : alertNow.active ? "ALERT ACTIVE" : "ARMED");
      break;
    case PG_CLOUD:
      // Telegram (fw 1.2.0): the "cloud" of the system
      if (!tgToken[0]) { lcdRow(0, "%c TELEGRAM OFF", CLOUDG); lcdRow(1, "ADD BOT IN APP"); break; }
      if (!tgChats[0]) { lcdRow(0, "%c TELEGRAM OFF", CLOUDG); lcdRow(1, "ADD CHAT ID"); break; }
      if (cloud.state == CLOUD_FAILED) lcdRow(0, "%c TELEGRAM FAIL", CLOUDG);
      else if (cloud.pendingEvents) lcdRow(0, "%c TG %lu TO SEND", CLOUDG, (unsigned long)cloud.pendingEvents);
      else if (cloud.state == CLOUD_SYNCED) lcdRow(0, "%c TELEGRAM OK", CLOUDG);
      else lcdRow(0, "%c TELEGRAM WAIT", CLOUDG);
      if (!settings.wifiSsid[0]) lcdRow(1, "WIFI NOT SET");
      else if (cloud.state == CLOUD_FAILED && cloud.lastError[0] && (millis() / 3000) % 2) {   // why, in short
        const char *e = cloud.lastError;
        lcdRow(1, "%s", strstr(e, "token") ? "TOKEN REJECTED" : strstr(e, "Start") || strstr(e, "not found") ? "OPEN BOT, START" :
                        strstr(e, "blocked") ? "BOT BLOCKED" : strstr(e, "memory") ? "LOW MEMORY" : strstr(e, "reach") ? "NO INTERNET" : "SEE APP");
      }
      else if (cloud.wifiUp) lcdRow(1, "WIFI %s", cloud.wifiIp);
      else lcdRow(1, "WIFI CONNECTING");
      break;
    case PG_APP:                                 // on a Wi-Fi with internet, the app is also at this IP (street map works there)
      if (cloud.wifiUp && (millis() / 3000) % 2) { lcdRow(0, "APP ON WIFI:"); lcdRow(1, "%s", cloud.wifiIp); }
      else { lcdRow(0, "%s", apSsid.c_str()); lcdRow(1, "APP 192.168.4.1"); }
      break;
  }
}

// Emergency takes over the whole display; row 2 rotates through the facts that matter.
void drawLcdAlert() {
  lcdRow(0, "%c EMERGENCY #%u", WARN, alertNow.bandEventId);
  char t[16];
  Location loc = bestLocation();
  const char *town = loc.src ? placeShort(loc.lat, loc.lon) : "";
  switch ((millis() / 1600) % 4) {
    case 0: lcdRow(1, "%s", alertNow.trigger == TRIG_BOTH ? "BTN+VOICE+VIB" : alertNow.trigger == TRIG_BUTTON ? "PANIC BUTTON" : "VOICE+VIBRATION"); break;
    case 1:
      if (alertNow.stage == AS_SMS_SENT) lcdRow(1, "SMS SENT %u/%u", alertNow.smsOk, alertNow.smsTotal);
      else if (alertNow.stage == AS_SMS_SENDING) lcdRow(1, "SENDING SMS...");
      else if (alertNow.stage == AS_SMS_FAILED) lcdRow(1, "SMS FAILED");
      else if (alertNow.stage == AS_SMS_OFF) lcdRow(1, "SMS OFF: LOGGED");
      else lcdRow(1, "ALERT LOGGED");
      break;
    case 2:
      if (town[0]) lcdRow(1, "%s %s", loc.src == LOC_CELL ? "~" : "NEAR", town);
      else if (loc.src) lcdRow(1, "%.4f,%.4f", loc.lat, loc.lon);
      else lcdRow(1, "NO LOCATION");
      break;
    default:
      localTimeStr(t, sizeof(t), alertNow.epoch, true);
      lcdRow(1, alertNow.acknowledged ? "%s ACK" : "%s", t);
      break;
  }
}

void lcdBootRow(const char *top, const char *bottom) {
  lcdRow(0, "%s", top);
  lcdRow(1, "%s", bottom);
  lcdFlush();
}

// New text slides in from the right, one column at a time (16 steps, about 0.4 s)
void lcdSlideTo(const char *top, const char *bottom) {
  if (!lcdOk) return;
  char a[2][17], b[2][17];
  for (int r = 0; r < 2; r++) { memcpy(a[r], lcdShadow[r], 16); a[r][16] = 0; }
  snprintf(b[0], 17, "%-16s", top); snprintf(b[1], 17, "%-16s", bottom);
  for (int s = 1; s <= 16; s++) {
    for (int r = 0; r < 2; r++) {
      char line[17];
      for (int c = 0; c < 16; c++) line[c] = c + s < 16 ? a[r][c + s] : b[r][c + s - 16];
      line[16] = 0;
      lcdRow(r, "%s", line);
    }
    lcdFlush();
    delay(25);
  }
}
static void centre16(char *out, const char *s) { int n = strlen(s); if (n > 16) n = 16; int pad = (16 - n) / 2; snprintf(out, 17, "%*s%.*s", pad, "", n, s); }
// Boot: university and department, then the project title (word-wrapped), then the unit and wearer
void lcdBootSequence() {
  char t[17], u[17];
  centre16(t, "UNIVERSITY OF"); centre16(u, "IBADAN");                     lcdSlideTo(t, u); delay(1500);
  centre16(t, "DEPT. OF COMPUT."); centre16(u, "SCIENCE & AI");            lcdSlideTo(t, u); delay(1500);
  // project title in 16-character lines, two at a time
  char lines[8][17]; int n = 0; char line[17] = "", buf[100];
  strlcpy(buf, PROJECT_TITLE, sizeof(buf));
  for (char *w = strtok(buf, " "); w && n < 8; w = strtok(nullptr, " ")) {
    if (strlen(line) + (line[0] ? 1 : 0) + strlen(w) <= 16) { if (line[0]) strcat(line, " "); strcat(line, w); }
    else { strlcpy(lines[n++], line, 17); strlcpy(line, w, 17); }
  }
  if (line[0] && n < 8) strlcpy(lines[n++], line, 17);
  for (int i = 0; i < n; i += 2) { centre16(t, lines[i]); centre16(u, i + 1 < n ? lines[i + 1] : ""); lcdSlideTo(t, u); delay(1300); }
  centre16(t, "SECONDARY UNIT"); centre16(u, ownerName[0] ? ownerName : "fw " FW_VERSION);
  lcdSlideTo(t, u); delay(1000);
}

// A short message on row 2 (e.g. "LEFT UI CAMPUS"), shown over the normal pages for a few seconds
char lcdBannerText[17] = "";
unsigned long lcdBannerUntil = 0;
void lcdBanner(const char *text, unsigned long ms) { strlcpy(lcdBannerText, text, sizeof(lcdBannerText)); lcdBannerUntil = millis() + ms; }
