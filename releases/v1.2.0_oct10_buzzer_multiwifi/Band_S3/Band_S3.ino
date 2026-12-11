/*
  ============================================================================
  SMART SAFETY DEVICE  |  BAND (wearable)  |  ESP32-S3 Super Mini   fw 1.1.1
  ============================================================================
  ARDUINO MENU: "ESP32S3 Dev Module", USB CDC On Boot = Enabled,
                USB Mode = Hardware CDC and JTAG, Flash 4MB, PSRAM QSPI
  LIBRARY:      U8g2 (by oliver)

  WIRING                                   S3 GPIO
    INMP441   SCK / WS / SD / L/R          4 / 5 / 6 / GND     VDD 3V3
    Vibration DO                           8                   VCC 3V3
    Panic button  (other leg to GND)       7
    1.3" OLED SDA / SCK                    9 / 10              VDD 3V3
    Battery sense (optional, see README)   2  via 100k/100k divider
    Status LED                             48 (on board)

  BUTTON
    short press (< 0.7 s)            -> PANIC  (path B)
    hold 0.7 s, then release         -> next watch face (screen shows the hint)
    keep holding to 3 s              -> PANIC  (a frightened hold still raises the alarm)

  DANGER LOGIC (unchanged from Stage 4, tested)
    PATH A  voice AND vibration within 5 s     PATH B  button     BOTH  A and B in one event

  SERIAL TEST KEYS: v voice, m vibration, b button, f next face, s status, c recalibrate mic
  ============================================================================
*/
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_system.h>
#include <ESP_I2S.h>
#include <Preferences.h>
#include "Protocol.h"
#include "BandState.h"
#include "WatchUI.h"

#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "Wrong board. The BAND firmware is for the ESP32-S3 Super Mini (ESP32S3 Dev Module)."
#endif
#if !ARDUINO_USB_CDC_ON_BOOT
#error "Set Tools > USB CDC On Boot = Enabled."
#endif

#define MIC_IS_ANALOG 0            // 1 = analog mic module on GPIO1 instead of the INMP441
#define BAT_ADC_PIN  -1            // set to 2 after fitting the battery divider (README)
const int PIN_MIC_BCLK = 4, PIN_MIC_WS = 5, PIN_MIC_SD = 6, PIN_MIC_AO = 1;
const int PIN_BUTTON = 7, PIN_VIB = 8, PIN_LED = 48;

const unsigned long VOICE_MIN_MS = 150;        // sustained sound, not a click
const float ABS_MIN_DBFS = -65.0;
const unsigned long BUTTON_MIN_GAP_MS = 2000;  // the button is never blocked longer than this
Preferences prefs;
I2SClass i2s;

volatile uint32_t vibEdges = 0;
void IRAM_ATTR onVibEdge() { vibEdges = vibEdges + 1; }
unsigned long loudSince = 0, lastButtonDangerAt = 0;
bool voiceLatched = false, buttonEdge = false;
int btnStable = HIGH, btnLastRaw = HIGH;
unsigned long btnChangedAt = 0;
bool holdConsumed = false;

uint32_t pktCounter = 0, bootSession = 0;
bool eventAcknowledged = false;
portMUX_TYPE inboxLock = portMUX_INITIALIZER_UNLOCKED;
bool stateDirty = true;
volatile uint8_t sendFails = 0;
volatile bool hubPending = false, cfgPending = false;
HubStatusPacket hubIn;
ConfigPacket cfgIn;

bool inAlert() { return state == ST_DANGER || state == ST_ALERT_SENT; }

// ======================= MICROPHONE =======================
float readMicDb() {
#if MIC_IS_ANALOG
  double sum = 0, sq = 0;
  for (int i = 0; i < 200; i++) { double v = analogReadMilliVolts(PIN_MIC_AO); sum += v; sq += v * v; }
  double mean = sum / 200, var = sq / 200 - mean * mean;
  return 20.0 * log10((var > 1 ? sqrt(var) : 1) / 1650.0);
#else
  static int32_t buf[256];                                 // 16 ms at 16 kHz
  size_t got = i2s.readBytes((char *)buf, sizeof(buf));
  int n = got / 4;
  if (n == 0) return -120;
  double sum = 0, sq = 0;
  for (int i = 0; i < n; i++) { double s = buf[i] >> 8; sum += s; sq += s * s; }
  double mean = sum / n, var = sq / n - mean * mean;
  return 20.0 * log10((var > 1 ? sqrt(var) : 1) / 8388608.0);
#endif
}

void calibrateMic() {
  double acc = 0, mn = 0, mx = -200;
  int n = 0;
  unsigned long t0 = millis();
  while (millis() - t0 < 1200) { float d = readMicDb(); acc += d; n++; mn = min(mn, (double)d); mx = max(mx, (double)d); }
  noiseFloor = acc / max(n, 1);
  micOk = (mx > -115) && (mx - mn > 0.05);
  Serial.printf("[MIC] background %.1f dBFS, %s\n", noiseFloor, micOk ? "OK" : "NO SIGNAL");
}

void micTask(unsigned long now) {
  micDb = readMicDb();
  bool loud = micDb > noiseFloor + cfg.voiceThresholdDb && micDb > ABS_MIN_DBFS;
  if (loud) {
    if (!loudSince) loudSince = now;
    if (!voiceLatched && now - loudSince >= VOICE_MIN_MS) {
      voiceLatched = true;
      voiceAt = now;
      stateDirty = true;
      Serial.printf("VOICE DETECTED (%.1f dB above background)\n", micDb - noiseFloor);
    }
  } else {
    loudSince = 0;
    voiceLatched = false;
    noiseFloor = 0.995f * noiseFloor + 0.005f * micDb;
  }
}

// ======================= VIBRATION =======================
void vibTask(unsigned long now) {
  static unsigned long winStart = 0;
  if (now - winStart < 250) return;
  winStart = now;
  noInterrupts(); uint32_t e = vibEdges; vibEdges = 0; interrupts();
  if (e >= cfg.vibMinPulses) {
    if (now - vibAt > 1000) { Serial.printf("VIBRATION DETECTED (%lu pulses)\n", (unsigned long)e); stateDirty = true; }
    vibAt = now;
  }
}

// ======================= BUTTON: short = panic, hold = face, long hold = SOS =======================
void nextFace(unsigned long now) {
  cfg.face = (cfg.face + 1) % FACE_COUNT;
  prefs.putUChar("face", cfg.face);
  faceToastUntil = now + 1100;
  stateDirty = true;
  Serial.printf("WATCH FACE -> %s\n", FACE_NAMES[cfg.face]);
}

void buttonTask(unsigned long now) {
  int raw = digitalRead(PIN_BUTTON);
  if (raw != btnLastRaw) { btnLastRaw = raw; btnChangedAt = now; }
  if (now - btnChangedAt >= cfg.debounceMs && raw != btnStable) {
    btnStable = raw;
    if (btnStable == LOW) { holdStartMs = now - cfg.debounceMs; holdConsumed = false; }
    else {
      unsigned long held = now - holdStartMs;
      if (!holdConsumed) {
        if (held < cfg.faceHoldMs) { buttonEdge = true; Serial.println("BUTTON SHORT PRESS -> PANIC"); }
        else if (!inAlert()) nextFace(now);              // never change face over an alert
      }
      holdPhase = 0;
    }
  }
  if (btnStable == LOW && !holdConsumed) {
    unsigned long held = now - holdStartMs;
    if (held >= cfg.sosHoldMs) {
      buttonEdge = true;
      holdConsumed = true;
      holdPhase = 0;
      Serial.println("BUTTON HELD -> PANIC (SOS hold)");
    } else if (held >= cfg.faceHoldMs && !inAlert()) holdPhase = 1;
  }
}

// ======================= DANGER STATE MACHINE (tested in Stage 4) =======================
void setState(BandState s) {
  if (s == state) return;
  state = s;
  stateDirty = true;
  Serial.printf("STATE -> %s\n", bandStateName(s));
}

void startDanger(uint8_t trig) {
  eventId++;
  if (!eventId) eventId = 1;
  eventAcknowledged = false;
  prefs.putUShort("event", eventId);         // persisted counter, qualified by boot session
  trigger = trig;
  latchVoice = latchVib = (trig == TRIG_VOICE_VIBRATION || trig == TRIG_BOTH);
  latchButton = (trig == TRIG_BUTTON || trig == TRIG_BOTH);
  if (latchButton) lastButtonDangerAt = millis();
  dangerAt = alertStartMs = millis();
  lastAlertEpoch = nowEpoch();
  Serial.printf("*** DANGER CONFIRMED  event #%u  SOURCE: %s ***\n", eventId, triggerName(trig));
  setState(ST_DANGER);
}

void stateMachine(unsigned long now) {
  bool voiceRecent = voiceAt && now - voiceAt <= cfg.windowMs;
  bool vibRecent = vibAt && now - vibAt <= cfg.windowMs;
  bool pathA = voiceRecent && vibRecent;
  bool pathB = buttonEdge;
  buttonEdge = false;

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
      if (pathB && trigger == TRIG_VOICE_VIBRATION) {
        trigger = TRIG_BOTH; latchButton = true; stateDirty = true; ackedEventId = 0; eventAcknowledged = false;
        Serial.println("*** BUTTON ALSO PRESSED: SOURCE -> BOTH ***");
        setState(ST_DANGER);
      }
      if (pathA && trigger == TRIG_BUTTON) {
        trigger = TRIG_BOTH; latchVoice = latchVib = true; stateDirty = true; ackedEventId = 0; eventAcknowledged = false;
        Serial.println("*** VOICE + VIBRATION ALSO CONFIRMED: SOURCE -> BOTH ***");
        setState(ST_DANGER);
      }
      if (state == ST_DANGER && eventAcknowledged) {
        Serial.printf("ALERT SENT: hub confirmed event #%u\n", eventId);
        setState(ST_ALERT_SENT);
      }
      if (now - dangerAt >= cfg.dangerHoldMs && state == ST_ALERT_SENT) {
        latchVoice = latchVib = latchButton = false;
        trigger = TRIG_NONE;
        voiceAt = vibAt = 0;
        cooldownAt = now;
        setState(ST_COOLDOWN);
      }
      break;

    case ST_COOLDOWN:
      if (pathB && now - lastButtonDangerAt >= BUTTON_MIN_GAP_MS) startDanger(TRIG_BUTTON);
      else if (now - cooldownAt >= cfg.cooldownMs) { voiceAt = vibAt = 0; setState(ST_IDLE); }
      break;
  }
}

// ======================= ESP-NOW LINK =======================
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
void onSent(const esp_now_send_info_t *, esp_now_send_status_t st) {
#else
void onSent(const uint8_t *, esp_now_send_status_t st) {
#endif
  if (st == ESP_NOW_SEND_SUCCESS) sendFails = 0;
  else if (sendFails < 250) sendFails = sendFails + 1;
}

void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (memcmp(info->src_addr, HUB_MAC, 6) != 0) return;
  portENTER_CRITICAL(&inboxLock);
  if (len == sizeof(HubStatusPacket) && !hubPending) { memcpy(&hubIn, data, len); hubPending = true; }
  else if (len == sizeof(ConfigPacket) && !cfgPending) { memcpy(&cfgIn, data, len); cfgPending = true; }
  portEXIT_CRITICAL(&inboxLock);
}

void sendState() {
  StatePacket p = {};
  p.msgType = MSG_STATE;
  unsigned long now = millis();
  p.voice = inAlert() ? latchVoice : voiceRecentForUi();
  p.vibration = inAlert() ? latchVib : vibRecentForUi();
  p.button = inAlert() ? latchButton : 0;
  p.danger = inAlert();
  p.trigger = inAlert() ? trigger : (uint8_t)TRIG_NONE;
  p.state = state;
  p.sensorsOk = (micOk ? 1 : 0) | 2 | (buttonOk ? 4 : 0) | (oledOk ? 8 : 0);
  p.battery = batteryPct;
  p.cfgVersion = cfg.cfgVersion;
  p.face = cfg.face;
  p.micDb10 = (int16_t)(micDb * 10);
  p.eventId = eventId;
  p.session = bootSession;
  p.counter = ++pktCounter;
  p.uptimeMs = now;
  pktSeal(p);
  // Immediate API failures do not necessarily produce a send callback.
  esp_err_t result = esp_now_send(HUB_MAC, (const uint8_t *)&p, sizeof(p));
  if (result != ESP_OK && sendFails < 250) sendFails = sendFails + 1;
}

void linkTask(unsigned long now) {
  static unsigned long lastSend = 0, lastHop = 0;
  // fast while searching for the hub or while an alert is unconfirmed
  unsigned long period = !hubLinked() ? 250 : state == ST_DANGER ? 300 : 1000;
  if (stateDirty || now - lastSend >= period) {
    stateDirty = false;
    lastSend = now;
    sendState();
  }
  // The hub may move channel when it joins a Wi-Fi network: follow it.
  // Search even if callbacks stop or link-layer success has no application reply.
  if (!hubLinked() && now - lastHop >= 1000) {
    lastHop = now;
    sendFails = 0;
    uint8_t next = channel % 13 + 1;
    if (esp_wifi_set_channel(next, WIFI_SECOND_CHAN_NONE) == ESP_OK) channel = next;
  }
}

void handleIncoming() {
  if (hubPending) {
    portENTER_CRITICAL(&inboxLock);
    HubStatusPacket h = hubIn;
    hubPending = false;
    portEXIT_CRITICAL(&inboxLock);
    if (pktValid(h, MSG_HUB_STATUS)) {
      if (!hubLinked()) Serial.printf("[LINK] hub found on channel %u\n", channel);
      hub = h;
      hubSeen = true;
      hubRxMs = millis();
      if (h.ackSession == bootSession && h.ackEventId == eventId &&
          h.ackTrigger == trigger && inAlert()) {
        ackedEventId = h.ackEventId;
        eventAcknowledged = true;
      }
      tzMin = h.tzMin;
      if (h.epoch > 1700000000UL) { epochBase = h.epoch; hubEpochAtMs = millis(); }
    }
  }
  if (cfgPending) {
    portENTER_CRITICAL(&inboxLock);
    ConfigPacket c = cfgIn;
    cfgPending = false;
    portEXIT_CRITICAL(&inboxLock);
    if (pktValid(c, MSG_CONFIG) && c.cfgVersion != cfg.cfgVersion) {
      cfg.cfgVersion = c.cfgVersion;
      cfg.voiceThresholdDb = constrain(c.voiceThresholdDb, 3, 60);
      cfg.vibMinPulses = constrain(c.vibMinPulses, 1, 50);
      cfg.windowMs = constrain(c.windowMs, 1000, 30000);
      cfg.debounceMs = constrain(c.debounceMs, 5, 200);
      cfg.cooldownMs = constrain(c.cooldownMs, 2000, 60000);
      cfg.dangerHoldMs = constrain(c.dangerHoldMs, 5000, 60000);
      cfg.faceHoldMs = constrain(c.faceHoldMs, 400, 1500);
      cfg.sosHoldMs = constrain(c.sosHoldMs, (uint16_t)(cfg.faceHoldMs + 1000), 8000);
      if (c.face < FACE_COUNT) { cfg.face = c.face; prefs.putUChar("face", cfg.face); }
      prefs.putBytes("cfg", &cfg, sizeof(cfg));
      Serial.printf("[CFG] v%u applied\n", cfg.cfgVersion);
      stateDirty = true;
    }
  }
}

// ======================= BATTERY (optional hardware) =======================
void batteryTask(unsigned long now) {
#if BAT_ADC_PIN >= 0
  static unsigned long last = 0;
  if (now - last < 10000 && last) return;
  last = now;
  uint32_t mv = 0;
  for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(BAT_ADC_PIN);
  mv = mv / 16 * 2;                                         // 100k/100k divider
  // Li-ion: 3.3 V = 0 %, 4.15 V = 100 % (simple linear estimate)
  batteryPct = constrain(((int)mv - 3300) * 100 / 850, 0, 100);
#else
  (void)now;                                                 // no divider fitted: battery stays "not measured"
#endif
}

void ledTask(unsigned long now) {
  static unsigned long last = 0;
  if (now - last < 100) return;
  last = now;
  bool blink = (now / 250) % 2;
  switch (state) {
    case ST_IDLE:           rgbLedWrite(PIN_LED, 0, (now / 1000) % 4 == 0 && hubLinked() ? 5 : 0, 0); break;
    case ST_VOICE_WAIT_VIB:
    case ST_VIB_WAIT_VOICE: rgbLedWrite(PIN_LED, 25, 14, 0); break;
    case ST_DANGER:         rgbLedWrite(PIN_LED, blink ? 60 : 0, 0, 0); break;
    case ST_ALERT_SENT:     rgbLedWrite(PIN_LED, 40, 0, 0); break;
    case ST_COOLDOWN:       rgbLedWrite(PIN_LED, 0, 0, 15); break;
  }
}

void serialTask() {
  if (!Serial.available()) return;
  static String input;
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\n') break;
    if (ch != '\r' && input.length() < 32) input += ch;
    if (!Serial.available()) return;
  }
  String c = input;
  input = "";
  c.trim();
  unsigned long now = millis();
  if (c == "v")      { voiceAt = now; stateDirty = true; Serial.println("VOICE (simulated)"); }
  else if (c == "m") { vibAt = now; stateDirty = true; Serial.println("VIBRATION (simulated)"); }
  else if (c == "b") { buttonEdge = true; Serial.println("BUTTON (simulated)"); }
  else if (c == "f") nextFace(now);
  else if (c == "c") calibrateMic();
  else if (c == "s") Serial.printf("[STATUS] %s trig=%s event=#%u acked=#%u hub=%s ch=%u stage=%s mic=%.1f\n",
                                   bandStateName(state), triggerName(trigger), eventId, ackedEventId,
                                   hubLinked() ? "linked" : "lost", channel, alertStageName(hub.alertStage), micDb);
}

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 1500) delay(10);
  Serial.printf("\n=== %s | BAND | fw %s ===\n", PRODUCT_NAME, FW_VERSION);

  prefs.begin("band", false);
  if (prefs.getBytesLength("cfg") == sizeof(cfg)) prefs.getBytes("cfg", &cfg, sizeof(cfg));
  cfg.face = prefs.getUChar("face", cfg.face) % FACE_COUNT;
  eventId = prefs.getUShort("event", 0);

  oledOk = oled.begin();
  oled.setBusClock(400000);                       // 400 kHz: a full frame takes ~25 ms
  oled.setContrast(200);
  if (oledOk) bootLogoReveal();
  bootScreen(0, 0, 0, "BAND STARTING");

  pinMode(PIN_BUTTON, INPUT_PULLUP);
  delay(5);
  buttonOk = digitalRead(PIN_BUTTON) == HIGH;
  btnStable = btnLastRaw = digitalRead(PIN_BUTTON);
  pinMode(PIN_VIB, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIN_VIB), onVibEdge, CHANGE);

#if MIC_IS_ANALOG
  analogSetPinAttenuation(PIN_MIC_AO, ADC_11db);
#else
  i2s.setPins(PIN_MIC_BCLK, PIN_MIC_WS, -1, PIN_MIC_SD);
  i2s.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT);
  for (int i = 0; i < 10; i++) readMicDb();
#endif
  calibrateMic();
  bootScreen(micOk ? 1 : 2, buttonOk ? 1 : 2, 0, "FINDING HUB...");

  WiFi.mode(WIFI_STA);
  bootSession = esp_random();
  if (!bootSession) bootSession = 1;
  WiFi.setSleep(false);
  WiFi.disconnect();
  esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  esp_now_init();
  esp_now_register_send_cb(onSent);
  esp_now_register_recv_cb(onRecv);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, HUB_MAC, 6);
  peer.channel = 0;                               // 0 = whatever channel the radio is on now
  peer.ifidx = WIFI_IF_STA;
  esp_now_add_peer(&peer);

  // Look for the hub for up to 12 s (all 13 channels), then continue anyway
  t0 = millis();
  // Link discovery continues in loop(), where panic/sensor processing is active.
  linkTask(millis());
  bootScreen(micOk ? 1 : 2, buttonOk ? 1 : 2, hubLinked() ? 1 : 2, hubLinked() ? "READY" : "READY - NO HUB YET");
  delay(700);
  Serial.println("Ready. Keys: v m b f s c");
}

void loop() {
  unsigned long now = millis();
  micTask(now);              // 16 ms (one microphone block)
  vibTask(now);
  buttonTask(now);
  serialTask();
  handleIncoming();
  stateMachine(now);         // emergency logic runs before any drawing
  linkTask(now);
  batteryTask(now);
  ledTask(now);
  static unsigned long lastDraw = 0;
  unsigned long period = (holdPhase || inAlert()) ? 100 : 200;
  if (oledOk && now - lastDraw >= period) { lastDraw = now; drawWatch(); }
}
