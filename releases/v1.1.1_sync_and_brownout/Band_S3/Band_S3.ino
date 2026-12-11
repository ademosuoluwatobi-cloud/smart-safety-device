/*
  ============================================================================
  SMART SAFETY DEVICE  |  WEARABLE (band)  |  ESP32-S3 Super Mini   fw 1.1.0
  ============================================================================
  ARDUINO MENU: "ESP32S3 Dev Module", USB CDC On Boot = Enabled,
                USB Mode = Hardware CDC and JTAG, Flash 4MB, PSRAM QSPI
  LIBRARY:      U8g2 (by oliver)

  WIRING                                   S3 GPIO
    INMP441   SCK / WS / SD / L/R          5 / 12 / 6 / GND    VDD 3V3
    Vibration DO                           8                   VCC 3V3
    Panic button  (other leg to GND)       7
    1.3" OLED SDA / SCK                    9 / 10              VDD 3V3
    Battery   not measured: percentage estimated from on-time (about 30 min per charge)
    Status LED                             48 (on board)

  BUTTON (GPIO 7, the only button)
    short press (< 0.7 s)            -> PANIC  (path B)
    hold 0.7 s, then release         -> next watch face (slides in); after the last face: POWER page
    on the POWER page: hold 1.85 s, then release -> band OFF (deep sleep)
    keep holding to 3 s              -> PANIC  (a frightened hold still raises the alarm, on any page)
    band OFF: hold 1.5 s             -> band ON (a short touch does not wake it)

  DANGER LOGIC (unchanged from Stage 4, tested)
    PATH A  voice AND vibration within 5 s     PATH B  button     BOTH  A and B in one event

  SERIAL TEST KEYS: v voice, m vibration, b button, f next face, s status, c recalibrate mic, o power off
  ============================================================================
*/
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <ESP_I2S.h>
#include <Preferences.h>
#include <esp_sleep.h>
#include <driver/rtc_io.h>
#include "Protocol.h"
#include "BandState.h"
#include "WatchUI.h"

#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "Wrong board. The wearable firmware is for the ESP32-S3 Super Mini (ESP32S3 Dev Module)."
#endif
#if !ARDUINO_USB_CDC_ON_BOOT
#error "Set Tools > USB CDC On Boot = Enabled."
#endif

#define MIC_IS_ANALOG 0            // 1 = analog mic module on GPIO1 instead of the INMP441
// Battery: no voltage is measured. The cell lasts about 25-30 min of use, so the percentage is counted
// down from on-time (see BATTERY below). Change these two if a bigger cell is fitted.
const uint32_t BAT_LIFE_S = 30 * 60;      // 100 % -> 0 % over 30 minutes switched on
const uint32_t BAT_WARN_S = 25 * 60;      // "RECHARGE BATTERY" from 25 minutes
void batterySave();
const int PIN_MIC_BCLK = 5, PIN_MIC_WS = 12, PIN_MIC_SD = 6, PIN_MIC_AO = 1;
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

uint32_t pktCounter = 0;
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
// Faces 0..FACE_COUNT-1, then the POWER page, then face 0 again. The new page slides in.
void nextFace(unsigned long now) {
  fxBegin();                                         // the frame on screen now slides out to the left
  if (powerPage) { powerPage = false; cfg.face = 0; }
  else if (cfg.face + 1 >= FACE_COUNT) powerPage = true;
  else cfg.face++;
  if (!powerPage) prefs.putUChar("face", cfg.face);
  faceToastUntil = now + FX_MS + 1100;
  stateDirty = true;
  Serial.printf("WATCH FACE -> %s\n", powerPage ? "POWER" : FACE_NAMES[cfg.face]);
}

// ======================= POWER: the same button turns the band off and on =======================
// OFF = deep sleep. Wake source: the button (GPIO 7 is an RTC pin). A wake only counts as ON after a
// 1.5 s hold, so a knock or brush against the button does not switch the band on.
const unsigned long POWER_ON_HOLD_MS = 1500;
void sleepUntilButton() {
  rgbLedWrite(PIN_LED, 0, 0, 0);
  if (oledOk) oled.setPowerSave(1);
  while (digitalRead(PIN_BUTTON) == LOW) delay(10);  // wait for release, or it would wake at once
  delay(50);
  rtc_gpio_pullup_en((gpio_num_t)PIN_BUTTON);
  rtc_gpio_pulldown_dis((gpio_num_t)PIN_BUTTON);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)PIN_BUTTON, 0);
  Serial.println("[POWER] band off (deep sleep). Hold the button 1.5 s to turn it on.");
  Serial.flush();
  esp_deep_sleep_start();
}
void powerOff() {
  Serial.println("[POWER] turning off");
  batterySave();
  if (oledOk) powerOffScreen();
  powerPage = false;
  sleepUntilButton();
}
// Runs first in setup(). After a button wake: ON only if the button stays held for 1.5 s.
void powerOnCheck() {
  if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_EXT0) return;   // power-up or reset: start normally
  rtc_gpio_deinit((gpio_num_t)PIN_BUTTON);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  oledOk = oled.begin();
  if (oledOk) { oled.setBusClock(400000); oled.setPowerSave(0); }
  unsigned long t0 = millis();
  while (digitalRead(PIN_BUTTON) == LOW) {
    float p = (millis() - t0) / (float)POWER_ON_HOLD_MS;
    if (oledOk) powerOnHoldScreen(p);
    if (p >= 1) {                                    // ON: wait for release so the hold is not read as SOS
      while (digitalRead(PIN_BUTTON) == LOW) delay(10);
      return;
    }
    delay(20);
  }
  sleepUntilButton();                                // released too early: stay off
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
        else if (powerPage && held >= powerHoldMs() && !inAlert()) powerOff();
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
    } else if (held >= cfg.faceHoldMs && !inAlert()) holdPhase = (powerPage && held >= powerHoldMs()) ? 3 : 1;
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
  prefs.putUShort("event", eventId);         // event numbers never repeat after a reboot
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
        trigger = TRIG_BOTH; latchButton = true; stateDirty = true; ackedEventId = 0;
        Serial.println("*** BUTTON ALSO PRESSED: SOURCE -> BOTH ***");
        setState(ST_DANGER);
      }
      if (pathA && trigger == TRIG_BUTTON) {
        trigger = TRIG_BOTH; latchVoice = latchVib = true; stateDirty = true; ackedEventId = 0;
        Serial.println("*** VOICE + VIBRATION ALSO CONFIRMED: SOURCE -> BOTH ***");
        setState(ST_DANGER);
      }
      if (state == ST_DANGER && ackedEventId == eventId) {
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
  if (len == sizeof(HubStatusPacket) && !hubPending) { memcpy(&hubIn, data, len); hubPending = true; }
  else if (len == sizeof(ConfigPacket) && !cfgPending) { memcpy(&cfgIn, data, len); cfgPending = true; }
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
  p.counter = ++pktCounter;
  p.uptimeMs = now;
  pktSeal(p);
  esp_now_send(HUB_MAC, (const uint8_t *)&p, sizeof(p));
}

void linkTask(unsigned long now) {
  static unsigned long lastSend = 0;
  // fast while searching for the hub or while an alert is unconfirmed
  unsigned long period = !hubLinked() ? 250 : state == ST_DANGER ? 300 : 1000;
  if (stateDirty || now - lastSend >= period) {
    stateDirty = false;
    lastSend = now;
    sendState();
  }
  // The hub may move channel when it joins a Wi-Fi network: follow it.
  if (sendFails >= 3 && !hubLinked()) {
    sendFails = 0;
    channel = channel % 13 + 1;
    esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  }
}

void handleIncoming() {
  if (hubPending) {
    HubStatusPacket h = hubIn;
    hubPending = false;
    if (pktValid(h, MSG_HUB_STATUS)) {
      if (!hubLinked()) Serial.printf("[LINK] secondary unit found on channel %u\n", channel);
      hub = h;
      hubSeen = true;
      hubRxMs = millis();
      ackedEventId = h.ackEventId;
      tzMin = h.tzMin;
      if (h.epoch > 1700000000UL) { epochBase = h.epoch; hubEpochAtMs = millis(); }
    }
  }
  if (cfgPending) {
    ConfigPacket c = cfgIn;
    cfgPending = false;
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
      if (c.face < FACE_COUNT) { cfg.face = c.face; powerPage = false; prefs.putUChar("face", cfg.face); }
      c.owner[sizeof(c.owner) - 1] = 0;
      if (strcmp(c.owner, ownerName)) { strlcpy(ownerName, c.owner, sizeof(ownerName)); prefs.putString("owner", ownerName); }
      prefs.putBytes("cfg", &cfg, sizeof(cfg));
      Serial.printf("[CFG] v%u applied\n", cfg.cfgVersion);
      stateDirty = true;
    }
  }
}

// ======================= BATTERY (estimated from on-time) =======================
// 100 % at a cold power-up (battery switch or USB plugged in = freshly charged), then down in a straight
// line to 0 % after BAT_LIFE_S of on-time. Turning the band off and on with the button keeps the count,
// and so does a crash or brown-out restart (the count is saved every minute). The on-time itself is never shown.
uint32_t batUsedS = 0;
unsigned long batTickMs = 0, batNextWarn = 0;
void batterySave() { prefs.putUInt("batUsed", batUsedS); }
uint8_t batteryEstimate() {
  if (batUsedS >= BAT_LIFE_S) return 0;
  return (uint8_t)(100 - (batUsedS * 100) / BAT_LIFE_S);
}
void batteryBegin() {
  esp_reset_reason_t r = esp_reset_reason();
  batUsedS = r == ESP_RST_POWERON ? 0 : prefs.getUInt("batUsed", 0);
  if (r == ESP_RST_POWERON) batterySave();
  batTickMs = millis();
  Serial.printf("[BATT] %s: %u %% (estimated from on-time)\n", r == ESP_RST_POWERON ? "cold start, full" : "continuing", batteryPct = batteryEstimate());
}
void batteryTask(unsigned long now) {
  if (now - batTickMs < 1000) return;
  uint32_t s = (now - batTickMs) / 1000;
  batTickMs += s * 1000;
  batUsedS += s;
  if (batUsedS % 60 < s) batterySave();                     // once a minute
  uint8_t pct = batteryEstimate();
  if (pct != batteryPct) { batteryPct = pct; stateDirty = true; }
  batteryLow = batUsedS >= BAT_WARN_S;
  // warning card: when it starts, then every 60 s for 4 s (never over an alert screen)
  if (batteryLow && now >= batNextWarn) { rechargeUntil = now + 4000; batNextWarn = now + 60000; Serial.printf("[BATT] %u %%: RECHARGE BATTERY\n", batteryPct); }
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
  String c = Serial.readStringUntil('\n');
  c.trim();
  unsigned long now = millis();
  if (c == "v")      { voiceAt = now; stateDirty = true; Serial.println("VOICE (simulated)"); }
  else if (c == "m") { vibAt = now; stateDirty = true; Serial.println("VIBRATION (simulated)"); }
  else if (c == "b") { buttonEdge = true; Serial.println("BUTTON (simulated)"); }
  else if (c == "f") nextFace(now);
  else if (c == "o") powerOff();
  else if (c == "c") calibrateMic();
  else if (c == "s") Serial.printf("[STATUS] %s trig=%s event=#%u acked=#%u hub=%s ch=%u stage=%s mic=%.1f\n",
                                   bandStateName(state), triggerName(trigger), eventId, ackedEventId,
                                   hubLinked() ? "linked" : "lost", channel, alertStageName(hub.alertStage), micDb);
  else if (c == "w") Serial.printf("[WEARER] %s\n", ownerName[0] ? ownerName : "(not registered)");
}

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 1500) delay(10);
  powerOnCheck();                                 // after "off": stay off unless the button is held 1.5 s
  Serial.printf("\n=== %s | WEARABLE | fw %s ===\n", PRODUCT_NAME, FW_VERSION);

  prefs.begin("band", false);
  strlcpy(ownerName, prefs.getString("owner", "").c_str(), sizeof(ownerName));
  if (prefs.getBytesLength("cfg") == sizeof(cfg)) prefs.getBytes("cfg", &cfg, sizeof(cfg));
  cfg.face = prefs.getUChar("face", cfg.face) % FACE_COUNT;
  eventId = prefs.getUShort("event", 0);
  batteryBegin();

  if (!oledOk) oledOk = oled.begin();
  oled.setBusClock(400000);                       // 400 kHz: a full frame takes ~25 ms
  oled.setPowerSave(0);
  oled.setContrast(200);
  if (oledOk) { bootSequence(); bootCheckSlideIn(); }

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
  bootScreen(micOk ? 1 : 2, buttonOk ? 1 : 2, 0, "FINDING UNIT...");

  WiFi.mode(WIFI_STA);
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

  // Look for the secondary unit for up to 12 s (all 13 channels), then continue anyway
  t0 = millis();
  while (!hubLinked() && millis() - t0 < 12000) { linkTask(millis()); handleIncoming(); delay(20); }
  bootScreen(micOk ? 1 : 2, buttonOk ? 1 : 2, hubLinked() ? 1 : 2, hubLinked() ? "READY" : "READY - NO UNIT YET");
  delay(700);
  Serial.println("Ready. Keys: v m b f s c w o");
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
  // slide transitions and the BUDDY eyes need ~30 frames/s; the other faces update 5 times a second
  unsigned long period = watchNeedsFastFrames() ? 30 : (holdPhase || inAlert()) ? 100 : 200;
  if (oledOk && now - lastDraw >= period) { lastDraw = now; drawWatch(); }
}
