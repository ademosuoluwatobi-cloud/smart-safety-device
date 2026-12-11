/*
  ============================================================================
  SMART SAFETY DEVICE  |  SENDER  |  ESP32-S3 Super Mini
  ============================================================================
  ARDUINO MENU: "ESP32S3 Dev Module", USB CDC On Boot = Enabled,
                USB Mode = Hardware CDC and JTAG, Flash 4MB, PSRAM QSPI
  LIBRARIES:    none to install (ESP_I2S, Preferences, esp_now are in core 3.x)

  WIRING (see README for the full table)
    INMP441  SCK->GPIO4  WS->GPIO5  SD->GPIO6  L/R->GND  VDD->3V3  GND->GND
    Vibration (3-pin)  DO->GPIO8   VCC->3V3   GND->GND
    Button   one leg->GPIO7, other leg->GND (internal pull-up)
    Status LED: on-board GPIO48

  DANGER LOGIC
    PATH A  voice event AND vibration within WINDOW (either order) -> DANGER
    PATH B  button press                                           -> DANGER
    BOTH    the other path also confirms while the event is active -> BOTH
    Voice alone or vibration alone never declares danger.

  TEST WITHOUT SENSORS (Serial Monitor, line ending "Newline")
    v = simulate voice   m = simulate vibration (motion)   b = simulate button
    s = status           c = recalibrate microphone noise floor
  ============================================================================
*/
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <ESP_I2S.h>
#include <Preferences.h>
#include <esp_system.h>
#include "Protocol.h"

#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "Wrong board. This is the SENDER for the ESP32-S3 Super Mini (ESP32S3 Dev Module)."
#endif
#if !ARDUINO_USB_CDC_ON_BOOT
#error "Set Tools > USB CDC On Boot = Enabled."
#endif

// ---------------- Hardware options ----------------
#define MIC_IS_ANALOG 0          // 0 = INMP441 (I2S), 1 = analog mic module on GPIO1
const int PIN_MIC_BCLK = 4, PIN_MIC_WS = 5, PIN_MIC_SD = 6, PIN_MIC_AO = 1;
const int PIN_BUTTON = 7;
const int PIN_VIB = 8;
const int PIN_LED = 48;

// ---------------- Settings (defaults; the receiver can change them) ----------------
struct Settings {
  uint8_t  cfgVersion = 0;
  uint8_t  voiceThresholdDb = 18;   // dB above background noise
  uint8_t  vibMinPulses = 3;        // pulses within 250 ms
  uint16_t windowMs = 5000;         // VOICE_VIBRATION_WINDOW_MS
  uint16_t debounceMs = 30;
  uint16_t cooldownMs = 10000;      // automatic detection pause after an alert
  uint16_t dangerHoldMs = 30000;    // how long a danger event stays active
} cfg;
const unsigned long VOICE_MIN_MS = 150;       // sound must last this long to count as voice-like
const float ABS_MIN_DBFS = -65.0;             // ignore anything quieter than this
const unsigned long BUTTON_MIN_GAP_MS = 2000; // the manual button is never blocked longer than this
Preferences prefs;

// ---------------- Inputs ----------------
I2SClass i2s;
float noiseFloor = -80, micDb = -120;
bool micOk = false, buttonOk = true;
unsigned long voiceAt = 0, vibAt = 0, loudSince = 0;
bool voiceLatched = false;
volatile uint32_t vibEdges = 0;
void IRAM_ATTR onVibEdge() { vibEdges = vibEdges + 1; }
int btnStable = HIGH, btnLastRaw = HIGH;
unsigned long btnChangedAt = 0, lastButtonDangerAt = 0;
bool buttonEdge = false;          // set once per debounced press, consumed by the state machine

// ---------------- State ----------------
SenderState state = ST_IDLE;
uint8_t trigger = TRIG_NONE;
bool latchVoice = false, latchVib = false, latchButton = false;
uint16_t eventId = 0;
uint32_t sessionId = 0;
volatile uint16_t ackedEventId = 0;
volatile uint8_t ackedTrigger = TRIG_NONE;
portMUX_TYPE ackLock = portMUX_INITIALIZER_UNLOCKED;
unsigned long dangerAt = 0, cooldownAt = 0;

// ---------------- Link ----------------
uint32_t pktCounter = 0;
bool stateDirty = true;
volatile bool cfgPending = false;
ConfigPacket cfgIn;

// ======================= MICROPHONE =======================
float readMicDb() {
#if MIC_IS_ANALOG
  // Analog module: RMS of 200 samples, relative to half of 3.3 V
  double sum = 0, sq = 0;
  const int N = 200;
  for (int i = 0; i < N; i++) { double v = analogReadMilliVolts(PIN_MIC_AO); sum += v; sq += v * v; }
  double mean = sum / N, var = sq / N - mean * mean;
  return 20.0 * log10((var > 1 ? sqrt(var) : 1) / 1650.0);
#else
  static int32_t buf[256];                                // 256 samples = 16 ms at 16 kHz
  size_t got = i2s.readBytes((char *)buf, sizeof(buf));
  int n = got / 4;
  if (n == 0) return -120;
  double sum = 0, sq = 0;
  for (int i = 0; i < n; i++) { double s = buf[i] >> 8; sum += s; sq += s * s; }   // 24-bit samples
  double mean = sum / n, var = sq / n - mean * mean;
  return 20.0 * log10((var > 1 ? sqrt(var) : 1) / 8388608.0);
#endif
}

void calibrateMic() {
  Serial.println(F("[MIC] measuring background noise for 1.5 s, stay quiet..."));
  double acc = 0, mn = 0, mx = -200;
  int n = 0;
  unsigned long t0 = millis();
  while (millis() - t0 < 1500) { float d = readMicDb(); acc += d; n++; mn = min(mn, (double)d); mx = max(mx, (double)d); }
  noiseFloor = acc / max(n, 1);
  micOk = (mx > -115) && (mx - mn > 0.05);   // dead mic = flat -120 dB or perfectly constant
  Serial.printf("[MIC] floor %.1f dBFS, %s\n", noiseFloor, micOk ? "OK" : "NO SIGNAL (check wiring)");
}

void micTask(unsigned long now) {
  micDb = readMicDb();
  bool loud = micDb > noiseFloor + cfg.voiceThresholdDb && micDb > ABS_MIN_DBFS;
  if (loud) {
    if (!loudSince) loudSince = now;
    if (!voiceLatched && now - loudSince >= VOICE_MIN_MS) {   // sustained sound, not a click
      voiceLatched = true;
      voiceAt = now;
      Serial.printf("VOICE DETECTED  (%.1f dBFS, %.1f dB above floor)\n", micDb, micDb - noiseFloor);
    }
  } else {
    loudSince = 0;
    voiceLatched = false;
    noiseFloor = 0.995f * noiseFloor + 0.005f * micDb;          // slowly follow the background
  }
}

// ======================= VIBRATION =======================
void vibTask(unsigned long now) {
  static unsigned long winStart = 0;
  if (now - winStart < 250) return;
  winStart = now;
  noInterrupts(); uint32_t e = vibEdges; vibEdges = 0; interrupts();
  if (e >= cfg.vibMinPulses) {
    if (now - vibAt > 1000) Serial.printf("VIBRATION DETECTED  (%lu pulses / 250 ms)\n", (unsigned long)e);
    vibAt = now;
  }
}

// ======================= BUTTON (debounced) =======================
void buttonTask(unsigned long now) {
  int raw = digitalRead(PIN_BUTTON);
  if (raw != btnLastRaw) { btnLastRaw = raw; btnChangedAt = now; }
  if (now - btnChangedAt >= cfg.debounceMs && raw != btnStable) {
    btnStable = raw;
    if (btnStable == LOW) { buttonEdge = true; Serial.println(F("BUTTON PRESSED")); }
    else Serial.println(F("BUTTON RELEASED"));
  }
}

// ======================= STATE MACHINE =======================
void setState(SenderState s) {
  if (s == state) return;
  state = s;
  stateDirty = true;
  Serial.printf("STATE -> %s\n", stateName(s));
}

void startDanger(uint8_t trig) {
  eventId++;
  portENTER_CRITICAL(&ackLock); ackedEventId = 0; ackedTrigger = TRIG_NONE; portEXIT_CRITICAL(&ackLock);
  trigger = trig;
  latchVoice = latchVib = (trig == TRIG_VOICE_VIBRATION || trig == TRIG_BOTH);
  latchButton = (trig == TRIG_BUTTON || trig == TRIG_BOTH);
  if (latchButton) lastButtonDangerAt = millis();
  dangerAt = millis();
  Serial.printf("\n*** DANGER CONFIRMED  event #%u  SOURCE: %s ***\n", eventId, triggerLabel(trig));
  setState(ST_DANGER);
  stateDirty = true;
}

void stateMachine(unsigned long now) {
  bool voiceRecent = voiceAt && now - voiceAt <= cfg.windowMs;
  bool vibRecent = vibAt && now - vibAt <= cfg.windowMs;
  bool pathA = voiceRecent && vibRecent;     // PATH A: both, in either order, inside the window
  bool pathB = buttonEdge;                   // PATH B: a fresh button press
  buttonEdge = false;

  portENTER_CRITICAL(&ackLock);
  uint8_t acknowledgedTrigger = ackedTrigger;
  bool eventAcked = ackedEventId == eventId && acknowledgedTrigger == trigger;
  portEXIT_CRITICAL(&ackLock);
  switch (state) {
    case ST_IDLE:
    case ST_VOICE_WAIT_VIB:
    case ST_VIB_WAIT_VOICE:
      if (pathA || pathB) startDanger(pathA && pathB ? TRIG_BOTH : pathA ? TRIG_VOICE_VIBRATION : TRIG_BUTTON);
      else if (voiceRecent) setState(ST_VOICE_WAIT_VIB);
      else if (vibRecent) setState(ST_VIB_WAIT_VOICE);
      else setState(ST_IDLE);
      break;

    case ST_DANGER:
    case ST_ALERT_SENT:
      // Upgrade to BOTH if the other pathway also confirms during the active event
      if (pathB && trigger == TRIG_VOICE_VIBRATION) {
        trigger = TRIG_BOTH; latchButton = true; stateDirty = true;
        Serial.println(F("*** BUTTON ALSO PRESSED: SOURCE -> BOTH PATHWAYS ***"));
        // The trigger in the ACK distinguishes the upgraded event.
        setState(ST_DANGER);
      }
      if (pathA && trigger == TRIG_BUTTON) {
        trigger = TRIG_BOTH; latchVoice = latchVib = true; stateDirty = true;
        Serial.println(F("*** VOICE + VIBRATION ALSO CONFIRMED: SOURCE -> BOTH PATHWAYS ***"));
        // A previous trigger ACK cannot acknowledge BOTH.
        setState(ST_DANGER);
      }
      if (state == ST_DANGER && eventAcked && trigger == acknowledgedTrigger) {
        Serial.printf("ALERT SENT: receiver confirmed event #%u\n", eventId);
        setState(ST_ALERT_SENT);
      }
      // Leave the event only when it has been held long enough AND the receiver confirmed it
      if (now - dangerAt >= cfg.dangerHoldMs) {
        if (state == ST_ALERT_SENT) {
          latchVoice = latchVib = latchButton = false;
          trigger = TRIG_NONE;
          voiceAt = vibAt = 0;
          cooldownAt = now;
          setState(ST_COOLDOWN);
        } else {
          static unsigned long warned = 0;
          if (now - warned > 5000) { warned = now; Serial.println(F("[WARN] alert not confirmed by receiver yet, still retrying")); }
        }
      }
      break;

    case ST_COOLDOWN:
      // Automatic detection is paused. The manual button still works (after a 2 s gap).
      if (pathB && now - lastButtonDangerAt >= BUTTON_MIN_GAP_MS) startDanger(TRIG_BUTTON);
      else if (now - cooldownAt >= cfg.cooldownMs) { voiceAt = vibAt = 0; setState(ST_IDLE); }
      break;
  }
}

// ======================= ESP-NOW LINK =======================
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
void onSent(const esp_now_send_info_t *, esp_now_send_status_t) {}
#else
void onSent(const uint8_t *, esp_now_send_status_t) {}
#endif

void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (memcmp(info->src_addr, RECEIVER_MAC, 6) != 0) return;            // only our receiver
  if (len == sizeof(AckPacket)) {
    AckPacket a; memcpy(&a, data, sizeof(a));
    if (pktValid(a, MSG_ACK) && a.sessionId == sessionId) {
      portENTER_CRITICAL(&ackLock); ackedEventId = a.eventId; ackedTrigger = a.trigger; portEXIT_CRITICAL(&ackLock);
    }
  } else if (len == sizeof(ConfigPacket) && !cfgPending) {
    memcpy(&cfgIn, data, sizeof(cfgIn));
    if (pktValid(cfgIn, MSG_CONFIG)) cfgPending = true;                 // applied in loop()
  }
}

void sendState() {
  StatePacket p = {};
  p.magic = PKT_MAGIC; p.version = PKT_VERSION; p.msgType = MSG_STATE;
  unsigned long now = millis();
  bool inEvent = (state == ST_DANGER || state == ST_ALERT_SENT);
  p.sessionId = sessionId;
  p.voice = inEvent ? latchVoice : (voiceAt && now - voiceAt <= cfg.windowMs);
  p.vibration = inEvent ? latchVib : (vibAt && now - vibAt <= cfg.windowMs);
  p.button = inEvent ? latchButton : 0;
  p.danger = inEvent;
  p.trigger = inEvent ? trigger : (uint8_t)TRIG_NONE;
  p.state = state;
  p.sensorsOk = (micOk ? 1 : 0) | 2 | (buttonOk ? 4 : 0);   // a digital vibration switch cannot self-test
  p.battery = 255;                                          // no battery measurement yet
  p.cfgVersion = cfg.cfgVersion;
  p.micDb10 = (int16_t)(micDb * 10);
  if (state == ST_COOLDOWN) p.voice = p.vibration = 0;
  p.eventId = eventId;
  p.counter = ++pktCounter;
  p.uptimeMs = now;
  pktSeal(p);
  esp_now_send(RECEIVER_MAC, (const uint8_t *)&p, sizeof(p));
}

void linkTask(unsigned long now) {
  static unsigned long lastSend = 0;
  unsigned long period = (state == ST_DANGER) ? 300 : 1000;   // repeat fast until the receiver confirms
  if (stateDirty || now - lastSend >= period) {
    stateDirty = false;
    lastSend = now;
    sendState();
  }
}

void applyConfig() {
  if (!cfgPending) return;
  if (cfgIn.cfgVersion != cfg.cfgVersion) {
    cfg.cfgVersion = cfgIn.cfgVersion;
    cfg.voiceThresholdDb = constrain(cfgIn.voiceThresholdDb, 3, 60);
    cfg.vibMinPulses = constrain(cfgIn.vibMinPulses, 1, 50);
    cfg.windowMs = constrain(cfgIn.windowMs, 1000, 30000);
    cfg.debounceMs = constrain(cfgIn.debounceMs, 5, 200);
    cfg.cooldownMs = constrain(cfgIn.cooldownMs, 2000, 60000);
    cfg.dangerHoldMs = constrain(cfgIn.dangerHoldMs, 5000, 60000);
    prefs.putBytes("cfg", &cfg, sizeof(cfg));
    Serial.printf("[CFG] v%u applied: voice +%u dB, vib %u pulses, window %u ms, cooldown %u ms\n", cfg.cfgVersion,
                  cfg.voiceThresholdDb, cfg.vibMinPulses, cfg.windowMs, cfg.cooldownMs);
    stateDirty = true;
  }
  cfgPending = false;
}

// ======================= STATUS LED =======================
void ledTask(unsigned long now) {
  static unsigned long last = 0;
  if (now - last < 100) return;
  last = now;
  bool blink = (now / 250) % 2;
  switch (state) {
    case ST_IDLE:           rgbLedWrite(PIN_LED, 0, (now / 1000) % 3 == 0 ? 6 : 0, 0); break;  // dim green pulse
    case ST_VOICE_WAIT_VIB:
    case ST_VIB_WAIT_VOICE: rgbLedWrite(PIN_LED, 30, 18, 0); break;                            // amber
    case ST_DANGER:         rgbLedWrite(PIN_LED, blink ? 60 : 0, 0, 0); break;                 // fast red blink
    case ST_ALERT_SENT:     rgbLedWrite(PIN_LED, 50, 0, 0); break;                             // solid red
    case ST_COOLDOWN:       rgbLedWrite(PIN_LED, 0, 0, 20); break;                             // blue
  }
}

// ======================= SERIAL TEST COMMANDS =======================
void serialTask() {
  if (!Serial.available()) return;
  String c = Serial.readStringUntil('\n');
  c.trim();
  unsigned long now = millis();
  if (c == "v")      { voiceAt = now; Serial.println(F("VOICE DETECTED  (simulated)")); }
  else if (c == "m") { vibAt = now; Serial.println(F("VIBRATION DETECTED  (simulated)")); }
  else if (c == "b") { buttonEdge = true; Serial.println(F("BUTTON PRESSED  (simulated)")); }
  else if (c == "c") calibrateMic();
  else if (c == "s") Serial.printf("[STATUS] state=%s trigger=%s event=#%u acked=#%u mic=%.1f dBFS floor=%.1f cfg=v%u\n",
                                   stateName(state), triggerLabel(trigger), eventId, ackedEventId, micDb, noiseFloor,
                                   cfg.cfgVersion);
}

void setup() {
  sessionId = esp_random();
  if (!sessionId) sessionId = 1;
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 3000) delay(10);
  Serial.printf("\n=== %s | SENDER | fw %s ===\n", DEVICE_NAME, FW_VERSION);

  prefs.begin("ssd", false);
  if (prefs.getBytesLength("cfg") == sizeof(cfg)) prefs.getBytes("cfg", &cfg, sizeof(cfg));   // saved settings

  pinMode(PIN_BUTTON, INPUT_PULLUP);
  delay(5);
  buttonOk = digitalRead(PIN_BUTTON) == HIGH;   // stuck LOW at boot = wiring fault
  if (!buttonOk) Serial.println(F("[WARN] button reads PRESSED at boot: check wiring"));
  btnStable = btnLastRaw = digitalRead(PIN_BUTTON);

  pinMode(PIN_VIB, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIN_VIB), onVibEdge, CHANGE);

#if MIC_IS_ANALOG
  analogSetPinAttenuation(PIN_MIC_AO, ADC_11db);
#else
  i2s.setPins(PIN_MIC_BCLK, PIN_MIC_WS, -1, PIN_MIC_SD);
  if (!i2s.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT))
    Serial.println(F("[MIC] I2S start FAILED"));
  for (int i = 0; i < 10; i++) readMicDb();     // discard start-up samples
#endif
  calibrateMic();

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) Serial.println(F("[LINK] ESP-NOW init FAILED"));
  esp_now_register_send_cb(onSent);
  esp_now_register_recv_cb(onRecv);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, RECEIVER_MAC, 6);
  peer.channel = ESPNOW_CHANNEL;
  peer.ifidx = WIFI_IF_STA;
  esp_now_add_peer(&peer);
  Serial.println(F("Ready. Test keys: v=voice m=vibration b=button s=status c=recalibrate"));
}

void loop() {
  unsigned long now = millis();
  micTask(now);          // ~16 ms per call (one microphone block)
  vibTask(now);
  buttonTask(now);
  serialTask();
  applyConfig();
  now = millis();
  stateMachine(now);
  linkTask(now);
  ledTask(now);
}
