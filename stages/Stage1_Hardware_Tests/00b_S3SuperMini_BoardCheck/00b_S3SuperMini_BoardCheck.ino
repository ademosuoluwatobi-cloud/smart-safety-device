/*
  ============================================================================
  SMART SAFETY DEVICE  |  STAGE 1  |  TEST 00b  |  ESP32-S3 SUPER MINI CHECK
  ============================================================================
  BOARD:        ESP32-S3 Super Mini (secondary / controller board)
  ARDUINO MENU: Tools > Board > esp32 > "ESP32S3 Dev Module"
                Tools > USB CDC On Boot  : "Enabled"      <-- REQUIRED
                Tools > USB Mode         : "Hardware CDC and JTAG"
                Tools > Flash Size       : "4MB (32Mb)"
                Tools > PSRAM            : "QSPI PSRAM"   (the usual ESP32-S3FH4R2 chip has 2 MB)
  CORE:         Arduino-ESP32 3.x (tested to compile on 3.3.12)

  WHY "USB CDC On Boot = Enabled"?
    The Super Mini has no separate USB-to-serial chip. Its USB-C port is wired
    straight to the ESP32-S3's own USB pins (GPIO19/20). With CDC disabled,
    Serial goes to GPIO43/44 instead and the Serial Monitor shows nothing.

  WHAT IT DOES
    1. Prints chip info, flash and PSRAM size (confirms which S3 variant you have).
    2. Prints the Wi-Fi STATION MAC address (the one ESP-NOW uses).
    3. Tests the on-board LED on GPIO48 in TWO ways, alternating:
         Phase A: drives it as an RGB (WS2812) LED -> red, green, blue
         Phase B: drives it as a plain LED         -> on/off
       Watch the board and note which phase lights the LED. Different Super
       Mini batches use different LEDs, so this tells you which one you have.
    4. Echoes anything you type (proves both USB directions work).

  GPIO USED: GPIO48 (on-board LED only). NO EXTERNAL WIRING.
  ============================================================================
*/

#include <WiFi.h>
#include <esp_mac.h>

#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "Wrong board selected. This sketch is for ESP32-S3 Super Mini: choose Tools > Board > esp32 > ESP32S3 Dev Module."
#endif
#if ESP_ARDUINO_VERSION_MAJOR < 3
#error "Please install Arduino-ESP32 core 3.x (Boards Manager > esp32 by Espressif Systems)."
#endif
#if !ARDUINO_USB_CDC_ON_BOOT
#error "Set Tools > USB CDC On Boot = Enabled. Otherwise Serial output never reaches the Super Mini USB port."
#endif

const int LED_PIN = 48;   // on-board LED on the common ESP32-S3 Super Mini

String macToString(const uint8_t *m) {
  char buf[18];
  snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
  return String(buf);
}

void printInfo() {
  Serial.println();
  Serial.println(F("========================================"));
  Serial.println(F(" SMART SAFETY TEST 00b: ESP32-S3 SUPER MINI"));
  Serial.println(F("========================================"));
  Serial.printf("Chip model      : %s\n", ESP.getChipModel());
  Serial.printf("Chip revision   : %d\n", ESP.getChipRevision());
  Serial.printf("CPU cores       : %d\n", ESP.getChipCores());
  Serial.printf("CPU frequency   : %lu MHz\n", (unsigned long)ESP.getCpuFreqMHz());
  Serial.printf("Flash size      : %lu MB\n", (unsigned long)(ESP.getFlashChipSize() / (1024 * 1024)));
  Serial.printf("PSRAM size      : %lu bytes (about 2 MB expected if PSRAM is enabled in Tools)\n",
                (unsigned long)ESP.getPsramSize());
  Serial.printf("Arduino core    : %s\n", ESP_ARDUINO_VERSION_STR);

  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);           // from eFuse, Wi-Fi not needed
  Serial.printf("Wi-Fi STA MAC (eFuse)  : %s\n", macToString(mac).c_str());
  WiFi.mode(WIFI_STA);                           // core 3.x: start radio before WiFi.macAddress()
  delay(100);
  Serial.printf("Wi-Fi STA MAC (driver) : %s\n", WiFi.macAddress().c_str());
  Serial.println(F("Both MAC lines must match. WRITE THIS MAC DOWN: it is the ESP-NOW sender address."));
  Serial.println(F("Type 'i' + Enter to print this again. Anything else is echoed."));
  Serial.println(F("----------------------------------------"));
}

void setup() {
  Serial.begin(115200);
  // Native USB: wait up to 5 s for the Serial Monitor to open, so no lines are lost.
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 5000) delay(10);
  printInfo();
}

void loop() {
  // ---- LED test, one step every 700 ms ----------------------------------------
  static unsigned long last = 0;
  static int step = 0;
  if (millis() - last >= 700) {
    last = millis();
    switch (step) {
      case 0: Serial.println(F("[LED] Phase A (RGB/WS2812): RED"));   rgbLedWrite(LED_PIN, 40, 0, 0); break;
      case 1: Serial.println(F("[LED] Phase A (RGB/WS2812): GREEN")); rgbLedWrite(LED_PIN, 0, 40, 0); break;
      case 2: Serial.println(F("[LED] Phase A (RGB/WS2812): BLUE"));  rgbLedWrite(LED_PIN, 0, 0, 40); break;
      case 3: rgbLedWrite(LED_PIN, 0, 0, 0);                           // RGB off
              pinMode(LED_PIN, OUTPUT);                                // switch pin back to plain GPIO
              Serial.println(F("[LED] Phase B (plain LED): ON"));  digitalWrite(LED_PIN, HIGH); break;
      case 4: Serial.println(F("[LED] Phase B (plain LED): OFF")); digitalWrite(LED_PIN, LOW);  break;
      case 5: Serial.println(F("[LED] Phase B (plain LED): ON"));  digitalWrite(LED_PIN, HIGH); break;
      case 6: Serial.println(F("[LED] Phase B (plain LED): OFF")); digitalWrite(LED_PIN, LOW);  break;
    }
    step = (step + 1) % 7;
  }

  // ---- Echo / commands ---------------------------------------------------------
  if (Serial.available()) {
    String line = Serial.readStringUntil('\n');
    line.trim();
    if (line == "i") printInfo();
    else if (line.length()) Serial.printf("ECHO: %s\n", line.c_str());
  }
}
