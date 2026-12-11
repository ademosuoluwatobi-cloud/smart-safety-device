/*
  ============================================================================
  SMART SAFETY DEVICE  |  STAGE 3  |  S3A  |  ESP-NOW RECEIVER (MAIN BOARD)
  ============================================================================
  BOARD:        ESP32-WROOM-32  (Tools > Board > esp32 > "ESP32 Dev Module")
  CORE:         Arduino-ESP32 3.x (uses ESP-IDF esp_now.h directly)
  WIRING:       NONE. USB only. No sensors in this stage.

  THIS BOARD'S MAC (receiver):  F0:24:F9:09:70:E4
  ACCEPTS PACKETS ONLY FROM:    90:DA:72:49:96:A0  (ESP32-S3 Super Mini)

  WHAT IT DOES
    - Listens for SafetyPacket messages over ESP-NOW on Wi-Fi channel 1.
    - Checks every packet: size, magic number, version, checksum, sender MAC.
    - Prints TEST / BUTTON / VOICE messages with signal strength (RSSI).
    - Detects lost packets (gaps in the counter) and duplicates (retries).
    - Heartbeats are counted silently; a LINK line prints every 5 s.
    - If nothing arrives for 6 s it prints LINK LOST.

  RULE: never do slow work (Serial printing) inside the ESP-NOW callback.
  The callback only copies the packet into a small queue; loop() prints it.
  ============================================================================
*/

#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "Wrong board. This is the RECEIVER sketch for ESP32-WROOM-32 (ESP32 Dev Module)."
#endif

#include "SafetyPacket.h"   // shared packet definition (same file in both sketches)

// The only board we accept packets from (ESP32-S3 Super Mini STA MAC)
const uint8_t CTRL_MAC[6] = {0x90, 0xDA, 0x72, 0x49, 0x96, 0xA0};

// ---- Small queue between the Wi-Fi callback and loop() ---------------------
struct RxItem { SafetyPacket pkt; int rssi; int len; uint8_t src[6]; };
const int QSIZE = 32;   // holds a full burst: printing one line takes ~7 ms, packets can arrive every ~2 ms
RxItem q[QSIZE];
volatile int qHead = 0, qTail = 0;
volatile uint32_t qDropped = 0;
portMUX_TYPE qLock = portMUX_INITIALIZER_UNLOCKED;

// ESP-NOW receive callback (runs in the Wi-Fi task: keep it short!)
void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  portENTER_CRITICAL(&qLock);
  int next = (qHead + 1) % QSIZE;
  if (next == qTail) { qDropped = qDropped + 1; portEXIT_CRITICAL(&qLock); return; }  // queue full
  RxItem &it = q[qHead];
  it.len = len;
  it.rssi = info->rx_ctrl ? info->rx_ctrl->rssi : 0;
  memcpy(it.src, info->src_addr, 6);
  memset(&it.pkt, 0, sizeof(SafetyPacket));
  memcpy(&it.pkt, data, min((int)sizeof(SafetyPacket), len));
  qHead = next;
  portEXIT_CRITICAL(&qLock);
}

// ---- Statistics --------------------------------------------------------------
uint32_t rxGood = 0, rxBad = 0, rxDup = 0, rxLost = 0, rxHeartbeats = 0;
uint32_t lastCounter = 0;
bool haveCounter = false, linkUp = false;
unsigned long lastRxMs = 0;
int lastRssi = 0;

void printMac(const uint8_t *m) {
  Serial.printf("%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

void handle(const RxItem &it) {
  // 1) Validate: wrong size, wrong sender, wrong magic/version or bad checksum = reject
  const char *why = nullptr;
  if (it.len != (int)sizeof(SafetyPacket))            why = "wrong size";
  else if (memcmp(it.src, CTRL_MAC, 6) != 0)          why = "unknown sender";
  else if (it.pkt.magic != PKT_MAGIC)                  why = "bad magic";
  else if (it.pkt.version != PKT_VERSION)              why = "version mismatch";
  else if (it.pkt.checksum != calcChecksum(it.pkt))    why = "bad checksum";
  if (why) {
    rxBad++;
    Serial.printf("[REJECTED] %s (len %d from ", why, it.len);
    printMac(it.src);
    Serial.println(")");
    return;
  }

  lastRxMs = millis();
  lastRssi = it.rssi;
  if (!linkUp) { linkUp = true; Serial.println(F(">>> LINK UP: controller connected")); }

  // 2) Duplicate / lost detection using the counter
  if (haveCounter && it.pkt.counter == lastCounter) { rxDup++; return; }   // a retry we already have
  if (haveCounter && it.pkt.counter > lastCounter + 1) {
    uint32_t gap = it.pkt.counter - lastCounter - 1;
    rxLost += gap;
    Serial.printf("[WARN] %lu packet(s) missing before #%lu\n", (unsigned long)gap, (unsigned long)it.pkt.counter);
  }
  if (haveCounter && it.pkt.counter < lastCounter) Serial.println(F("[INFO] sender restarted (counter reset)"));
  lastCounter = it.pkt.counter;
  haveCounter = true;
  rxGood++;

  // 3) Act on the message
  if (it.pkt.msgType == MSG_HEARTBEAT) { rxHeartbeats++; return; }   // counted, not printed
  Serial.printf("RECEIVED %-6s #%-5lu  button=%u voice=%u vib=%u  sender_up=%lus  RSSI=%d dBm\n",
                typeName(it.pkt.msgType), (unsigned long)it.pkt.counter, it.pkt.buttonState, it.pkt.voiceEvent,
                it.pkt.vibrationEvent, (unsigned long)(it.pkt.uptimeMs / 1000), it.rssi);
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println();
  Serial.println(F("=================================================="));
  Serial.println(F(" SMART SAFETY DEVICE | STAGE 3 | ESP-NOW RECEIVER"));
  Serial.println(F(" Board: ESP32-WROOM-32 (main controller)"));
  Serial.println(F("=================================================="));

  // Radio on in station mode, not connected to any router, fixed channel
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);
  { uint8_t m[6]; esp_wifi_get_mac(WIFI_IF_STA, m);   // read MAC from the driver (WiFi.macAddress() can return zeros this early)
    char mbuf[18]; snprintf(mbuf, sizeof(mbuf), "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
    Serial.printf("My MAC   : %s   channel %d\n", mbuf, ESPNOW_CHANNEL); }
  Serial.print(F("Expecting: "));
  printMac(CTRL_MAC);
  Serial.printf("   packet size %u bytes\n", (unsigned)sizeof(SafetyPacket));

  if (esp_now_init() != ESP_OK) {
    Serial.println(F("ESP-NOW init FAILED. Reset the board."));
    while (true) delay(1000);
  }
  esp_now_register_recv_cb(onDataRecv);
  // The receiver does not need to add the sender as a peer to RECEIVE.
  Serial.println(F("ESP-NOW ready. Waiting for the controller..."));
}

void loop() {
  // Drain the queue filled by the callback
  while (true) {
    RxItem it;
    portENTER_CRITICAL(&qLock);
    bool empty = (qTail == qHead);
    if (!empty) { it = q[qTail]; qTail = (qTail + 1) % QSIZE; }
    portEXIT_CRITICAL(&qLock);
    if (empty) break;
    handle(it);
  }

  // Link watchdog: sender heartbeats every 2 s, so 6 s of silence means trouble
  if (linkUp && millis() - lastRxMs > 6000) {
    linkUp = false;
    Serial.println(F("<<< LINK LOST: no packets for 6 s (sender off, out of range or wrong channel)"));
  }

  // Status line every 5 s
  static unsigned long lastStatus = 0;
  if (millis() - lastStatus >= 5000) {
    lastStatus = millis();
    Serial.printf("[LINK %s] good=%lu heartbeats=%lu dup=%lu lost=%lu rejected=%lu qdrop=%lu RSSI=%d dBm\n",
                  linkUp ? "OK  " : "DOWN", (unsigned long)rxGood, (unsigned long)rxHeartbeats, (unsigned long)rxDup,
                  (unsigned long)rxLost, (unsigned long)rxBad, (unsigned long)qDropped, lastRssi);
  }
}
