"""Host regression tests execute production state-machine/communications code with fake hardware.
Requires Python 3, g++ and Node.js. ESP32 compile and hardware tests are separate.
"""
from pathlib import Path
import subprocess, tempfile, re, gzip, json
R=Path(__file__).resolve().parents[1]
def run(*args): subprocess.run(args,check=True)
with tempfile.TemporaryDirectory() as d:
    exe=str(Path(d)/'comms')
    run('g++','-std=c++17','-Wall','-Wextra','-Wno-unused-parameter','-I'+str(R/'tests/fakes'),str(R/'tests/communications_test.cpp'),'-o',exe)
    run(exe)
    sender=(R/'Sender_S3/Sender_S3.ino').read_text()
    functions=sender[sender.index('void setState('):sender.index('// ======================= ESP-NOW LINK')]
    preamble='''#include <cassert>
#include <iostream>
#include "Arduino.h"
#include "Protocol.h"
uint32_t fakeMillis=10000;
struct {uint16_t windowMs=5000,dangerHoldMs=30000,cooldownMs=10000;} cfg;
SenderState state=ST_IDLE; uint8_t trigger=TRIG_NONE,ackedTrigger=TRIG_NONE;
uint16_t eventId=0,ackedEventId=0;bool latchVoice=false,latchVib=false,latchButton=false,stateDirty=false,buttonEdge=false;
unsigned long voiceAt=0,vibAt=0,dangerAt=0,cooldownAt=0,lastButtonDangerAt=0;
const unsigned long BUTTON_MIN_GAP_MS=2000;portMUX_TYPE ackLock=0;
'''
    tests='''
void reset(){state=ST_IDLE;trigger=TRIG_NONE;eventId=ackedEventId=0;ackedTrigger=TRIG_NONE;latchVoice=latchVib=latchButton=buttonEdge=false;voiceAt=vibAt=dangerAt=cooldownAt=lastButtonDangerAt=0;fakeMillis=10000;}
void tick(unsigned long ms){fakeMillis+=ms;stateMachine(fakeMillis);}
int main(){
reset();voiceAt=fakeMillis;tick(0);assert(state==ST_VOICE_WAIT_VIB);tick(5001);assert(state==ST_IDLE);
reset();vibAt=fakeMillis;tick(0);assert(state==ST_VIB_WAIT_VOICE);tick(5001);voiceAt=fakeMillis;tick(0);assert(state==ST_VOICE_WAIT_VIB);
reset();voiceAt=fakeMillis;tick(4999);vibAt=fakeMillis;tick(0);assert(state==ST_DANGER && trigger==TRIG_VOICE_VIBRATION);
tick(60000);assert(state==ST_DANGER);ackedEventId=eventId;ackedTrigger=trigger;tick(0);assert(state==ST_COOLDOWN);
voiceAt=vibAt=fakeMillis;tick(100);assert(state==ST_COOLDOWN);buttonEdge=true;tick(0);assert(state==ST_DANGER && trigger==TRIG_BUTTON);
reset();buttonEdge=true;tick(0);assert(state==ST_DANGER && !latchVoice && latchButton);ackedEventId=eventId;ackedTrigger=TRIG_BUTTON;tick(0);assert(state==ST_ALERT_SENT);
voiceAt=vibAt=fakeMillis;tick(0);assert(trigger==TRIG_BOTH && state==ST_DANGER);tick(1);assert(state==ST_DANGER);ackedTrigger=TRIG_BOTH;tick(0);assert(state==ST_ALERT_SENT);
reset();voiceAt=vibAt=fakeMillis;tick(0);ackedEventId=eventId;ackedTrigger=trigger;tick(0);buttonEdge=true;tick(0);assert(trigger==TRIG_BOTH && state==ST_DANGER);
reset();voiceAt=vibAt=fakeMillis;buttonEdge=true;tick(0);assert(trigger==TRIG_BOTH);
std::cout<<"PASS: sender pathways, time windows, missing ACK, cooldown override and revision-specific ACK\\n";
}
'''
    f=Path(d)/'sender.cpp';f.write_text(preamble+functions+tests)
    run('g++','-std=c++17','-I'+str(R/'tests/fakes'),'-I'+str(R/'Sender_S3'),str(f),'-o',exe);run(exe)
    receiver=(R/'Receiver_WROOM32/Receiver_WROOM32.ino').read_text()
    fn=receiver[receiver.index('void processState('):receiver.index('void processQueue(')]
    src='''#include <cassert>
#include <iostream>
#include "Arduino.h"
uint32_t fakeMillis=10000;
#include "LocationSms.h"
bool cfgSyncDue=false;uint16_t lastAckLogged=0;uint32_t lastAckSession=0;unsigned long lastMismatchLog=0;
void sendAck(uint32_t,uint16_t,uint8_t){}
'''+fn+'''
int main(){
StatePacket p={};p.sessionId=1;p.counter=1;p.state=ST_COOLDOWN;p.voice=p.vibration=1;
processState(p,-40);assert(!app.danger); // cooldown respected even for inconsistent flags
p.counter++;p.state=ST_DANGER;p.button=1;p.danger=1;p.trigger=TRIG_BOTH;p.eventId=1;
processState(p,-40);assert(app.danger && app.emergencyActive);
uint32_t count=app.packets;processState(p,-40);assert(app.packets==count);
app.emergencyActive=false;p.counter++;processState(p,-40);assert(!app.emergencyActive);
p.sessionId=2;p.counter=1;processState(p,-40);assert(app.emergencyActive && app.emergencySessionId==2);
std::cout<<"PASS: receiver cooldown, packet duplicates, acknowledgement persistence and sender reboot identity\\n";
}
'''
    f=Path(d)/'receiver.cpp';f.write_text(src)
    run('g++','-std=c++17','-I'+str(R/'tests/fakes'),'-I'+str(R/'Receiver_WROOM32'),str(f),'-o',exe);run(exe)
for f in (R/'PWA').glob('*.js'):run('node','--check',str(f))
run('node',str(R/'tests/transport_test.js'))
assert (R/'Sender_S3/Protocol.h').read_bytes()==(R/'Receiver_WROOM32/Protocol.h').read_bytes()
h=(R/'Receiver_WROOM32/WebAssets.h').read_text()
arrays={i:bytes(map(int,b.split(','))) for i,b in re.findall(r'ASSET_(\d+)\[\] PROGMEM = \{([^}]+)\}',h)}
for path,i,length in re.findall(r'\{"/([^"\n]+)", "[^"]+", ASSET_(\d+), (\d+)\}',h):
    assert gzip.decompress(arrays[i])==(R/'PWA'/path).read_bytes(),path
    assert len(arrays[i])==int(length)
ids=set(re.findall(r'id="([^"]+)"',(R/'PWA/index.html').read_text()))
refs=set(re.findall(r'\$\("([^"]+)"\)',(R/'PWA/app.js').read_text()))
assert not refs-ids,refs-ids
print('PASS: JavaScript syntax, DOM references, shared packet identity and all embedded assets')
