#pragma once
// UART tasks are polled; no wait loops or delays during GSM transactions.
#include <TinyGPSPlus.h>
#include <Preferences.h>
#include <sys/time.h>
#include "AppState.h"

HardwareSerial gpsPort(2), modemPort(1);
TinyGPSPlus gps;
TinyGPSCustom qualityGP(gps, "GPGGA", 6), qualityGN(gps, "GNGGA", 6);
Preferences commPrefs;
struct CommSettings { uint32_t schema = 1; char phone[17] = ""; bool enabled = false; } comm;
uint32_t gpsByteAt = 0, gpsSentenceAt = 0;
bool gpsBytesSeen = false, gpsSentenceSeen = false;
const uint32_t GPS_FRESH_MS = 10000;

bool validPhone(const String &p) {
  if (p.length() < 8 || p.length() > 16 || p[0] != '+' || p[1] == '0') return false;
  for (unsigned i = 1; i < p.length(); ++i) if (p[i] < '0' || p[i] > '9') return false;
  return true;
}
bool gpsFresh() {
  // A recent explicit GGA no-fix overrides a previously valid position.
  TinyGPSCustom *q = nullptr;
  if (qualityGP.isValid()) q = &qualityGP;
  if (qualityGN.isValid() && (!q || qualityGN.age() < q->age())) q = &qualityGN;
  return gps.location.isValid() && gps.location.age() <= GPS_FRESH_MS &&
         gpsSentenceSeen && millis() - gpsSentenceAt <= GPS_FRESH_MS &&
         !(q && q->age() <= GPS_FRESH_MS && atoi(q->value()) == 0);
}
void gpsTask() {
  int budget = 512;
  while (budget-- && gpsPort.available()) {
    gpsBytesSeen = true; gpsByteAt = millis();
    if (gps.encode(gpsPort.read())) { gpsSentenceSeen = true; gpsSentenceAt = millis(); }
  }
  // GPS supplies UTC without requiring a phone. Do not set a stale or incomplete clock.
  if (!clockSet() && gps.date.isValid() && gps.time.isValid() &&
      gps.date.age() < 2000 && gps.time.age() < 2000 && gps.date.year() >= 2024) {
    tm utc = {}; utc.tm_year = gps.date.year() - 1900; utc.tm_mon = gps.date.month() - 1;
    utc.tm_mday = gps.date.day(); utc.tm_hour = gps.time.hour();
    utc.tm_min = gps.time.minute(); utc.tm_sec = gps.time.second();
    timeval tv = {mktime(&utc), 0}; settimeofday(&tv, nullptr);
  }
}

// Persisted outbox. An in-flight submission is NEVER blindly resent after reset.
// +CMGS means accepted for submission, not delivered to the recipient.
enum SmsStatus : uint8_t { SMS_PENDING, SMS_INFLIGHT, SMS_SUBMITTED, SMS_FAILED, SMS_UNKNOWN };
struct SmsJob {
  uint32_t session; uint16_t event; uint8_t trigger, kind, status, attempts;
  char phone[17]; char body[161];
};
struct Outbox {
  uint32_t schema = 2;
  uint8_t count = 0, nextEvict = 0;
  SmsJob jobs[8] = {};
} outbox;
uint32_t queuedAt[8] = {}, retryAt[8] = {};
String smsStatus = "NOT_CONFIGURED", gsmError;
uint32_t smsSubmitted = 0, smsFailures = 0, smsUnknown = 0;
bool storageOk = true;
int activeJob = -1;
struct LocationFollowup { bool active = false; uint32_t session = 0, at = 0; uint16_t event = 0; uint8_t trigger = 0; } followup;

bool saveOutbox() {
  bool ok = commPrefs.putBytes("outbox2", &outbox, sizeof(outbox)) == sizeof(outbox);
  storageOk = storageOk && ok;
  return ok;
}
bool smsQueued() { for (int i=0; i<outbox.count; i++) if (outbox.jobs[i].status == SMS_PENDING || outbox.jobs[i].status == SMS_INFLIGHT) return true; return false; }
String messageBody(uint16_t event, uint8_t trigger, uint8_t kind) {
  String b = kind == 2 ? "TEST - Smart Safety. " : kind == 1 ? "LOCATION UPDATE " : "DANGER ";
  if (kind != 2) b += String("#") + event + " " + triggerLabel(trigger) + ". ";
  if (gpsFresh()) {
    b += "Receiver GPS: https://maps.google.com/?q=" + String(gps.location.lat(), 6) + "," + String(gps.location.lng(), 6);
  } else b += "Receiver GPS unavailable. Check the wearer now.";
  return b;
}
bool queueSms(uint32_t session, uint16_t event, uint8_t trigger, uint8_t kind) {
  if (!comm.enabled || !validPhone(comm.phone)) { smsStatus = "NOT_CONFIGURED"; return false; }
  if (!storageOk) { smsStatus = "STORAGE_ERROR"; return false; }
  // Keep completed records as a bounded duplicate ledger across receiver resets.
  for (int i=0; i<outbox.count; i++) {
    SmsJob &j=outbox.jobs[i];
    if (kind != 2 && j.session==session && j.event==event && j.trigger==trigger && j.kind==kind) return true;
  }
  int slot=-1;
  if (outbox.count < 8) slot=outbox.count++;
  else {
    for (int n=0; n<8; n++) { int i=(outbox.nextEvict+n)%8; if (outbox.jobs[i].status >= SMS_SUBMITTED && i != activeJob) { slot=i; outbox.nextEvict=(i+1)%8; break; } }
  }
  if (slot < 0) { smsStatus="QUEUE_FULL"; addEvent(EV_SMS_FAILED,trigger); return false; }
  SmsJob &j=outbox.jobs[slot]; j={}; j.session=session; j.event=event; j.trigger=trigger; j.kind=kind; j.status=SMS_PENDING;
  strlcpy(j.phone,comm.phone,sizeof(j.phone)); String body=messageBody(event,trigger,kind);
  if (body.length()>160) { j.status=SMS_FAILED; smsStatus="MESSAGE_TOO_LONG"; return false; }
  strlcpy(j.body,body.c_str(),sizeof(j.body)); queuedAt[slot]=millis(); retryAt[slot]=millis();
  if (!saveOutbox()) { j.status=SMS_FAILED; smsStatus="STORAGE_ERROR"; return false; }
  smsStatus="QUEUED"; addEvent(EV_SMS_QUEUED,trigger); return true;
}
void queueDangerSms(uint32_t session, uint16_t event, uint8_t trigger) {
  bool noFix=!gpsFresh();
  if (queueSms(session,event,trigger,0) && noFix) followup={true,session,millis(),event,trigger};
}

// One command at a time. Parse complete lines, not arbitrary substring "OK".
enum ModemOp : uint8_t { M_NONE, M_AT, M_ECHO, M_TEXT, M_CHARSET, M_PARAMS, M_PIN, M_REG, M_SIGNAL, M_PROMPT, M_RESULT };
ModemOp modemOp=M_NONE;
uint32_t opAt=0, opTimeout=0, nextCommandAt=0, healthAt=0;
int initStep=0, probe=0, probeTry=0, healthStep=0;
const uint32_t BAUDS[]={115200,9600,57600,38400,19200};
bool modemReady=false, simReady=false, registered=false, gotCmgs=false, pinSeen=false, regSeen=false;
int signalRssi=99, registration=0;
String modemLine;

void modemCommand(const String &cmd, ModemOp op, uint32_t timeout=3000) {
  modemLine=""; modemOp=op; opAt=millis(); opTimeout=timeout;
  if(op==M_PIN) {pinSeen=false;simReady=false;}
  if(op==M_REG) {regSeen=false;registered=false;}
  modemPort.print(cmd); modemPort.print("\r\n");
}
void finishSms(uint8_t result, const String &reason) {
  if(activeJob<0) return;
  SmsJob &j=outbox.jobs[activeJob]; j.status=result; gsmError=reason;
  if(result==SMS_SUBMITTED) { smsStatus="SUBMITTED_NOT_DELIVERY_CONFIRMED"; smsSubmitted++; addEvent(EV_SMS_SUBMITTED,j.trigger); }
  else if(result==SMS_UNKNOWN) { smsStatus="UNCERTAIN_DO_NOT_AUTO_RESEND"; smsUnknown++; addEvent(EV_SMS_UNKNOWN,j.trigger); }
  else if(j.attempts<3 && comm.enabled) {
    j.status=SMS_PENDING; retryAt[activeJob]=millis()+15000; smsStatus="RETRY_PENDING";
  } else { smsStatus="FAILED"; smsFailures++; addEvent(EV_SMS_FAILED,j.trigger); }
  saveOutbox(); activeJob=-1; modemOp=M_NONE; nextCommandAt=millis()+1500;
}
void modemFailure(const String &reason, bool timeout=false) {
  ModemOp failed=modemOp; modemOp=M_NONE; gsmError=reason;
  if(failed==M_RESULT) {
    finishSms((timeout || gotCmgs) ? SMS_UNKNOWN : SMS_FAILED,reason);
  } else if(failed==M_PROMPT) {
    modemPort.write(0x1B); finishSms(SMS_FAILED,reason);
  } else if(!modemReady) {
    if(initStep==0 && ++probeTry>=3) {probeTry=0;probe=(probe+1)%5;modemPort.updateBaudRate(BAUDS[probe]);}
    initStep=0; nextCommandAt=millis()+1500;
  } else {
    // Re-probe after a lost UART response. Explicit SIM/network errors are retried in health polls.
    if(timeout) {modemReady=false;simReady=false;registered=false;initStep=0;}
    nextCommandAt=millis()+1500;
  }
}
void modemOk() {
  ModemOp done=modemOp;
  if(done==M_RESULT) {if(gotCmgs) finishSms(SMS_SUBMITTED,""); return;}
  if(done==M_PROMPT || done==M_NONE) return;
  modemOp=M_NONE;
  if(!modemReady) {
    initStep++;
    if(initStep>=5) {modemReady=true;healthAt=millis()-10000;healthStep=0;gsmError="";}
  } else if(done==M_PIN && !pinSeen) simReady=false;
  else if(done==M_REG && !regSeen) registered=false;
  nextCommandAt=millis()+100;
}
void modemHandleLine(String line) {
  line.trim(); if(!line.length()) return;
  if(line=="OK") {modemOk();return;}
  if(line=="ERROR" || line.startsWith("+CME ERROR:") || line.startsWith("+CMS ERROR:")) {modemFailure(line);return;}
  if(line.startsWith("+CPIN:")) {pinSeen=true;simReady=line.substring(6).indexOf("READY")>=0;if(!simReady) gsmError=line;}
  if(line.startsWith("+CREG:")) {
    int n=-1,stat=-1; const char *s=line.c_str()+6;
    int parsed=sscanf(s," %d,%d",&n,&stat); registration=parsed==2?stat:n;
    regSeen=true; registered=registration==1 || registration==5;
  }
  if(line.startsWith("+CSQ:")) {int ber;sscanf(line.c_str()+5," %d,%d",&signalRssi,&ber);}
  if(line.startsWith("+CMGS:") && modemOp==M_RESULT) gotCmgs=true;
  if(line=="READY" || line=="RDY" || line.startsWith("^SYSSTART")) {
    if(activeJob>=0) finishSms(modemOp==M_RESULT?SMS_UNKNOWN:SMS_FAILED,"Modem restarted");
    modemOp=M_NONE;modemReady=false;simReady=false;registered=false;initStep=0;nextCommandAt=millis()+1000;
  }
}
void modemRead() {
  int budget=512;
  while(budget-- && modemPort.available()) {
    char c=modemPort.read();
    if(c=='>' && modemOp==M_PROMPT && activeJob>=0) {
      SmsJob &j=outbox.jobs[activeJob]; j.status=SMS_INFLIGHT;
      if(!saveOutbox()) {modemPort.write(0x1B);finishSms(SMS_FAILED,"Storage write failed");continue;}
      modemOp=M_RESULT;opAt=millis();opTimeout=60000;gotCmgs=false;modemLine="";
      modemPort.print(j.body);modemPort.write(0x1A);smsStatus="SUBMITTING";
    } else if(c=='\n') {String line=modemLine;modemLine="";modemHandleLine(line);}
    else if(c!='\r' && modemLine.length()<240) modemLine+=c;
  }
}
void communicationsBegin() {
  setenv("TZ","UTC0",1);tzset();
  storageOk=commPrefs.begin("ssd-comms",false);
  if(commPrefs.getBytesLength("settings")==sizeof(comm)) commPrefs.getBytes("settings",&comm,sizeof(comm));
  if(comm.schema!=1) comm=CommSettings();
  comm.phone[16]=0;
  if(!validPhone(comm.phone)) comm.enabled=false;
  if(commPrefs.getBytesLength("outbox2")==sizeof(outbox)) commPrefs.getBytes("outbox2",&outbox,sizeof(outbox));
  if(outbox.schema!=2 || outbox.count>8) outbox=Outbox();
  for(int i=0;i<outbox.count;i++) {
    SmsJob &j=outbox.jobs[i];j.phone[16]=0;j.body[160]=0;
    // Pending jobs from a previous receiver boot need manual investigation; no stale alerts on startup.
    if(j.status==SMS_INFLIGHT) {j.status=SMS_UNKNOWN;smsStatus="UNCERTAIN_AFTER_RESTART";smsUnknown++;}
    else if(j.status==SMS_PENDING) {j.status=SMS_FAILED;smsStatus="PENDING_CANCELLED_AFTER_RESTART";smsFailures++;}
  }
  saveOutbox();
  gpsPort.setRxBufferSize(2048);gpsPort.begin(9600,SERIAL_8N1,16,17);
  modemPort.setRxBufferSize(2048);modemPort.setTxBufferSize(512);modemPort.begin(115200,SERIAL_8N1,26,27);
  nextCommandAt=millis()+5000; // allow externally powered A9 to boot; auto-probe continues if still off
  if(comm.enabled && smsStatus=="NOT_CONFIGURED") smsStatus="IDLE";
}
void communicationsTask() {
  gpsTask();modemRead();uint32_t now=millis();
  if(followup.active) {
    if(!comm.enabled || now-followup.at>300000) followup.active=false;
    else if(gpsFresh() && queueSms(followup.session,followup.event,followup.trigger,1)) followup.active=false;
  }
  // Expiry must also work while the modem is powered off or never registers.
  for(int i=0;i<outbox.count;i++) if(i!=activeJob && outbox.jobs[i].status==SMS_PENDING && now-queuedAt[i]>600000) {
    outbox.jobs[i].status=SMS_FAILED;smsStatus="EXPIRED_NO_NETWORK";smsFailures++;
    addEvent(EV_SMS_FAILED,outbox.jobs[i].trigger);saveOutbox();
  }
  if(modemOp!=M_NONE) {
    if(now-opAt>opTimeout) modemFailure("AT response timeout",true);
    return;
  }
  if((int32_t)(now-nextCommandAt)<0) return;
  if(!modemReady) {
    static const char *init[]={"AT","ATE0","AT+CMGF=1","AT+CSCS=\"GSM\"","AT+CSMP=17,167,0,0"};
    static const ModemOp ops[]={M_AT,M_ECHO,M_TEXT,M_CHARSET,M_PARAMS};
    modemCommand(init[initStep],ops[initStep],2000);return;
  }
  // Health cycle completes before any SMS starts; SIM and registration cannot be assumed from boot.
  if(healthStep || now-healthAt>=10000) {
    if(healthStep==0) {healthAt=now;healthStep=1;modemCommand("AT+CPIN?",M_PIN);}
    else if(healthStep==1) {healthStep=2;modemCommand("AT+CREG?",M_REG);}
    else {healthStep=0;modemCommand("AT+CSQ",M_SIGNAL);}
    return;
  }
  for(int i=0;i<outbox.count;i++) {
    SmsJob &j=outbox.jobs[i];if(j.status!=SMS_PENDING) continue;
    if(!comm.enabled || now-queuedAt[i]>600000) {
      j.status=SMS_FAILED;smsStatus=comm.enabled?"EXPIRED_NO_NETWORK":"CANCELLED";smsFailures++;
      addEvent(EV_SMS_FAILED,j.trigger);saveOutbox();continue;
    }
    if(!storageOk || !simReady || !registered || (int32_t)(now-retryAt[i])<0) continue;
    activeJob=i;j.attempts++;gotCmgs=false;
    modemCommand(String("AT+CMGS=\"")+j.phone+"\"",M_PROMPT,10000);smsStatus="WAITING_FOR_PROMPT";return;
  }
}
