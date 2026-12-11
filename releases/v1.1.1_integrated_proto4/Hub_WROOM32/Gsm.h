#pragma once
// A9 GSM/GPRS driver (your module is a plain A9: NO GPS inside).
// Fully non-blocking: one AT command in flight, checked every loop, so the alert logic,
// ESP-NOW and the LCD never wait for the modem.
// SMS has priority between commands. Optional cell commands can take up to 40 seconds.
// Cell location is OFF by default; GPS and SMS do not require a data APN.
#include "HubState.h"
#include "Storage.h"

const int PIN_A9_RX = 26, PIN_A9_TX = 27;     // ESP32 RX <- A9 UTX, ESP32 TX -> A9 URX (use appropriate 3.3V/2.8V UART level conversion)
#define A9_PWR_PIN -1                          // optional power-key transistor, see README (-1 = use the board's own button)
HardwareSerial A9(1);

enum AtExpect : uint8_t { EXP_OK, EXP_PROMPT };
enum AtTag : uint8_t { T_PING, T_INIT, T_CPIN, T_CREG, T_CSQ, T_COPS, T_SMS_HEAD, T_SMS_BODY, T_CGATT, T_CGDCONT, T_CGACT, T_LOC };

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
  uint8_t kind;          // 0 alert, 1 location follow-up, 2 cancel notice, 3 test
  uint32_t ref = 0;
  uint8_t trigger = TRIG_NONE;
  unsigned long created = 0;
  bool cancelled = false;
  uint8_t tries = 0;
  unsigned long notBefore = 0;
};
const int SMS_CAPACITY = 12;
SmsJob smsQ[SMS_CAPACITY];
int smsActive = -1;
void smsResult(const SmsJob &job, bool ok, const char *err);   // implemented by the alert manager

enum GsmPhase : uint8_t { P_POWER, P_PROBE, P_INIT, P_READY };
GsmPhase phase = P_POWER;
unsigned long phaseAt = 0, nextPollAt = 0, nextCopsAt = 0, nextCellAt = 0;
uint8_t probeTries = 0, initStep = 0, initFailures = 0, pollStep = 0, cellStep = 0;
uint8_t commandTimeouts = 0;
String idleLine;
static bool due(unsigned long now, unsigned long when) { return (int32_t)(now - when) >= 0; }
bool cellWanted = false;

const char *const INIT_CMDS[] = {"ATE0", "AT+CMEE=2", "AT+CMGF=1", "AT+CSCS=\"GSM\"", "AT+CSMP=17,167,0,0", "AT+CNMI=0,0,0,0,0"};

void atSend(const String &cmd, uint32_t timeoutMs, uint8_t tag, uint8_t expect = EXP_OK) {
  while (A9.available()) A9.read();
  at.busy = true;
  at.resp = "";
  at.tag = tag;
  at.expect = expect;
  at.deadline = millis() + timeoutMs;
  A9.print(cmd);
  A9.print("\r");
}

void gsmBegin() {
  A9.setRxBufferSize(2048);
  A9.begin(115200, SERIAL_8N1, PIN_A9_RX, PIN_A9_TX);   // A9 default; it also auto-bauds on "AT"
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
  // Keep commands and Ctrl+Z out of user-controlled numbers/text.
  size_t len = strlen(number);
  if (len < 9 || len > 16 || number[0] != '+' || strlen(text) > 160) return false;
  for (size_t i = 1; i < len; ++i) if (number[i] < '0' || number[i] > '9') return false;
  for (const char *c = text; *c; ++c) if ((uint8_t)*c < 32 || (uint8_t)*c > 126) return false;
  for (auto &j : smsQ) if (!j.used) {
    j.used = true;
    strlcpy(j.number, number, sizeof(j.number));
    strlcpy(j.text, text, sizeof(j.text));
    j.kind = kind; j.tries = 0; j.notBefore = millis();
    j.created = millis(); j.ref = kind == 3 ? 0 : alertNow.logSeq;
    j.trigger = kind == 3 ? (uint8_t)TRIG_NONE : alertNow.trigger;
    j.cancelled = false;
    return true;
  }
  return false;
}

// Unsent jobs may be removed. Never reuse the modem's active slot.
void cancelQueuedSms(uint32_t ref) {
  for (int i = 0; i < SMS_CAPACITY; ++i) {
    SmsJob &j = smsQ[i];
    if (!j.used || j.ref != ref || j.kind > 1) continue;
    if (i == smsActive) j.cancelled = true;
    else j.used = false;
  }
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

static String finalError(const String &r) {
  int start = 0;
  while (start < (int)r.length()) {
    int end = r.indexOf('\n', start);
    if (end < 0) break;
    String line = r.substring(start, end); line.trim();
    if (line == "ERROR" || line.startsWith("+CMS ERROR:") || line.startsWith("+CME ERROR:")) return line;
    start = end + 1;
  }
  return "";
}

static void handleResult(uint8_t tag, bool ok, const String &r) {
  switch (tag) {
    case T_PING:
      if (ok) { phase = P_INIT; initStep = initFailures = 0; Serial.println("[GSM] A9 answered"); }
      break;
    case T_INIT:
      if (!ok) {
        snprintf(gsm.lastError, sizeof(gsm.lastError), "init %u failed", initStep);
        if (++initFailures >= 3) {
          setGsmState(GSM_ERROR); phase = P_POWER; phaseAt = millis();
        }
        break;
      }
      initFailures = 0;
      initStep++;
      if (initStep >= sizeof(INIT_CMDS) / sizeof(INIT_CMDS[0])) { phase = P_READY; nextPollAt = millis(); setGsmState(GSM_SEARCHING); }
      break;
    case T_CPIN:
      gsm.sim = false;
      if (ok) {
        int start = r.indexOf("+CPIN:");
        if (start >= 0) {
          int end = r.indexOf('\n', start);
          if (end >= 0) {
            String pin = r.substring(start + 6, end); pin.trim();
            gsm.sim = pin == "READY";
          }
        }
      }
      if (!gsm.sim) { setGsmState(GSM_NO_SIM); pollStep = 0; nextPollAt = millis() + 10000; }
      else pollStep = 1;
      break;
    case T_CREG: {
      int i = r.indexOf("+CREG:");
      int stat = -1;
      if (ok && i >= 0) {
        int mode;
        if (sscanf(r.c_str() + i + 6, "%d,%d", &mode, &stat) != 2)
          sscanf(r.c_str() + i + 6, "%d", &stat);
      }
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
      if (smsQ[smsActive].cancelled) {
        A9.write(0x1B);
        smsQ[smsActive].used = false; smsActive = -1;
      } else if (ok) {                              // got the prompt, submit exactly once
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
      int reference = -1;
      int cmgs = r.indexOf("+CMGS:");
      bool sent = ok && cmgs >= 0 &&
                  sscanf(r.c_str() + cmgs + 6, "%d", &reference) == 1 && reference >= 0;
      if (sent) gsm.lastError[0] = 0;
      String err = finalError(r);
      // After Ctrl+Z a lost response does NOT prove failure. Never retry this job.
      if (!sent && !err.length()) {
        err = "UNKNOWN: submit reply lost";
        // Give late modem output time to drain, then re-probe and reinitialize.
        phase = P_POWER; phaseAt = millis(); setGsmState(GSM_SEARCHING);
      }
      bool cancellationNotice = j.cancelled && (sent || err.startsWith("UNKNOWN")) && settings.smsCancelNotice;
      SmsJob completed = j;
      smsResult(j, sent, err.c_str()); j.used = false;
      if (cancellationNotice) {
        char text[120];
        snprintf(text, sizeof(text), "%s: the earlier SOS was marked as a FALSE ALARM by the owner.", settings.deviceName);
        if (!queueSms(completed.number, text, 2)) {
          completed.kind = 2; smsResult(completed, false, "cancel queue full");
        }
      }
      smsActive = -1;
      break;
    }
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
    while (A9.available()) { char c = A9.read(); if (at.resp.length() >= 600) at.resp.remove(0, 200); at.resp += c; }
    bool done = false, ok = false;
    int start = 0;
    while (start < (int)at.resp.length()) {
      int end = at.resp.indexOf('\n', start);
      if (end < 0) break;  // wait for a complete final response
      String line = at.resp.substring(start, end); line.trim();
      if (line == "OK") { done = true; ok = at.expect == EXP_OK; }
      if (line == "ERROR" || line.startsWith("+CMS ERROR:") || line.startsWith("+CME ERROR:")) { done = true; ok = false; }
      start = end + 1;
    }
    String tail = at.resp.substring(start); tail.trim();
    if (!done && at.expect == EXP_PROMPT && tail == ">") done = ok = true;
    bool timedOut = !done && due(now, at.deadline);
    if (timedOut) done = true;
    if (!done) return;
    at.busy = false;
    uint8_t completedTag = at.tag;
    handleResult(completedTag, ok, at.resp);
    if (timedOut) commandTimeouts++;
    else commandTimeouts = 0;
    if (commandTimeouts >= 3 && !at.busy) {
      commandTimeouts = 0; gsm.sim = false; gsm.gprs = false;
      cellStep = pollStep = 0; setGsmState(GSM_ERROR);
      phase = P_POWER; phaseAt = now;
    }
    return;
  }
  while (A9.available()) {
    char c = A9.read();
    if (c == '\n') {
      idleLine.trim();
      if (idleLine.startsWith("+CREG:")) {
        int stat = -1, mode = 0;
        if (sscanf(idleLine.c_str() + 6, "%d,%d", &mode, &stat) != 2)
          sscanf(idleLine.c_str() + 6, "%d", &stat);
        setGsmState(stat == 1 || stat == 5 ? GSM_REGISTERED : GSM_SEARCHING);
      }
      idleLine = "";
    } else if (idleLine.length() < 120) idleLine += c;
  }
  for (int i = 0; i < SMS_CAPACITY; ++i) {
    if (smsQ[i].used && i != smsActive && now - smsQ[i].created >= 900000UL) {
      smsResult(smsQ[i], false, "expired before submission"); smsQ[i].used = false;
    }
  }

  switch (phase) {
    case P_POWER:                                 // the A9 needs a few seconds after power-up
      if ((long)(now - phaseAt) > 4000) { phase = P_PROBE; probeTries = 0; }
      return;
    case P_PROBE:
      if (now - phaseAt < 1000) return;
      phaseAt = now;
      if (++probeTries > 30) { setGsmState(GSM_ERROR); strcpy(gsm.lastError, "A9 not answering"); phase = P_POWER; phaseAt = now + 26000; return; }
      atSend("AT", 800, T_PING);
      return;
    case P_INIT:
      atSend(INIT_CMDS[initStep], 2000, T_INIT);
      return;
    case P_READY: break;
  }

  // 2) SMS first at command boundaries; never interrupt an already submitted SMS.
  if (gsm.state == GSM_REGISTERED) {
    for (int i = 0; i < SMS_CAPACITY; i++) {
      if (smsQ[i].used && due(now, smsQ[i].notBefore)) {
        smsActive = i;
        atSend(String("AT+CMGS=\"") + smsQ[i].number + "\"", 8000, T_SMS_HEAD, EXP_PROMPT);
        return;
      }
    }
  }

  // 3) cell-tower location (only when GPS has no fix)
  bool wantCell = settings.cellLocation && settings.apn[0] && gsm.state == GSM_REGISTERED && !gpsFresh &&
                  (cellWanted || due(now, nextCellAt));
  if (cellStep || wantCell) {
    switch (cellStep) {
      case 0: case 1: cellStep = 1; atSend("AT+CGATT=1", 25000, T_CGATT); return;
      case 2: atSend(String("AT+CGDCONT=1,\"IP\",\"") + settings.apn + "\"", 5000, T_CGDCONT); return;
      case 3: if (gsm.gprs) { cellStep = 4; break; } atSend("AT+CGACT=1,1", 40000, T_CGACT); return;
      case 4: atSend("AT+LOCATION=1", 40000, T_LOC); return;
    }
  }

  // 4) status polling every 10 s: SIM -> registration -> signal
  if (due(now, nextPollAt) || pollStep) {
    if (pollStep == 0) atSend("AT+CPIN?", 3000, T_CPIN);
    else if (pollStep == 1) atSend("AT+CREG?", 3000, T_CREG);
    else atSend("AT+CSQ", 3000, T_CSQ);
    return;
  }
  if (gsm.state == GSM_REGISTERED && due(now, nextCopsAt)) atSend("AT+COPS?", 10000, T_COPS);
}
