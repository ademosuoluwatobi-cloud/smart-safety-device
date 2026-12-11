#pragma once
// Telegram messages: secondary unit -> (your Wi-Fi) -> Telegram Bot API -> up to 3 chats.
// From fw 1.2.0 this is the "cloud" of the system (it replaces the Google Sheets upload). The LCD,
// the band's cloud icon and the app show its state.
//
// What is sent: alerts (with a map pin), the panic button added to an alert, location updates,
// acknowledgements, false alarms, safe-zone entry and exit, and each start of the secondary unit.
// Other events stay in the log on the unit and in the app.
//
// How: the event log is the queue. The task reads events after the last one it handled ("tgSync" in
// NVS), so messages logged without internet are sent, oldest first, when Wi-Fi returns, and nothing is
// sent twice after a restart. It runs on core 0, so a slow request never delays an alert on core 1,
// and it waits while an SMS is being sent (Wi-Fi and GSM transmit peaks must not add up).
//
// "Sent" means Telegram accepted the message ("ok":true). It does not mean someone has read it.
// The bot token is kept on the unit (NVS) or in Secrets.h; it is never sent to the app or printed.
#include <WiFi.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include "HubState.h"
#include "Storage.h"
#include "Places.h"
#include "Secrets.h"

TaskHandle_t cloudTaskHandle = nullptr;
char tgToken[64] = "";                 // bot token: from the app (NVS "tgTok"), else Secrets.h
char tgChats[72] = "";                 // up to 3 chat IDs, comma separated: app (NVS "tgChats"), else Secrets.h
bool tgTokenFromApp = false, tgChatsFromApp = false;
char tgBot[40] = "";                   // "@smartsafety_alert_bot", from getMe (shown in the app)
uint32_t tgSentCount = 0;              // messages accepted by Telegram since start-up
uint32_t tgFromSeq = 0;                // events up to this number were logged before the current bot/chats were set: never sent

// Requests from the app, carried out by the task (the web server must never wait for the internet)
volatile bool tgFindReq = false, tgTestReq = false, tgFindBusy = false, tgTestBusy = false;
bool tgFindOk = false, tgTestOk = false;
uint32_t tgFindDone = 0, tgTestDone = 0;   // millis() when finished, 0 = never
String tgFound = "[]";                     // chats that have written to the bot: [{"id","name","type"}]
char tgFindMsg[120] = "", tgTestMsg[160] = "";
unsigned long tgRetryAt = 0;               // after "429 Too Many Requests"

bool cloudConfigured() { return tgToken[0] && tgChats[0]; }
int tgChatCount() { if (!tgChats[0]) return 0; int n = 1; for (const char *p = tgChats; *p; p++) n += *p == ','; return n; }
void cloudKick() { if (cloudTaskHandle) xTaskNotifyGive(cloudTaskHandle); }
String tokenHint() { size_t n = strlen(tgToken); return n > 4 ? String("ends ") + (tgToken + n - 4) : String(""); }

// ---------------- settings ----------------
// Token: "<bot id>:<secret>", e.g. 110201543:AAHdqTcvCH1vGWJxfSeofSAs0K5PALDsaw
bool tgValidToken(const String &t) {
  int c = t.indexOf(':');
  if (c < 5 || c > 15 || t.length() - c < 30 || t.length() > 60) return false;
  for (int i = 0; i < c; i++) if (!isdigit((unsigned char)t[i])) return false;
  for (size_t i = c + 1; i < t.length(); i++) if (!isalnum((unsigned char)t[i]) && t[i] != '_' && t[i] != '-') return false;
  return true;
}
// Chat IDs: up to 3, "512345678" (person), "-1001234567890" (group) or "@channelname". Returns "" if invalid.
String tgCleanChats(String s, String &err) {
  s.replace(" ", ""); s.replace(";", ",");
  String out; int n = 0, start = 0;
  while (start <= (int)s.length()) {
    int e = s.indexOf(',', start); if (e < 0) e = s.length();
    String id = s.substring(start, e);
    start = e + 1;
    if (!id.length()) continue;
    bool ok = id.length() <= 22;
    if (ok && id[0] == '@') { ok = id.length() >= 6; for (size_t i = 1; ok && i < id.length(); i++) ok = isalnum((unsigned char)id[i]) || id[i] == '_'; }
    else if (ok) { size_t i = id[0] == '-' ? 1 : 0; ok = id.length() - i >= 5; for (; ok && i < id.length(); i++) ok = isdigit((unsigned char)id[i]); }
    if (!ok) { err = "\"" + id + "\" is not a chat ID (a number such as 512345678, or -100... for a group)"; return ""; }
    if (++n > 3) { err = "At most 3 chat IDs"; return ""; }
    if (out.length()) out += ",";
    out += id;
  }
  return out;
}
// Start from the newest event whenever the bot or the chats change: old history is never replayed
static void tgStartFromNow() {
  evSynced = tgFromSeq = evSeq;
  prefs.putUInt("tgSync", evSynced); prefs.putUInt("tgFrom", tgFromSeq);
  cloud.lastError[0] = 0; cloud.pendingEvents = 0;
}

void telegramLoad() {
  String t = prefs.getString("tgTok", ""), c = prefs.getString("tgChats", "");
  tgTokenFromApp = t.length() > 0; tgChatsFromApp = c.length() > 0;
  strlcpy(tgToken, tgTokenFromApp ? t.c_str() : TELEGRAM_BOT_TOKEN, sizeof(tgToken));
  String err;
  strlcpy(tgChats, tgChatsFromApp ? c.c_str() : tgCleanChats(TELEGRAM_CHAT_IDS, err).c_str(), sizeof(tgChats));
  if (tgToken[0] && !tgValidToken(tgToken)) {
    Serial.println("[TELEGRAM] the token in Secrets.h is not in the right format; ignored");
    tgToken[0] = 0;
  }
  if (!prefs.isKey("tgSync")) tgStartFromNow();  // first start with Telegram: nothing from the past is sent
  else { evSynced = min(prefs.getUInt("tgSync", 0), evSeq); tgFromSeq = min(prefs.getUInt("tgFrom", 0), evSynced); }
  Serial.printf("[TELEGRAM] token %s (%s), chats: %s\n", tgToken[0] ? "set" : "not set",
                tgTokenFromApp ? "app" : tgToken[0] ? "Secrets.h" : "-", tgChats[0] ? tgChats : "none");
}
void telegramSetToken(const String &t) {          // "" = remove the app's token (Secrets.h applies again)
  if (t.length()) prefs.putString("tgTok", t); else prefs.remove("tgTok");
  telegramLoad();
  tgBot[0] = 0;
  tgStartFromNow();
  cloudKick();
}
void telegramSetChats(const String &c) {
  if (c.length()) prefs.putString("tgChats", c); else prefs.remove("tgChats");
  telegramLoad();
  tgStartFromNow();
  cloudKick();
}

// ---------------- small JSON helpers (the Bot API and our own log lines) ----------------
static String jStr(const String &s, const char *key) {
  String k = String("\"") + key + "\":\"";
  int i = s.indexOf(k);
  if (i < 0) return "";
  i += k.length();
  int e = i;
  while (e < (int)s.length() && !(s[e] == '"' && s[e - 1] != '\\')) e++;
  return s.substring(i, e);
}
static bool jNum(const String &s, const char *key, double &v) {   // false when missing or null
  String k = String("\"") + key + "\":";
  int i = s.indexOf(k);
  if (i < 0) return false;
  i += k.length();
  if (s.startsWith("null", i)) return false;
  v = strtod(s.c_str() + i, nullptr);
  return true;
}
static String tgEsc(const String &s) {             // text for a JSON string, keeps line breaks
  String o; o.reserve(s.length() + 16);
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if (c == '\n') o += "\\n";
    else if ((uint8_t)c >= 0x20) o += c;
  }
  return o;
}

// ---------------- Bot API call ----------------
// Returns the HTTP code (negative = no connection). resp holds Telegram's answer, or the reason.
// The address contains the token, so it is never printed.
static int tgCall(const char *method, const String &json, String &resp) {
  if (ESP.getMaxAllocHeap() < 36000) {             // an HTTPS connection needs about 30-40 KB in one piece
    resp = "low memory for HTTPS (" + String(ESP.getMaxAllocHeap() / 1024) + " KB)";
    return -2;
  }
  NetworkClientSecure tls;
  tls.useBuiltinCACertBundle();                    // verify Telegram's certificate (no setInsecure)
  HTTPClient http;
  http.setReuse(false);
  http.setTimeout(15000);
  if (!http.begin(tls, String("https://api.telegram.org/bot") + tgToken + "/" + method)) { resp = "bad address"; return -1; }
  int code;
  if (json.length()) { http.addHeader("Content-Type", "application/json"); code = http.POST(json); }
  else code = http.GET();
  resp = code > 0 ? http.getString() : String("cannot reach Telegram: ") + http.errorToString(code);
  http.end();
  Serial.printf("[TELEGRAM] %s -> %d\n", method, code);
  return code;
}
static String tgReason(int code, const String &resp, const String &chat) {
  String d = jStr(resp, "description");
  if (code < 0) return resp;
  if (code == 401 || code == 404) return "bot token not accepted: copy it again from @BotFather";
  if (code == 400 && d.indexOf("chat not found") >= 0) return "chat " + chat + " not found: open the bot and press Start";
  if (code == 403) return "chat " + chat + ": " + (d.indexOf("blocked") >= 0 ? "the bot was blocked" : "press Start on the bot first");
  if (code == 409) return "a webhook is set on this bot; remove it to use it here";
  if (code == 429) return "Telegram asked to slow down";
  return "HTTP " + String(code) + (d.length() ? ": " + d.substring(0, 60) : String(""));
}

// Sends one message (and optionally a map pin) to every chat.
// 0 = accepted for at least one chat, 1 = temporary problem (try again later), 2 = refused everywhere (settings)
static int tgSendAll(const String &text, bool pin, double lat, double lon, uint16_t accM) {
  int ok = 0, temp = 0;
  String chats = tgChats, resp, lastErr;
  int start = 0;
  while (start < (int)chats.length()) {
    int e = chats.indexOf(',', start); if (e < 0) e = chats.length();
    String id = chats.substring(start, e);
    start = e + 1;
    String body = "{\"chat_id\":\"" + id + "\",\"text\":\"" + tgEsc(text) + "\",\"disable_web_page_preview\":true}";
    int code = tgCall("sendMessage", body, resp);
    if (code == 200 && resp.indexOf("\"ok\":true") >= 0) {
      ok++; tgSentCount++;
      if (pin) {
        char b[200];
        snprintf(b, sizeof(b), "{\"chat_id\":\"%s\",\"latitude\":%.6f,\"longitude\":%.6f%s}", id.c_str(), lat, lon,
                 accM ? (String(",\"horizontal_accuracy\":") + String(min<uint16_t>(accM, 1500))).c_str() : "");
        tgCall("sendLocation", String(b), resp);  // the text already carries the map link
      }
      continue;
    }
    lastErr = tgReason(code, resp, id);
    if (code == 401 || code == 404) { snprintf(cloud.lastError, sizeof(cloud.lastError), "%s", lastErr.c_str()); return 2; }
    if (code == 429) { double ra = 30; jNum(resp, "retry_after", ra); tgRetryAt = millis() + (unsigned long)(ra * 1000) + 500; temp++; }
    else if (code == 400 || code == 403) { /* this chat refused; the others still get it */ }
    else temp++;
  }
  if (lastErr.length()) snprintf(cloud.lastError, sizeof(cloud.lastError), "%s", lastErr.c_str());
  if (ok) return 0;
  return temp ? 1 : 2;
}

// ---------------- messages ----------------
static const char *const TG_TYPES[] = {"DANGER_CONFIRMED", "BOTH_PATHWAYS_CONFIRMED", "LOCATION_UPDATE_SMS", "ALERT_ACKNOWLEDGED",
                                       "ALERT_CANCELLED", "ZONE_ENTER", "ZONE_EXIT", "SYSTEM_START"};
bool tgForwarded(const String &type) { for (auto t : TG_TYPES) if (type == t) return true; return false; }
bool tgForwardedType(uint8_t ev) {
  return ev == EV_DANGER || ev == EV_BOTH || ev == EV_LOCATION_SMS || ev == EV_ACKNOWLEDGED || ev == EV_CANCELLED ||
         ev == EV_ZONE_ENTER || ev == EV_ZONE_EXIT || ev == EV_SYSTEM_START;
}

static String tgWhen(uint32_t t) {
  if (!t) return "time not set";
  char hm[12]; localTimeStr(hm, sizeof(hm), t, false);
  time_t lt = (time_t)t + settings.tzMin * 60; struct tm m; gmtime_r(&lt, &m);
  char b[28]; snprintf(b, sizeof(b), "%s on %02d/%02d", hm, m.tm_mday, m.tm_mon + 1);
  return b;
}
static String tgLocation(const String &ev, bool &pin, double &lat, double &lon, uint16_t &acc) {
  String src = jStr(ev, "loc");
  double a = 0;
  pin = jNum(ev, "lat", lat) && jNum(ev, "lon", lon) && src != "NONE" && !(fabs(lat) < 0.0001 && fabs(lon) < 0.0001);
  jNum(ev, "acc", a); acc = (uint16_t)a;
  if (!pin) return "Location: not available (no GPS fix yet).";
  char place[40] = ""; placeSms(lat, lon, place, sizeof(place));
  char link[80]; snprintf(link, sizeof(link), "https://maps.google.com/?q=%.6f,%.6f", lat, lon);
  String near = place[0] ? String(", near ") + place : String("");
  if (src == "CELL") return "Location: APPROXIMATE (cell tower)" + (acc ? String(", within about ") + acc + " m" : String("")) + ".\n" + link;
  if (ev.indexOf("\"fresh\":true") >= 0) return "Location: GPS, accuracy " + String(acc) + " m" + near + ".\n" + link;
  return "Location: last known GPS position (not current)" + near + ".\n" + link;
}
static String tgTriggerWords(const String &src) {
  if (src == "BUTTON") return "the panic button";
  if (src == "VOICE+VIB") return "a shout with vibration";
  if (src == "BOTH PATHS") return "the panic button and a shout with vibration";
  return "the band";
}

// Builds the message for one log record. False = this event is not sent to Telegram.
static bool tgBuild(const String &ev, String &text, bool &pin, double &lat, double &lon, uint16_t &acc) {
  String type = jStr(ev, "type");
  if (!tgForwarded(type)) return false;
  double tv = 0; jNum(ev, "t", tv);
  uint32_t t = (uint32_t)tv;
  String name = smsName(), when = tgWhen(t), note = jStr(ev, "note");
  pin = false;
  if (type == "DANGER_CONFIRMED") {
    text = "SOS: " + name + "\nDanger confirmed by " + tgTriggerWords(jStr(ev, "src")) + " at " + when + ".\n" +
           tgLocation(ev, pin, lat, lon, acc);
    if (settings.smsEnabled && contactCount()) text += "\nSMS alerts are also going to the saved contacts.";
    text += "\nThis device does not contact emergency services.";
  } else if (type == "BOTH_PATHWAYS_CONFIRMED") {
    text = "Update for " + name + ": the panic button was also pressed during this alert (" + when + ").";
  } else if (type == "LOCATION_UPDATE_SMS") {
    text = "Better location for " + name + " (" + when + "):\n" + tgLocation(ev, pin, lat, lon, acc);
  } else if (type == "ALERT_ACKNOWLEDGED") {
    text = "The alert for " + name + " was acknowledged " + (note.length() ? note + " " : String("")) + "at " + when + ".";
  } else if (type == "ALERT_CANCELLED") {
    text = "FALSE ALARM: the alert for " + name + " was marked as a false alarm at " + when + ".";
  } else if (type == "ZONE_ENTER" || type == "ZONE_EXIT") {
    text = name + (type == "ZONE_ENTER" ? " entered " : " left ") + (note.length() ? note : String("a safe zone")) + " (safe zone) at " + when + ".";
  } else {                                          // SYSTEM_START: "fw 1.2.0, log ok, after brownout"
    int a = note.indexOf("after ");
    text = "Secondary unit of " + name + " started" + (a >= 0 ? " (" + note.substring(a) + ")" : String("")) +
           ". Telegram messages are on.";
  }
  uint32_t now = nowEpoch();
  if (t && now > t + 180) text += "\n(Sent late: the secondary unit had no internet at " + tgWhen(t) + ".)";
  return true;
}

// Events not yet sent that will be sent (shown as "pending" on the LCD and in the app)
static uint32_t tgCountPending() {
  String evs; int n = 0;
  readAfter(EV_FILE, EV_OLD, evSynced, 40, evs, n);
  uint32_t c = 0;
  for (auto t : TG_TYPES) { int i = 0; String k = String("\"type\":\"") + t + "\""; while ((i = evs.indexOf(k, i)) >= 0) { c++; i += k.length(); } }
  return c;
}

// ---------------- app requests: find chat IDs, send a test ----------------
static bool tgGetMe(String &err) {
  String resp;
  int code = tgCall("getMe", "", resp);
  if (code != 200 || resp.indexOf("\"ok\":true") < 0) { err = tgReason(code, resp, ""); return false; }
  snprintf(tgBot, sizeof(tgBot), "@%s", jStr(resp, "username").c_str());
  return true;
}
static void tgFind() {
  String err, resp;
  tgFindOk = false;
  if (!tgGetMe(err)) { snprintf(tgFindMsg, sizeof(tgFindMsg), "%s", err.c_str()); return; }
  int code = tgCall("getUpdates?limit=30&timeout=0", "", resp);
  if (code != 200 || resp.indexOf("\"ok\":true") < 0) { snprintf(tgFindMsg, sizeof(tgFindMsg), "%s", tgReason(code, resp, "").c_str()); return; }
  String list = "[", ids = ",";
  int i = 0, n = 0;
  while ((i = resp.indexOf("\"chat\":{\"id\":", i)) >= 0 && n < 8) {
    int e = resp.indexOf('}', i);
    String obj = resp.substring(i, e < 0 ? resp.length() : e);
    i += 13;
    String id = String((long long)strtoll(obj.c_str() + 13, nullptr, 10));
    if (ids.indexOf("," + id + ",") >= 0) continue;
    ids += id + ",";
    String name = jStr(obj, "title"); if (!name.length()) name = jStr(obj, "first_name") + (jStr(obj, "last_name").length() ? " " + jStr(obj, "last_name") : String(""));
    if (n++) list += ",";
    list += "{\"id\":\"" + id + "\",\"name\":\"" + name + "\",\"type\":\"" + jStr(obj, "type") + "\"}";
  }
  tgFound = list + "]";
  tgFindOk = true;
  snprintf(tgFindMsg, sizeof(tgFindMsg), n ? "%d chat(s) found for %s" : "No messages yet. Open %s in Telegram, press Start, then try again.", n, tgBot);
}
static void tgTest() {
  String err;
  tgTestOk = false;
  if (!tgGetMe(err)) { snprintf(tgTestMsg, sizeof(tgTestMsg), "%s", err.c_str()); return; }
  if (!tgChats[0]) { snprintf(tgTestMsg, sizeof(tgTestMsg), "Bot %s works. Add a chat ID to send messages.", tgBot); tgTestOk = true; return; }
  String text = "Test from the Smart Safety secondary unit of " + String(smsName()) + " (" + tgWhen(nowEpoch()) + "). Telegram messages work.";
  cloud.lastError[0] = 0;
  int r = tgSendAll(text, false, 0, 0, 0);
  tgTestOk = r == 0;
  if (r == 0) { cloud.lastOkEpoch = nowEpoch(); snprintf(tgTestMsg, sizeof(tgTestMsg), "Sent by %s.%s%s", tgBot, cloud.lastError[0] ? " Not every chat: " : "", cloud.lastError); }
  else snprintf(tgTestMsg, sizeof(tgTestMsg), "Not sent: %s", cloud.lastError[0] ? cloud.lastError : "no answer from Telegram");
}

// ---------------- the task ----------------
static void cloudTask(void *) {
  uint32_t waitMs = 5000, backoff = 15000;
  for (;;) {
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(waitMs));
    bool online = WiFi.status() == WL_CONNECTED;
    if (tgFindReq || tgTestReq) {
      bool find = tgFindReq;
      tgFindReq = false; tgTestReq = false;
      char *msg = find ? tgFindMsg : tgTestMsg;
      if (!tgToken[0]) snprintf(msg, 120, "Add the bot token first");
      else if (!online) snprintf(msg, 120, "The secondary unit is not on an internet Wi-Fi yet");
      else if (gsmSmsBusy()) { if (find) tgFindReq = true; else tgTestReq = true; waitMs = 2000; continue; }   // after the SMS
      else if (find) tgFind(); else tgTest();
      if (find) { tgFindBusy = false; tgFindDone = millis(); } else { tgTestBusy = false; tgTestDone = millis(); }
    }
    if (!cloudConfigured()) { cloud.state = CLOUD_OFF; cloud.pendingEvents = 0; waitMs = 10000; continue; }
    if (!online) { cloud.state = CLOUD_OFFLINE; cloud.pendingEvents = tgCountPending(); waitMs = 10000; continue; }
    if (gsmSmsBusy()) { waitMs = 2000; continue; }            // SMS first; Telegram a moment later
    if (tgRetryAt && (long)(millis() - tgRetryAt) < 0) { waitMs = 2000; continue; }
    tgRetryAt = 0;

    String evs; int n = 0;
    readAfter(EV_FILE, EV_OLD, evSynced, 15, evs, n);
    if (n == 0) {
      if (evSynced < evSeq) { evSynced = evSeq; prefs.putUInt("tgSync", evSynced); }   // records rotated away
      cloud.state = CLOUD_SYNCED; cloud.pendingEvents = 0; waitMs = 30000; continue;
    }
    bool stop = false;
    int pos = 0;
    uint32_t before = evSynced;
    while (pos < (int)evs.length() && !stop) {
      int end = evs.indexOf("},{\"seq\":", pos);
      String rec = end < 0 ? evs.substring(pos) : evs.substring(pos, end + 1);
      pos = end < 0 ? evs.length() : end + 2;
      double sv = 0; jNum(rec, "seq", sv);
      String text; bool pin; double lat = 0, lon = 0; uint16_t acc = 0;
      if (tgBuild(rec, text, pin, lat, lon, acc)) {
        cloud.state = CLOUD_PENDING;
        int r = tgSendAll(text, pin, lat, lon, acc);
        if (r != 0) {
          stop = true;
          cloud.state = CLOUD_FAILED;
          if (!cloud.lastError[0]) snprintf(cloud.lastError, sizeof(cloud.lastError), "no answer from Telegram");
          Serial.printf("[TELEGRAM] not sent (%s), retry in %lu s\n", cloud.lastError, (unsigned long)backoff / 1000);
          break;
        }
        cloud.lastOkEpoch = nowEpoch();
        evSynced = (uint32_t)sv; prefs.putUInt("tgSync", evSynced);
        vTaskDelay(pdMS_TO_TICKS(1000));                // Telegram: about 1 message per second per chat
        continue;
      }
      evSynced = (uint32_t)sv;
    }
    if (evSynced != before) prefs.putUInt("tgSync", evSynced);
    if (stop) { waitMs = tgRetryAt ? 2000 : backoff; backoff = min<uint32_t>(backoff * 2, 300000); continue; }
    backoff = 15000;
    cloud.pendingEvents = tgCountPending();
    bool more = evSynced < evSeq;
    cloud.state = more ? CLOUD_PENDING : CLOUD_SYNCED;
    if (!more) cloud.lastError[0] = 0;
    waitMs = more ? 500 : 30000;
  }
}

void cloudBegin() { telegramLoad(); xTaskCreatePinnedToCore(cloudTask, "telegram", 16384, nullptr, 1, &cloudTaskHandle, 0); }
