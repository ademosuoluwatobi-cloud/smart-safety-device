#include <cstdint>
#include <cassert>
#include <iostream>
uint32_t fakeMillis=10000;
#include "../Receiver_WROOM32/LocationSms.h"
void reset() {
 outbox=Outbox(); comm=CommSettings();comm.enabled=true;strlcpy(comm.phone,"+2348012345678",sizeof(comm.phone));
 activeJob=-1;followup={};storageOk=true;commPrefs=Preferences();modemOp=M_NONE;modemReady=true;registered=simReady=true;
 healthStep=0;healthAt=fakeMillis;nextCommandAt=fakeMillis;gps=TinyGPSPlus();gpsSentenceSeen=false;
 qualityGP.valid=qualityGN.valid=false;modemPort.input="";modemPort.output="";smsStatus="IDLE";
}
int main(){
 reset();assert(validPhone("+2348012345678"));assert(!validPhone("08012345678"));assert(!validPhone("+01234567"));assert(!validPhone("+234\"AT"));
 queueDangerSms(10,1,TRIG_BUTTON);assert(outbox.count==1);assert(strstr(outbox.jobs[0].body,"unavailable"));assert(followup.active);
 queueDangerSms(10,1,TRIG_BUTTON);assert(outbox.count==1);
 communicationsTask();assert(modemOp==M_PROMPT);modemPort.input="\r\n> ";modemRead();assert(modemOp==M_RESULT);assert(outbox.jobs[0].status==SMS_INFLIGHT);
 modemPort.input="\r\nOK\r\n";modemRead();assert(outbox.jobs[0].status==SMS_INFLIGHT); // OK alone does not prove submission
 modemPort.input="\r\n+CMGS: 7\r\nOK\r\n";modemRead();assert(outbox.jobs[0].status==SMS_SUBMITTED);
 gps.location.valid=true;gps.location.v=6.45;gpsSentenceSeen=true;gpsSentenceAt=fakeMillis;
 communicationsTask();assert(outbox.count==2);assert(outbox.jobs[1].kind==1);assert(strstr(outbox.jobs[1].body,"maps.google.com"));assert(!followup.active);
 qualityGP.valid=true;qualityGP.text="0";assert(!gpsFresh());qualityGP.text="1";assert(gpsFresh());gps.location.ageMs=10001;assert(!gpsFresh());
 reset();queueDangerSms(10,2,TRIG_BUTTON);communicationsTask();modemPort.input=">";modemRead();modemFailure("timeout",true);assert(outbox.jobs[0].status==SMS_UNKNOWN);assert(activeJob==-1);
 reset();queueDangerSms(10,3,TRIG_BUTTON);communicationsTask();modemFailure("no prompt",true);assert(outbox.jobs[0].status==SMS_PENDING);assert(outbox.jobs[0].attempts==1);
 fakeMillis+=16000;healthAt=fakeMillis;communicationsTask();modemFailure("no prompt",true);fakeMillis+=16000;healthAt=fakeMillis;communicationsTask();modemFailure("no prompt",true);assert(outbox.jobs[0].status==SMS_FAILED);
 reset();queueDangerSms(20,1,TRIG_BUTTON);queueDangerSms(21,1,TRIG_BUTTON);queueDangerSms(21,1,TRIG_BOTH);assert(outbox.count==3);
 reset();for(int i=0;i<8;i++)assert(queueSms(1,i,TRIG_BUTTON,0));assert(!queueSms(1,9,TRIG_BUTTON,0));
 reset();queueDangerSms(1,1,TRIG_BUTTON);modemReady=false;fakeMillis+=600001;communicationsTask();assert(outbox.jobs[0].status==SMS_FAILED);
 reset();commPrefs.writesOk=false;assert(!queueSms(1,1,TRIG_BUTTON,0));assert(!storageOk);assert(modemPort.output.empty());
 reset();queueDangerSms(1,1,TRIG_BUTTON);communicationsTask();modemPort.input=">";modemRead();communicationsBegin();assert(outbox.jobs[0].status==SMS_UNKNOWN);
 reset();queueDangerSms(1,1,TRIG_BUTTON);communicationsBegin();assert(outbox.jobs[0].status==SMS_FAILED);
 reset();modemHandleLine("+CREG: 0,5");assert(registered);modemHandleLine("+CREG: 2");assert(!registered);modemHandleLine("+CPIN: SIM PIN");assert(!simReady);
 std::cout<<"PASS: communications state, SMS retries/uncertainty/restarts, queue limits, phone validation, GPS freshness and follow-up\n";
}
