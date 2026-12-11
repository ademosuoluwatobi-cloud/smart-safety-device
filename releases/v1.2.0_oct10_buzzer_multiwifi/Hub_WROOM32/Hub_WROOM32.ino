/*
  ============================================================================
  SMART SAFETY DEVICE  |  HUB (portable unit)  |  ESP32-WROOM-32     fw 1.2.0
  ============================================================================
  ARDUINO MENU: "ESP32 Dev Module", Partition Scheme: "No OTA (2MB APP/2MB SPIFFS)"
  LIBRARIES:    TinyGPSPlus (Mikal Hart). Everything else is built in.

  WIRING                                      WROOM GPIO
    GPS (AT6558 / "NEO-6M")  TX -> 16, RX <- 17         rated breakout supply, GND
    A9 GSM   UTX -> 26,  URX <- 27 via matched UART level conversion; dedicated rated supply, GND common
    I2C LCD  SDA -> 21,  SCL -> 22                        VCC 5V (see README), GND
    Buzzer   S/IO -> 25 (module) or via NPN transistor (bare buzzer)   VCC per module, GND
    Button   on-board BOOT (GPIO0): short = next LCD page (during an alert: silence the siren),
             hold 2 s = acknowledge alert

  WHAT IT DOES
    - Receives the band's state over ESP-NOW, decides and logs every event to flash.
    - On a danger alert: confirms it to the band, sends SMS with location to up to 3
      contacts via the A9, follows up with a better location if one appears.
    - Location: external GPS (precise) > A9 cell-tower lookup (approximate) > last known.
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
#include <Wire.h>
#include "Protocol.h"
#include "HubState.h"
#include "Storage.h"
#include "Cities.h"
#include "Gps.h"
#include "Gsm.h"
#include "Buzzer.h"
#include "Lcd.h"
#include "Cloud.h"
#include "WebApi.h"

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "Wrong board. The HUB firmware is for the ESP32-WROOM-32 (ESP32 Dev Module)."
#endif

const int PIN_HUB_BUTTON = 0;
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
  strlcpy(h.city, l.src ? nearestTown(l.lat, l.lon) : "", sizeof(h.city));
  h.gsmState = gsm.state; h.gsmBars = gsm.state == GSM_REGISTERED ? gsm.bars : 0;
  h.alertStage = alertNow.active ? alertNow.stage : (uint8_t)AS_NONE;
  h.smsOk = alertNow.smsOk; h.smsTotal = alertNow.smsTotal;
  h.ackEventId = alertNow.bandEventId;
  h.ackSession = alertNow.bandSession;
  h.ackTrigger = alertNow.trigger;
  h.cloudState = cloud.state;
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

// SMS body, <= 160 GSM characters. Precise and approximate locations are worded differently.
void buildAlertText(char *out, size_t n, bool followUp) {
  char name[17];
  strlcpy(name, settings.deviceName, sizeof(name));
  for (int i = strlen(name) - 1; i >= 0 && name[i] == ' '; i--) name[i] = 0;   // no trailing space after shortening
  char when[40] = "";
  if (alertNow.epoch) {
    time_t t = (time_t)alertNow.epoch + settings.tzMin * 60;
    struct tm m; gmtime_r(&t, &m);
    snprintf(when, sizeof(when), " %d:%02d%s %02d/%02d", m.tm_hour % 12 == 0 ? 12 : m.tm_hour % 12, m.tm_min, m.tm_hour < 12 ? "AM" : "PM", m.tm_mday, m.tm_mon + 1);
  }
  Location l = bestLocation();
  char loc[110];
  char town[16] = "";
  if (l.src) {                                   // "ABUJA" -> "Abuja" for a friendlier SMS
    strlcpy(town, nearestTown(l.lat, l.lon), sizeof(town));
    for (int i = 1; town[i]; i++) if (town[i - 1] != ' ' && town[i - 1] != '-') town[i] = tolower(town[i]);
  }
  if (!l.src) snprintf(loc, sizeof(loc), "Location unavailable.");
  else if (l.src == LOC_GPS && l.fresh) snprintf(loc, sizeof(loc), "GPS est %um maps.google.com/?q=%.5f,%.5f%s%s", l.accM, l.lat, l.lon, town[0] ? " near " : "", town);
  else if (l.src == LOC_GPS) snprintf(loc, sizeof(loc), "Last GPS %umin ago maps.google.com/?q=%.5f,%.5f", locAgeMin(l), l.lat, l.lon);
  else snprintf(loc, sizeof(loc), "APPROX (cell tower) maps.google.com/?q=%.4f,%.4f", l.lat, l.lon);
  if (followUp) snprintf(out, n, "%s update: better location. %s", name, loc);
  else snprintf(out, n, "SOS %s: danger confirmed (%s)%s. %s", name, triggerWords(alertNow.trigger), when, loc);
  if (n) out[min<size_t>(160, n - 1)] = 0;
}

void startAlert(const StatePacket &p) {
  alertNow = Alert();
  alertNow.active = alertNow.live = true;
  alertNow.bandEventId = p.eventId;
  alertNow.bandSession = p.session;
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
  if (!gpsFresh) gsmRequestCellLocation();

  alertNow.locSrcAtSend = l.src; alertNow.locFreshAtSend = l.fresh;
  if (!settings.smsEnabled || !contactCount()) { alertNow.stage = AS_SMS_OFF; }
  else {
    char text[170];
    buildAlertText(text, sizeof(text), false);
    alertNow.smsTotal = contactCount();
    alertNow.stage = AS_SMS_SENDING;
    for (auto &c : settings.contacts) if (c[0] && !queueSms(c, text, 0)) {
      SmsJob failed = {}; failed.kind = 0; failed.ref = alertNow.logSeq;
      failed.trigger = alertNow.trigger; failed.created = alertNow.startMs;
      strlcpy(failed.number, c, sizeof(failed.number));
      smsResult(failed, false, "queue full");
    }
  }
  buzzerPlay(extra.buzzerMode == BUZ_SIREN ? BZ_SIREN : BZ_ALERT);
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
  e.src = job.trigger;
  e.ref = job.ref;
  e.delayS = (millis() - job.created) / 1000;
  bool unknown = !ok && strncmp(err, "UNKNOWN", 7) == 0;
  const char *what = job.kind == 0 ? "alert" : job.kind == 1 ? "location update" : job.kind == 2 ? "cancel notice" : "test";
  char note[96];
  snprintf(note, sizeof(note), "%s %s %s", ok ? what : err, masked, ok ? "" : what);
  strlcpy(e.note, note, sizeof(e.note));   // notes are short by design
  if (job.kind == 3) { e.ref = 0; e.src = TRIG_NONE; e.delayS = -1; buzzerPlay(ok ? BZ_SMS_SENT : BZ_SMS_FAILED); }
  if (job.kind == 0 && job.ref == alertNow.logSeq) {
    alertNow.smsDone++;
    if (ok) alertNow.smsOk++;
    if (unknown) alertNow.smsUnknown++;
    e.smsOk = alertNow.smsOk; e.smsTotal = alertNow.smsTotal;
    if (alertNow.smsDone >= alertNow.smsTotal) {
      alertNow.stage = alertNow.smsUnknown ? AS_SMS_UNKNOWN : alertNow.smsOk ? AS_SMS_SENT : AS_SMS_FAILED;
      buzzerPlay(alertNow.stage == AS_SMS_SENT ? BZ_SMS_SENT : BZ_SMS_FAILED);   // a running siren has priority
    } else if (ok) alertNow.stage = AS_SMS_SENT;
    hubStatusDirty = true;
  }
  logEvent(unknown ? EV_SMS_UNKNOWN : job.kind == 1 && ok ? EV_LOCATION_SMS : ok ? EV_SMS_SENT : EV_SMS_FAILED, e);
  if (!ok) strlcpy(gsm.lastError, err, sizeof(gsm.lastError));
}

void alertTask() {
  if (!alertNow.active || alertNow.cancelled) return;
  unsigned long age = millis() - alertNow.startMs;
  // No network for 3 minutes: report the failure honestly (the queued SMS still go out if it returns within 15 min)
  if (alertNow.stage == AS_SMS_SENDING && age > 180000 && alertNow.smsOk == 0 && gsm.state != GSM_REGISTERED) {
    alertNow.stage = AS_SMS_FAILED;
    HubEvent e; e.src = alertNow.trigger; e.ref = alertNow.logSeq; e.delayS = age / 1000;
    snprintf(e.note, sizeof(e.note), "no GSM network (%s)", gsmStateName(gsm.state));
    logEvent(EV_SMS_FAILED, e);
    buzzerPlay(BZ_SMS_FAILED);
    hubStatusDirty = true;
  }
  // Each queued job expires independently in gsmTask(); an in-flight job is never overwritten.
  // Better location within 10 minutes (e.g. GPS fix after a cell estimate): send one update
  bool hadPrecise = alertNow.locSrcAtSend == LOC_GPS && alertNow.locFreshAtSend;
  if (!hadPrecise && !alertNow.locationFollowUpSent && gpsFresh && alertNow.smsOk && age < 600000) {
    alertNow.locationFollowUpSent = true;
    char text[170];
    buildAlertText(text, sizeof(text), true);
    for (auto &c : settings.contacts) if (c[0] && !queueSms(c, text, 1)) {
      SmsJob failed = {}; failed.kind = 1; failed.ref = alertNow.logSeq;
      failed.trigger = alertNow.trigger; failed.created = alertNow.startMs;
      strlcpy(failed.number, c, sizeof(failed.number));
      smsResult(failed, false, "location queue full");
    }
  }
}

void acknowledgeAlert(const char *by) {
  if (!alertNow.active || alertNow.acknowledged) return;
  alertNow.acknowledged = true;
  HubEvent e; e.src = alertNow.trigger; e.ref = alertNow.logSeq; e.delayS = (millis() - alertNow.startMs) / 1000;
  snprintf(e.note, sizeof(e.note), "by %s", by);
  logEvent(EV_ACKNOWLEDGED, e);
  if (buzzerSirenOn()) buzzerStop();
  buzzerPlay(BZ_ACK);
  if (!alertNow.live) alertNow.active = false;   // event over and acknowledged: return to normal screens
  hubStatusDirty = true;
}

// Owner marks an alert as a false alarm. History keeps both entries; contacts are told if they were alerted.
bool cancelAlert(uint32_t seq, const char *by) {
  bool isCurrent = alertNow.logSeq == seq;
  if (!isCurrent) {                              // older alerts: confirm it is a DANGER entry in the log
    String out; int n = 0;
    readAfter(EV_FILE, EV_OLD, seq - 1, 1, out, n);
    if (!n || !out.startsWith(String("{\"seq\":") + seq + ",") || out.indexOf("\"DANGER_CONFIRMED\"") < 0) return false;
  }
  HubEvent e; e.ref = seq; e.src = isCurrent ? alertNow.trigger : (uint8_t)TRIG_NONE;
  snprintf(e.note, sizeof(e.note), "false alarm, by %s", by);
  logEvent(EV_CANCELLED, e);
  if (isCurrent) {
    alertNow.cancelled = true;
    cancelQueuedSms(seq);
    if (buzzerSirenOn()) buzzerStop();
    buzzerPlay(BZ_CANCELLED);
    if (settings.smsCancelNotice && (alertNow.smsOk || alertNow.smsUnknown)) {
      char text[120];
      snprintf(text, sizeof(text), "%s: the earlier SOS alert was marked as a FALSE ALARM by the owner.", settings.deviceName);
      for (auto &c : settings.contacts) if (c[0] && !queueSms(c, text, 2)) {
        SmsJob failed = {}; failed.kind = 2; failed.ref = seq;
        failed.trigger = alertNow.trigger; failed.created = alertNow.startMs;
        strlcpy(failed.number, c, sizeof(failed.number));
        smsResult(failed, false, "cancel queue full");
      }
    }
    // A submitted SMS cannot be recalled; gsmTask retains its slot until the final reply.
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
  // Ignore duplicate/out-of-order packets from the current boot.
  if (band.everSeen && p.session == band.last.session &&
      (int32_t)(p.counter - band.last.counter) <= 0) { band.rejected++; return; }
  bool prevVoice = band.last.voice, prevVib = band.last.vibration, prevBtn = band.last.button;
  band.last = p;
  band.packets++;
  band.lastRxMs = now;
  band.rssi = rssi;
  lastBandSeenEpoch = nowEpoch();
  if (!band.up) {
    if (band.everSeen && !alertNow.active) buzzerPlay(BZ_BAND_BACK);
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

  if (danger && (!alertNow.active || !alertNow.live || p.eventId != alertNow.bandEventId || p.session != alertNow.bandSession)) {
    if (!(p.eventId == alertNow.bandEventId && p.session == alertNow.bandSession)) startAlert(p);
    else { alertNow.live = true; }
  } else if (danger && p.trigger == TRIG_BOTH && alertNow.trigger != TRIG_BOTH) {
    alertNow.trigger = TRIG_BOTH;
    alertNow.voice |= p.voice; alertNow.vibration |= p.vibration; alertNow.button |= p.button;
    alertNow.acknowledged = false;
    HubEvent e; e.src = TRIG_BOTH; e.ref = alertNow.logSeq; e.bandEvent = p.eventId; e.delayS = (now - alertNow.startMs) / 1000;
    logEvent(EV_BOTH, e);
    if (extra.buzzerMode == BUZ_SIREN && !buz.muted) buzzerPlay(BZ_SIREN); else buzzerPlay(BZ_ALERT);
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
    if (extra.beepBandLost && !alertNow.active) buzzerPlay(BZ_BAND_LOST);
    hubStatusDirty = true;
  }
}

// ---------------- Wi-Fi client (internet for cloud + exact time) ----------------
// Up to 3 saved networks (e.g. home, office, the owner's phone hotspot), tried in turn.
// A phone hotspot gives the hub internet anywhere the phone has mobile data, and the phone
// can still open the app at the hub's address on that hotspot (shown on the LCD).
unsigned long staNextTry = 0, staStarted = 0;
bool staTrying = false, staWasUp = false;
int8_t staSlot = -1;                              // network being tried / in use
uint8_t routerChannel[3] = {0, 0, 0};             // remembered per network: faster joins, no full scan

static const char *RCH_KEY[3] = {"rch", "rch2", "rch3"};

void applyWifiSettings() {
  WiFi.disconnect(false, false);
  staTrying = false; staNextTry = millis() + 1000; staSlot = -1;
  for (int i = 0; i < 3; i++) { routerChannel[i] = 0; prefs.putUChar(RCH_KEY[i], 0); }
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
      if (staSlot >= 0) { routerChannel[staSlot] = WiFi.channel(); prefs.putUChar(RCH_KEY[staSlot], routerChannel[staSlot]); }
      configTime(0, 0, "pool.ntp.org", "time.google.com");
      logEvent(EV_WIFI_CONNECTED, [] { HubEvent e; char t[80]; snprintf(t, sizeof(t), "%.20s %s ch%d", WiFi.SSID().c_str(), cloud.wifiIp, (int)WiFi.channel());
                                strlcpy(e.note, t, sizeof(e.note)); return e; }());
      cloudKick();
    }
    return;
  }
  if (staWasUp) { staWasUp = false; cloud.wifiIp[0] = 0; logEvent(EV_WIFI_LOST); staNextTry = now + 5000; }
  uint8_t n = wifiCount();
  if (!n) return;
  if (staTrying && (alertNow.active || now - staStarted > 15000)) {        // give up this attempt: stop channel scanning
    WiFi.disconnect(false, false);
    staTrying = false;
    // a remembered channel can go stale (phone hotspots pick a new one): scan fully next time
    if (staSlot >= 0 && routerChannel[staSlot]) { routerChannel[staSlot] = 0; prefs.putUChar(RCH_KEY[staSlot], 0); }
    // try the next saved network soon; after a full round with no luck, wait a minute
    bool lastOfRound = true;
    for (int i = staSlot + 1; i < 3; i++) if (wifiSsidAt(i)[0]) lastOfRound = false;
    staNextTry = now + (lastOfRound ? 60000 : 2000);
  }
  // Never search for Wi-Fi during an alert: scanning moves the radio away from the band's channel
  if (!staTrying && now >= staNextTry && !alertNow.active) {
    for (int k = 1; k <= 3; k++) {                                         // next saved network after the last one tried
      int i = (staSlot + k + 3) % 3;
      if (wifiSsidAt(i)[0]) { staSlot = i; break; }
    }
    staTrying = true;
    staStarted = now;
    if (routerChannel[staSlot]) WiFi.begin(wifiSsidAt(staSlot), wifiPassAt(staSlot), routerChannel[staSlot]);
    else WiFi.begin(wifiSsidAt(staSlot), wifiPassAt(staSlot));
  }
}

// ---------------- hub button + LCD ----------------
uint8_t lcdPage = PG_HOME;
unsigned long pageAt = 0, manualUntil = 0, bootUntil = 0;
const uint16_t PAGE_MS[PG_COUNT] = {8000, 4000, 4000, 4000, 4000, 4000};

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
    else if (!longDone && alertNow.active) {                    // short press in an alert: silence the siren
      if (buzzerMute()) { HubEvent e; e.src = alertNow.trigger; e.ref = alertNow.logSeq; e.delayS = (now - alertNow.startMs) / 1000;
                          strlcpy(e.note, "hub button", sizeof(e.note)); logEvent(EV_SIREN_MUTED, e); }
    }
    else if (!longDone) { lcdPage = (lcdPage + 1) % PG_COUNT; pageAt = now; manualUntil = now + 30000; }
  }
  if (stable == LOW && !longDone && now - pressed > 2000) { longDone = true; acknowledgeAlert("hub button"); }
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
    lcdRow(0, "SMART SAFETY HUB");
    lcdRow(1, "GPS%c GSM%c BAND%c", g, s, b);
  } else if (alertNow.active) {
    drawLcdAlert();
    lcdSetBacklight(alertNow.acknowledged || (now / 500) % 2);   // blink until someone acknowledges
  } else {
    lcdSetBacklight(true);
    if (now > manualUntil && now - pageAt > PAGE_MS[lcdPage]) { lcdPage = (lcdPage + 1) % PG_COUNT; pageAt = now; }
    drawLcdPage(lcdPage);
  }
  lcdFlush();
}

// ---------------- setup / loop ----------------
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.printf("\n=== %s | HUB | fw %s ===\n", PRODUCT_NAME, FW_VERSION);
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
  loadSettings();
  for (int i = 0; i < 3; i++) routerChannel[i] = prefs.getUChar(RCH_KEY[i], 0);
  storageBegin();

  Wire.begin(21, 22);
  Wire.setClock(100000);
  if (lcdBegin()) { lcdBootRow("SMART SAFETY HUB", "  fw " FW_VERSION); delay(900); }
  bootUntil = millis() + 7000;

  buzzerBegin();
  gpsBegin();
  gsmBegin();

  WiFi.mode(WIFI_AP_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(false);                      // reconnection is managed by wifiTask()
  webBegin();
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
  buzzerPlay(fsOk ? BZ_BOOT : BZ_FAULT);
  logEvent(EV_SYSTEM_START, [] { HubEvent e; snprintf(e.note, sizeof(e.note), "fw %s, %s", FW_VERSION, fsOk ? "log ok" : "LOG ERROR"); return e; }());

  // Watchdog: if the main loop ever hangs for 15 s, the hub restarts instead of staying silent
  esp_task_wdt_config_t wdt = {.timeout_ms = 15000, .idle_core_mask = 0, .trigger_panic = true};
  if (esp_task_wdt_reconfigure(&wdt) != ESP_OK) esp_task_wdt_init(&wdt);
  esp_task_wdt_add(nullptr);
  Serial.printf("Hotspot %s  ->  http://192.168.4.1   (device %s)\n", apSsid.c_str(), deviceTag.c_str());
}

void loop() {
  esp_task_wdt_reset();
  unsigned long now = millis();
  gpsTask();
  processQueue();               // 1. band packets and alert decisions first
  bandWatchdog();
  alertTask();
  static unsigned long lastStatus = 0;
  if (hubStatusDirty || now - lastStatus >= 1000) { hubStatusDirty = false; lastStatus = now; sendHubStatus(); }
  static unsigned long lastCfg = 0;
  if (cfgSyncDue && band.up && now - lastCfg > 1000) { lastCfg = now; sendConfig(); }
  // 2. modem (non-blocking)
  gsmTask();
  static uint8_t lastGsm = 255;                 // one low tone when the modem or SIM needs attention
  if (gsm.state != lastGsm) {
    static unsigned long lastFault = 0;          // modem retries can repeat the error: beep at most every 10 min
    if ((gsm.state == GSM_ERROR || gsm.state == GSM_NO_SIM) && lastGsm != 255 && (!lastFault || now - lastFault > 600000)) {
      lastFault = now; buzzerPlay(BZ_FAULT);
    }
    lastGsm = gsm.state;
  }
  buzzerTask();
  static unsigned long lastCellLogged = 0;
  if (cellLoc.src && cellLoc.atMs != lastCellLogged) { lastCellLogged = cellLoc.atMs; logTrack(cellLoc); hubStatusDirty = true; }
  wifiTask();                   // 3. connectivity and user interface
  server.handleClient();
  hubButtonTask();
  lcdTask();
}
