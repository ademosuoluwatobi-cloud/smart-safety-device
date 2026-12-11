"""Host tests execute extracted production functions/drivers with simulated UART/time/GPS.
These do not replace ESP32 compilation, NMEA parser tests, or hardware acceptance.
Run: python3 tests/run_tests.py (requires g++ and node).
"""
from pathlib import Path
import re, subprocess, tempfile
ROOT=Path(__file__).resolve().parents[1]
def strip(s): return re.sub(r'^#(?:include|pragma once).*\n','',s,flags=re.M)
def function(s,name):
 start=re.search(r'^(?:void|bool) '+name+r'\(',s,re.M).start()
 b=s.index('{',start);depth=1;i=b+1
 while depth:
  if s[i]=='{': depth+=1
  elif s[i]=='}': depth-=1
  i+=1
 return s[start:i]
hub=(ROOT/'Hub_WROOM32/Hub_WROOM32.ino').read_text()
pre='''#include "Arduino.h"
#include "TinyGPSPlus.h"
#include <cassert>
#include <vector>
#include <sys/time.h>
#include "HubState.h"
uint32_t fakeMillis=10000;
struct HubEvent { uint8_t src=0,smsOk=0,smsTotal=0; uint32_t ref=0; int32_t delayS=-1; char note[96]={}; };
enum { EV_GSM_REGISTERED,EV_GSM_LOST,EV_CLOCK_SET,EV_GPS_FIX,EV_GPS_LOST,EV_SMS_UNKNOWN,EV_LOCATION_SMS,EV_SMS_SENT,EV_SMS_FAILED };
struct Log {int type;HubEvent e;}; std::vector<Log> logs;
void logEvent(int type,HubEvent e=HubEvent()){logs.push_back({type,e});}
enum BuzPattern{BZ_BOOT,BZ_ALERT,BZ_SIREN,BZ_SMS_SENT,BZ_SMS_FAILED};int buzzerPlays=0;bool buzzerPlay(BuzPattern){buzzerPlays++;return true;}
void logTrack(const Location& l){assert(l.src==LOC_GPS);}
float distKm(double a,double b,double c,double d){return hypot(a-c,b-d)*111;}
void cloudKick(){} bool hubStatusDirty=false;
'''
main=r'''
void reset(){
 for(auto& j:smsQ){j=SmsJob();}
 smsActive=-1;at=AtSlot();phase=P_READY;
 gsm=GsmInfo();gsm.state=GSM_REGISTERED;settings.cellLocation=0;
 fakeMillis=10000;nextPollAt=nextCopsAt=nextCellAt=fakeMillis+100000;
 alertNow=Alert();alertNow.active=true;alertNow.logSeq=42;alertNow.startMs=fakeMillis;
 alertNow.smsTotal=1;A9.input.clear();A9.output.clear();logs.clear();commandTimeouts=0;
}
void response(const char* s){A9.input=s;gsmTask();}
void submit(){assert(queueSms("+2348031234567","TEST",0));gsmTask();response("\r\n> ");assert(at.tag==T_SMS_BODY);}
int main(){
 // GPS must copy the updated coordinate before TinyGPSPlus accessors clear its flag.
 gps.location.valid=gps.location.updated=true;gps.location.v=0;gps.location.lon=3.2;
 gps.satellites.valid=true;gps.satellites.v=9;gps.hdop.valid=true;gps.hdop.v=1.2;ggaQualityGN.valid=true;
 gpsTask();assert(gpsFresh && gpsLoc.src==LOC_GPS && gpsLoc.lat==0 && gpsLoc.lon==3.2);
 gps.location.updated=true;gps.location.v=6.45;gps.location.lon=0;gpsTask();assert(gpsLoc.lat==6.45 && gpsLoc.lon==0);
 gps.satellites.ageMs=4000;gpsTask();assert(!gpsFresh);gps.satellites.ageMs=0;
 ggaQualityGN.text="0";gpsTask();assert(!gpsFresh);ggaQualityGN.text="1";
 gps.location.ageMs=4000;gpsTask();assert(!gpsFresh);gps.location.ageMs=0;
 puts("PASS GPS coordinates, equator/meridian, freshness and lost-fix quality");
 reset();submit();response("\r\n+CMGS: 12\r\nO");assert(at.busy && alertNow.smsOk==0);
 response("K\r\n");assert(!smsQ[0].used && alertNow.smsOk==1 && alertNow.stage==AS_SMS_SENT);
 puts("PASS complete CMGS + OK required, fragmented final response");
 reset();submit();fakeMillis+=60001;gsmTask();assert(!smsQ[0].used && alertNow.smsUnknown==1 && alertNow.stage==AS_SMS_UNKNOWN);
 auto output=A9.output;fakeMillis+=16000;gsmTask();assert(A9.output==output);
 puts("PASS uncertain submission is recorded and never auto-retried");
 reset();submit();response("\r\n+CMS ERROR: Unknown error\r\n");assert(!smsQ[0].used && alertNow.smsUnknown==0 && alertNow.smsDone==1);
 reset();submit();response("\r\n+CMS ERROR:");fakeMillis+=60001;gsmTask();assert(alertNow.smsUnknown==1);
 puts("PASS explicit modem failure kept separate from incomplete error/uncertainty");
 reset();assert(queueSms("+2348031234567","TEST",0));gsmTask();cancelQueuedSms(42);
 assert(smsQ[0].used && smsQ[0].cancelled);response("\r\n> ");assert(!smsQ[0].used && A9.output.find(char(26))==std::string::npos);
 reset();submit();cancelQueuedSms(42);assert(smsQ[0].used);response("\r\n+CMGS: 1\r\nOK\r\n");
 assert(smsQ[0].used && smsQ[0].kind==2);
 puts("PASS cancellation before prompt and after submission preserve slot ownership");
 reset();submit();alertNow.logSeq=99;alertNow.smsTotal=3;response("\r\n+CMGS: 2\r\nOK\r\n");
 assert(alertNow.smsDone==0 && logs.back().e.ref==42);
 puts("PASS old job results cannot mutate a newer alert");
 reset();for(int i=0;i<SMS_CAPACITY;i++)assert(queueSms("+2348031234567","TEST",0));assert(!queueSms("+2348031234567","TEST",0));
 gsm.state=GSM_SEARCHING;fakeMillis+=900001;gsmTask();for(auto&j:smsQ)assert(!j.used);
 assert(!queueSms("+2348\rAT","TEST",0));assert(!queueSms("+2348031234567","TEST\x1a",0));
 assert(due(10,0xfffffff0UL) && !due(0xfffffff0UL,10));
 puts("PASS queue full/expiry, command input validation and timer rollover");
 reset();phase=P_INIT;initStep=0;initFailures=0;handleResult(T_INIT,false,"ERROR");assert(initStep==0 && phase==P_INIT);
 handleResult(T_INIT,false,"ERROR");handleResult(T_INIT,false,"ERROR");assert(phase==P_POWER && gsm.state==GSM_ERROR);
 reset();handleResult(T_CPIN,true,"\r\n+CPIN:NOT READY\r\nOK\r\n");assert(!gsm.sim);
 handleResult(T_CPIN,true,"\r\n+CPIN: READY\r\nOK\r\n");assert(gsm.sim);
 reset();submit();response("\r\n+CMGS: garbage\r\nOK\r\n");assert(alertNow.smsOk==0 && alertNow.smsUnknown==1);
 puts("PASS exact SIM readiness and numeric SMS reference");
 puts("PASS failed modem initialization cannot become ready");
}
'''
with tempfile.TemporaryDirectory() as tmp:
 p=Path(tmp)/'hub.cpp'
 # static helper is short; keep its production body with the actual result handler.
 mask=hub[hub.index('static void maskNumber'):hub.index('void alertTask()')]
 p.write_text(pre+strip((ROOT/'Hub_WROOM32/Gsm.h').read_text())+'\n'+strip((ROOT/'Hub_WROOM32/Gps.h').read_text())+'\n'+mask+'\n'+main)
 subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Wno-unknown-pragmas','-I'+str(ROOT/'tests/fakes'),'-I'+str(ROOT/'Hub_WROOM32'),str(p),'-o',tmp+'/test'],check=True)
 subprocess.run([tmp+'/test'],check=True)
assert (ROOT/'Band_S3/Protocol.h').read_bytes()==(ROOT/'Hub_WROOM32/Protocol.h').read_bytes()
print('PASS identical protocol headers')
for p in list((ROOT/'PWA/js').glob('*.js'))+[ROOT/'PWA/sw.js']:
 subprocess.run(['node','--check',str(p)],check=True)
print('PASS app JavaScript syntax')

band=(ROOT/'Band_S3/Band_S3.ino').read_text()
preband='''
#include "Arduino.h"
#include "Preferences.h"
#include "BandState.h"
#include <cassert>
uint32_t fakeMillis=10000,bootSession=123;
Preferences prefs;
bool buttonEdge=false,stateDirty=false,eventAcknowledged=false;
unsigned long lastButtonDangerAt=0;
const unsigned long BUTTON_MIN_GAP_MS=2000;
portMUX_TYPE inboxLock=0;
bool hubPending=false,cfgPending=false;
HubStatusPacket hubIn;ConfigPacket cfgIn;
using esp_err_t=int;
const int ESP_OK=0,WIFI_SECOND_CHAN_NONE=0;
int fakeSendResult=0,fakeChannelResult=0;uint8_t requestedChannel=0;
volatile uint8_t sendFails=0;uint32_t pktCounter=0;
StatePacket lastSent={};
int esp_now_send(const uint8_t*,const uint8_t* data,size_t n){assert(n==sizeof(lastSent));memcpy(&lastSent,data,n);return fakeSendResult;}
int esp_wifi_set_channel(uint8_t ch,int){requestedChannel=ch;return fakeChannelResult;}

'''
bandmain=r'''
void ack(uint32_t session,uint16_t event,uint8_t trig){
 hubIn={};hubIn.msgType=MSG_HUB_STATUS;hubIn.ackSession=session;hubIn.ackEventId=event;hubIn.ackTrigger=trig;pktSeal(hubIn);hubPending=true;handleIncoming();
}
int main(){
 startDanger(TRIG_BUTTON);uint16_t first=eventId;
 ack(999,first,TRIG_BUTTON);stateMachine(fakeMillis);assert(state==ST_DANGER);
 ack(bootSession,first-1,TRIG_BUTTON);stateMachine(fakeMillis);assert(state==ST_DANGER);
 ack(bootSession,first,TRIG_BUTTON);stateMachine(fakeMillis);assert(state==ST_ALERT_SENT);
 // BOTH upgrade must wait for a fresh acknowledgement of BOTH, despite old ACKs in flight.
 voiceAt=vibAt=fakeMillis;stateMachine(fakeMillis);assert(trigger==TRIG_BOTH && state==ST_DANGER);
 ack(bootSession,eventId,TRIG_BUTTON);stateMachine(fakeMillis);assert(state==ST_DANGER);
 ack(bootSession,eventId,TRIG_BOTH);stateMachine(fakeMillis);assert(state==ST_ALERT_SENT);
 fakeMillis+=cfg.dangerHoldMs+1;stateMachine(fakeMillis);assert(state==ST_COOLDOWN);
 buttonEdge=true;stateMachine(fakeMillis);assert(state==ST_DANGER && eventId!=first);
 puts("PASS session/event/trigger acknowledgements, BOTH upgrade and cooldown panic");
 // Event counter rollover reserves zero; a new event never inherits ACK state.
 eventId=65535;startDanger(TRIG_BUTTON);assert(eventId==1 && !eventAcknowledged);
 StatePacket p={};p.msgType=MSG_STATE;pktSeal(p);assert(pktValid(p,MSG_STATE));p.danger^=1;assert(!pktValid(p,MSG_STATE));
 assert(sizeof(StatePacket)<=64 && sizeof(HubStatusPacket)<=64);
 puts("PASS counter rollover, checksum and ESP-NOW receive buffer sizes");
 fakeSendResult=1;sendState();assert(sendFails==1 && lastSent.session==bootSession);
 hubSeen=false;channel=1;fakeMillis+=1000;linkTask(fakeMillis);assert(channel==2);
 // A successful send API return without any callbacks must not freeze discovery.
 fakeSendResult=0;for(int i=0;i<12;i++){fakeMillis+=1000;linkTask(fakeMillis);}assert(channel==1);
 fakeChannelResult=1;fakeMillis+=1000;linkTask(fakeMillis);assert(channel==1);
 fakeChannelResult=0;hubSeen=true;hubRxMs=fakeMillis;fakeMillis+=1000;linkTask(fakeMillis);assert(channel==1);
 puts("PASS immediate send errors, callback-free channel recovery, failed channel change and linked stability");
}
'''
with tempfile.TemporaryDirectory() as tmp:
 p=Path(tmp)/'band.cpp'
 p.write_text(preband+'\n'.join(function(band,n) for n in ['inAlert','setState','startDanger','stateMachine','handleIncoming','sendState','linkTask'])+bandmain)
 subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-I'+str(ROOT/'tests/fakes'),'-I'+str(ROOT/'Band_S3'),str(p),'-o',tmp+'/test'],check=True)
 subprocess.run([tmp+'/test'],check=True)

# Hub buzzer (1.2.0): every wiring variant must pass the same behaviour checks.
with tempfile.TemporaryDirectory() as tmp:
 for variant in ([], ['-DBUZZER_ACTIVE_LOW=1'], ['-DBUZZER_PASSIVE=1']):
  subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Wno-unused-variable',*variant,'-I'+str(ROOT/'tests/fakes'),'-I'+str(ROOT/'Hub_WROOM32'),
                  str(ROOT/'tests/test_buzzer.cpp'),'-o',tmp+'/buz'],check=True)
  subprocess.run([tmp+'/buz'],check=True)
