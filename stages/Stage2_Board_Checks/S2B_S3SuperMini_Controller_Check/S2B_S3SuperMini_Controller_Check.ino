/*
  ============================================================================
  SMART SAFETY DEVICE  |  STAGE 2  |  TEST S2B  |  CONTROLLER BOARD CHECK
  ============================================================================
  BOARD:        ESP32-S3 Super Mini (controller / ESP-NOW SENDER)
  ARDUINO MENU: Tools > Board > esp32 > "ESP32S3 Dev Module"
                USB CDC On Boot : Enabled   (required, or Serial shows nothing)
                USB Mode        : Hardware CDC and JTAG
                Flash Size      : 4MB (32Mb)
                PSRAM           : QSPI PSRAM
  CORE:         Arduino-ESP32 3.x

  NO EXTERNAL WIRING. Disconnect the mic and button. USB cable only.

  CHECKS
    1. Chip info, flash and PSRAM (confirms the S3 variant)
    2. On-board LED on GPIO48, tried as RGB (Phase A) and as plain LED (Phase B)
    3. Serial both ways (type text, it echoes back)
    4. Wi-Fi STATION MAC, as text and as a C array
    5. ESP-NOW readiness: starts and stops the ESP-NOW driver once
  ============================================================================
*/

#include <WiFi.h>
#include <esp_mac.h>
#include <esp_now.h>
#include <esp_wifi.h>

#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "Wrong board. Choose Tools > Board > esp32 > ESP32S3 Dev Module (ESP32-S3 Super Mini)."
#endif
#if ESP_ARDUINO_VERSION_MAJOR < 3
#error "Install Arduino-ESP32 core 3.x."
#endif
#if !ARDUINO_USB_CDC_ON_BOOT
#error "Set Tools > USB CDC On Boot = Enabled."
#endif

const int LED_PIN = 48;
uint8_t mac[6];
bool espNowOk = false;

void printReport() {
  Serial.println();
  Serial.println(F("=================================================="));
  Serial.println(F(" SMART SAFETY DEVICE | STAGE 2 | CONTROLLER CHECK"));
  Serial.println(F(" Board: ESP32-S3 Super Mini (sender / controller)"));
  Serial.println(F("=================================================="));
  Serial.printf("Chip model    : %s rev %d, %d cores @ %lu MHz\n", ESP.getChipModel(), ESP.getChipRevision(),
                ESP.getChipCores(), (unsigned long)ESP.getCpuFreqMHz());
  Serial.printf("Flash / PSRAM : %lu MB / %lu KB\n", (unsigned long)(ESP.getFlashChipSize() / (1024 * 1024)),
                (unsigned long)(ESP.getPsramSize() / 1024));
  Serial.printf("Core / IDF    : %s / %s\n", ESP_ARDUINO_VERSION_STR, ESP.getSdkVersion());
  Serial.printf("STA MAC       : %02X:%02X:%02X:%02X:%02X:%02X\n", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  Serial.printf("STA MAC (C)   : uint8_t CTRL_MAC[6] = {0x%02X, 0x%02X, 0x%02X, 0x%02X, 0x%02X, 0x%02X};\n",
                mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  uint8_t ch; wifi_second_chan_t sc;
  esp_wifi_get_channel(&ch, &sc);
  Serial.printf("Wi-Fi channel : %d\n", ch);
  Serial.printf("ESP-NOW       : %s\n", espNowOk ? "READY (init + deinit OK)" : "FAILED");
  Serial.println(F("--------------------------------------------------"));
  Serial.println(F("RESULT: PASS if the LED lights in Phase A or B, echo works and ESP-NOW is READY."));
  Serial.println(F("Note which LED phase lit. Type 'i' to reprint."));
}

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 5000) delay(10);   // native USB: wait for the monitor

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);
  esp_read_mac(mac, ESP_MAC_WIFI_STA);

  espNowOk = (esp_now_init() == ESP_OK);
  if (espNowOk) esp_now_deinit();

  printReport();
}

void loop() {
  static unsigned long last = 0;
  static int step = 0;
  if (millis() - last >= 700) {
    last = millis();
    switch (step) {
      case 0: Serial.println(F("[LED] Phase A (RGB): RED"));   rgbLedWrite(LED_PIN, 40, 0, 0); break;
      case 1: Serial.println(F("[LED] Phase A (RGB): GREEN")); rgbLedWrite(LED_PIN, 0, 40, 0); break;
      case 2: Serial.println(F("[LED] Phase A (RGB): BLUE"));  rgbLedWrite(LED_PIN, 0, 0, 40); break;
      case 3: rgbLedWrite(LED_PIN, 0, 0, 0); pinMode(LED_PIN, OUTPUT);
              Serial.println(F("[LED] Phase B (plain): ON"));  digitalWrite(LED_PIN, HIGH); break;
      case 4: Serial.println(F("[LED] Phase B (plain): OFF")); digitalWrite(LED_PIN, LOW);  break;
    }
    step = (step + 1) % 5;
  }
  if (Serial.available()) {
    String s = Serial.readStringUntil('\n');
    s.trim();
    if (s == "i") printReport();
    else if (s.length()) Serial.printf("ECHO: %s\n", s.c_str());
  }
}
