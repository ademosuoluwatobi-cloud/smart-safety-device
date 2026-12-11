/*
  ============================================================================
  SMART SAFETY DEVICE  |  STAGE 3  |  S3B  |  ESP-NOW SENDER (CONTROLLER)
  ============================================================================
  BOARD:        ESP32-S3 Super Mini
  ARDUINO MENU: "ESP32S3 Dev Module", USB CDC On Boot = Enabled,
                USB Mode = Hardware CDC and JTAG, Flash 4MB, PSRAM QSPI
  CORE:         Arduino-ESP32 3.x
  WIRING:       NONE. USB only. No mic, no button in this stage.

  THIS BOARD'S MAC (sender):  90:DA:72:49:96:A0
  SENDS TO (receiver):        F0:24:F9:09:70:E4  (ESP32-WROOM-32)

  SERIAL COMMANDS (line ending "Newline")
    t  send TEST          b  send BUTTON        v  send VOICE
    s  show statistics    h  heartbeat on/off   x  burst: 20 TEST packets fast

  HOW DELIVERY IS CONFIRMED
    ESP-NOW unicast is acknowledged at radio level. After esp_now_send(),
    the send callback reports SUCCESS only if the receiver's radio ACKed.
    If it fails, we retry up to 3 times with the SAME counter, so the
    receiver can recognise and drop duplicates.

  CORE VERSION NOTE
    ESP-IDF 5.5 (Arduino core 3.3.x) changed the send-callback signature:
      old: void cb(const uint8_t *mac, esp_now_send_status_t status)
      new: void cb(const esp_now_send_info_t *info, esp_now_send_status_t status)
    The #if below picks the right one automatically.
  ============================================================================
*/

#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "Wrong board. This is the SENDER sketch for ESP32-S3 Super Mini (ESP32S3 Dev Module)."
#endif
#if !ARDUINO_USB_CDC_ON_BOOT
#error "Set Tools > USB CDC On Boot = Enabled."
#endif

#include "SafetyPacket.h"   // shared packet definition (same file in both sketches)

// Receiver = ESP32-WROOM-32 STA MAC
uint8_t MAIN_MAC[6] = {0xF0, 0x24, 0xF9, 0x09, 0x70, 0xE4};

const int MAX_TRIES = 3;                  // 1 send + 2 retries
const unsigned long HEARTBEAT_MS = 2000;  // "I am alive" every 2 s

uint32_t counter = 0;
bool heartbeatOn = true;
uint32_t stSent = 0, stDelivered = 0, stFailed = 0, stRetries = 0;

// Set by the send callback, read by sendReliable()
volatile bool cbDone = false;
volatile bool cbOk = false;

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
void onDataSent(const esp_now_send_info_t *info, esp_now_send_status_t status) {
#else
void onDataSent(const uint8_t *mac, esp_now_send_status_t status) {
#endif
  cbOk = (status == ESP_NOW_SEND_SUCCESS);   // SUCCESS = receiver radio acknowledged
  cbDone = true;
}

// Build a packet, send it, wait for the ACK result, retry if needed.
bool sendReliable(MsgType type, bool quiet = false) {
  SafetyPacket p = {};
  p.magic = PKT_MAGIC;
  p.version = PKT_VERSION;
  p.msgType = type;
  p.buttonState = (type == MSG_BUTTON) ? 1 : 0;
  p.voiceEvent = (type == MSG_VOICE) ? 1 : 0;
  p.vibrationEvent = 0;
  p.counter = ++counter;                  // new message = new number
  p.uptimeMs = millis();
  p.checksum = calcChecksum(p);

  for (int attempt = 1; attempt <= MAX_TRIES; attempt++) {
    cbDone = false;
    esp_err_t err = esp_now_send(MAIN_MAC, (const uint8_t *)&p, sizeof(p));
    stSent++;
    if (err != ESP_OK) {
      Serial.printf("  esp_now_send error: %s\n", esp_err_to_name(err));
    } else {
      unsigned long t0 = millis();
      while (!cbDone && millis() - t0 < 200) delay(1);   // wait for the ACK result
      if (cbDone && cbOk) {
        stDelivered++;
        if (!quiet) Serial.printf("SENT %-6s #%-5lu -> DELIVERED (attempt %d)\n", typeName(type),
                                  (unsigned long)p.counter, attempt);
        return true;
      }
    }
    if (attempt < MAX_TRIES) { stRetries++; delay(20 * attempt); }   // short back-off before retry
  }
  stFailed++;
  Serial.printf("SENT %-6s #%-5lu -> FAILED after %d attempts (receiver off, far away or wrong MAC/channel)\n",
                typeName(type), (unsigned long)p.counter, MAX_TRIES);
  return false;
}

void printStats() {
  Serial.printf("[STATS] messages=%lu delivered=%lu failed=%lu radio_sends=%lu retries=%lu heartbeat=%s\n",
                (unsigned long)counter, (unsigned long)stDelivered, (unsigned long)stFailed, (unsigned long)stSent,
                (unsigned long)stRetries, heartbeatOn ? "ON" : "OFF");
}

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 5000) delay(10);
  Serial.println();
  Serial.println(F("=================================================="));
  Serial.println(F(" SMART SAFETY DEVICE | STAGE 3 | ESP-NOW SENDER"));
  Serial.println(F(" Board: ESP32-S3 Super Mini (controller)"));
  Serial.println(F("=================================================="));

  // 1) Radio on, station mode, no router, fixed channel (must match the receiver)
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);
  { uint8_t m[6]; esp_wifi_get_mac(WIFI_IF_STA, m);   // read MAC from the driver (WiFi.macAddress() can return zeros this early)
    char mbuf[18]; snprintf(mbuf, sizeof(mbuf), "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
    Serial.printf("My MAC  : %s   channel %d\n", mbuf, ESPNOW_CHANNEL); }

  // 2) Start ESP-NOW
  if (esp_now_init() != ESP_OK) {
    Serial.println(F("ESP-NOW init FAILED. Reset the board."));
    while (true) delay(1000);
  }
  esp_now_register_send_cb(onDataSent);

  // 3) Register the receiver as a peer (required before sending unicast)
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, MAIN_MAC, 6);
  peer.channel = ESPNOW_CHANNEL;
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;                   // plain for now; encryption can be added later
  if (esp_now_add_peer(&peer) != ESP_OK) {
    Serial.println(F("Adding peer FAILED."));
    while (true) delay(1000);
  }
  Serial.printf("Peer    : %02X:%02X:%02X:%02X:%02X:%02X (ESP32-WROOM-32)   packet %u bytes\n", MAIN_MAC[0],
                MAIN_MAC[1], MAIN_MAC[2], MAIN_MAC[3], MAIN_MAC[4], MAIN_MAC[5], (unsigned)sizeof(SafetyPacket));
  Serial.println(F("Commands: t=TEST b=BUTTON v=VOICE s=stats h=heartbeat on/off x=burst of 20"));

  sendReliable(MSG_TEST);                 // one TEST right away
}

void loop() {
  // Heartbeat keeps the receiver's LINK status alive (sent quietly)
  static unsigned long lastHb = 0;
  if (heartbeatOn && millis() - lastHb >= HEARTBEAT_MS) {
    lastHb = millis();
    sendReliable(MSG_HEARTBEAT, true);
  }

  // Stats every 10 s
  static unsigned long lastSt = 0;
  if (millis() - lastSt >= 10000) { lastSt = millis(); printStats(); }

  if (Serial.available()) {
    String c = Serial.readStringUntil('\n');
    c.trim();
    if      (c == "t") sendReliable(MSG_TEST);
    else if (c == "b") sendReliable(MSG_BUTTON);
    else if (c == "v") sendReliable(MSG_VOICE);
    else if (c == "s") printStats();
    else if (c == "h") { heartbeatOn = !heartbeatOn; Serial.printf("Heartbeat %s\n", heartbeatOn ? "ON" : "OFF"); }
    else if (c == "x") {
      uint32_t ok = 0;
      for (int i = 0; i < 20; i++) if (sendReliable(MSG_TEST, true)) ok++;
      Serial.printf("BURST: %lu / 20 delivered\n", (unsigned long)ok);
    }
  }
}
