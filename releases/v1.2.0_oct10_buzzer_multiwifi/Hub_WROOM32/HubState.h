#pragma once
// Hub settings (NVS) and runtime state shared by every module.
#include <Arduino.h>
#include <time.h>
#include <Preferences.h>
#include "Protocol.h"

struct HubSettings {                          // saved in NVS as one blob ("hub")
  char     deviceName[32] = PRODUCT_NAME;
  // band behaviour (forwarded to the band)
  uint8_t  cfgVersion = 1;
  uint8_t  voiceThresholdDb = 18, vibMinPulses = 3;
  uint16_t windowMs = 5000, debounceMs = 30, cooldownMs = 10000, dangerHoldMs = 30000;
  uint16_t faceHoldMs = 700, sosHoldMs = 3000;
  uint8_t  face = 0;
  // alerts
  uint8_t  smsEnabled = 1;
  uint8_t  smsCancelNotice = 1;               // tell contacts when the owner marks a false alarm
  char     contacts[3][20] = {"", "", ""};     // international format, e.g. +2348031234567
  char     apn[32] = "web.gprs.mtnnigeria.net"; // needed only for cell-tower location
  uint8_t  cellLocation = 0;
  // location
  uint16_t trackIntervalS = 120;              // log a track point at most this often (also on 30 m moves)
  int16_t  tzMin = 60;                        // West Africa Time
  // connectivity (secrets never leave the hub)
  char     apPass[24] = "safety1234";
  char     wifiSsid[33] = "";
  char     wifiPass[65] = "";
  char     sheetsUrl[160] = "";
  char     sheetsKey[48] = "";
};

// Settings added in 1.2.0. Kept in their own NVS blob ("hub2") so upgrading never
// resets the contacts and keys stored in "hub" (that blob is rejected if its size changes).
enum BuzzerMode : uint8_t { BUZ_OFF = 0, BUZ_DISCREET = 1, BUZ_SIREN = 2 };
struct HubExtra {
  uint8_t  buzzerMode = BUZ_DISCREET;         // off / short confirmation beeps / loud siren on alert
  uint16_t sirenMaxS = 120;                   // a siren never runs longer than this
  uint8_t  beepBandLost = 1;                  // three low beeps when the band goes out of range
  char     wifiSsid2[33] = "", wifiPass2[65] = "";   // e.g. office
  char     wifiSsid3[33] = "", wifiPass3[65] = "";   // e.g. the owner's phone hotspot
};

HubSettings settings;
HubExtra extra;
Preferences prefs;
String deviceTag;                             // "SSD-70E4": unique per hub, prefixes every event id
String apSsid;                                // "SmartSafety-70E4": the hub's own Wi-Fi

void saveSettings() { prefs.putBytes("hub", &settings, sizeof(settings)); prefs.putBytes("hub2", &extra, sizeof(extra)); }
void loadSettings() {
  if (prefs.getBytesLength("hub") == sizeof(settings)) prefs.getBytes("hub", &settings, sizeof(settings));
  if (prefs.getBytesLength("hub2") == sizeof(extra)) prefs.getBytes("hub2", &extra, sizeof(extra));
}
// Saved internet networks, in the order they are tried. Slot 0 is the original setting.
const char *wifiSsidAt(int i) { return i == 0 ? settings.wifiSsid : i == 1 ? extra.wifiSsid2 : extra.wifiSsid3; }
const char *wifiPassAt(int i) { return i == 0 ? settings.wifiPass : i == 1 ? extra.wifiPass2 : extra.wifiPass3; }
uint8_t wifiCount() { uint8_t n = 0; for (int i = 0; i < 3; i++) if (wifiSsidAt(i)[0]) n++; return n; }
uint8_t contactCount() { uint8_t n = 0; for (auto &c : settings.contacts) if (c[0]) n++; return n; }

// ---------------- location ----------------
struct Location {
  uint8_t  src = LOC_NONE;
  bool     fresh = false;
  double   lat = 0, lon = 0;
  uint16_t accM = 0;
  uint32_t epoch = 0;                         // when it was measured (UTC), 0 if unknown
  unsigned long atMs = 0;                     // millis() when it was measured
  uint8_t  sats = 0;
  float    hdop = 0, speedKmh = 0;
};

// ---------------- band link + alert ----------------
struct BandLink {
  bool     up = false, everSeen = false;
  unsigned long lastRxMs = 0;
  int      rssi = 0;
  uint32_t packets = 0, rejected = 0, linkLosses = 0;
  StatePacket last = {};
};

struct Alert {
  bool     active = false;                    // an alert is in progress (shown with priority)
  bool     live = false;                      // band still reports danger
  bool     acknowledged = false;
  uint32_t bandSession = 0;
  bool cancelled = false;
  uint8_t smsUnknown = 0;
  uint16_t bandEventId = 0;
  uint32_t logSeq = 0;                        // seq of the DANGER_CONFIRMED log entry
  uint8_t  trigger = TRIG_NONE;
  bool     voice = false, vibration = false, button = false;
  uint32_t epoch = 0;
  unsigned long startMs = 0;
  uint8_t  stage = AS_NONE;
  uint8_t  smsOk = 0, smsTotal = 0, smsDone = 0;
  bool     locationFollowUpSent = false;
  uint8_t  locSrcAtSend = LOC_NONE;
  bool     locFreshAtSend = false;
};

struct GsmInfo {
  uint8_t  state = GSM_OFF;
  uint8_t  csq = 99;                          // 0..31, 99 unknown
  uint8_t  bars = 0;
  char     op[16] = "";
  bool     sim = false;
  bool     gprs = false;
  char     lastError[40] = "";
};

struct CloudInfo {
  uint8_t  state = CLOUD_OFF;
  uint32_t pendingEvents = 0, pendingTrack = 0;
  uint32_t lastOkEpoch = 0;
  char     lastError[64] = "";
  bool     wifiUp = false;
  int      wifiRssi = 0;
  char     wifiIp[16] = "";
};

BandLink band;
Alert alertNow;
GsmInfo gsm;
CloudInfo cloud;
Location gpsLoc, cellLoc;                     // latest of each source
bool gpsFresh = false;
uint32_t gpsChars = 0;
unsigned long gpsLastCharMs = 0;

bool clockSet() { return time(nullptr) > 1700000000; }
uint32_t nowEpoch() { return clockSet() ? (uint32_t)time(nullptr) : 0; }
const char *clockSource = "none";

// Best location right now: fresh GPS > recent cell (15 min) > last GPS > last cell > none
Location bestLocation() {
  Location l;
  unsigned long now = millis();
  if (gpsLoc.src && gpsFresh) { l = gpsLoc; l.fresh = true; return l; }
  if (cellLoc.src && now - cellLoc.atMs < 15UL * 60000) { l = cellLoc; l.fresh = true; return l; }
  if (gpsLoc.src) { l = gpsLoc; l.fresh = false; return l; }
  if (cellLoc.src) { l = cellLoc; l.fresh = false; return l; }
  return l;
}
uint16_t locAgeMin(const Location &l) { return l.src ? (uint16_t)min<unsigned long>((millis() - l.atMs) / 60000, 65535) : 0; }

void localTimeStr(char *out, size_t n, uint32_t epoch, bool seconds) {   // "9:41 AM" / "9:41:07 AM"
  if (!epoch) { snprintf(out, n, seconds ? "--:--:--" : "--:--"); return; }
  time_t t = (time_t)epoch + (time_t)settings.tzMin * 60;
  struct tm tmv;
  gmtime_r(&t, &tmv);
  int h = tmv.tm_hour % 12 == 0 ? 12 : tmv.tm_hour % 12;
  if (seconds) snprintf(out, n, "%d:%02d:%02d %s", h, tmv.tm_min, tmv.tm_sec, tmv.tm_hour < 12 ? "AM" : "PM");
  else snprintf(out, n, "%d:%02d %s", h, tmv.tm_min, tmv.tm_hour < 12 ? "AM" : "PM");
}
