/*
  ============================================================================
  SMART SAFETY DEVICE  |  RECEIVER  |  ESP32-WROOM-32
  ============================================================================
  ARDUINO MENU: "ESP32 Dev Module", Partition Scheme: "Default 4MB with spiffs"
  LIBRARIES:    U8g2 (by oliver). Everything else is in core 3.x.

  WIRING
    1.3" OLED  VDD->3V3  GND->GND  SCK->GPIO22  SDA->GPIO21
    Watch-face button: the on-board BOOT button (GPIO0). No wiring needed.
      short press = status popup, or acknowledge an alert on screen
      long press  = next watch face (saved, survives reboot)

  WHAT IT DOES
    - Receives the sender's state over ESP-NOW, validates every packet.
    - Decides: danger = (voice && vibration) || button, and records the source.
    - Confirms each danger event back to the sender (ACK), so the sender
      knows the alert arrived (sender state ALERT_SENT).
    - Shows boot animation, 3 watch faces and a priority emergency screen.
    - Runs a Wi-Fi hotspot with the PWA at http://192.168.4.1
    - Never claims an emergency service was contacted: no such link exists yet.
  ============================================================================
*/
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Preferences.h>
#include "Protocol.h"
#include "AppState.h"
#include "Display.h"
#include "LocationSms.h"
#include "WebApi.h"

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "Wrong board. This is the RECEIVER for the ESP32-WROOM-32 (ESP32 Dev Module)."
#endif

const int PIN_FACE_BUTTON = 0;              // on-board BOOT button
const unsigned long LINK_TIMEOUT_MS = 3500; // sender heartbeat is 1 s
Preferences prefs;
bool oledOk = false;

// ---------------- packet queue (callback -> loop) ----------------
struct RxItem { uint8_t data[48]; int len; int rssi; uint8_t src[6]; };
const int QSIZE = 16;
RxItem rxq[QSIZE];
volatile int qHead = 0, qTail = 0;
portMUX_TYPE qLock = portMUX_INITIALIZER_UNLOCKED;

void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len > 48) return;
  portENTER_CRITICAL(&qLock);
  int next = (qHead + 1) % QSIZE;
  if (next != qTail) {
    RxItem &it = rxq[qHead];
    memcpy(it.data, data, len);
    it.len = len;
    it.rssi = info->rx_ctrl ? info->rx_ctrl->rssi : 0;
    memcpy(it.src, info->src_addr, 6);
    qHead = next;
  }
  portEXIT_CRITICAL(&qLock);
}

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
void onSent(const esp_now_send_info_t *, esp_now_send_status_t) {}
#else
void onSent(const uint8_t *, esp_now_send_status_t) {}
#endif

// ---------------- settings ----------------
void saveSettings() { prefs.putBytes("rx", &settings, sizeof(settings)); }
void loadSettings() {
  if (prefs.getBytesLength("rx") == sizeof(settings)) prefs.getBytes("rx", &settings, sizeof(settings));
}

// ---------------- messages to the sender ----------------
bool cfgSyncDue = true;
void requestConfigSync() { cfgSyncDue = true; }

void sendAck(uint32_t sessionId, uint16_t eventId, uint8_t trigger) {
  AckPacket a = {};
  a.magic = PKT_MAGIC; a.version = PKT_VERSION; a.msgType = MSG_ACK; a.eventId = eventId; a.sessionId = sessionId; a.trigger = trigger;
  pktSeal(a);
  esp_now_send(SENDER_MAC, (const uint8_t *)&a, sizeof(a));
}

void sendConfig() {
  ConfigPacket c = {};
  c.magic = PKT_MAGIC; c.version = PKT_VERSION; c.msgType = MSG_CONFIG;
  c.cfgVersion = settings.cfgVersion;
  c.voiceThresholdDb = settings.voiceThresholdDb;
  c.vibMinPulses = settings.vibMinPulses;
  c.windowMs = settings.windowMs;
  c.debounceMs = settings.debounceMs;
  c.cooldownMs = settings.cooldownMs;
  c.dangerHoldMs = settings.dangerHoldMs;
  pktSeal(c);
  esp_now_send(SENDER_MAC, (const uint8_t *)&c, sizeof(c));
}

void acknowledgeEmergency(const char *from) {
  if (!app.emergencyActive) return;
  app.emergencyActive = false;
  addEvent(EV_ACKNOWLEDGED, app.emergencyTrigger, true);
  Serial.printf("[ALERT] acknowledged on %s (event #%u). The event stays in the history.\n", from, app.emergencyEventId);
}

// ---------------- the decision logic ----------------
uint16_t lastAckLogged = 0;
uint32_t lastAckSession = 0;
unsigned long lastMismatchLog = 0;

void processState(const StatePacket &p, int rssi) {
  unsigned long now = millis();
  if (app.everLinked && p.sessionId == app.last.sessionId && (int32_t)(p.counter-app.last.counter)<=0) return;
  app.last = p;
  app.packets++;
  app.lastRxMs = now;
  app.rssi = rssi;
  if (!app.linkUp) {
    app.linkUp = true;
    app.everLinked = true;
    cfgSyncDue = true;
    addEvent(EV_LINK_UP);
    Serial.println(F("[LINK] sender CONNECTED"));
  }

  // Edges of the individual sensor flags become history entries
  if (p.voice && !app.voice) addEvent(EV_VOICE);
  if (p.vibration && !app.vibration) addEvent(EV_VIBRATION);
  if (p.button && !app.button) addEvent(EV_BUTTON);
  app.voice = p.voice;
  app.vibration = p.vibration;
  app.button = p.button;

  // Receiver's own evaluation of the received flags
  bool pathA = p.state != ST_COOLDOWN && app.voice && app.vibration;      // PATH A: voice + vibration
  bool pathB = app.button;                      // PATH B: manual button
  bool rxDanger = pathA || pathB;
  uint8_t rxTrigger = (pathA && pathB) ? TRIG_BOTH : pathA ? TRIG_VOICE_VIBRATION : pathB ? TRIG_BUTTON : TRIG_NONE;

  // Cross-check with the sender's own conclusion. Any disagreement is logged;
  // the receiver fails safe and shows danger if EITHER side says danger.
  if (rxDanger != (bool)p.danger || (p.danger && rxTrigger != p.trigger)) {
    if (now - lastMismatchLog > 10000) {
      lastMismatchLog = now;
      addEvent(EV_MISMATCH, p.trigger);
      Serial.printf("[WARN] mismatch: sender danger=%u (%s), receiver evaluation danger=%u (%s)\n", p.danger,
                    triggerName(p.trigger), rxDanger, triggerName(rxTrigger));
    }
  }
  app.danger = rxDanger || p.danger;
  app.trigger = rxDanger ? rxTrigger : p.trigger;

  if (app.danger) {
    if (!app.emergencyLive || p.eventId != app.emergencyEventId || p.sessionId != app.emergencySessionId) {   // a NEW danger event
      app.emergencyActive = true;
      app.emergencyLive = true;
      app.emergencyEventId = p.eventId;
      app.emergencySessionId = p.sessionId;
      app.emergencyTrigger = app.trigger;
      app.emVoice = app.voice; app.emVib = app.vibration; app.emButton = app.button;
      app.emergencyEpoch = clockSet() ? time(nullptr) : 0;
      app.emergencyUpMs = now;
      addEvent(EV_DANGER, app.trigger, true);
      queueDangerSms(p.sessionId, p.eventId, app.trigger);
      Serial.printf("\n!!! DANGER CONFIRMED  (event #%u)  SOURCE: %s !!!\n", p.eventId, triggerLabel(app.trigger));
    } else if (app.trigger == TRIG_BOTH && app.emergencyTrigger != TRIG_BOTH) {   // upgraded during the event
      app.emergencyTrigger = TRIG_BOTH;
      app.emVoice |= app.voice; app.emVib |= app.vibration; app.emButton |= app.button;
      app.emergencyActive = true;                     // re-show even if it was acknowledged
      addEvent(EV_UPGRADE, TRIG_BOTH, true);
      queueDangerSms(p.sessionId, p.eventId, TRIG_BOTH);
      Serial.println(F("!!! BOTH PATHWAYS CONFIRMED !!!"));
    }
  } else if (app.emergencyLive) {
    app.emergencyLive = false;
    addEvent(EV_DANGER_ENDED, app.emergencyTrigger, true);
    Serial.println(F("[ALERT] sender ended the danger event"));
  }

  // Confirm danger packets back to the sender (it keeps repeating until it sees this)
  if (p.danger) {
    sendAck(p.sessionId, p.eventId, p.trigger);
    if (lastAckLogged != p.eventId || lastAckSession != p.sessionId) { lastAckLogged = p.eventId; lastAckSession = p.sessionId; addEvent(EV_ALERT_RECEIVED, p.trigger, true); }
  }

  if (p.cfgVersion != settings.cfgVersion) cfgSyncDue = true;
  else cfgSyncDue = false;

  app.system = app.danger ? SYS_DANGER
             : (p.state == ST_VOICE_WAIT_VIB || p.state == ST_VIB_WAIT_VOICE) ? SYS_WAITING : SYS_SAFE;
}

void processQueue() {
  while (true) {
    RxItem it;
    portENTER_CRITICAL(&qLock);
    bool empty = (qTail == qHead);
    if (!empty) { it = rxq[qTail]; qTail = (qTail + 1) % QSIZE; }
    portEXIT_CRITICAL(&qLock);
    if (empty) return;
    StatePacket p;
    if (memcmp(it.src, SENDER_MAC, 6) != 0 || it.len != sizeof(StatePacket)) { app.rejected++; continue; }
    memcpy(&p, it.data, sizeof(p));
    if (!pktValid(p, MSG_STATE) || !p.sessionId || p.voice > 1 || p.vibration > 1 || p.button > 1 || p.danger > 1 || p.trigger > TRIG_BOTH || p.state > ST_COOLDOWN) { app.rejected++; continue; }
    processState(p, it.rssi);
  }
}

void linkWatchdog() {
  if (app.linkUp && millis() - app.lastRxMs > LINK_TIMEOUT_MS) {
    app.linkUp = false;
    app.voice = app.vibration = app.button = false;   // unknown now: do not show stale "detected"
    app.danger = false;
    app.system = SYS_NO_LINK;
    addEvent(EV_LINK_LOST);
    Serial.println(F("[LINK] sender DISCONNECTED (no packet for 3.5 s)"));
  }
}

// ---------------- BOOT button: short / long press ----------------
void faceButtonTask() {
  static int stable = HIGH, lastRaw = HIGH;
  static unsigned long changedAt = 0, pressedAt = 0;
  static bool longFired = false;
  unsigned long now = millis();
  int raw = digitalRead(PIN_FACE_BUTTON);
  if (raw != lastRaw) { lastRaw = raw; changedAt = now; }
  if (now - changedAt >= 30 && raw != stable) {          // 30 ms debounce
    stable = raw;
    if (stable == LOW) { pressedAt = now; longFired = false; }
    else if (!longFired) {                               // released before the long-press time = short press
      if (app.emergencyActive) acknowledgeEmergency("device");
      else popupUntil = now + 3000;
    }
  }
  // Long press fires while still held, so the user feels the change at the right moment
  if (stable == LOW && !longFired && now - pressedAt >= settings.longPressMs) {
    longFired = true;
    if (!app.emergencyActive) {                          // never hide an unacknowledged alert
      settings.face = (settings.face + 1) % 3;
      saveSettings();
      faceToastUntil = now + 1200;
      Serial.printf("[UI] watch face -> %s\n", FACE_NAMES[settings.face]);
    }
  }
}

// ---------------- serial log of state changes ----------------
void logChanges() {
  static String lastLine;
  char line[160];
  snprintf(line, sizeof(line), "VOICE: %s | VIBRATION: %s | BUTTON: %s | COMMUNICATION: %s | SYSTEM: %s",
           app.voice ? "DETECTED" : "NOT DETECTED", app.vibration ? "DETECTED" : "NOT DETECTED",
           app.button ? "PRESSED" : "NOT PRESSED", app.linkUp ? "CONNECTED" : "DISCONNECTED", systemName(app.system));
  if (lastLine != line) { lastLine = line; Serial.println(line); }
}

// boot-check callbacks
bool bootSysOk() { return oledOk && storageOk; }
void bootPump() { communicationsTask(); processQueue(); }
bool bootLinkOk() { return app.linkUp; }
bool bootSensorsOk() { return (app.last.sensorsOk & 7) == 7; }

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.printf("\n=== %s | RECEIVER | fw %s ===\n", DEVICE_NAME, FW_VERSION);
  pinMode(PIN_FACE_BUTTON, INPUT_PULLUP);

  prefs.begin("ssd", false);
  loadSettings();
  communicationsBegin();
  oledOk = oled.begin();
  oled.setContrast(220);
  addEvent(EV_BOOT);

  WiFi.mode(WIFI_AP_STA);
  webBegin();                                        // hotspot on ESPNOW_CHANNEL + web server
  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) Serial.println(F("[LINK] ESP-NOW init FAILED"));
  esp_now_register_recv_cb(onRecv);
  esp_now_register_send_cb(onSent);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, SENDER_MAC, 6);
  peer.channel = ESPNOW_CHANNEL;
  peer.ifidx = WIFI_IF_STA;
  esp_now_add_peer(&peer);

  bootAnimation(bootSysOk, bootLinkOk, bootSensorsOk, bootPump);
  Serial.println(F("Ready. BOOT button: short = status / acknowledge, long = next watch face"));
}

void loop() {
  communicationsTask();
  processQueue();
  linkWatchdog();
  faceButtonTask();
  server.handleClient();

  static unsigned long lastCfg = 0;
  if (cfgSyncDue && app.linkUp && millis() - lastCfg > 1000) { lastCfg = millis(); sendConfig(); }

  static unsigned long lastDraw = 0;
  if (millis() - lastDraw >= 100) { lastDraw = millis(); drawUI(); }
  logChanges();
}
