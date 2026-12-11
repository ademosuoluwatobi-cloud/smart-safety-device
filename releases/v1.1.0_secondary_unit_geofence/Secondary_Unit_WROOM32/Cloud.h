#pragma once
// Google Sheets upload: Hub -> (your Wi-Fi) -> Google Apps Script web app -> Sheets.
// Runs in its own task on core 0, so a slow HTTPS request never delays an alert on core 1.
// Records are uploaded oldest-first; the "synced up to" number is kept in NVS, so nothing is
// lost or duplicated across power cuts (the script also ignores ids it already has).
#include <WiFi.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include "HubState.h"
#include "Storage.h"
#include "Places.h"
extern uint8_t unitBatteryPct;                   // Secondary_Unit_WROOM32.ino (255 = not fitted)

TaskHandle_t cloudTaskHandle = nullptr;
const int BATCH_EVENTS = 15, BATCH_TRACK = 30;

bool cloudConfigured() { return settings.sheetsUrl[0] && settings.sheetsKey[0]; }
void cloudKick() { if (cloudTaskHandle) xTaskNotifyGive(cloudTaskHandle); }

// Apps Script answers a POST with "302 Found" to a one-time result URL. The script has ALREADY
// run at that point. The ESP32 "follow redirects" option would re-send the POST to that URL,
// which fails, so the redirect is followed by hand with a GET.
static int postScript(const String &body, String &resp) {
  NetworkClientSecure tls;
  tls.useBuiltinCACertBundle();                  // verify Google's certificate (no setInsecure)
  HTTPClient http;
  http.setTimeout(20000);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  const char *keep[] = {"Location"};
  http.collectHeaders(keep, 1);
  if (!http.begin(tls, settings.sheetsUrl)) { resp = "bad URL"; return -1; }
  http.addHeader("Content-Type", "application/json");
  int code = http.POST(body);
  if (code == 302 || code == 303) {
    String next = http.header("Location");
    http.end();
    HTTPClient g;
    g.setTimeout(20000);
    if (!g.begin(tls, next)) { resp = "bad redirect"; return -1; }
    code = g.GET();
    resp = g.getString();
    g.end();
  } else {
    resp = code > 0 ? http.getString() : http.errorToString(code);
    http.end();
  }
  return code;
}

static String statusJson() {                     // latest device status, stored in the "Status" sheet
  Location l = bestLocation();
  char b[560];
  snprintf(b, sizeof(b),
           "{\"tag\":\"%s\",\"name\":\"%s\",\"fw\":\"%s\",\"t\":%lu,\"bandLinked\":%s,\"bandState\":\"%s\",\"bandBattery\":%s,"
           "\"gsm\":\"%s\",\"csq\":%u,\"operator\":\"%s\",\"loc\":\"%s\",\"fresh\":%s,\"lat\":%s,\"lon\":%s,\"acc\":%u,"
           "\"alert\":%s,\"trigger\":\"%s\",\"owner\":\"%s\",\"unitBattery\":%s,\"zone\":\"%s\"}",
           deviceTag.c_str(), jsonEsc(settings.deviceName).c_str(), FW_VERSION, (unsigned long)nowEpoch(),
           band.up ? "true" : "false", band.up ? bandStateName(band.last.state) : "UNKNOWN",
           band.up && band.last.battery <= 100 ? String(band.last.battery).c_str() : "null",
           gsmStateName(gsm.state), gsm.csq, gsm.op, locSourceName(l.src), l.fresh ? "true" : "false",
           l.src ? String(l.lat, 6).c_str() : "null", l.src ? String(l.lon, 6).c_str() : "null", l.accM,
           alertNow.active ? "true" : "false", triggerName(alertNow.trigger), jsonEsc(ownerName).c_str(),
           unitBatteryPct <= 100 ? String(unitBatteryPct).c_str() : "null",
           zoneCount() ? (insideAnyZone ? jsonEsc(lastZone).c_str() : "OUTSIDE") : "");
  return String(b);
}

static void cloudTask(void *) {
  uint32_t waitMs = 10000, backoff = 15000;
  unsigned long lastStatusPush = 0;
  for (;;) {
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(waitMs));
    cloud.pendingEvents = evSeq > evSynced ? evSeq - evSynced : 0;
    cloud.pendingTrack = trSeq > trSynced ? trSeq - trSynced : 0;
    if (!cloudConfigured()) { cloud.state = CLOUD_OFF; waitMs = 10000; continue; }
    if (WiFi.status() != WL_CONNECTED) { cloud.state = CLOUD_OFFLINE; waitMs = 10000; continue; }

    String evs, trk;
    int nE = 0, nT = 0;
    uint32_t lastE = readAfter(EV_FILE, EV_OLD, evSynced, BATCH_EVENTS, evs, nE);
    uint32_t lastT = readAfter(TR_FILE, TR_OLD, trSynced, BATCH_TRACK, trk, nT);
    if (nE == 0 && evSynced < evSeq) { evSynced = evSeq; prefs.putUInt("evSync", evSynced); }   // records rotated away
    if (nT == 0 && trSynced < trSeq) { trSynced = trSeq; prefs.putUInt("trSync", trSynced); }
    bool statusDue = millis() - lastStatusPush > 300000 || alertNow.active;
    if (nE == 0 && nT == 0 && !statusDue) { cloud.state = CLOUD_SYNCED; waitMs = 30000; continue; }

    String body = "{\"key\":\"" + jsonEsc(settings.sheetsKey) + "\",\"device\":" + statusJson() +
                  ",\"events\":[" + evs + "],\"track\":[" + trk + "]}";
    String resp;
    int code = postScript(body, resp);
    if (code == 200 && resp.indexOf("\"ok\":true") >= 0) {
      evSynced = lastE; trSynced = lastT;
      prefs.putUInt("evSync", evSynced);
      prefs.putUInt("trSync", trSynced);
      cloud.lastOkEpoch = nowEpoch();
      cloud.lastError[0] = 0;
      lastStatusPush = millis();
      bool more = evSynced < evSeq || trSynced < trSeq;
      cloud.state = more ? CLOUD_PENDING : CLOUD_SYNCED;
      waitMs = more ? 1500 : (alertNow.active ? 15000 : 30000);
      backoff = 15000;
    } else {
      cloud.state = CLOUD_FAILED;
      if (code == 200) {                           // script answered, but refused (wrong key, sheet error)
        int i = resp.indexOf("\"error\":\"");
        String err = i >= 0 ? resp.substring(i + 9, resp.indexOf('"', i + 9)) : String("script error");
        snprintf(cloud.lastError, sizeof(cloud.lastError), "%s", err.c_str());
      } else snprintf(cloud.lastError, sizeof(cloud.lastError), "HTTP %d %s", code, resp.substring(0, 40).c_str());
      Serial.printf("[CLOUD] upload failed: %s\n", cloud.lastError);
      waitMs = backoff;
      backoff = min<uint32_t>(backoff * 2, 300000);   // 15 s, 30 s, 1 min ... max 5 min
    }
  }
}

void cloudBegin() { xTaskCreatePinnedToCore(cloudTask, "cloud", 12288, nullptr, 1, &cloudTaskHandle, 0); }
