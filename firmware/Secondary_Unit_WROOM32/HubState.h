#pragma once
// Secondary unit settings (NVS) and runtime state shared by every module.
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
  uint8_t  cellLocation = 1;
  // location
  uint16_t trackIntervalS = 120;              // log a track point at most this often (also on 30 m moves)
  int16_t  tzMin = 60;                        // West Africa Time
  // connectivity (secrets never leave the hub)
  char     apPass[24] = "safety1234";
  char     wifiSsid[33] = "";
  char     wifiPass[65] = "";
  char     sheetsUrl[160] = "";               // not used from fw 1.2.0 (Telegram replaced Google Sheets);
  char     sheetsKey[48] = "";                // kept so the saved settings keep their size and are not lost
};

HubSettings settings;
Preferences prefs;
// Settings added in fw 1.1.0 are separate NVS keys, so the "hub" blob above keeps its size and
// contacts, Wi-Fi and Sheets settings from fw 1.0.0 are kept after the update.
char ownerName[32] = "";                     // registered wearer ("owner"), shown everywhere
bool smsCommands = true;                     // reply to WHERE / STATUS texts from saved contacts ("smsCmd")
bool callLocate = true;                      // reject calls from saved contacts and reply with the location ("callLoc")
void loadExtraSettings() {
  strlcpy(ownerName, prefs.getString("owner", "").c_str(), sizeof(ownerName));
  smsCommands = prefs.getUChar("smsCmd", 1);
  callLocate = prefs.getUChar("callLoc", 1);
}
// Name used in SMS: the wearer's name when registered, otherwise the device name
const char *smsName() { return ownerName[0] ? ownerName : settings.deviceName; }
String deviceTag;                             // "SSD-52B8": unique per hub, prefixes every event id
String apSsid;                                // "SmartSafety-52B8": the hub's own Wi-Fi

void saveSettings() { prefs.putBytes("hub", &settings, sizeof(settings)); }
void loadSettings() { if (prefs.getBytesLength("hub") == sizeof(settings)) prefs.getBytes("hub", &settings, sizeof(settings)); }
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
  uint16_t bandEventId = 0;
  uint32_t logSeq = 0;                        // seq of the DANGER_CONFIRMED log entry
  uint8_t  trigger = TRIG_NONE;
  bool     voice = false, vibration = false, button = false;
  uint32_t epoch = 0;
  unsigned long startMs = 0;
  uint8_t  stage = AS_NONE;
  uint8_t  smsOk = 0, smsTotal = 0, smsDone = 0;
  uint8_t  smsDelivered = 0;                  // confirmed by a network delivery report (never assumed)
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
  char     lastError[100] = "";
  bool     wifiUp = false;
  int      wifiRssi = 0;
  char     wifiIp[16] = "";
};

BandLink band;
Alert alertNow;
GsmInfo gsm;
CloudInfo cloud;
Location gpsLoc, cellLoc;                     // latest of each source
Location savedLoc;                            // last GPS fix from before the last power-off (NVS "lastLoc")
struct SavedFix { double lat, lon; uint16_t accM; uint32_t epoch; };
bool gpsFresh = false;
uint32_t gpsChars = 0;
unsigned long gpsLastCharMs = 0;

bool clockSet() { return time(nullptr) > 1700000000; }
uint32_t nowEpoch() { return clockSet() ? (uint32_t)time(nullptr) : 0; }
const char *clockSource = "none";

// Best location right now: fresh GPS > recent cell (15 min) > last GPS > last cell > last GPS before power-off > none
Location bestLocation() {
  Location l;
  unsigned long now = millis();
  if (gpsLoc.src && gpsFresh) { l = gpsLoc; l.fresh = true; return l; }
  if (cellLoc.src && now - cellLoc.atMs < 15UL * 60000) { l = cellLoc; l.fresh = true; return l; }
  if (gpsLoc.src) { l = gpsLoc; l.fresh = false; return l; }
  if (cellLoc.src) { l = cellLoc; l.fresh = false; return l; }
  if (savedLoc.src) { l = savedLoc; l.fresh = false; return l; }
  return l;
}
// Age in minutes. A fix from before the last power-off has atMs = 0: its age comes from the clock,
// and is 65535 ("unknown") until the clock is set.
uint16_t locAgeMin(const Location &l) {
  if (!l.src) return 0;
  if (!l.atMs) return l.epoch && time(nullptr) > 1700000000 ? (uint16_t)min<long>(((long)time(nullptr) - (long)l.epoch) / 60, 65534) : 65535;
  return (uint16_t)min<unsigned long>((millis() - l.atMs) / 60000, 65535);
}
void loadSavedFix() {
  SavedFix f;
  if (prefs.getBytesLength("lastLoc") != sizeof(f)) return;
  prefs.getBytes("lastLoc", &f, sizeof(f));
  if (fabs(f.lat) < 0.0001 && fabs(f.lon) < 0.0001) return;
  savedLoc.src = LOC_GPS; savedLoc.fresh = false; savedLoc.lat = f.lat; savedLoc.lon = f.lon;
  savedLoc.accM = f.accM; savedLoc.epoch = f.epoch; savedLoc.atMs = 0;
}
void storeSavedFix(const Location &l) {             // at most every 5 minutes (flash wear), and at alerts
  static unsigned long last = 0;
  if (l.src != LOC_GPS || (last && millis() - last < 300000)) return;
  last = millis();
  SavedFix f = {l.lat, l.lon, l.accM, l.epoch};
  prefs.putBytes("lastLoc", &f, sizeof(f));
}

void localTimeStr(char *out, size_t n, uint32_t epoch, bool seconds) {   // "9:41 AM" / "9:41:07 AM"
  if (!epoch) { snprintf(out, n, seconds ? "--:--:--" : "--:--"); return; }
  time_t t = (time_t)epoch + (time_t)settings.tzMin * 60;
  struct tm tmv;
  gmtime_r(&t, &tmv);
  int h = tmv.tm_hour % 12 == 0 ? 12 : tmv.tm_hour % 12;
  if (seconds) snprintf(out, n, "%d:%02d:%02d %s", h, tmv.tm_min, tmv.tm_sec, tmv.tm_hour < 12 ? "AM" : "PM");
  else snprintf(out, n, "%d:%02d %s", h, tmv.tm_min, tmv.tm_hour < 12 ? "AM" : "PM");
}
