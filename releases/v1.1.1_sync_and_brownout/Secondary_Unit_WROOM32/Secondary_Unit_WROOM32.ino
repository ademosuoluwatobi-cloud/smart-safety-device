/*
  ============================================================================
  SMART SAFETY DEVICE  |  SECONDARY UNIT  |  ESP32-WROOM-32     fw 1.1.0
  Formerly "Hub_WROOM32". Settings saved by fw 1.0.0 are kept (same NVS namespace "ssd-hub").
  ============================================================================
  ARDUINO MENU: "ESP32 Dev Module", Partition Scheme: "No OTA (2MB APP/2MB SPIFFS)"
  LIBRARIES:    TinyGPSPlus (Mikal Hart). Everything else is built in.

  WIRING                                      WROOM GPIO
    GPS (AT6558 / "NEO-6M")  TX -> 16, RX <- 17         VCC 5V, GND
    A9 GSM   UTX -> 18,  URX <- 19 via 10k / (10k+10k)    5 V from the XL4015 rail, GND common
    I2C LCD  SDA -> 21,  SCL -> 22                        VCC 5V (see README), GND
    Battery  2S pack -> 10k -> 10k -> GPIO34 -> 10k -> GND (divides by 3; 8.4 V -> 2.8 V)
    Button   on-board BOOT (GPIO0): short = next LCD page, hold 2 s = acknowledge alert

  WHAT IT DOES
    - Receives the band's state over ESP-NOW, decides and logs every event to flash.
    - On a danger alert: confirms it to the band, sends SMS with location to up to 3
      contacts via the A9, follows up with a better location if one appears.
    - Location: external GPS (precise) > A9 cell-tower lookup (approximate) > last known
      (kept through power-off). Saved places and safe zones (geofences) from the app.
    - Uploads events + location history to Google Sheets over Wi-Fi when available.
    - Serves the app on its own hotspot (http://192.168.4.1) and on your Wi-Fi.
    - Never claims an emergency service was contacted.
  ============================================================================
*/
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_mac.h>
#include <esp_task_wdt.h>
#include <esp_sntp.h>
#include <esp_system.h>
#include <Wire.h>
#include "Protocol.h"
#include "HubState.h"
#include "Storage.h"
#include "Cities.h"
#include "Gps.h"
#include "Places.h"
#include "Gsm.h"
#include "Lcd.h"
#include "Cloud.h"
#include "WebApi.h"

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "Wrong board. The secondary unit firmware is for the ESP32-WROOM-32 (ESP32 Dev Module)."
#endif

const int PIN_HUB_BUTTON = 0;
extern uint8_t unitBatteryPct;                // battery sense, below
extern uint16_t unitBatteryMv;
const unsigned long BAND_TIMEOUT_MS = 4000;
uint32_t lastBandSeenEpoch = 0;

// ---------------- ESP-NOW receive queue (callback -> loop) ----------------
struct RxItem { uint8_t data[64]; int len; int rssi; uint8_t src[6]; };
const int QSIZE = 16;
RxItem rxq[QSIZE];
volatile int qHead = 0, qTail = 0;
portMUX_TYPE qLock = portMUX_INITIALIZER_UNLOCKED;

void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len > 64) return;
  portENTER_CRITICAL(&qLock);
  int next = (qHead + 1) % QSIZE;
  if (next != qTail) {
    RxItem &it = rxq[qHead];
    memcpy(it.data, data, len);
    it.len = len;
    it.rssi = info->rx_ctrl ? info->rx_ctrl->rssi : 0;
    memcpy(it.src, info->src_addr, 6);
    qHead = next;
  }
  portEXIT_CRITICAL(&qLock);
}
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
void onSent(const esp_now_send_info_t *, esp_now_send_status_t) {}
#else
void onSent(const uint8_t *, esp_now_send_status_t) {}
#endif

// ---------------- messages to the band ----------------
bool cfgSyncDue = true, hubStatusDirty = true;
uint8_t pendingFace = 255;
void requestConfigSync(bool faceChanged) {
  settings.cfgVersion = settings.cfgVersion == 255 ? 1 : settings.cfgVersion + 1;
  if (faceChanged) pendingFace = settings.face;
  saveSettings();
  cfgSyncDue = true;
}

void sendConfig() {
  ConfigPacket c = {};
  c.msgType = MSG_CONFIG;
  c.cfgVersion = settings.cfgVersion;
  c.voiceThresholdDb = settings.voiceThresholdDb;
  c.vibMinPulses = settings.vibMinPulses;
  c.windowMs = settings.windowMs; c.debounceMs = settings.debounceMs;
  c.cooldownMs = settings.cooldownMs; c.dangerHoldMs = settings.dangerHoldMs;
  c.faceHoldMs = settings.faceHoldMs; c.sosHoldMs = settings.sosHoldMs;
  c.face = pendingFace;
  strlcpy(c.owner, ownerName, sizeof(c.owner));        // registered wearer, shown on the band
  pktSeal(c);
  esp_now_send(BAND_MAC, (const uint8_t *)&c, sizeof(c));
}

void sendHubStatus() {
  HubStatusPacket h = {};
  h.msgType = MSG_HUB_STATUS;
  h.epoch = nowEpoch();
  h.tzMin = settings.tzMin;
  Location l = bestLocation();
  h.locSource = l.src; h.locFresh = l.fresh;
  h.latE6 = (int32_t)(l.lat * 1e6); h.lonE6 = (int32_t)(l.lon * 1e6);
  h.accM = l.accM; h.locAgeMin = locAgeMin(l);
  strlcpy(h.city, l.src ? placeShort(l.lat, l.lon) : "", sizeof(h.city));
  h.gsmState = gsm.state; h.gsmBars = gsm.state == GSM_REGISTERED ? gsm.bars : 0;
  h.alertStage = alertNow.active ? alertNow.stage : (uint8_t)AS_NONE;
  h.smsOk = alertNow.smsOk; h.smsTotal = alertNow.smsTotal;
  h.ackEventId = alertNow.bandEventId;
  h.cloudState = cloud.state;
  h.unitBattery = unitBatteryPct;
  h.zoneFlags = (zoneCount() ? 1 : 0) | (insideAnyZone ? 2 : 0);
  strlcpy(h.zone, lastZone, sizeof(h.zone));
  pktSeal(h);
  esp_now_send(BAND_MAC, (const uint8_t *)&h, sizeof(h));
}

// ---------------- alerts ----------------
uint8_t systemStatusCode() {
  if (alertNow.active) return 2;
  if (!band.up) return 3;
  if (band.last.state == ST_VOICE_WAIT_VIB || band.last.state == ST_VIB_WAIT_VOICE) return 1;
  return 0;
}

static const char *triggerWords(uint8_t t) {
  return t == TRIG_BUTTON ? "panic button" : t == TRIG_VOICE_VIBRATION ? "voice+vibration" : t == TRIG_BOTH ? "both pathways" : "unknown";
}

// Location wording shared by alert, follow-up and WHERE replies. Precise and approximate are worded differently.
void locationPhrase(char *loc, size_t n) {
  Location l = bestLocation();
  char town[24] = "";
  if (l.src) placeSms(l.lat, l.lon, town, sizeof(town));          // "Faculty of Technology", "University of Ibadan"
  if (!l.src) snprintf(loc, n, "Location unavailable (no GPS fix yet).");
  else if (l.src == LOC_GPS && l.fresh) snprintf(loc, n, "GPS acc %um maps.google.com/?q=%.5f,%.5f%s%s", l.accM, l.lat, l.lon, town[0] ? " near " : "", town);
  else if (l.src == LOC_GPS && locAgeMin(l) == 65535) snprintf(loc, n, "Last known GPS (before restart) maps.google.com/?q=%.5f,%.5f%s%s", l.lat, l.lon, town[0] ? " near " : "", town);
  else if (l.src == LOC_GPS) snprintf(loc, n, "Last known GPS %umin ago maps.google.com/?q=%.5f,%.5f%s%s", locAgeMin(l), l.lat, l.lon, town[0] ? " near " : "", town);
  else snprintf(loc, n, "APPROX (cell tower) maps.google.com/?q=%.4f,%.4f", l.lat, l.lon);
}

// SMS body, <= 160 GSM characters.
void buildAlertText(char *out, size_t n, bool followUp) {
  char name[21];
  strlcpy(name, smsName(), sizeof(name));                // registered wearer, else the device name
  for (int i = strlen(name) - 1; i >= 0 && name[i] == ' '; i--) name[i] = 0;   // no trailing space after shortening
  char when[40] = "";
  if (alertNow.epoch) {
    time_t t = (time_t)alertNow.epoch + settings.tzMin * 60;
    struct tm m; gmtime_r(&t, &m);
    snprintf(when, sizeof(when), " %d:%02d%s %02d/%02d", m.tm_hour % 12 == 0 ? 12 : m.tm_hour % 12, m.tm_min, m.tm_hour < 12 ? "AM" : "PM", m.tm_mday, m.tm_mon + 1);
  }
  char loc[110];
  locationPhrase(loc, sizeof(loc));
  if (followUp) snprintf(out, n, "%s update: better location. %s", name, loc);
  else snprintf(out, n, "SOS %s: danger confirmed (%s)%s. %s", name, triggerWords(alertNow.trigger), when, loc);
  out[160] = 0;
}

void startAlert(const StatePacket &p) {
  alertNow = Alert();
  alertNow.active = alertNow.live = true;
  alertNow.bandEventId = p.eventId;
  alertNow.trigger = p.trigger;
  alertNow.voice = p.voice; alertNow.vibration = p.vibration; alertNow.button = p.button;
  alertNow.epoch = nowEpoch();
  alertNow.startMs = millis();
  HubEvent e; e.src = p.trigger; e.bandEvent = p.eventId;
  snprintf(e.note, sizeof(e.note), "%s%s%s", p.voice ? "voice " : "", p.vibration ? "vibration " : "", p.button ? "button" : "");
  alertNow.logSeq = logEvent(EV_DANGER, e);
  HubEvent r; r.src = p.trigger; r.bandEvent = p.eventId; r.ref = alertNow.logSeq; r.delayS = 0;
  logEvent(EV_ALERT_RECEIVED, r);
  Location l = bestLocation();
  if (l.src) logTrack(l);                       // the map always shows where alerts happened
  if (l.src == LOC_GPS && l.fresh) { SavedFix f = {l.lat, l.lon, l.accM, l.epoch}; prefs.putBytes("lastLoc", &f, sizeof(f)); }
  if (!gpsFresh) gsmRequestCellLocation();

  alertNow.locSrcAtSend = l.src; alertNow.locFreshAtSend = l.fresh;
  if (!settings.smsEnabled || !contactCount()) { alertNow.stage = AS_SMS_OFF; }
  else {
    char text[170];
    buildAlertText(text, sizeof(text), false);
    for (auto &c : settings.contacts) if (c[0] && queueSms(c, text, 0)) alertNow.smsTotal++;
    alertNow.stage = AS_SMS_SENDING;
  }
  hubStatusDirty = true;
  cloudKick();
  Serial.printf("\n!!! DANGER CONFIRMED  band event #%u  SOURCE: %s  (log #%lu) !!!\n", p.eventId, triggerName(p.trigger), (unsigned long)alertNow.logSeq);
}

static void maskNumber(char *out, size_t cap, const char *num) {   // "...7012": logs never hold full numbers
  size_t n = strlen(num);
  snprintf(out, cap, "...%s", n > 4 ? num + n - 4 : num);
}

void smsResult(const SmsJob &job, bool ok, const char *err) {
  HubEvent e;
  char masked[24];
  maskNumber(masked, sizeof(masked), job.number);
  e.src = alertNow.trigger;
  e.ref = alertNow.logSeq;
  e.delayS = alertNow.active ? (millis() - alertNow.startMs) / 1000 : -1;
  const char *what = job.kind == 0 ? "alert" : job.kind == 1 ? "location update" : job.kind == 2 ? "cancel notice" :
                     job.kind == 4 ? "location reply" : job.kind == 5 ? "status reply" : "test";
  char note[96];
  snprintf(note, sizeof(note), "%s %s %s", what, masked, ok ? "" : err);
  strlcpy(e.note, note, sizeof(e.note));   // notes are short by design
  if (job.kind >= 3) { e.ref = 0; e.src = TRIG_NONE; e.delayS = -1; }
  if (job.kind == 0) {
    alertNow.smsDone++;
    if (ok) alertNow.smsOk++;
    e.smsOk = alertNow.smsOk; e.smsTotal = alertNow.smsTotal;
    if (alertNow.smsDone >= alertNow.smsTotal) alertNow.stage = alertNow.smsOk ? AS_SMS_SENT : AS_SMS_FAILED;
    else if (ok) alertNow.stage = AS_SMS_SENT;
    hubStatusDirty = true;
  }
  logEvent(job.kind == 1 && ok ? EV_LOCATION_SMS : ok ? EV_SMS_SENT : EV_SMS_FAILED, e);
  if (!ok) strlcpy(gsm.lastError, err, sizeof(gsm.lastError));
}

// ---------------- delivery reports, and requests from saved contacts ----------------
void smsDelivered(const SentSms &sm, bool delivered, int status) {
  HubEvent e;
  char masked[24];
  maskNumber(masked, sizeof(masked), sm.number);
  e.ref = sm.ref;
  e.src = sm.ref && sm.ref == alertNow.logSeq ? alertNow.trigger : (uint8_t)TRIG_NONE;
  e.delayS = sm.ref && sm.ref == alertNow.logSeq ? (long)((millis() - alertNow.startMs) / 1000) : -1;
  const char *what = sm.kind == 0 ? "alert" : sm.kind == 1 ? "location update" : sm.kind == 2 ? "cancel notice" : sm.kind == 4 ? "location reply" : sm.kind == 5 ? "status reply" : "test";
  if (delivered) {
    if (sm.kind == 0 && sm.ref == alertNow.logSeq && alertNow.active) { alertNow.smsDelivered++; e.smsOk = alertNow.smsDelivered; e.smsTotal = alertNow.smsTotal; hubStatusDirty = true; }
    snprintf(e.note, sizeof(e.note), "%s %s", what, masked);
    logEvent(EV_SMS_DELIVERED, e);
  } else {
    snprintf(e.note, sizeof(e.note), "%s %s not delivered (%d)", what, masked, status);
    logEvent(EV_SMS_FAILED, e);
  }
}

static int contactIndex(const char *num) {        // same phone if the last 10 digits match (+234803... = 0803...)
  char a[24] = ""; int na = 0;
  for (const char *p = num; *p && na < 23; p++) if (isdigit((unsigned char)*p)) a[na++] = *p;
  if (na < 7) return -1;
  for (int i = 0; i < 3; i++) {
    const char *c = settings.contacts[i];
    if (!c[0]) continue;
    char b[24] = ""; int nb = 0;
    for (const char *p = c; *p && nb < 23; p++) if (isdigit((unsigned char)*p)) b[nb++] = *p;
    int k = min(10, min(na, nb));
    if (k >= 7 && !strcmp(a + na - k, b + nb - k)) return i;
  }
  return -1;
}
static unsigned long lastReplyMs[3] = {0, 0, 0};
static bool replyAllowed(int ci) {               // at most one reply per contact per minute (airtime)
  if (lastReplyMs[ci] && millis() - lastReplyMs[ci] < 60000) return false;
  lastReplyMs[ci] = millis();
  return true;
}
static void sendWhereReply(int ci, const char *how) {
  char name[21], loc[110], text[170], masked[24];
  strlcpy(name, smsName(), sizeof(name));
  locationPhrase(loc, sizeof(loc));
  snprintf(text, sizeof(text), "%s location: %s", name, loc);
  queueSms(settings.contacts[ci], text, 4);
  maskNumber(masked, sizeof(masked), settings.contacts[ci]);
  HubEvent e; snprintf(e.note, sizeof(e.note), "%s from %s", how, masked);
  logEvent(EV_LOCATION_REQUESTED, e);
}
static void sendStatusReply(int ci) {
  char name[21], text[170], t[12];
  strlcpy(name, smsName(), sizeof(name));
  localTimeStr(t, sizeof(t), nowEpoch(), false);
  Location l = bestLocation();
  char bat[12] = "";
  if (band.up && band.last.battery <= 100) snprintf(bat, sizeof(bat), " bat %u%%", band.last.battery);
  snprintf(text, sizeof(text), "%s status %s: band %s%s; GPS %s; signal %u/31; alert %s.", name, t,
           band.up ? "linked" : "not linked", bat,
           gpsFresh ? (String("fix ") + gpsLoc.sats + " sats").c_str() : l.src ? "no fix, last known kept" : "no fix",
           gsm.csq == 99 ? 0 : gsm.csq, alertNow.active ? (alertNow.acknowledged ? "acknowledged" : "ACTIVE") : "none");
  queueSms(settings.contacts[ci], text, 5);
}
// Texts from saved contacts: WHERE (or LOC / LOCATION) and STATUS get an answer. Anything else, and any
// text from a number that is not a saved contact, gets no reply (no airtime spent).
void onSmsReceived(const char *from, const char *text) {
  char cmd[12] = ""; int n = 0;
  while (*text == ' ') text++;
  for (; *text && *text != ' ' && n < 11; text++) cmd[n++] = toupper((unsigned char)*text);
  cmd[n] = 0;
  int ci = contactIndex(from);
  char masked[24]; maskNumber(masked, sizeof(masked), from);
  Serial.printf("[GSM] SMS from %s: %s%s\n", masked, cmd, ci < 0 ? " (not a saved contact: ignored)" : "");
  if (ci < 0 || !smsCommands) return;               // switched off in the app: no reply, no airtime
  bool where = !strcmp(cmd, "WHERE") || !strcmp(cmd, "LOC") || !strcmp(cmd, "LOCATION");
  bool status = !strcmp(cmd, "STATUS");
  if ((!where && !status) || !replyAllowed(ci)) return;
  if (where) sendWhereReply(ci, "WHERE by SMS"); else sendStatusReply(ci);
}
// A call from a saved contact is rejected and answered with the location by SMS (the caller is not charged).
void onCallFrom(const char *from) {
  int ci = contactIndex(from);
  if (ci < 0 || !callLocate) return;             // other callers, or feature off: the call simply rings out
  gsmHangup();
  if (replyAllowed(ci)) sendWhereReply(ci, "call");
}

void alertTask() {
  if (!alertNow.active) return;
  unsigned long age = millis() - alertNow.startMs;
  // No network for 3 minutes: report the failure honestly (the queued SMS still go out if it returns within 15 min)
  if (alertNow.stage == AS_SMS_SENDING && age > 180000 && alertNow.smsOk == 0 && gsm.state != GSM_REGISTERED) {
    alertNow.stage = AS_SMS_FAILED;
    HubEvent e; e.src = alertNow.trigger; e.ref = alertNow.logSeq; e.delayS = age / 1000;
    snprintf(e.note, sizeof(e.note), "no GSM network (%s)", gsmStateName(gsm.state));
    logEvent(EV_SMS_FAILED, e);
    hubStatusDirty = true;
  }
  if (age > 900000) for (auto &j : smsQ) if (j.used && j.kind == 0) j.used = false;   // give up after 15 min
  // Better location within 10 minutes (e.g. GPS fix after a cell estimate): send one update
  bool hadPrecise = alertNow.locSrcAtSend == LOC_GPS && alertNow.locFreshAtSend;
  if (!hadPrecise && !alertNow.locationFollowUpSent && gpsFresh && alertNow.smsOk && age < 600000) {
    alertNow.locationFollowUpSent = true;
    char text[170];
    buildAlertText(text, sizeof(text), true);
    for (auto &c : settings.contacts) if (c[0]) queueSms(c, text, 1);
  }
}

void acknowledgeAlert(const char *by) {
  if (!alertNow.active || alertNow.acknowledged) return;
  alertNow.acknowledged = true;
  HubEvent e; e.src = alertNow.trigger; e.ref = alertNow.logSeq; e.delayS = (millis() - alertNow.startMs) / 1000;
  snprintf(e.note, sizeof(e.note), "by %s", by);
  logEvent(EV_ACKNOWLEDGED, e);
  if (!alertNow.live) alertNow.active = false;   // event over and acknowledged: return to normal screens
  hubStatusDirty = true;
}

// Owner marks an alert as a false alarm. History keeps both entries; contacts are told if they were alerted.
bool cancelAlert(uint32_t seq, const char *by) {
  bool isCurrent = alertNow.logSeq == seq;
  if (!isCurrent) {                              // older alerts: confirm it is a DANGER entry in the log
    String out; int n = 0;
    readAfter(EV_FILE, EV_OLD, seq - 1, 1, out, n);
    if (!n || out.indexOf("\"DANGER_CONFIRMED\"") < 0) return false;
  }
  HubEvent e; e.ref = seq; e.src = isCurrent ? alertNow.trigger : (uint8_t)TRIG_NONE;
  snprintf(e.note, sizeof(e.note), "false alarm, by %s", by);
  logEvent(EV_CANCELLED, e);
  if (isCurrent) {
    if (settings.smsCancelNotice && alertNow.smsOk) {
      char text[120];
      snprintf(text, sizeof(text), "%s: the earlier SOS alert was marked as a FALSE ALARM by the wearer.", smsName());
      for (auto &c : settings.contacts) if (c[0]) queueSms(c, text, 2);
    }
    for (auto &j : smsQ) if (j.used && j.kind <= 1) j.used = false;   // stop unsent alert SMS
    alertNow.acknowledged = true;
    if (!alertNow.live) alertNow.active = false;
  }
  hubStatusDirty = true;
  cloudKick();
  return true;
}

// ---------------- band packets ----------------
unsigned long lastVoiceLog = 0, lastVibLog = 0;

void processState(const StatePacket &p, int rssi) {
  unsigned long now = millis();
  bool prevVoice = band.last.voice, prevVib = band.last.vibration, prevBtn = band.last.button;
  band.last = p;
  band.packets++;
  band.lastRxMs = now;
  band.rssi = rssi;
  lastBandSeenEpoch = nowEpoch();
  if (!band.up) {
    band.up = true;
    cfgSyncDue = true;
    hubStatusDirty = true;
    logEvent(EV_BAND_CONNECTED, [&] { HubEvent e; e.rssi = rssi; return e; }());
    band.everSeen = true;
  }
  // individual signals (rate limited so a noisy room cannot flood the log)
  if (p.voice && !prevVoice && !p.danger && now - lastVoiceLog > 10000) { lastVoiceLog = now; logEvent(EV_VOICE); }
  if (p.vibration && !prevVib && !p.danger && now - lastVibLog > 10000) { lastVibLog = now; logEvent(EV_VIBRATION); }
  if (p.button && !prevBtn) logEvent(EV_BUTTON, [&] { HubEvent e; e.src = TRIG_BUTTON; e.bandEvent = p.eventId; return e; }());

  // Independent check of the band's decision: danger = (voice && vibration) || button
  bool pathA = p.voice && p.vibration, pathB = p.button;
  bool hubDanger = pathA || pathB;
  if (hubDanger != (bool)p.danger) {
    static unsigned long lastMis = 0;
    if (now - lastMis > 30000) { lastMis = now; logEvent(EV_MISMATCH, [&] { HubEvent e; e.src = p.trigger; snprintf(e.note, sizeof(e.note), "band=%u hub=%u", p.danger, hubDanger); return e; }()); }
  }
  bool danger = hubDanger || p.danger;               // fail safe: either side's danger counts

  if (danger && (!alertNow.active || !alertNow.live || p.eventId != alertNow.bandEventId)) {
    if (!(alertNow.active && p.eventId == alertNow.bandEventId)) startAlert(p);
    else { alertNow.live = true; }
  } else if (danger && p.trigger == TRIG_BOTH && alertNow.trigger != TRIG_BOTH) {
    alertNow.trigger = TRIG_BOTH;
    alertNow.voice |= p.voice; alertNow.vibration |= p.vibration; alertNow.button |= p.button;
    alertNow.acknowledged = false;
    HubEvent e; e.src = TRIG_BOTH; e.ref = alertNow.logSeq; e.bandEvent = p.eventId; e.delayS = (now - alertNow.startMs) / 1000;
    logEvent(EV_BOTH, e);
    hubStatusDirty = true;
  } else if (!danger && alertNow.live) {
    alertNow.live = false;
    HubEvent e; e.src = alertNow.trigger; e.ref = alertNow.logSeq; e.delayS = (now - alertNow.startMs) / 1000;
    logEvent(EV_DANGER_ENDED, e);
    if (alertNow.acknowledged) alertNow.active = false;
    hubStatusDirty = true;
  }
  if (p.cfgVersion != settings.cfgVersion) cfgSyncDue = true;
  else { cfgSyncDue = false; pendingFace = 255; }
  if (p.danger) hubStatusDirty = true;               // confirm alerts immediately
}

void processQueue() {
  while (true) {
    RxItem it;
    portENTER_CRITICAL(&qLock);
    bool empty = qTail == qHead;
    if (!empty) { it = rxq[qTail]; qTail = (qTail + 1) % QSIZE; }
    portEXIT_CRITICAL(&qLock);
    if (empty) return;
    StatePacket p;
    if (memcmp(it.src, BAND_MAC, 6) != 0 || it.len != sizeof(StatePacket)) { band.rejected++; continue; }
    memcpy(&p, it.data, sizeof(p));
    if (!pktValid(p, MSG_STATE)) { band.rejected++; continue; }
    processState(p, it.rssi);
  }
}

void bandWatchdog() {
  if (band.up && millis() - band.lastRxMs > BAND_TIMEOUT_MS) {
    band.up = false;
    band.linkLosses++;
    logEvent(EV_BAND_DISCONNECTED);
    hubStatusDirty = true;
  }
}

// ---------------- Wi-Fi client (internet for cloud + exact time) ----------------
unsigned long staNextTry = 0, staStarted = 0;
bool staTrying = false, staWasUp = false;
uint8_t routerChannel = 0;

void applyWifiSettings() {
  WiFi.disconnect(false, false);
  staTrying = false; staNextTry = millis() + 1000; routerChannel = 0;
  prefs.putUChar("rch", 0);
}

void wifiTask() {
  unsigned long now = millis();
  bool up = WiFi.status() == WL_CONNECTED;
  cloud.wifiUp = up;
  if (up) {
    cloud.wifiRssi = WiFi.RSSI();
    if (!staWasUp) {
      staWasUp = true; staTrying = false;
      strlcpy(cloud.wifiIp, WiFi.localIP().toString().c_str(), sizeof(cloud.wifiIp));
      routerChannel = WiFi.channel();
      prefs.putUChar("rch", routerChannel);
      configTime(0, 0, "pool.ntp.org", "time.google.com");
      logEvent(EV_WIFI_CONNECTED, [] { HubEvent e; snprintf(e.note, sizeof(e.note), "%s ch%d", cloud.wifiIp, (int)WiFi.channel()); return e; }());
      cloudKick();
    }
    return;
  }
  if (staWasUp) { staWasUp = false; cloud.wifiIp[0] = 0; logEvent(EV_WIFI_LOST); staNextTry = now + 5000; }
  if (!settings.wifiSsid[0]) return;
  if (staTrying && now - staStarted > 15000) {        // give up this attempt: stop channel scanning
    WiFi.disconnect(false, false);
    staTrying = false;
    staNextTry = now + 60000;
  }
  // Never search for Wi-Fi during an alert: scanning moves the radio away from the band's channel
  if (!staTrying && now >= staNextTry && !alertNow.active) {
    staTrying = true;
    staStarted = now;
    if (routerChannel) WiFi.begin(settings.wifiSsid, settings.wifiPass, routerChannel);
    else WiFi.begin(settings.wifiSsid, settings.wifiPass);
  }
}

// ---------------- why the last restart happened ----------------
// Shown on the LCD at start-up, logged in SYSTEM_START and sent to the app (Devices page).
//   POWER ON   = switched on, or the EN/RST button, or the supply fell away completely
//   BROWNOUT   = the 3.3 V supply dipped (usually the A9 transmitting on a weak 5 V rail)
//   CRASH      = a software fault; the Serial Monitor shows "Guru Meditation" and a backtrace
//   WATCHDOG   = the program stopped for 15 s
esp_reset_reason_t resetReason = ESP_RST_UNKNOWN;
uint32_t brownoutCount = 0, crashCount = 0;
const char *resetName(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return "POWER ON";
    case ESP_RST_EXT: return "RESET PIN";
    case ESP_RST_SW: return "SOFTWARE RESTART";
    case ESP_RST_PANIC: return "CRASH";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "WATCHDOG";
    case ESP_RST_DEEPSLEEP: return "WAKE";
    case ESP_RST_BROWNOUT: return "BROWNOUT";
    default: return "UNKNOWN";
  }
}
void noteResetReason() {
  resetReason = esp_reset_reason();
  brownoutCount = prefs.getUInt("brownouts", 0);
  crashCount = prefs.getUInt("crashes", 0);
  if (resetReason == ESP_RST_BROWNOUT) prefs.putUInt("brownouts", ++brownoutCount);
  if (resetReason == ESP_RST_PANIC || resetReason == ESP_RST_INT_WDT || resetReason == ESP_RST_TASK_WDT || resetReason == ESP_RST_WDT)
    prefs.putUInt("crashes", ++crashCount);
  Serial.printf("[RESET] last restart: %s  (brownouts so far %lu, crashes %lu)\n", resetName(resetReason),
                (unsigned long)brownoutCount, (unsigned long)crashCount);
  if (resetReason == ESP_RST_BROWNOUT)
    Serial.println("[RESET] BROWNOUT: the supply dipped. See README 'Restarts when an SMS is sent'.");
}

// The band's battery is estimated from its on-time (about 30 min per charge). Log once when it warns.
void bandBatteryTask() {
  static bool logged = false;
  if (!band.up || band.last.battery > 100) return;
  if (band.last.battery >= 90) logged = false;               // band was recharged (cold start)
  if (band.last.battery <= 17 && !logged) {
    logged = true;
    HubEvent e; snprintf(e.note, sizeof(e.note), "band about %u%% left: recharge", band.last.battery);
    logEvent(EV_LOW_BATTERY, e);
  }
}

// ---------------- battery sense (2S pack, divider 3:1 on GPIO34) ----------------
const int PIN_UNIT_BAT = 34;                  // ADC1 (works with Wi-Fi on); input only
const float BAT_DIVIDER = 3.0f;               // 20k (two 10k) on top, 10k to GND
uint8_t unitBatteryPct = 255;                 // 255 = divider not fitted
uint16_t unitBatteryMv = 0;
void unitBatteryTask() {
  static unsigned long last = 0;
  static bool lowLogged = false;
  if (last && millis() - last < 10000) return;
  last = millis();
  uint32_t mv = 0;
  for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(PIN_UNIT_BAT);
  mv = (uint32_t)(mv / 16 * BAT_DIVIDER);
  if (mv < 3000) { unitBatteryPct = 255; unitBatteryMv = 0; return; }   // nothing on the pin: not fitted
  unitBatteryMv = mv;
  // 2S Li-ion: 6.6 V (3.3 V per cell) = 0 %, 8.3 V = 100 %, straight line (a guide, not a fuel gauge)
  unitBatteryPct = (uint8_t)constrain(((int)mv - 6600) * 100 / 1700, 0, 100);
  if (unitBatteryPct <= 15 && !lowLogged) {
    lowLogged = true;
    HubEvent e; snprintf(e.note, sizeof(e.note), "secondary unit %u.%u V", mv / 1000, (mv % 1000) / 100);
    logEvent(EV_LOW_BATTERY, e);
  }
  if (unitBatteryPct >= 25) lowLogged = false;
}

// ---------------- secondary unit button + LCD ----------------
uint8_t lcdPage = PG_HOME;
unsigned long pageAt = 0, manualUntil = 0, bootUntil = 0;
const uint16_t PAGE_MS[PG_COUNT] = {8000, 4000, 4000, 4000, 4000, 4000, 4000};

void hubButtonTask() {
  static int stable = HIGH, lastRaw = HIGH;
  static unsigned long changed = 0, pressed = 0;
  static bool longDone = false;
  unsigned long now = millis();
  int raw = digitalRead(PIN_HUB_BUTTON);
  if (raw != lastRaw) { lastRaw = raw; changed = now; }
  if (now - changed >= 30 && raw != stable) {
    stable = raw;
    if (stable == LOW) { pressed = now; longDone = false; }
    else if (!longDone && !alertNow.active) { lcdPage = (lcdPage + 1) % PG_COUNT; pageAt = now; manualUntil = now + 30000; }
  }
  if (stable == LOW && !longDone && now - pressed > 2000) { longDone = true; acknowledgeAlert("secondary unit button"); }
}

void lcdTask() {
  static unsigned long last = 0;
  unsigned long now = millis();
  if (!lcdOk || now - last < 250) return;
  last = now;
  if (now < bootUntil) {
    char g = gpsWired() ? (gpsFresh ? TICK : '.') : CROSS;
    char s = gsm.state == GSM_REGISTERED ? TICK : gsm.state == GSM_ERROR || gsm.state == GSM_NO_SIM ? CROSS : '.';
    char b = band.up ? TICK : '.';
    lcdRow(0, " SECONDARY UNIT");
    lcdRow(1, "GPS%c GSM%c BAND%c", g, s, b);
  } else if (alertNow.active) {
    drawLcdAlert();
    lcdSetBacklight(alertNow.acknowledged || (now / 500) % 2);   // blink until someone acknowledges
  } else {
    lcdSetBacklight(true);
    if (now > manualUntil && now - pageAt > PAGE_MS[lcdPage]) { lcdPage = (lcdPage + 1) % PG_COUNT; pageAt = now; }
    drawLcdPage(lcdPage);
    if (now < lcdBannerUntil) lcdRow(1, "%s", lcdBannerText);   // e.g. "LEFT UI CAMPUS" for a few seconds
  }
  lcdFlush();
}

// ---------------- setup / loop ----------------
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.printf("\n=== %s | SECONDARY UNIT | fw %s ===\n", PRODUCT_NAME, FW_VERSION);
  setenv("TZ", "UTC0", 1);                            // system clock runs in UTC; local time is computed
  tzset();
  pinMode(PIN_HUB_BUTTON, INPUT_PULLUP);

  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char tag[24];
  snprintf(tag, sizeof(tag), "SSD-%02X%02X", mac[4], mac[5]);
  deviceTag = tag;
  snprintf(tag, sizeof(tag), "SmartSafety-%02X%02X", mac[4], mac[5]);
  apSsid = tag;

  prefs.begin("ssd-hub", false);
  noteResetReason();
  loadSettings();
  routerChannel = prefs.getUChar("rch", 0);
  storageBegin();
  loadExtraSettings();
  loadSavedFix();
  placesLoad();
  analogSetPinAttenuation(PIN_UNIT_BAT, ADC_11db);
  uint32_t purged = purgeZeroTrack();                // remove 0,0 points left by the old GPS read-order bug
  if (purged) Serial.printf("[LOG] removed %lu invalid 0,0 location points\n", (unsigned long)purged);

  Wire.begin(21, 22);
  Wire.setClock(100000);
  if (lcdBegin()) {
    lcdBootSequence();                             // university, department, project title, unit + wearer
    if (resetReason != ESP_RST_POWERON && resetReason != ESP_RST_SW) {   // unexpected restart: say why, for 4 s
      lcdBootRow("LAST RESTART:", resetName(resetReason));
      delay(4000);
    }
  }
  bootUntil = millis() + 7000;

  gpsBegin();
  gsmBegin();

  WiFi.mode(WIFI_AP_STA);
  WiFi.setAutoReconnect(false);                      // reconnection is managed by wifiTask()
  webBegin();
  // 15 dBm instead of the 19.5 dBm default: plenty for a phone and the band within about 30 m, and
  // a lower transmit current peak on the 5 V rail that the A9 also draws its 2 A bursts from.
  WiFi.setTxPower(WIFI_POWER_15dBm);
  esp_now_init();
  esp_now_register_recv_cb(onRecv);
  esp_now_register_send_cb(onSent);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, BAND_MAC, 6);
  peer.channel = 0;                                  // follow the radio's current channel
  peer.ifidx = WIFI_IF_STA;
  esp_now_add_peer(&peer);
  sntp_set_time_sync_notification_cb([](struct timeval *) { clockSource = "NTP"; });

  cloudBegin();
  logEvent(EV_SYSTEM_START, [] { HubEvent e; snprintf(e.note, sizeof(e.note), "fw %s, %s, after %s", FW_VERSION, fsOk ? "log ok" : "LOG ERROR", resetName(resetReason)); return e; }());
  if (purged) { HubEvent e; snprintf(e.note, sizeof(e.note), "removed %lu 0,0 points", (unsigned long)purged); logEvent(EV_SETTINGS, e); }

  // Watchdog: if the main loop ever hangs for 15 s, the secondary unit restarts instead of staying silent
  esp_task_wdt_config_t wdt = {.timeout_ms = 15000, .idle_core_mask = 0, .trigger_panic = true};
  if (esp_task_wdt_reconfigure(&wdt) != ESP_OK) esp_task_wdt_init(&wdt);
  esp_task_wdt_add(nullptr);
  Serial.printf("Hotspot %s  ->  http://192.168.4.1   (device %s)\n", apSsid.c_str(), deviceTag.c_str());
}

void loop() {
  esp_task_wdt_reset();
  unsigned long now = millis();
  processQueue();               // 1. band packets and alert decisions first
  bandWatchdog();
  alertTask();
  static unsigned long lastStatus = 0;
  if (hubStatusDirty || now - lastStatus >= 1000) { hubStatusDirty = false; lastStatus = now; sendHubStatus(); }
  static unsigned long lastCfg = 0;
  if (cfgSyncDue && band.up && now - lastCfg > 1000) { lastCfg = now; sendConfig(); }
  gpsTask();                    // 2. sensors and modem (all non-blocking)
  gsmTask();
  unitBatteryTask();
  bandBatteryTask();
  char banner[17] = "";
  if (zonesTask(banner, sizeof(banner))) { hubStatusDirty = true; if (banner[0]) lcdBanner(banner, 6000); }
  static unsigned long lastCellLogged = 0;
  if (cellLoc.src && cellLoc.atMs != lastCellLogged) { lastCellLogged = cellLoc.atMs; logTrack(cellLoc); hubStatusDirty = true; }
  wifiTask();                   // 3. connectivity and user interface
  server.handleClient();
  hubButtonTask();
  lcdTask();
}
