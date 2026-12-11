#pragma once
// Secondary unit hotspot + web server: serves the PWA (compiled into the firmware) and the JSON API.
// Secrets (Wi-Fi password, Telegram bot token, hotspot password) can be written but are never sent back.
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include "HubState.h"
#include "Storage.h"
#include "Gsm.h"
#include "Gps.h"
#include "Cities.h"
#include "Places.h"
#include "Telegram.h"
#include "WebAssets.h"

WebServer server(80);
void acknowledgeAlert(const char *by);           // Secondary_Unit_WROOM32.ino
bool cancelAlert(uint32_t seq, const char *by);   // Secondary_Unit_WROOM32.ino
void requestConfigSync(bool faceChanged);        // Secondary_Unit_WROOM32.ino
void applyWifiSettings();                        // Secondary_Unit_WROOM32.ino
uint8_t systemStatusCode();                      // Secondary_Unit_WROOM32.ino
extern esp_reset_reason_t resetReason;           // Secondary_Unit_WROOM32.ino
extern uint32_t brownoutCount, crashCount;
const char *resetName(esp_reset_reason_t r);
extern bool hubStatusDirty;
extern uint32_t lastBandSeenEpoch;

static String q(const char *s) { return "\"" + jsonEsc(s) + "\""; }
static const char *tf(bool b) { return b ? "true" : "false"; }
static void sendJson(const String &body, int code = 200) {
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", body);
}
static const char *SYS_NAMES[] = {"SAFE", "WAITING", "DANGER", "NO_BAND"};

void apiState() {
  unsigned long now = millis();
  Location l = bestLocation();
  const StatePacket &p = band.last;
  String j;
  j.reserve(1800);
  j = "{\"device\":{\"name\":" + q(settings.deviceName) + ",\"owner\":" + q(ownerName) +
      ",\"tag\":" + q(deviceTag.c_str()) + ",\"firmware\":\"" FW_VERSION "\"" +
      ",\"uptimeMs\":" + String(now) + ",\"freeHeap\":" + String(ESP.getFreeHeap()) + ",\"storageBytes\":" + String(logBytes()) +
      ",\"reset\":" + q(resetName(resetReason)) + ",\"brownouts\":" + String(brownoutCount) + ",\"crashes\":" + String(crashCount) +
      ",\"firstEventSeq\":" + String(evFirstSeq) + ",\"badLines\":" + String(badLines) + "}";
  j += ",\"clock\":{\"epoch\":" + String(nowEpoch()) + ",\"source\":" + q(clockSource) + ",\"tzMin\":" + String(settings.tzMin) + "}";
  j += ",\"system\":" + q(SYS_NAMES[systemStatusCode()]);
  j += ",\"band\":{\"linked\":" + String(tf(band.up)) + ",\"everSeen\":" + tf(band.everSeen) +
       ",\"lastSeenAgoMs\":" + String(band.everSeen ? (long)(now - band.lastRxMs) : -1L) + ",\"lastSeenEpoch\":" + String(lastBandSeenEpoch) +
       ",\"rssi\":" + String(band.up ? band.rssi : 0) + ",\"state\":" + q(band.everSeen ? bandStateName(p.state) : "UNKNOWN") +
       ",\"micOk\":" + tf(p.sensorsOk & 1) + ",\"vibrationOk\":" + tf(p.sensorsOk & 2) + ",\"buttonOk\":" + tf(p.sensorsOk & 4) +
       ",\"displayOk\":" + tf(p.sensorsOk & 8) + ",\"face\":" + String(p.face) + ",\"micDb\":" + String(p.micDb10 / 10.0, 1) +
       ",\"packets\":" + String(band.packets) + ",\"linkLosses\":" + String(band.linkLosses) +
       ",\"settingsSynced\":" + tf(p.cfgVersion == settings.cfgVersion) + "}";
  j += ",\"sensors\":{\"voice\":" + String(tf(band.up && p.voice)) + ",\"vibration\":" + tf(band.up && p.vibration) +
       ",\"button\":" + tf(band.up && p.button) + "}";
  j += ",\"alert\":{\"active\":" + String(tf(alertNow.active)) + ",\"live\":" + tf(alertNow.live) + ",\"acknowledged\":" + tf(alertNow.acknowledged) +
       ",\"eventId\":" + String(alertNow.bandEventId) + ",\"seq\":" + String(alertNow.logSeq) + ",\"uid\":" +
       q((deviceTag + "-" + String(alertNow.logSeq)).c_str()) + ",\"trigger\":" + q(triggerName(alertNow.trigger)) +
       ",\"voice\":" + tf(alertNow.voice) + ",\"vibration\":" + tf(alertNow.vibration) + ",\"button\":" + tf(alertNow.button) +
       ",\"epoch\":" + String(alertNow.epoch) + ",\"agoMs\":" + String(alertNow.active ? (long)(now - alertNow.startMs) : -1L) +
       ",\"stage\":" + q(alertStageName(alertNow.stage)) + ",\"smsOk\":" + String(alertNow.smsOk) + ",\"smsTotal\":" + String(alertNow.smsTotal) + ",\"smsDelivered\":" + String(alertNow.smsDelivered) + "}";
  j += ",\"location\":{\"source\":" + q(locSourceName(l.src)) + ",\"fresh\":" + tf(l.fresh) +
       ",\"lat\":" + (l.src ? String(l.lat, 6) : String("null")) + ",\"lon\":" + (l.src ? String(l.lon, 6) : String("null")) +
       ",\"accuracyM\":" + String(l.accM) + ",\"ageMin\":" + String(locAgeMin(l)) + ",\"epoch\":" + String(l.epoch) +
       ",\"town\":" + q(l.src ? placeShort(l.lat, l.lon) : "") + ",\"gpsSats\":" + String(gpsFresh ? gpsLoc.sats : 0) +
       ",\"gpsHdop\":" + String(gpsFresh ? gpsLoc.hdop : 0, 1) + ",\"gpsWired\":" + tf(gpsWired()) + ",\"gpsFix\":" + tf(gpsFresh) +
       ",\"cellEnabled\":" + tf(settings.cellLocation && settings.apn[0]) + "}";
  j += ",\"gsm\":{\"state\":" + q(gsmStateName(gsm.state)) + ",\"csq\":" + String(gsm.csq) + ",\"bars\":" + String(gsm.bars) +
       ",\"operator\":" + q(gsm.op) + ",\"sim\":" + tf(gsm.sim) + ",\"error\":" + q(gsm.lastError) +
       ",\"smsEnabled\":" + tf(settings.smsEnabled) + ",\"smsCommands\":" + tf(smsCommands) + ",\"callLocate\":" + tf(callLocate) +
       ",\"contacts\":" + String(contactCount()) + "}";
  j += ",\"zones\":{\"places\":" + String(placeCount) + ",\"zones\":" + String(zoneCount()) + ",\"inside\":" + tf(insideAnyZone) +
       ",\"zone\":" + q(lastZone) + "}";
  // "cloud" = Telegram from fw 1.2.0 (same keys as before, so older app copies still read it)
  j += ",\"cloud\":{\"service\":\"telegram\",\"configured\":" + String(tf(cloudConfigured())) + ",\"tokenSet\":" + tf(tgToken[0]) +
       ",\"chats\":" + String(tgChatCount()) +
       ",\"bot\":" + q(tgBot) + ",\"sent\":" + String(tgSentCount) + ",\"fromSeq\":" + String(tgFromSeq) + ",\"state\":" + q(cloudStateName(cloud.state)) +
       ",\"pendingEvents\":" + String(cloud.pendingEvents) + ",\"pendingTrack\":0" +
       ",\"syncedSeq\":" + String(evSynced) + ",\"lastOkEpoch\":" + String(cloud.lastOkEpoch) + ",\"error\":" + q(cloud.lastError) +
       ",\"wifiSsid\":" + q(settings.wifiSsid) + ",\"wifiUp\":" + tf(cloud.wifiUp) + ",\"wifiRssi\":" + String(cloud.wifiRssi) +
       ",\"ip\":" + q(cloud.wifiIp) + "}";
  j += ",\"hotspot\":{\"ssid\":" + q(apSsid.c_str()) + ",\"clients\":" + String(WiFi.softAPgetStationNum()) + "}";
  j += ",\"lastEventSeq\":" + String(evSeq) + ",\"lastTrackSeq\":" + String(trSeq) + "}";
  sendJson(j);
}

static void apiList(const char *path, const char *old) {
  uint32_t after = server.hasArg("after") ? strtoul(server.arg("after").c_str(), nullptr, 10) : 0;
  // At most 80 records (about 30 KB) per answer: a 300-record page needed over 100 KB of RAM in one
  // String and could fail with Wi-Fi running. The app simply asks again for the next page.
  int limit = server.hasArg("limit") ? constrain(server.arg("limit").toInt(), 1, 80) : 80;
  String out;
  out.reserve(limit * 360 + 200);
  out = "{\"items\":[";
  int n;
  readAfter(path, old, after, limit, out, n);
  out += "],\"count\":" + String(n) + ",\"syncedSeq\":" + String(path == EV_FILE ? evSynced : trSynced) +
         ",\"deviceTag\":" + q(deviceTag.c_str()) + ",\"receiverUptimeMs\":" + String(millis()) + "}";
  sendJson(out);
}

void apiTime() {
  if (!server.hasArg("epoch")) { sendJson("{\"ok\":false,\"error\":\"epoch missing\"}", 400); return; }
  if (server.hasArg("tz")) { settings.tzMin = constrain(server.arg("tz").toInt(), -720, 840); saveSettings(); }
  // The phone only sets the clock if nothing more accurate (NTP, GPS) already did
  if (strcmp(clockSource, "NTP") != 0 && strcmp(clockSource, "GPS") != 0) {
    struct timeval tv = {(time_t)strtoul(server.arg("epoch").c_str(), nullptr, 10), 0};
    bool first = !clockSet();
    settimeofday(&tv, nullptr);
    clockSource = "phone";
    if (first) logEvent(EV_CLOCK_SET, [] { HubEvent e; strcpy(e.note, "from phone"); return e; }());
  }
  sendJson("{\"ok\":true,\"source\":" + q(clockSource) + "}");
}

void apiSettingsGet() {
  String j = "{\"deviceName\":" + q(settings.deviceName) + ",\"owner\":" + q(ownerName) + ",\"face\":" + String(settings.face) +
             ",\"smsCommands\":" + tf(smsCommands) + ",\"callLocate\":" + tf(callLocate) +
             ",\"faceHoldMs\":" + String(settings.faceHoldMs) + ",\"sosHoldMs\":" + String(settings.sosHoldMs) +
             ",\"voiceThresholdDb\":" + String(settings.voiceThresholdDb) + ",\"vibMinPulses\":" + String(settings.vibMinPulses) +
             ",\"windowMs\":" + String(settings.windowMs) + ",\"debounceMs\":" + String(settings.debounceMs) +
             ",\"cooldownMs\":" + String(settings.cooldownMs) + ",\"dangerHoldMs\":" + String(settings.dangerHoldMs) +
             ",\"smsEnabled\":" + tf(settings.smsEnabled) + ",\"smsCancelNotice\":" + tf(settings.smsCancelNotice) +
             ",\"contacts\":[" + q(settings.contacts[0]) + "," + q(settings.contacts[1]) + "," + q(settings.contacts[2]) + "]" +
             ",\"apn\":" + q(settings.apn) + ",\"cellLocation\":" + tf(settings.cellLocation) +
             ",\"trackIntervalS\":" + String(settings.trackIntervalS) + ",\"tzMin\":" + String(settings.tzMin) +
             ",\"wifiSsid\":" + q(settings.wifiSsid) + ",\"wifiPassSet\":" + tf(settings.wifiPass[0]) +
             ",\"tgTokenSet\":" + tf(tgToken[0]) + ",\"tgTokenFrom\":" + q(tgTokenFromApp ? "app" : tgToken[0] ? "firmware" : "") +
             ",\"tgTokenHint\":" + q(tokenHint().c_str()) + ",\"tgChats\":" + q(tgChats) + ",\"tgChatsFrom\":" + q(tgChatsFromApp ? "app" : tgChats[0] ? "firmware" : "") +
             ",\"apPassSet\":" + tf(true) + "}";
  sendJson(j);
}

static bool validPhone(const String &s) {         // +<country><number>, 8..16 digits
  if (s.length() == 0) return true;               // empty = remove contact
  if (s[0] != '+' || s.length() < 9 || s.length() > 17) return false;
  for (size_t i = 1; i < s.length(); i++) if (!isdigit((unsigned char)s[i])) return false;
  return true;
}

void apiSettingsPost() {
  auto num = [&](const char *k, long lo, long hi, long cur) -> long { return server.hasArg(k) ? constrain(server.arg(k).toInt(), lo, hi) : cur; };
  auto flag = [&](const char *k, uint8_t cur) -> uint8_t { return server.hasArg(k) ? (server.arg(k) == "1" || server.arg(k) == "true") : cur; };
  auto text = [&](const char *k, char *dst, size_t n) { if (server.hasArg(k)) { String v = server.arg(k); v.trim(); strlcpy(dst, v.c_str(), n); } };

  // validate first, change nothing if anything is invalid
  for (int i = 0; i < 3; i++) {
    String k = "contact" + String(i);
    if (server.hasArg(k)) { String v = server.arg(k); v.replace(" ", ""); if (!validPhone(v)) { sendJson("{\"ok\":false,\"error\":\"Contact " + String(i + 1) + " must look like +2348031234567\"}", 400); return; } }
  }
  if (server.hasArg("apPass") && server.arg("apPass").length() && server.arg("apPass").length() < 8) { sendJson("{\"ok\":false,\"error\":\"Hotspot password needs at least 8 characters\"}", 400); return; }
  String tgTok = server.arg("tgToken"), tgCh, chErr;
  tgTok.trim();
  if (tgTok.length() && !tgValidToken(tgTok)) { sendJson("{\"ok\":false,\"error\":\"That is not a bot token. It looks like 110201543:AAHdqTcv... (copy it whole from @BotFather)\"}", 400); return; }
  if (server.hasArg("tgChats")) {
    tgCh = tgCleanChats(server.arg("tgChats"), chErr);
    if (chErr.length()) { sendJson("{\"ok\":false,\"error\":" + q(chErr.c_str()) + "}", 400); return; }
  }

  HubSettings before = settings;
  if (server.hasArg("deviceName")) {
    String n = server.arg("deviceName"), clean;
    for (char c : n) if (isalnum((unsigned char)c) || c == ' ' || c == '-' || c == '_' || c == '.' || c == '\'') clean += c;
    clean.trim();
    if (clean.length()) strlcpy(settings.deviceName, clean.c_str(), sizeof(settings.deviceName));
  }
  bool ownerChanged = false;
  if (server.hasArg("owner")) {                  // registered wearer: letters, digits, space - _ . '
    String n = server.arg("owner"), clean;
    for (char c : n) if (isalnum((unsigned char)c) || c == ' ' || c == '-' || c == '_' || c == '.' || c == '\'') clean += c;
    clean.trim();
    if (clean.length() > 19) clean = clean.substring(0, 19);
    if (strcmp(clean.c_str(), ownerName)) { strlcpy(ownerName, clean.c_str(), sizeof(ownerName)); prefs.putString("owner", ownerName); ownerChanged = true; }
  }
  if (server.hasArg("smsCommands")) { smsCommands = flag("smsCommands", smsCommands); prefs.putUChar("smsCmd", smsCommands); }
  if (server.hasArg("callLocate")) { callLocate = flag("callLocate", callLocate); prefs.putUChar("callLoc", callLocate); }
  settings.face = num("face", 0, 5, settings.face);   // DIGITAL BUDDY ANALOG GUARDIAN NAVIGATOR PROFILE
  settings.faceHoldMs = num("faceHoldMs", 400, 1500, settings.faceHoldMs);
  settings.sosHoldMs = num("sosHoldMs", settings.faceHoldMs + 1000, 8000, settings.sosHoldMs);
  settings.voiceThresholdDb = num("voiceThresholdDb", 3, 60, settings.voiceThresholdDb);
  settings.vibMinPulses = num("vibMinPulses", 1, 50, settings.vibMinPulses);
  settings.windowMs = num("windowMs", 1000, 30000, settings.windowMs);
  settings.debounceMs = num("debounceMs", 5, 200, settings.debounceMs);
  settings.cooldownMs = num("cooldownMs", 2000, 60000, settings.cooldownMs);
  settings.dangerHoldMs = num("dangerHoldMs", 5000, 60000, settings.dangerHoldMs);
  settings.smsEnabled = flag("smsEnabled", settings.smsEnabled);
  settings.smsCancelNotice = flag("smsCancelNotice", settings.smsCancelNotice);
  settings.cellLocation = flag("cellLocation", settings.cellLocation);
  settings.trackIntervalS = num("trackIntervalS", 30, 3600, settings.trackIntervalS);
  settings.tzMin = num("tzMin", -720, 840, settings.tzMin);
  for (int i = 0; i < 3; i++) { String k = "contact" + String(i); if (server.hasArg(k)) { String v = server.arg(k); v.replace(" ", ""); strlcpy(settings.contacts[i], v.c_str(), 20); } }
  text("apn", settings.apn, sizeof(settings.apn));
  text("wifiSsid", settings.wifiSsid, sizeof(settings.wifiSsid));
  if (server.hasArg("wifiPass") && server.arg("wifiPass").length()) strlcpy(settings.wifiPass, server.arg("wifiPass").c_str(), sizeof(settings.wifiPass));
  if (tgTok.length() && tgTok != tgToken) telegramSetToken(tgTok);
  else if (server.hasArg("clearTgToken")) telegramSetToken("");
  if (server.hasArg("tgChats") && tgCh != tgChats) telegramSetChats(tgCh);
  if (server.hasArg("clearWifi")) { settings.wifiSsid[0] = 0; settings.wifiPass[0] = 0; }
  if (server.hasArg("apPass") && server.arg("apPass").length() >= 8) strlcpy(settings.apPass, server.arg("apPass").c_str(), sizeof(settings.apPass));

  bool bandChanged = before.voiceThresholdDb != settings.voiceThresholdDb || before.vibMinPulses != settings.vibMinPulses ||
                     before.windowMs != settings.windowMs || before.debounceMs != settings.debounceMs ||
                     before.cooldownMs != settings.cooldownMs || before.dangerHoldMs != settings.dangerHoldMs ||
                     before.faceHoldMs != settings.faceHoldMs || before.sosHoldMs != settings.sosHoldMs || before.face != settings.face;
  saveSettings();
  if (bandChanged || ownerChanged) requestConfigSync(before.face != settings.face);
  if (ownerChanged) hubStatusDirty = true;
  if (strcmp(before.wifiSsid, settings.wifiSsid) || strcmp(before.wifiPass, settings.wifiPass)) applyWifiSettings();
  logEvent(EV_SETTINGS);
  apiSettingsGet();
  if (strcmp(before.apPass, settings.apPass)) { delay(300); WiFi.softAP(apSsid.c_str(), settings.apPass, WiFi.channel(), 0, 4); }
}

// ---------------- places and safe zones ----------------
// GET  -> {"items":[{"name","short","lat","lon","radius","zone"}...],"max":40}
// POST -> body "text" = lines name|short|lat|lon|radius|zone (the whole list; replaces the saved one)
void apiPlacesGet() {
  String j = "{\"ok\":true,\"max\":" + String(MAX_PLACES) + ",\"items\":[";
  for (int i = 0; i < placeCount; i++) {
    const UserPlace &p = places[i];
    if (i) j += ",";
    j += "{\"name\":" + q(p.name) + ",\"short\":" + q(p.shortName) + ",\"lat\":" + String(p.lat, 6) + ",\"lon\":" + String(p.lon, 6) +
         ",\"radius\":" + String(p.radiusM) + ",\"zone\":" + tf(p.zone) + "}";
  }
  sendJson(j + "]}");
}
void apiPlacesPost() {
  String text = server.arg("text");
  if (text.length() > 6000) { sendJson("{\"ok\":false,\"error\":\"List too long\"}", 400); return; }
  static UserPlace tmp[MAX_PLACES];
  int n = placesParse(text, tmp, MAX_PLACES);
  memcpy(places, tmp, sizeof(UserPlace) * n);
  placeCount = n;
  bool ok = placesSave();
  zonesReset();
  hubStatusDirty = true;
  logEvent(EV_SETTINGS);
  if (!ok) { sendJson("{\"ok\":false,\"error\":\"Could not save to flash\"}", 500); return; }
  apiPlacesGet();
}

void apiAck() {
  if (!alertNow.active) { sendJson("{\"ok\":false,\"error\":\"No active alert\"}"); return; }
  acknowledgeAlert("app");
  sendJson("{\"ok\":true}");
}

void apiCancel() {
  uint32_t seq = server.hasArg("seq") ? strtoul(server.arg("seq").c_str(), nullptr, 10) : 0;
  if (!seq) { sendJson("{\"ok\":false,\"error\":\"seq missing\"}", 400); return; }
  bool ok = cancelAlert(seq, "app");
  sendJson(ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"That event is not a danger alert\"}");
}

void apiSmsTest() {
  String to = server.arg("to");
  to.replace(" ", "");
  if (!to.length() || !validPhone(to)) { sendJson("{\"ok\":false,\"error\":\"Number must look like +2348031234567\"}", 400); return; }
  if (gsm.state != GSM_REGISTERED) { sendJson("{\"ok\":false,\"error\":\"GSM not registered: " + String(gsmStateName(gsm.state)) + "\"}"); return; }
  char text[120];
  snprintf(text, sizeof(text), "%s: test message. SMS alerts from this device work.", smsName());
  bool queued = queueSms(to.c_str(), text, 3);
  sendJson(queued ? "{\"ok\":true,\"queued\":true}" : "{\"ok\":false,\"error\":\"SMS queue full, try again shortly\"}");
}

void apiLogDownload() {                            // full history straight from the hub's flash (JSON lines)
  bool track = server.arg("kind") == "track";
  const char *a = track ? TR_OLD : EV_OLD, *b = track ? TR_FILE : EV_FILE;
  server.sendHeader("Content-Disposition", String("attachment; filename=\"") + deviceTag + (track ? "-track" : "-events") + ".jsonl\"");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "application/x-ndjson", "");
  xSemaphoreTake(fsLock, portMAX_DELAY);
  for (const char *p : {a, b}) {
    File f = LittleFS.open(p, FILE_READ);
    if (!f) continue;
    uint8_t buf[512];
    while (f.available()) { size_t n = f.read(buf, sizeof(buf)); server.sendContent((const char *)buf, n); }
    f.close();
  }
  xSemaphoreGive(fsLock);
  server.sendContent("");
}

// GPS check: what the module is sending right now and why a fix is or is not used (no secrets in here)
String gpsUtcText() {                             // "2026-11-11 09:10:01", or null
  if (!gps.date.isValid() || !gps.time.isValid() || gps.date.year() < 2020) return "null";
  char b[24];
  snprintf(b, sizeof(b), "\"%04u-%02u-%02u %02u:%02u:%02u\"", gps.date.year(), gps.date.month(), gps.date.day(), gps.time.hour(), gps.time.minute(), gps.time.second());
  return b;
}
void apiGps() {
  unsigned long now = millis();
  bool lv = gpsDiag.modValid;   // cached copy: reading gps.location here would clear its "updated" flag
  String j = "{\"wired\":" + String(tf(gpsWired())) + ",\"pins\":\"GPS TX -> GPIO16, GPS RX <- GPIO17, 9600 baud\"" +
             ",\"chars\":" + String(gpsChars) + ",\"lastDataAgoMs\":" + String(gpsChars ? (long)(now - gpsLastCharMs) : -1L) +
             ",\"checksumOk\":" + String(gps.passedChecksum()) + ",\"checksumFailed\":" + String(gps.failedChecksum()) +
             ",\"sentencesWithFix\":" + String(gps.sentencesWithFix()) + ",\"quality\":" + String(gpsDiag.quality) +
             ",\"sats\":" + (gps.satellites.isValid() ? String(gps.satellites.value()) : String("null")) +
             ",\"hdop\":" + (gps.hdop.isValid() ? String(gps.hdop.hdop(), 2) : String("null")) +
             ",\"moduleLat\":" + (lv ? String(gpsDiag.modLat, 6) : String("null")) + ",\"moduleLon\":" + (lv ? String(gpsDiag.modLon, 6) : String("null")) +
             ",\"moduleFixAgeMs\":" + (lv ? String(now - gpsDiag.modAt) : String("null")) +
             ",\"utc\":" + gpsUtcText() +
             ",\"accepted\":" + tf(gpsDiag.accepted) + ",\"reason\":" + q(gpsDiag.reason) +
             ",\"jumpsRejected\":" + String(gpsDiag.jumpsRejected) + ",\"pointsSaved\":" + String(gpsDiag.pointsSaved) +
             ",\"rmc\":" + q(gpsDiag.rmc) + ",\"rmcAgoMs\":" + String(gpsDiag.rmcAt ? (long)(now - gpsDiag.rmcAt) : -1L) +
             ",\"gga\":" + q(gpsDiag.gga) + ",\"ggaAgoMs\":" + String(gpsDiag.ggaAt ? (long)(now - gpsDiag.ggaAt) : -1L) +
             ",\"gsa\":" + q(gpsDiag.gsa) + "}";
  sendJson(j);
}

// Delete the location history stored on the hub (events are kept). Point numbers keep counting up.
void apiTrackClear() {
  xSemaphoreTake(fsLock, portMAX_DELAY);
  LittleFS.remove(TR_FILE);
  LittleFS.remove(TR_OLD);
  xSemaphoreGive(fsLock);
  trSynced = trSeq;
  prefs.putUInt("trSync", trSynced);
  lastTracked = Location();
  HubEvent e; strcpy(e.note, "location history cleared");
  logEvent(EV_SETTINGS, e);
  sendJson("{\"ok\":true,\"lastTrackSeq\":" + String(trSeq) + "}");
}

// ---------------- Telegram: find chat IDs, send a test ----------------
// The unit's web server must never wait for the internet, so these only start the job; the app then
// asks GET /api/telegram every second until "busy" is false. The token is never part of any answer.
void apiTelegramGet() {
  sendJson(String("{\"ok\":true,\"bot\":") + q(tgBot) + ",\"findBusy\":" + tf(tgFindBusy) + ",\"findOk\":" + tf(tgFindOk) +
           ",\"findMsg\":" + q(tgFindMsg) + ",\"found\":" + (tgFindBusy ? String("[]") : tgFound) +
           ",\"testBusy\":" + tf(tgTestBusy) + ",\"testOk\":" + tf(tgTestOk) + ",\"testMsg\":" + q(tgTestMsg) + "}");
}
void apiTelegramStart(bool find) {
  String t = server.arg("tgToken");                // a token typed in the app is saved first
  t.trim();
  if (t.length()) {
    if (!tgValidToken(t)) { sendJson("{\"ok\":false,\"error\":\"That is not a bot token. Copy it whole from @BotFather\"}", 400); return; }
    if (t != tgToken) telegramSetToken(t);
  }
  if (!tgToken[0]) { sendJson("{\"ok\":false,\"error\":\"Add the bot token first\"}", 400); return; }
  if (WiFi.status() != WL_CONNECTED) { sendJson("{\"ok\":false,\"error\":\"The secondary unit is not on an internet Wi-Fi. Set the Wi-Fi above and save first.\"}"); return; }
  if (find) { tgFindMsg[0] = 0; tgFindBusy = true; tgFindReq = true; }
  else { tgTestMsg[0] = 0; tgTestBusy = true; tgTestReq = true; }
  cloudKick();
  sendJson("{\"ok\":true,\"started\":true}");
}

static void serveAsset(const WebAsset &a) {
  server.sendHeader("Content-Encoding", "gzip");
  server.sendHeader("Cache-Control", strstr(a.path, "/fonts/") || strstr(a.path, "/vendor/") ? "max-age=604800" : "no-cache");
  server.send_P(200, a.mime, (const char *)a.data, a.len);
}

void webBegin() {
  WiFi.softAP(apSsid.c_str(), settings.apPass, 1, 0, 4);
  MDNS.begin("safety");
  for (size_t i = 0; i < WEB_ASSET_COUNT; i++) {
    const WebAsset *a = &WEB_ASSETS[i];
    server.on(a->path, HTTP_GET, [a]() { serveAsset(*a); });
  }
  server.on("/", HTTP_GET, []() { serveAsset(WEB_ASSETS[0]); });
  server.on("/api/state", HTTP_GET, apiState);
  server.on("/api/events", HTTP_GET, []() { apiList(EV_FILE, EV_OLD); });
  server.on("/api/track", HTTP_GET, []() { apiList(TR_FILE, TR_OLD); });
  server.on("/api/time", HTTP_POST, apiTime);
  server.on("/api/settings", HTTP_GET, apiSettingsGet);
  server.on("/api/settings", HTTP_POST, apiSettingsPost);
  server.on("/api/ack", HTTP_POST, apiAck);
  server.on("/api/cancel", HTTP_POST, apiCancel);
  server.on("/api/sms-test", HTTP_POST, apiSmsTest);
  server.on("/api/log", HTTP_GET, apiLogDownload);
  server.on("/api/gps", HTTP_GET, apiGps);
  server.on("/api/track/clear", HTTP_POST, apiTrackClear);
  server.on("/api/places", HTTP_GET, apiPlacesGet);
  server.on("/api/places", HTTP_POST, apiPlacesPost);
  server.on("/api/telegram", HTTP_GET, apiTelegramGet);
  server.on("/api/telegram/find", HTTP_POST, []() { apiTelegramStart(true); });
  server.on("/api/telegram/test", HTTP_POST, []() { apiTelegramStart(false); });
  server.onNotFound([]() {
    if (server.uri().startsWith("/api/")) sendJson("{\"ok\":false,\"error\":\"unknown endpoint\"}", 404);
    else serveAsset(WEB_ASSETS[0]);
  });
  server.begin();
}
