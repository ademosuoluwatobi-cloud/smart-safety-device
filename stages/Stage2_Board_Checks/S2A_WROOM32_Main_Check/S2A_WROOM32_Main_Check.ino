/*
  ============================================================================
  SMART SAFETY DEVICE  |  STAGE 2  |  TEST S2A  |  MAIN BOARD CHECK
  ============================================================================
  BOARD:        ESP32-WROOM-32 (main controller / ESP-NOW RECEIVER)
  ARDUINO MENU: Tools > Board > esp32 > "ESP32 Dev Module"
  CORE:         Arduino-ESP32 3.x

  NO EXTERNAL WIRING. Disconnect all modules. USB cable only.

  CHECKS
    1. Chip info (model, cores, CPU MHz, flash)
    2. LED blink on GPIO2
    3. Serial both ways (type text, it echoes back)
    4. Wi-Fi STATION MAC address, printed 2 ways:
         - normal text      24:6F:28:AA:BB:CC
         - C array          {0x24, 0x6F, 0x28, 0xAA, 0xBB, 0xCC}
       The C array line gets pasted into the S3 sender sketch in Stage 3.
    5. ESP-NOW readiness: starts and stops the ESP-NOW driver once.

  WHY THE MAC MATTERS FOR ESP-NOW
    ESP-NOW has no router and no IP address. A sender reaches a receiver by
    its Wi-Fi MAC address, like a phone number. The S3 must know THIS board's
    STA MAC, or its packets go nowhere.
  ============================================================================
*/

#include <WiFi.h>
#include <esp_mac.h>
#include <esp_now.h>
#include <esp_wifi.h>

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "Wrong board. Choose Tools > Board > esp32 > ESP32 Dev Module (ESP32-WROOM-32)."
#endif
#if ESP_ARDUINO_VERSION_MAJOR < 3
#error "Install Arduino-ESP32 core 3.x."
#endif

const int LED_PIN = 2;   // on-board LED on most ESP32 DevKit boards
uint8_t mac[6];
bool espNowOk = false;

void printReport() {
  Serial.println();
  Serial.println(F("=================================================="));
  Serial.println(F(" SMART SAFETY DEVICE | STAGE 2 | MAIN BOARD CHECK"));
  Serial.println(F(" Board: ESP32-WROOM-32 (receiver / main controller)"));
  Serial.println(F("=================================================="));
  Serial.printf("Chip model    : %s rev %d, %d cores @ %lu MHz\n", ESP.getChipModel(), ESP.getChipRevision(),
                ESP.getChipCores(), (unsigned long)ESP.getCpuFreqMHz());
  Serial.printf("Flash         : %lu MB\n", (unsigned long)(ESP.getFlashChipSize() / (1024 * 1024)));
  Serial.printf("Free heap     : %lu bytes\n", (unsigned long)ESP.getFreeHeap());
  Serial.printf("Core / IDF    : %s / %s\n", ESP_ARDUINO_VERSION_STR, ESP.getSdkVersion());
  Serial.printf("STA MAC       : %02X:%02X:%02X:%02X:%02X:%02X\n", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  Serial.printf("STA MAC (C)   : uint8_t MAIN_MAC[6] = {0x%02X, 0x%02X, 0x%02X, 0x%02X, 0x%02X, 0x%02X};\n",
                mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  uint8_t ch; wifi_second_chan_t sc;
  esp_wifi_get_channel(&ch, &sc);
  Serial.printf("Wi-Fi channel : %d (both boards must use the same channel for ESP-NOW)\n", ch);
  Serial.printf("ESP-NOW       : %s\n", espNowOk ? "READY (init + deinit OK)" : "FAILED");
  Serial.println(F("--------------------------------------------------"));
  Serial.println(F("RESULT: PASS if the LED blinks, echo works and ESP-NOW is READY."));
  Serial.println(F("Copy the 'STA MAC (C)' line and keep it for Stage 3. Type 'i' to reprint."));
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  pinMode(LED_PIN, OUTPUT);

  // Start Wi-Fi in STATION mode without connecting to any router.
  // ESP-NOW needs the radio on. The STA MAC is the address ESP-NOW uses in STA mode.
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);
  esp_read_mac(mac, ESP_MAC_WIFI_STA);

  // ESP-NOW readiness test: start the driver, then stop it again.
  espNowOk = (esp_now_init() == ESP_OK);
  if (espNowOk) esp_now_deinit();

  printReport();
}

void loop() {
  static unsigned long last = 0;
  static bool on = false;
  if (millis() - last >= 500) {           // 1 Hz blink without delay()
    last = millis();
    on = !on;
    digitalWrite(LED_PIN, on);
  }
  if (Serial.available()) {
    String s = Serial.readStringUntil('\n');
    s.trim();
    if (s == "i") printReport();
    else if (s.length()) Serial.printf("ECHO: %s\n", s.c_str());
  }
}
