#pragma once
// OLED user interface: boot animation, three watch faces, emergency screen, status popup.
#include <U8g2lib.h>
#include "AppState.h"
#include "Logo.h"

#define OLED_IS_SH1106 1   // 1.3" modules are usually SH1106. Set 0 for SSD1306 (see Stage 1 test 03b).
#if OLED_IS_SH1106
U8G2_SH1106_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE, 22, 21);
#else
U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE, 22, 21);
#endif

const char *FACE_NAMES[3] = {"MINIMAL", "SAFETY MONITOR", "SYSTEM MONITOR"};
unsigned long popupUntil = 0;     // short-press status popup
unsigned long faceToastUntil = 0; // "FACE 2/3" after a long press

// ---------- small drawing helpers ----------
void centerStr(int y, const char *s) { oled.drawStr((128 - oled.getStrWidth(s)) / 2, y, s); }

void iconCheck(int x, int y) {        // check mark, 7x7, (x,y) = top-left
  oled.drawLine(x, y + 4, x + 2, y + 6);
  oled.drawLine(x + 2, y + 6, x + 7, y + 1);
  oled.drawLine(x, y + 3, x + 2, y + 5);
  oled.drawLine(x + 2, y + 5, x + 7, y);
}
void iconOpen(int x, int y) { oled.drawCircle(x + 3, y + 3, 3); }   // hollow circle = not detected

void iconWarn(int x, int y) {         // filled triangle with a "!" cut out, 11 px
  oled.drawTriangle(x + 5, y, x, y + 10, x + 10, y + 10);
  oled.setDrawColor(0);
  oled.drawBox(x + 5, y + 3, 1, 4);
  oled.drawPixel(x + 5, y + 8);
  oled.setDrawColor(1);
}

void iconLink(int x, int y, bool up) { // three signal bars, crossed out when down
  for (int i = 0; i < 3; i++) {
    int h = 3 + i * 2;
    if (up) oled.drawBox(x + i * 3, y + 7 - h, 2, h);
    else oled.drawFrame(x + i * 3, y + 7 - h, 2, h);
  }
  if (!up) oled.drawLine(x - 1, y, x + 9, y + 8);
}

void row(int y, const char *label, bool on) {   // "VOICE ........ check / circle + word"
  oled.setFont(u8g2_font_6x10_tf);
  oled.drawStr(2, y, label);
  if (on) { iconCheck(84, y - 8); oled.drawStr(95, y, "YES"); }
  else    { iconOpen(84, y - 7);  oled.drawStr(95, y, "NO"); }
}

// ---------- boot animation ----------
void bootStep(const char *label, int y, int state) {   // state: 0 pending, 1 ok, 2 not ok
  oled.setFont(u8g2_font_6x10_tf);
  if (state == 1) oled.drawDisc(46, y - 4, 3);
  else oled.drawCircle(46, y - 4, 3);
  oled.drawStr(54, y, label);
  if (state == 2) oled.drawStr(102, y, "--");
}

// pump: called every frame so the link keeps working during the animation
void bootAnimation(bool (*sysOk)(), bool (*linkOk)(), bool (*sensorsOk)(), void (*pump)()) {
  // 1) logo grows from the top, line by line
  for (int h = 2; h <= LOGO_H; h += 2) {
    oled.clearBuffer();
    oled.setClipWindow(0, 0, 127, 2 + h);
    oled.drawXBMP(48, 2, LOGO_W, LOGO_H, LOGO_BITS);
    oled.setMaxClipWindow();
    oled.sendBuffer();
    pump(); delay(25);
  }
  // 2) name + initializing
  auto frame = [&](int s, int l, int n, bool ready) {
    oled.clearBuffer();
    oled.drawXBMP(4, 4, LOGO_W, LOGO_H, LOGO_BITS);
    oled.setFont(u8g2_font_6x10_tf);
    oled.drawStr(42, 10, "SMART SAFETY");
    oled.drawStr(42, 20, ready ? "READY" : "INITIALIZING...");
    bootStep("SYSTEM", 34, s);
    bootStep("SENSORS", 46, n);
    bootStep("LINK", 58, l);
    oled.sendBuffer();
  };
  frame(0, 0, 0, false); delay(400);
  int s = sysOk() ? 1 : 2;
  frame(s, 0, 0, false); delay(350);
  // wait up to 5 s for the sender (a missing sender never blocks the receiver)
  unsigned long t0 = millis();
  while (!linkOk() && millis() - t0 < 5000) { pump(); frame(s, 0, 0, false); delay(50); }
  int l = linkOk() ? 1 : 2;
  int n = linkOk() ? (sensorsOk() ? 1 : 2) : 2;
  frame(s, l, 0, false); delay(300);
  frame(s, l, n, false); delay(400);
  frame(s, l, n, true);  delay(900);
}

// ---------- watch faces ----------
void header(bool showTime) {        // top line: time (left), link icon (right)
  char t[10];
  oled.setFont(u8g2_font_6x10_tf);
  if (showTime) { localTimeStr(t, sizeof(t), false); oled.drawStr(2, 9, t); }
  iconLink(116, 1, app.linkUp);
}

void faceMinimal() {
  char t[10];
  localTimeStr(t, sizeof(t), false);
  iconLink(116, 1, app.linkUp);
  oled.setFont(u8g2_font_logisoso24_tn);
  centerStr(32, t);
  oled.setFont(u8g2_font_6x10_tf);
  centerStr(46, settings.deviceName);
  const char *msg = !app.linkUp ? "SENDER NOT CONNECTED" : app.system == SYS_WAITING ? "WAITING: CHECKING" : app.danger ? "DANGER STILL ACTIVE" : "SYSTEM READY";
  centerStr(60, msg);
}

void faceSafety() {
  header(true);
  row(23, "VOICE", app.voice);
  row(34, "VIBRATION", app.vibration);
  row(45, "BUTTON", app.button);
  oled.drawHLine(0, 49, 128);
  oled.setFont(u8g2_font_6x10_tf);
  char s[28];
  snprintf(s, sizeof(s), "STATUS: %s", systemName(app.system));
  oled.drawStr(2, 61, s);
}

void faceSystem() {
  char t[10], s[32];
  oled.setFont(u8g2_font_5x8_tf);
  localTimeStr(t, sizeof(t), true);
  oled.drawStr(0, 7, t);
  snprintf(s, sizeof(s), "%s %ddBm", app.linkUp ? "LINK OK" : "NO LINK", app.linkUp ? app.rssi : 0);
  oled.drawStr(128 - oled.getStrWidth(s), 7, s);
  oled.drawHLine(0, 9, 128);
  snprintf(s, sizeof(s), "VOICE   %s", app.voice ? "DETECTED" : "-");      oled.drawStr(0, 18, s);
  snprintf(s, sizeof(s), "VIBRAT. %s", app.vibration ? "DETECTED" : "-");  oled.drawStr(0, 26, s);
  snprintf(s, sizeof(s), "BUTTON  %s", app.button ? "PRESSED" : "-");      oled.drawStr(0, 34, s);
  snprintf(s, sizeof(s), "SYSTEM  %s", systemName(app.system));           oled.drawStr(0, 42, s);
  snprintf(s, sizeof(s), "SENDER  %s", app.linkUp ? stateName(app.last.state) : "-");
  s[31] = 0; oled.drawStr(0, 50, s);
  if (app.linkUp && app.last.battery <= 100) snprintf(s, sizeof(s), "BAT %u%%", app.last.battery);
  else snprintf(s, sizeof(s), "BAT N/A");
  oled.drawStr(0, 60, s);
  snprintf(s, sizeof(s), "UP %lum", millis() / 60000);
  oled.drawStr(128 - oled.getStrWidth(s), 60, s);
}

// ---------- emergency screen (overrides any face) ----------
void emergencyScreen() {
  bool flash = (millis() / 500) % 2;
  // header bar inverts every 0.5 s, but the words are always present (meaning is never carried by blinking alone)
  if (flash) { oled.drawBox(0, 0, 128, 13); oled.setDrawColor(0); }
  oled.setFont(u8g2_font_6x10_tf);
  iconWarn(2, 1);
  oled.setDrawColor(flash ? 0 : 1);
  oled.drawStr(17, 10, "DANGER CONFIRMED");
  oled.setDrawColor(1);

  int y = 23;
  oled.setFont(u8g2_font_5x8_tf);
  if (app.emergencyTrigger != TRIG_BUTTON) {
    oled.drawStr(2, y, "VOICE");     app.emVoice ? iconCheck(50, y - 7) : iconOpen(50, y - 6); y += 9;
    oled.drawStr(2, y, "VIBRATION"); app.emVib ? iconCheck(50, y - 7) : iconOpen(50, y - 6);   y += 9;
  }
  oled.drawStr(2, y, "BUTTON"); app.emButton ? iconCheck(50, y - 7) : iconOpen(50, y - 6);

  // right column: trigger + time
  oled.drawStr(66, 23, "TRIGGER:");
  oled.setFont(u8g2_font_6x10_tf);
  const char *lab = triggerLabel(app.emergencyTrigger);
  if (app.emergencyTrigger == TRIG_VOICE_VIBRATION) { oled.drawStr(66, 34, "VOICE +"); oled.drawStr(66, 44, "VIBRATION"); }
  else if (app.emergencyTrigger == TRIG_BUTTON)     { oled.drawStr(66, 34, "MANUAL"); oled.drawStr(66, 44, "BUTTON"); }
  else if (app.emergencyTrigger == TRIG_BOTH)       { oled.drawStr(66, 34, "BOTH"); oled.drawStr(66, 44, "PATHWAYS"); }
  else oled.drawStr(66, 34, lab);

  oled.drawHLine(0, 50, 128);
  char t[12];
  localTimeStr(t, sizeof(t), true, app.emergencyEpoch);
  if (!app.emergencyEpoch) snprintf(t, sizeof(t), "+%lus", (millis() - app.emergencyUpMs) / 1000);
  oled.drawStr(2, 62, t);
  oled.setFont(u8g2_font_5x8_tf);
  oled.drawStr(60, 62, !app.linkUp ? "LINK LOST" : app.emergencyLive ? "ACTIVE" : "ENDED-PRESS");
}

void statusPopup() {
  oled.drawFrame(6, 8, 116, 48);
  oled.setDrawColor(0); oled.drawBox(7, 9, 114, 46); oled.setDrawColor(1);
  oled.setFont(u8g2_font_5x8_tf);
  char s[32];
  snprintf(s, sizeof(s), "LINK   %s", app.linkUp ? "CONNECTED" : "DISCONNECTED"); oled.drawStr(12, 19, s);
  snprintf(s, sizeof(s), "SIGNAL %d dBm", app.linkUp ? app.rssi : 0);              oled.drawStr(12, 28, s);
  snprintf(s, sizeof(s), "SYSTEM %s", systemName(app.system));                      oled.drawStr(12, 37, s);
  if (app.evCount) snprintf(s, sizeof(s), "LAST %s", eventName(app.events[app.evCount - 1].type));
  else snprintf(s, sizeof(s), "LAST -");
  s[22] = 0; oled.drawStr(12, 46, s);   // keep inside the popup frame
  oled.drawStr(12, 53, "APP 192.168.4.1");
}

void drawUI() {
  oled.clearBuffer();
  if (app.emergencyActive) emergencyScreen();
  else {
    if (settings.face == 0) faceMinimal();
    else if (settings.face == 1) faceSafety();
    else faceSystem();
    if (millis() < faceToastUntil) {
      char s[24];
      snprintf(s, sizeof(s), "FACE %u/3", settings.face + 1);
      oled.setDrawColor(0); oled.drawBox(30, 24, 68, 16); oled.setDrawColor(1);
      oled.drawFrame(30, 24, 68, 16);
      oled.setFont(u8g2_font_6x10_tf); centerStr(35, s);
    }
    if (millis() < popupUntil) statusPopup();
  }
  oled.sendBuffer();
}
