#pragma once
// Durable event log + location track on LittleFS (survives power loss and reboots).
// Nothing is lost while offline: alerts and other important events wait here and are sent to
// Telegram oldest-first when Wi-Fi returns (Telegram.h); the app also keeps a copy on each phone.
// Format: one JSON object per line. Every record has a sequence number that never repeats
// (stored in NVS), so the app and Telegram never get a record twice.
#include <LittleFS.h>
#include "HubState.h"

enum EvType : uint8_t {
  EV_SYSTEM_START, EV_BAND_CONNECTED, EV_BAND_DISCONNECTED, EV_VOICE, EV_VIBRATION, EV_BUTTON,
  EV_DANGER, EV_BOTH, EV_ALERT_RECEIVED, EV_SMS_SENT, EV_SMS_FAILED, EV_LOCATION_SMS, EV_DANGER_ENDED,
  EV_ACKNOWLEDGED, EV_CANCELLED, EV_GPS_FIX, EV_GPS_LOST, EV_GSM_REGISTERED, EV_GSM_LOST, EV_WIFI_CONNECTED,
  EV_WIFI_LOST, EV_SETTINGS, EV_CLOCK_SET, EV_LOW_BATTERY, EV_MISMATCH, EV_SMS_DELIVERED, EV_LOCATION_REQUESTED, EV_ZONE_ENTER, EV_ZONE_EXIT, EV_TYPE_COUNT
};
static const char *const EV_NAMES[EV_TYPE_COUNT] = {
  "SYSTEM_START", "BAND_CONNECTED", "BAND_DISCONNECTED", "VOICE_DETECTED", "VIBRATION_DETECTED", "BUTTON_PRESSED",
  "DANGER_CONFIRMED", "BOTH_PATHWAYS_CONFIRMED", "ALERT_RECEIVED", "SMS_SENT", "SMS_FAILED", "LOCATION_UPDATE_SMS",
  "DANGER_ENDED", "ALERT_ACKNOWLEDGED", "ALERT_CANCELLED", "GPS_FIX", "GPS_LOST", "GSM_REGISTERED", "GSM_LOST",
  "WIFI_CONNECTED", "WIFI_LOST", "SETTINGS_CHANGED", "CLOCK_SET", "LOW_BATTERY", "STATE_MISMATCH", "SMS_DELIVERED",
  "LOCATION_REQUESTED", "ZONE_ENTER", "ZONE_EXIT"};

struct HubEvent {
  uint32_t seq = 0, epoch = 0, upMs = 0;
  uint8_t  type = 0, src = TRIG_NONE;
  uint16_t bandEvent = 0;
  int32_t  latE6 = 0, lonE6 = 0;
  uint16_t accM = 0;
  uint8_t  locSrc = LOC_NONE;
  bool     locFresh = false;
  int8_t   rssi = 0;           // band link RSSI (dBm), 0 = unknown
  uint8_t  csq = 99;           // GSM signal 0..31, 99 unknown
  uint8_t  bat = 255;          // band battery %, 255 unknown
  uint8_t  smsOk = 0, smsTotal = 0;
  uint32_t ref = 0;            // seq of the event this one refers to (cancel, ack, SMS)
  int32_t  delayS = -1;        // seconds since the danger event (SMS, ack), -1 n/a
  char     note[32] = "";
};

const char *EV_FILE = "/events.log", *EV_OLD = "/events.1", *TR_FILE = "/track.log", *TR_OLD = "/track.1";
const size_t ROTATE_BYTES = 300 * 1024;          // keep ~600 KB of history per log (current + previous file)
SemaphoreHandle_t fsLock;
bool fsOk = false;
uint32_t evSeq = 0, trSeq = 0, evSynced = 0, trSynced = 0;   // evSynced: last event handled by Telegram.h
void cloudKick();                                // Telegram.h
bool tgForwardedType(uint8_t ev);
uint32_t evFirstSeq = 0;                         // oldest event still on flash (older ones were rotated out)

const int RING = 60;                             // recent events kept in RAM for fast API answers
HubEvent ring[RING];
int ringCount = 0;

uint32_t firstSeqIn(const char *path) {          // seq of the first line of a log file, 0 if none
  File f = LittleFS.open(path, FILE_READ);
  if (!f) return 0;
  String line = f.readStringUntil('\n');
  f.close();
  int i = line.indexOf("\"seq\":");
  return i < 0 ? 0 : strtoul(line.c_str() + i + 6, nullptr, 10);
}
void updateFirstSeq() { uint32_t a = firstSeqIn(EV_OLD); evFirstSeq = a ? a : firstSeqIn(EV_FILE); }

void storageBegin() {
  fsLock = xSemaphoreCreateMutex();
  fsOk = LittleFS.begin(true);                   // formats on first use
  evSeq = prefs.getUInt("evSeq", 0);
  trSeq = prefs.getUInt("trSeq", 0);
  trSynced = prefs.getUInt("trSync", 0);
  if (fsOk) updateFirstSeq();
}

String jsonEsc(const char *s) {
  String o;
  for (const char *p = s; *p; p++) {
    if (*p == '"' || *p == '\\') { o += '\\'; o += *p; }
    else if ((uint8_t)*p >= 0x20) o += *p;
  }
  return o;
}

// One JSON shape for every event: the same keys are always present (CSV/Sheets friendly).
String eventJson(const HubEvent &e) {
  char buf[420];
  String uid = deviceTag + "-" + String(e.seq);
  snprintf(buf, sizeof(buf),
           "{\"seq\":%lu,\"uid\":\"%s\",\"t\":%lu,\"up\":%lu,\"type\":\"%s\",\"src\":\"%s\",\"band\":%u,"
           "\"lat\":%s,\"lon\":%s,\"acc\":%u,\"loc\":\"%s\",\"fresh\":%s,\"rssi\":%d,\"csq\":%u,\"bat\":%s,"
           "\"smsOk\":%u,\"smsTotal\":%u,\"ref\":%lu,\"delay\":%ld,\"note\":\"%s\"}",
           (unsigned long)e.seq, uid.c_str(), (unsigned long)e.epoch, (unsigned long)e.upMs, EV_NAMES[e.type],
           triggerName(e.src), e.bandEvent,
           e.locSrc ? String(e.latE6 / 1e6, 6).c_str() : "null", e.locSrc ? String(e.lonE6 / 1e6, 6).c_str() : "null",
           e.accM, locSourceName(e.locSrc), e.locFresh ? "true" : "false", e.rssi, e.csq,
           e.bat <= 100 ? String(e.bat).c_str() : "null", e.smsOk, e.smsTotal, (unsigned long)e.ref, (long)e.delayS,
           jsonEsc(e.note).c_str());
  return String(buf);
}

void appendLine(const char *path, const char *old, const String &line) {
  if (!fsOk) return;
  xSemaphoreTake(fsLock, portMAX_DELAY);
  File f = LittleFS.open(path, FILE_APPEND);
  if (f) {
    f.println(line);
    size_t sz = f.size();
    f.close();
    if (sz > ROTATE_BYTES) { LittleFS.remove(old); LittleFS.rename(path, old); if (!strcmp(path, EV_FILE)) updateFirstSeq(); }
    else if (!evFirstSeq && !strcmp(path, EV_FILE)) updateFirstSeq();
  }
  xSemaphoreGive(fsLock);
}

// Fill location + link context automatically, then store.
uint32_t logEvent(uint8_t type, HubEvent e = HubEvent()) {
  e.seq = ++evSeq;
  prefs.putUInt("evSeq", evSeq);
  e.type = type;
  e.epoch = nowEpoch();
  e.upMs = millis();
  if (!e.locSrc) {
    Location l = bestLocation();
    e.locSrc = l.src; e.locFresh = l.fresh; e.accM = l.accM;
    e.latE6 = (int32_t)(l.lat * 1e6); e.lonE6 = (int32_t)(l.lon * 1e6);
  }
  if (!e.rssi && band.up) e.rssi = band.rssi;
  e.csq = gsm.csq;
  if (e.bat == 255 && band.up) e.bat = band.last.battery;
  if (ringCount < RING) ring[ringCount++] = e;
  else { memmove(ring, ring + 1, sizeof(HubEvent) * (RING - 1)); ring[RING - 1] = e; }
  appendLine(EV_FILE, EV_OLD, eventJson(e));
  if (tgForwardedType(type)) cloudKick();        // Telegram sends it within seconds
  Serial.printf("[LOG] #%lu %s %s\n", (unsigned long)e.seq, EV_NAMES[type], e.src ? triggerName(e.src) : "");
  return e.seq;
}

void logTrack(const Location &l) {
  if (!l.src || (fabs(l.lat) < 0.0001 && fabs(l.lon) < 0.0001)) return;   // never store an empty or 0,0 position
  char buf[200];
  trSeq++;
  prefs.putUInt("trSeq", trSeq);
  snprintf(buf, sizeof(buf), "{\"seq\":%lu,\"uid\":\"%s-T%lu\",\"t\":%lu,\"lat\":%.6f,\"lon\":%.6f,\"acc\":%u,\"loc\":\"%s\",\"spd\":%.1f,\"sats\":%u}",
           (unsigned long)trSeq, deviceTag.c_str(), (unsigned long)trSeq, (unsigned long)(l.epoch ? l.epoch : nowEpoch()),
           l.lat, l.lon, l.accM, locSourceName(l.src), l.speedKmh, l.sats);
  appendLine(TR_FILE, TR_OLD, String(buf));
}

// Reads records with seq > after (oldest first) from the previous + current file.
// Appends up to maxN JSON objects (comma separated) to out; returns the last seq included.
uint32_t badLines = 0;                           // half-written records skipped since start-up (power cuts)
uint32_t readAfter(const char *path, const char *old, uint32_t after, int maxN, String &out, int &count) {
  uint32_t last = after;
  count = 0;
  if (!fsOk) return last;
  xSemaphoreTake(fsLock, portMAX_DELAY);
  const char *files[2] = {old, path};
  for (const char *fp : files) {
    File f = LittleFS.open(fp, FILE_READ);
    if (!f) continue;
    while (f.available() && count < maxN) {
      String line = f.readStringUntil('\n');
      line.trim();
      // A power cut while a line is being written leaves it half-written, and the next record may be
      // glued onto it. Keep only the last complete record on the line; skip anything not a full {...}.
      // One broken line used to make the whole answer invalid JSON, so the app showed no events at all.
      int k = line.lastIndexOf("{\"seq\":");
      if (k > 0) line = line.substring(k);
      if (line.length() < 10 || line[0] != '{' || line[line.length() - 1] != '}') { if (line.length()) badLines++; continue; }
      int i = line.indexOf("\"seq\":");
      if (i < 0) continue;
      uint32_t s = strtoul(line.c_str() + i + 6, nullptr, 10);
      if (s <= after) continue;
      if (count) out += ",";
      out += line;
      count++;
      last = s;
    }
    f.close();
    if (count >= maxN) break;
  }
  xSemaphoreGive(fsLock);
  return last;
}

size_t logBytes() {
  size_t n = 0;
  if (!fsOk) return 0;
  xSemaphoreTake(fsLock, portMAX_DELAY);
  for (const char *p : {EV_FILE, EV_OLD, TR_FILE, TR_OLD}) { File f = LittleFS.open(p, FILE_READ); if (f) { n += f.size(); f.close(); } }
  xSemaphoreGive(fsLock);
  return n;
}

// One-time clean-up: removes 0,0 points saved by the earlier GPS read-order bug. Runs at start-up,
// rewrites a track file only if it contains such points. Returns how many were removed.
uint32_t purgeZeroTrack() {
  if (!fsOk) return 0;
  uint32_t removed = 0;
  const char *bad = "\"lat\":0.000000,\"lon\":0.000000";
  for (const char *path : {TR_OLD, TR_FILE}) {
    File f = LittleFS.open(path, FILE_READ);
    if (!f) continue;
    bool any = false;
    while (f.available() && !any) any = f.readStringUntil('\n').indexOf(bad) >= 0;
    f.close();
    if (!any) continue;
    File in = LittleFS.open(path, FILE_READ), out = LittleFS.open("/purge.tmp", FILE_WRITE);
    while (in && out && in.available()) {
      String line = in.readStringUntil('\n');
      if (line.indexOf(bad) >= 0) { removed++; continue; }
      if (line.length() > 2) out.println(line);
    }
    if (in) in.close();
    if (out) out.close();
    LittleFS.remove(path);
    LittleFS.rename("/purge.tmp", path);
  }
  return removed;
}
