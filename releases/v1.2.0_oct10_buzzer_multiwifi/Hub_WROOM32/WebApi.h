#pragma once
// Hub hotspot + web server: serves the PWA (compiled into the firmware) and the JSON API.
// Secrets (Wi-Fi password, Sheets key, hotspot password) can be written but are never sent back.
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include "HubState.h"
#include "Storage.h"
#include "Gsm.h"
#include "Buzzer.h"
#include "Gps.h"
#include "Cities.h"
#include "WebAssets.h"

WebServer server(80);
void acknowledgeAlert(const char *by);           // Hub_WROOM32.ino
bool cancelAlert(uint32_t seq, const char *by);   // Hub_WROOM32.ino
void requestConfigSync(bool faceChanged);        // Hub_WROOM32.ino
void applyWifiSettings();                        // Hub_WROOM32.ino
uint8_t systemStatusCode();                      // Hub_WROOM32.ino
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
  j = "{\"device\":{\"name\":" + q(settings.deviceName) + ",\"tag\":" + q(deviceTag.c_str()) + ",\"firmware\":\"" FW_VERSION "\"" +
      ",\"uptimeMs\":" + String(now) + ",\"freeHeap\":" + String(ESP.getFreeHeap()) + ",\"storageBytes\":" + String(logBytes()) + "}";
  j += ",\"clock\":{\"epoch\":" + String(nowEpoch()) + ",\"source\":" + q(clockSource) + ",\"tzMin\":" + String(settings.tzMin) + "}";
  j += ",\"system\":" + q(SYS_NAMES[systemStatusCode()]);
  j += ",\"band\":{\"linked\":" + String(tf(band.up)) + ",\"everSeen\":" + tf(band.everSeen) +
       ",\"lastSeenAgoMs\":" + String(band.everSeen ? (long)(now - band.lastRxMs) : -1L) + ",\"lastSeenEpoch\":" + String(lastBandSeenEpoch) +
       ",\"rssi\":" + String(band.up ? band.rssi : 0) + ",\"state\":" + q(band.everSeen ? bandStateName(p.state) : "UNKNOWN") +
       ",\"battery\":" + (band.up && p.battery <= 100 ? String(p.battery) : String("null")) +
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
       ",\"stage\":" + q(alertStageName(alertNow.stage)) + ",\"smsOk\":" + String(alertNow.smsOk) + ",\"smsTotal\":" + String(alertNow.smsTotal) + "}";
  j += ",\"location\":{\"source\":" + q(locSourceName(l.src)) + ",\"fresh\":" + tf(l.fresh) +
       ",\"lat\":" + (l.src ? String(l.lat, 6) : String("null")) + ",\"lon\":" + (l.src ? String(l.lon, 6) : String("null")) +
       ",\"accuracyM\":" + String(l.accM) + ",\"ageMin\":" + String(locAgeMin(l)) + ",\"epoch\":" + String(l.epoch) +
       ",\"town\":" + q(l.src ? nearestTown(l.lat, l.lon) : "") + ",\"gpsSats\":" + String(gpsFresh ? gpsLoc.sats : 0) +
       ",\"gpsHdop\":" + String(gpsFresh ? gpsLoc.hdop : 0, 1) + ",\"gpsWired\":" + tf(gpsWired()) + ",\"gpsFix\":" + tf(gpsFresh) +
       ",\"cellEnabled\":" + tf(settings.cellLocation && settings.apn[0]) + "}";
  j += ",\"gsm\":{\"state\":" + q(gsmStateName(gsm.state)) + ",\"csq\":" + String(gsm.csq) + ",\"bars\":" + String(gsm.bars) +
       ",\"operator\":" + q(gsm.op) + ",\"sim\":" + tf(gsm.sim) + ",\"error\":" + q(gsm.lastError) +
       ",\"smsEnabled\":" + tf(settings.smsEnabled) + ",\"contacts\":" + String(contactCount()) + "}";
  j += ",\"cloud\":{\"configured\":" + String(tf(settings.sheetsUrl[0] && settings.sheetsKey[0])) + ",\"state\":" + q(cloudStateName(cloud.state)) +
       ",\"pendingEvents\":" + String(cloud.pendingEvents) + ",\"pendingTrack\":" + String(cloud.pendingTrack) +
       ",\"syncedSeq\":" + String(evSynced) + ",\"lastOkEpoch\":" + String(cloud.lastOkEpoch) + ",\"error\":" + q(cloud.lastError) +
       ",\"wifiSsid\":" + q(cloud.wifiUp ? WiFi.SSID().c_str() : wifiSsidAt(0)[0] ? wifiSsidAt(0) : wifiSsidAt(1)[0] ? wifiSsidAt(1) : wifiSsidAt(2)) +
       ",\"wifiNetworks\":" + String(wifiCount()) + ",\"wifiUp\":" + tf(cloud.wifiUp) + ",\"wifiRssi\":" + String(cloud.wifiRssi) +
       ",\"ip\":" + q(cloud.wifiIp) + "}";
  static const char *BM[3] = {"OFF", "DISCREET", "SIREN"};
  j += ",\"buzzer\":{\"mode\":" + q(BM[extra.buzzerMode % 3]) + ",\"sounding\":" + q(buz.playing >= 0 ? BZ_NAMES[buz.playing] : "") +
       ",\"muted\":" + tf(buz.muted) + ",\"wired\":" + tf(buz.ready) + "}";
  j += ",\"hotspot\":{\"ssid\":" + q(apSsid.c_str()) + ",\"clients\":" + String(WiFi.softAPgetStationNum()) + "}";
  j += ",\"lastEventSeq\":" + String(evSeq) + ",\"lastTrackSeq\":" + String(trSeq) + "}";
  sendJson(j);
}

static void apiList(const char *path, const char *old) {
  uint32_t after = server.hasArg("after") ? strtoul(server.arg("after").c_str(), nullptr, 10) : 0;
  int limit = server.hasArg("limit") ? constrain(server.arg("limit").toInt(), 1, 300) : 200;
  String out = "{\"items\":[";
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
  String j = "{\"deviceName\":" + q(settings.deviceName) + ",\"face\":" + String(settings.face) +
             ",\"faceHoldMs\":" + String(settings.faceHoldMs) + ",\"sosHoldMs\":" + String(settings.sosHoldMs) +
             ",\"voiceThresholdDb\":" + String(settings.voiceThresholdDb) + ",\"vibMinPulses\":" + String(settings.vibMinPulses) +
             ",\"windowMs\":" + String(settings.windowMs) + ",\"debounceMs\":" + String(settings.debounceMs) +
             ",\"cooldownMs\":" + String(settings.cooldownMs) + ",\"dangerHoldMs\":" + String(settings.dangerHoldMs) +
             ",\"smsEnabled\":" + tf(settings.smsEnabled) + ",\"smsCancelNotice\":" + tf(settings.smsCancelNotice) +
             ",\"contacts\":[" + q(settings.contacts[0]) + "," + q(settings.contacts[1]) + "," + q(settings.contacts[2]) + "]" +
             ",\"apn\":" + q(settings.apn) + ",\"cellLocation\":" + tf(settings.cellLocation) +
             ",\"trackIntervalS\":" + String(settings.trackIntervalS) + ",\"tzMin\":" + String(settings.tzMin) +
             ",\"wifiSsid\":" + q(settings.wifiSsid) + ",\"wifiPassSet\":" + tf(settings.wifiPass[0]) +
             ",\"sheetsUrl\":" + q(settings.sheetsUrl) + ",\"sheetsKeySet\":" + tf(settings.sheetsKey[0]) +
             ",\"wifiSsid2\":" + q(extra.wifiSsid2) + ",\"wifiPass2Set\":" + tf(extra.wifiPass2[0]) +
             ",\"wifiSsid3\":" + q(extra.wifiSsid3) + ",\"wifiPass3Set\":" + tf(extra.wifiPass3[0]) +
             ",\"buzzerMode\":" + String(extra.buzzerMode) + ",\"sirenMaxS\":" + String(extra.sirenMaxS) +
             ",\"beepBandLost\":" + tf(extra.beepBandLost) +
             ",\"apPassSet\":" + tf(true) + "}";
  sendJson(j);
}

static bool validPhone(const String &s) {         // +<country><number>, 8..16 digits
  if (s.length() == 0) return true;               // empty = remove contact
  if (s[0] != '+' || s.length() < 9 || s.length() > 16) return false;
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
  if (server.hasArg("sheetsUrl") && server.arg("sheetsUrl").length() && !server.arg("sheetsUrl").startsWith("https://script.google.com/")) {
    sendJson("{\"ok\":false,\"error\":\"The web app URL must start with https://script.google.com/\"}", 400); return;
  }

  if (server.hasArg("apn")) {
    String apn = server.arg("apn");
    if (apn.length() >= sizeof(settings.apn)) { sendJson("{\"ok\":false,\"error\":\"APN too long\"}", 400); return; }
    for (char c : apn) if (!isalnum((unsigned char)c) && c != '.' && c != '-') {
      sendJson("{\"ok\":false,\"error\":\"Invalid APN\"}", 400); return;
    }
  }
  HubSettings before = settings;
  HubExtra beforeX = extra;
  if (server.hasArg("deviceName")) {
    String n = server.arg("deviceName"), clean;
    for (char c : n) if (isalnum((unsigned char)c) || c == ' ' || c == '-' || c == '_' || c == '.' || c == '\'') clean += c;
    clean.trim();
    if (clean.length()) strlcpy(settings.deviceName, clean.c_str(), sizeof(settings.deviceName));
  }
  settings.face = num("face", 0, 3, settings.face);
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
  text("sheetsUrl", settings.sheetsUrl, sizeof(settings.sheetsUrl));
  if (server.hasArg("wifiPass") && server.arg("wifiPass").length()) strlcpy(settings.wifiPass, server.arg("wifiPass").c_str(), sizeof(settings.wifiPass));
  if (server.hasArg("sheetsKey") && server.arg("sheetsKey").length()) strlcpy(settings.sheetsKey, server.arg("sheetsKey").c_str(), sizeof(settings.sheetsKey));
  if (server.hasArg("clearWifi")) { settings.wifiSsid[0] = 0; settings.wifiPass[0] = 0; }
  // extra Wi-Fi networks (passwords write-only, like the first one)
  text("wifiSsid2", extra.wifiSsid2, sizeof(extra.wifiSsid2));
  text("wifiSsid3", extra.wifiSsid3, sizeof(extra.wifiSsid3));
  if (server.hasArg("wifiPass2") && server.arg("wifiPass2").length()) strlcpy(extra.wifiPass2, server.arg("wifiPass2").c_str(), sizeof(extra.wifiPass2));
  if (server.hasArg("wifiPass3") && server.arg("wifiPass3").length()) strlcpy(extra.wifiPass3, server.arg("wifiPass3").c_str(), sizeof(extra.wifiPass3));
  if (server.hasArg("clearWifi2")) { extra.wifiSsid2[0] = 0; extra.wifiPass2[0] = 0; }
  if (server.hasArg("clearWifi3")) { extra.wifiSsid3[0] = 0; extra.wifiPass3[0] = 0; }
  extra.buzzerMode = num("buzzerMode", 0, 2, extra.buzzerMode);
  extra.sirenMaxS = num("sirenMaxS", 10, 600, extra.sirenMaxS);
  extra.beepBandLost = flag("beepBandLost", extra.beepBandLost);
  if (extra.buzzerMode != BUZ_SIREN && buzzerSirenOn()) buzzerStop();
  if (server.hasArg("apPass") && server.arg("apPass").length() >= 8) strlcpy(settings.apPass, server.arg("apPass").c_str(), sizeof(settings.apPass));

  bool bandChanged = before.voiceThresholdDb != settings.voiceThresholdDb || before.vibMinPulses != settings.vibMinPulses ||
                     before.windowMs != settings.windowMs || before.debounceMs != settings.debounceMs ||
                     before.cooldownMs != settings.cooldownMs || before.dangerHoldMs != settings.dangerHoldMs ||
                     before.faceHoldMs != settings.faceHoldMs || before.sosHoldMs != settings.sosHoldMs || before.face != settings.face;
  saveSettings();
  if (bandChanged) requestConfigSync(before.face != settings.face);
  if (strcmp(before.wifiSsid, settings.wifiSsid) || strcmp(before.wifiPass, settings.wifiPass) ||
      strcmp(beforeX.wifiSsid2, extra.wifiSsid2) || strcmp(beforeX.wifiPass2, extra.wifiPass2) ||
      strcmp(beforeX.wifiSsid3, extra.wifiSsid3) || strcmp(beforeX.wifiPass3, extra.wifiPass3)) applyWifiSettings();
  logEvent(EV_SETTINGS);
  apiSettingsGet();
  if (strcmp(before.apPass, settings.apPass)) { delay(300); WiFi.softAP(apSsid.c_str(), settings.apPass, WiFi.channel(), 0, 4); }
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
  snprintf(text, sizeof(text), "%s: test message. SMS alerts from this device work.", settings.deviceName);
  bool queued = queueSms(to.c_str(), text, 3);
  sendJson(queued ? "{\"ok\":true,\"queued\":true}" : "{\"ok\":false,\"error\":\"SMS queue full, try again shortly\"}");
}

void apiBuzzerTest() {                            // lets the owner hear the buzzer and check the wiring
  if (alertNow.active) { sendJson("{\"ok\":false,\"error\":\"Not during an alert\"}"); return; }
  if (server.arg("p") == "stop") { buzzerStop(); sendJson("{\"ok\":true}"); return; }
  bool ok = buzzerPlay(BZ_TEST);
  sendJson(ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"Buzzer not ready\"}");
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

static void serveAsset(const WebAsset &a) {
  server.sendHeader("Content-Encoding", "gzip");
  server.sendHeader("Cache-Control", strstr(a.path, "/fonts/") ? "max-age=604800" : "no-cache");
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
  server.on("/api/buzzer-test", HTTP_POST, apiBuzzerTest);
  server.on("/api/log", HTTP_GET, apiLogDownload);
  server.onNotFound([]() {
    if (server.uri().startsWith("/api/")) sendJson("{\"ok\":false,\"error\":\"unknown endpoint\"}", 404);
    else serveAsset(WEB_ASSETS[0]);
  });
  server.begin();
}
