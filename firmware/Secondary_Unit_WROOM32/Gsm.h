#pragma once
// A9 GSM/GPRS driver (your module is a plain A9: NO GPS inside).
// Fully non-blocking: one AT command in flight, checked every loop, so the alert logic,
// ESP-NOW and the LCD never wait for the modem.
// Jobs, in priority order: hang up a locate call  >  SMS  >  cell-tower location (AT+LOCATION=1)  >  status polling.
// Incoming (unsolicited) lines are read all the time: SMS from saved contacts (WHERE / STATUS), calls from
// saved contacts (rejected, then answered by SMS) and network delivery reports for the SMS this device sent.
#include "HubState.h"
#include "Storage.h"

// A9 UTX -> GPIO18 (direct: 2.8 V reads as HIGH). GPIO19 -> 10k -> A9 URX, and A9 URX -> 10k -> 10k -> GND
// (3.3 V x 20k / 30k = 2.2 V, safe for the A9's 2.8 V input). Never TX0/RX0: that is the USB serial line.
const int PIN_A9_RX = 18, PIN_A9_TX = 19;     // ESP32 RX <- A9 UTX, ESP32 TX -> divider -> A9 URX
#define A9_PWR_PIN -1                          // optional power-key transistor, see README (-1 = use the board's own button)
HardwareSerial A9(1);

enum AtExpect : uint8_t { EXP_OK, EXP_PROMPT };
enum AtTag : uint8_t { T_PING, T_INIT, T_CPIN, T_CREG, T_CSQ, T_COPS, T_SMS_HEAD, T_SMS_BODY, T_CGATT, T_CGDCONT, T_CGACT, T_LOC, T_HANGUP };

struct AtSlot {
  bool busy = false;
  String resp;
  unsigned long deadline = 0;
  uint8_t expect = EXP_OK, tag = 0;
} at;

struct SmsJob {
  bool used = false;
  char number[20];
  char text[161];
  uint8_t kind;          // 0 alert, 1 location follow-up, 2 cancel notice, 3 test, 4 location reply, 5 status reply
  uint8_t tries = 0;
  unsigned long notBefore = 0;
};
SmsJob smsQ[6];
int smsActive = -1;
// True while an SMS is queued or being sent. The cloud upload waits meanwhile, so the ESP32's Wi-Fi
// transmit current does not add to the A9's 2 A transmit bursts on the same 5 V rail.
bool gsmSmsBusy();
void smsResult(const SmsJob &job, bool ok, const char *err);   // implemented by the alert manager

// Delivery reports: the network answers each sent SMS with a status (0 = delivered to the phone).
// "Delivered" is only ever shown after such a report. Without one, the SMS stays "sent" (accepted by the network).
struct SentSms { bool used = false; uint8_t mr = 0, kind = 0; char number[20] = ""; uint32_t ref = 0; unsigned long at = 0; };
SentSms sentQ[8];
void smsDelivered(const SentSms &s, bool delivered, int status);   // implemented by the alert manager
void onSmsReceived(const char *from, const char *text);            // implemented by the alert manager
void onCallFrom(const char *from);                                  // implemented by the alert manager
bool hangupWanted = false;
void gsmHangup() { hangupWanted = true; }
uint32_t a9Baud = 115200;

enum GsmPhase : uint8_t { P_POWER, P_PROBE, P_INIT, P_READY };
GsmPhase phase = P_POWER;
unsigned long phaseAt = 0, nextPollAt = 0, nextCopsAt = 0, nextCellAt = 0;
uint8_t probeTries = 0, initStep = 0, pollStep = 0, cellStep = 0;
bool cellWanted = false;

// CSMP 49 = request a delivery report. CLIP 1 = show the caller's number. CNMI 2,2,0,1 = new SMS and delivery
// reports are sent straight to the ESP32 (nothing piles up on the SIM). CMGD 1,4 = clear SMS already stored.
const char *const INIT_CMDS[] = {"ATE0", "AT+CMEE=2", "AT+CMGF=1", "AT+CSCS=\"GSM\"", "AT+CSMP=49,167,0,0", "AT+CLIP=1",
                                 "AT+CNMI=2,2,0,1,0", "AT+CMGD=1,4"};

// ---------------- unsolicited lines (URC) ----------------
static char urcLine[200];
static uint8_t urcLen = 0;
static bool cmtBody = false;
static char cmtFrom[24] = "";
static void quoted(const char *line, char *out, size_t n) {   // first "..." in a line
  out[0] = 0;
  const char *a = strchr(line, '"'); if (!a) return;
  const char *b = strchr(a + 1, '"'); if (!b) return;
  size_t len = min((size_t)(b - a - 1), n - 1); memcpy(out, a + 1, len); out[len] = 0;
}
static void onDeliveryReport(const char *line) {             // +CDS: <fo>,<mr>,"<ra>",<tora>,"<scts>","<dt>",<st>
  int mr = -1; const char *p = strchr(line, ',');
  if (p) mr = atoi(p + 1);
  const char *last = strrchr(line, ',');
  int st = last ? atoi(last + 1) : -1;
  if (mr < 0 || st < 0) return;
  for (auto &s : sentQ) if (s.used && s.mr == mr) {
    if (st == 0) { smsDelivered(s, true, st); s.used = false; }
    else if (st >= 64) { smsDelivered(s, false, st); s.used = false; }   // 32..63 = network still trying
    return;
  }
}
// Returns true when the line was an unsolicited message (and must not be read as a command reply).
static bool handleUrc(const char *line) {
  if (cmtBody) { cmtBody = false; onSmsReceived(cmtFrom, line); return true; }
  if (!strncmp(line, "+CMT:", 5)) { quoted(line, cmtFrom, sizeof(cmtFrom)); cmtBody = true; return true; }
  if (!strncmp(line, "+CLIP:", 6)) { char n[24]; quoted(line, n, sizeof(n)); if (n[0]) onCallFrom(n); return true; }
  if (!strcmp(line, "RING") || !strcmp(line, "NO CARRIER") || !strncmp(line, "+CIEV:", 6)) return true;
  if (!strncmp(line, "+CDS:", 5)) { onDeliveryReport(line); return true; }
  return false;
}
static void feedA9(char c, bool collecting) {                // every byte from the A9 goes through here
  if (collecting && at.resp.length() < 600) at.resp += c;
  if (c == '\n' || c == '\r') {
    if (!urcLen) return;
    urcLine[urcLen] = 0;
    urcLen = 0;
    if (handleUrc(urcLine) && collecting) at.resp.replace(urcLine, "");   // keep replies clean
  } else if (urcLen < sizeof(urcLine) - 1) urcLine[urcLen++] = c;
}

void atSend(const String &cmd, uint32_t timeoutMs, uint8_t tag, uint8_t expect = EXP_OK) {
  while (A9.available()) feedA9(A9.read(), false);   // unsolicited lines are still handled, never dropped
  at.busy = true;
  at.resp = "";
  at.tag = tag;
  at.expect = expect;
  at.deadline = millis() + timeoutMs;
  A9.print(cmd);
  A9.print("\r");
}

void gsmBegin() {
  a9Baud = prefs.getUInt("a9baud", 115200);            // last speed that worked; 115200 and 9600 are both tried
  A9.begin(a9Baud, SERIAL_8N1, PIN_A9_RX, PIN_A9_TX);
#if A9_PWR_PIN >= 0
  pinMode(A9_PWR_PIN, OUTPUT);
  digitalWrite(A9_PWR_PIN, HIGH);   // transistor pulls PWR_KEY low...
  delay(2500);
  digitalWrite(A9_PWR_PIN, LOW);    // ...for 2.5 s, then releases it
#endif
  phase = P_POWER;
  phaseAt = millis();
}

void gsmRequestCellLocation() { cellWanted = true; }

bool queueSms(const char *number, const char *text, uint8_t kind) {
  for (auto &j : smsQ) if (!j.used) {
    j.used = true;
    strlcpy(j.number, number, sizeof(j.number));
    strlcpy(j.text, text, sizeof(j.text));
    j.kind = kind; j.tries = 0; j.notBefore = 0;
    return true;
  }
  return false;
}

static void setBars() {
  uint8_t c = gsm.csq;
  gsm.bars = c == 99 ? 0 : c >= 20 ? 4 : c >= 15 ? 3 : c >= 10 ? 2 : c >= 5 ? 1 : 0;
}

static void setGsmState(uint8_t s) {
  if (s == gsm.state) return;
  bool wasReg = gsm.state == GSM_REGISTERED;
  gsm.state = s;
  if (s == GSM_REGISTERED) { logEvent(EV_GSM_REGISTERED, [] { HubEvent e; strlcpy(e.note, gsm.op, sizeof(e.note)); return e; }()); nextCellAt = millis() + 5000; }
  else if (wasReg) logEvent(EV_GSM_LOST, [] { HubEvent e; strlcpy(e.note, gsmStateName(gsm.state), sizeof(e.note)); return e; }());
}

static void opName(const String &num) {          // MCC/MNC -> brand
  if (num == "62130") strcpy(gsm.op, "MTN NG");
  else if (num == "62120") strcpy(gsm.op, "AIRTEL NG");
  else if (num == "62150") strcpy(gsm.op, "GLO NG");
  else if (num == "62160") strcpy(gsm.op, "9MOBILE");
  else strlcpy(gsm.op, num.c_str(), sizeof(gsm.op));
}

static void cellDone(bool ok, const char *err) {
  cellStep = 0;
  cellWanted = false;
  nextCellAt = millis() + (ok ? 10UL : 5UL) * 60000;
  if (!ok) strlcpy(gsm.lastError, err, sizeof(gsm.lastError));
}

static void handleResult(uint8_t tag, bool ok, const String &r) {
  switch (tag) {
    case T_PING:
      if (ok) {
        phase = P_INIT; initStep = 0;
        Serial.printf("[GSM] A9 answered at %lu baud\n", (unsigned long)a9Baud);
        if (prefs.getUInt("a9baud", 115200) != a9Baud) prefs.putUInt("a9baud", a9Baud);
      }
      break;
    case T_INIT:
      initStep++;
      if (initStep >= sizeof(INIT_CMDS) / sizeof(INIT_CMDS[0])) { phase = P_READY; nextPollAt = millis(); setGsmState(GSM_SEARCHING); }
      break;
    case T_CPIN:
      gsm.sim = ok && r.indexOf("READY") >= 0;
      if (!gsm.sim) { setGsmState(GSM_NO_SIM); pollStep = 0; nextPollAt = millis() + 10000; }
      else pollStep = 1;
      break;
    case T_CREG: {
      int i = r.indexOf("+CREG:");
      int stat = -1;
      if (i >= 0) { int c = r.indexOf(',', i); stat = (c > 0 ? r.substring(c + 1) : r.substring(i + 6)).toInt(); }
      setGsmState(stat == 1 || stat == 5 ? GSM_REGISTERED : GSM_SEARCHING);
      pollStep = 2;
      break;
    }
    case T_CSQ: {
      int i = r.indexOf("+CSQ:");
      gsm.csq = i >= 0 ? r.substring(i + 5).toInt() : 99;
      setBars();
      pollStep = 0;
      nextPollAt = millis() + 10000;
      break;
    }
    case T_COPS: {
      int q1 = r.indexOf('"'), q2 = r.indexOf('"', q1 + 1);
      if (q1 >= 0 && q2 > q1) opName(r.substring(q1 + 1, q2));
      nextCopsAt = millis() + 300000;
      break;
    }
    case T_SMS_HEAD:
      if (ok) {                                     // got the "> " prompt: send the text, end with Ctrl+Z
        A9.print(smsQ[smsActive].text);
        A9.write(0x1A);
        at.busy = true; at.resp = ""; at.tag = T_SMS_BODY; at.expect = EXP_OK; at.deadline = millis() + 60000;
      } else {
        A9.write(0x1B);                             // abort the half-started SMS
        SmsJob &j = smsQ[smsActive];
        String err = r.indexOf("CMS ERROR") >= 0 ? r.substring(r.indexOf("CMS ERROR")) : String("no prompt");
        err.trim();
        if (++j.tries < 2) { j.notBefore = millis() + 15000; }
        else { smsResult(j, false, err.c_str()); j.used = false; }
        smsActive = -1;
      }
      break;
    case T_SMS_BODY: {
      SmsJob &j = smsQ[smsActive];
      bool sent = ok && r.indexOf("+CMGS") >= 0;
      if (sent) {                                   // remember the message reference for its delivery report
        int k = r.indexOf("+CMGS:");
        SentSms *slot = &sentQ[0];
        for (auto &x : sentQ) { if (!x.used) { slot = &x; break; } if (x.at < slot->at) slot = &x; }
        slot->used = true; slot->mr = (uint8_t)r.substring(k + 6).toInt(); slot->kind = j.kind; slot->at = millis();
        strlcpy(slot->number, j.number, sizeof(slot->number));
        slot->ref = j.kind <= 1 ? alertNow.logSeq : 0;
      }
      String err = r.indexOf("CMS ERROR") >= 0 ? r.substring(r.indexOf("CMS ERROR")) : String(sent ? "" : "timeout");
      err.trim();
      if (sent || ++j.tries >= 2) { smsResult(j, sent, err.c_str()); j.used = false; }
      else j.notBefore = millis() + 15000;          // one retry after 15 s
      smsActive = -1;
      break;
    }
    case T_HANGUP: break;
    case T_CGATT:   if (ok) cellStep = 2; else cellDone(false, "GPRS attach failed"); break;
    case T_CGDCONT: if (ok) cellStep = 3; else cellDone(false, "APN rejected"); break;
    case T_CGACT:   if (ok) { gsm.gprs = true; cellStep = 4; } else cellDone(false, "data session failed"); break;
    case T_LOC: {
      double la = 0, lo = 0;
      bool good = false;
      int start = 0;
      while (start < (int)r.length()) {            // find a "lat,lon" line in the reply
        int e = r.indexOf('\n', start);
        if (e < 0) e = r.length();
        String line = r.substring(start, e);
        line.trim();
        if (sscanf(line.c_str(), "%lf,%lf", &la, &lo) == 2 && fabs(la) <= 90 && fabs(lo) <= 180 && (fabs(la) > 0.01 || fabs(lo) > 0.01)) { good = true; break; }
        start = e + 1;
      }
      if (ok && good) {
        cellLoc.src = LOC_CELL;
        cellLoc.lat = la; cellLoc.lon = lo;
        cellLoc.accM = 0;                          // the A9 does not report accuracy: shown as "approximate"
        cellLoc.atMs = millis();
        cellLoc.epoch = nowEpoch();
        Serial.printf("[GSM] cell location %.5f, %.5f (approximate)\n", la, lo);
        cellDone(true, "");
      } else cellDone(false, "cell location unavailable");
      break;
    }
  }
}

void gsmTask() {
  unsigned long now = millis();
  // 1) finish the command in flight
  if (at.busy) {
    while (A9.available()) feedA9(A9.read(), true);
    bool done = false, ok = false;
    if (at.expect == EXP_PROMPT && at.resp.indexOf('>') >= 0) { done = ok = true; }
    else if (at.resp.indexOf("\nOK") >= 0 || at.resp.startsWith("OK")) { done = ok = true; }
    else if (at.resp.indexOf("ERROR") >= 0) { done = true; }
    else if ((long)(now - at.deadline) > 0) { done = true; }
    if (!done) return;
    at.busy = false;
    handleResult(at.tag, ok, at.resp);
    return;
  }
  while (A9.available()) feedA9(A9.read(), false);   // idle: unsolicited lines (SMS, calls, delivery reports)

  switch (phase) {
    case P_POWER:                                 // the A9 needs a few seconds after power-up
      if ((long)(now - phaseAt) > 4000) { phase = P_PROBE; probeTries = 0; }
      return;
    case P_PROBE:
      if (now - phaseAt < 1000) return;
      phaseAt = now;
      if (++probeTries > 30) { setGsmState(GSM_ERROR); strcpy(gsm.lastError, "A9 not answering"); phase = P_POWER; phaseAt = now + 26000; return; }
      if (probeTries % 4 == 0) {                    // no answer: try the other speed (115200 <-> 9600)
        a9Baud = a9Baud == 115200 ? 9600 : 115200;
        A9.updateBaudRate(a9Baud);
      }
      atSend("AT", 800, T_PING);
      return;
    case P_INIT:
      atSend(INIT_CMDS[initStep], 5000, T_INIT);
      return;
    case P_READY: break;
  }

  // 1b) a saved contact called to locate: reject the call first, the reply SMS follows
  if (hangupWanted) { hangupWanted = false; atSend("ATH", 5000, T_HANGUP); return; }

  // 2) SMS first: an emergency message never waits behind anything else
  if (gsm.state == GSM_REGISTERED) {
    for (int i = 0; i < 6; i++) {
      if (smsQ[i].used && now >= smsQ[i].notBefore) {
        smsActive = i;
        atSend(String("AT+CMGS=\"") + smsQ[i].number + "\"", 8000, T_SMS_HEAD, EXP_PROMPT);
        return;
      }
    }
  }

  // 3) cell-tower location (only when GPS has no fix)
  bool wantCell = settings.cellLocation && settings.apn[0] && gsm.state == GSM_REGISTERED && !gpsFresh &&
                  (cellWanted || now >= nextCellAt);
  if (cellStep || wantCell) {
    switch (cellStep) {
      case 0: case 1: cellStep = 1; atSend("AT+CGATT=1", 25000, T_CGATT); return;
      case 2: atSend(String("AT+CGDCONT=1,\"IP\",\"") + settings.apn + "\"", 5000, T_CGDCONT); return;
      case 3: if (gsm.gprs) { cellStep = 4; break; } atSend("AT+CGACT=1,1", 40000, T_CGACT); return;
      case 4: atSend("AT+LOCATION=1", 40000, T_LOC); return;
    }
  }

  // 4) status polling every 10 s: SIM -> registration -> signal
  if (now >= nextPollAt || pollStep) {
    if (pollStep == 0) atSend("AT+CPIN?", 3000, T_CPIN);
    else if (pollStep == 1) atSend("AT+CREG?", 3000, T_CREG);
    else atSend("AT+CSQ", 3000, T_CSQ);
    return;
  }
  if (gsm.state == GSM_REGISTERED && now >= nextCopsAt) atSend("AT+COPS?", 10000, T_COPS);
}

bool gsmSmsBusy() {
  if (smsActive >= 0) return true;
  for (auto &j : smsQ) if (j.used) return true;
  return false;
}
