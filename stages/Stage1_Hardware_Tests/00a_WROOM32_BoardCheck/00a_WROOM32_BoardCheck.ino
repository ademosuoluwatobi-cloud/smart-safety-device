/*
  ============================================================================
  SMART SAFETY DEVICE  |  STAGE 1  |  TEST 00a  |  ESP32-WROOM-32 BOARD CHECK
  ============================================================================
  BOARD:        ESP32-WROOM-32 (main / master board)
  ARDUINO MENU: Tools > Board > esp32 > "ESP32 Dev Module"
  CORE:         Arduino-ESP32 3.x (tested to compile on 3.3.12)

  WHAT IT DOES
    1. Prints chip info (model, revision, cores, CPU MHz, flash size).
    2. Prints the Wi-Fi STATION MAC address (the one ESP-NOW uses).
    3. Blinks the on-board LED on GPIO2 (most DevKit boards have one there).
    4. Echoes anything you type in the Serial Monitor (proves RX works too).

  GPIO USED
    GPIO2  -> on-board LED (output only). GPIO2 is a strapping pin, but driving
              an LED on it AFTER boot is safe. Nothing external is connected.

  NO EXTERNAL WIRING. Just the USB cable.
  ============================================================================
*/

#include <WiFi.h>      // Wi-Fi driver, needed to start the radio and read its MAC
#include <esp_mac.h>   // esp_read_mac(): reads MAC from eFuse without starting Wi-Fi

// ---- Guard: stop the build if the wrong board is selected -------------------
#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "Wrong board selected. This sketch is for ESP32-WROOM-32: choose Tools > Board > esp32 > ESP32 Dev Module."
#endif
#if ESP_ARDUINO_VERSION_MAJOR < 3
#error "Please install Arduino-ESP32 core 3.x (Boards Manager > esp32 by Espressif Systems)."
#endif

const int LED_PIN = 2;               // on-board LED on most ESP32 DevKit V1 boards
const unsigned long BLINK_MS = 500;  // blink period (half cycle)

// Formats a 6-byte MAC as AA:BB:CC:DD:EE:FF
String macToString(const uint8_t *m) {
  char buf[18];
  snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
  return String(buf);
}

void setup() {
  Serial.begin(115200);   // must match the Serial Monitor baud rate
  delay(1000);            // give the USB-UART chip time so the first lines are not lost

  pinMode(LED_PIN, OUTPUT);

  Serial.println();
  Serial.println(F("========================================"));
  Serial.println(F(" SMART SAFETY TEST 00a: ESP32-WROOM-32 CHECK"));
  Serial.println(F("========================================"));

  // ---- Chip information ------------------------------------------------------
  Serial.printf("Chip model      : %s\n", ESP.getChipModel());
  Serial.printf("Chip revision   : %d\n", ESP.getChipRevision());
  Serial.printf("CPU cores       : %d\n", ESP.getChipCores());
  Serial.printf("CPU frequency   : %lu MHz\n", (unsigned long)ESP.getCpuFreqMHz());
  Serial.printf("Flash size      : %lu MB\n", (unsigned long)(ESP.getFlashChipSize() / (1024 * 1024)));
  Serial.printf("Free heap       : %lu bytes\n", (unsigned long)ESP.getFreeHeap());
  Serial.printf("PSRAM size      : %lu bytes (0 is normal for WROOM-32)\n", (unsigned long)ESP.getPsramSize());
  Serial.printf("Arduino core    : %s\n", ESP_ARDUINO_VERSION_STR);
  Serial.printf("ESP-IDF version : %s\n", ESP.getSdkVersion());

  // ---- MAC address -----------------------------------------------------------
  // Method 1: read straight from eFuse. Works even with Wi-Fi off.
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  Serial.printf("Wi-Fi STA MAC (eFuse)  : %s\n", macToString(mac).c_str());

  // Method 2: start Wi-Fi in station mode, then ask the driver.
  // NOTE (core 3.x change): WiFi.macAddress() returns 00:00:00:00:00:00 if the
  // radio has not been started yet. That is why WiFi.mode() comes first.
  WiFi.mode(WIFI_STA);
  delay(100);
  Serial.printf("Wi-Fi STA MAC (driver) : %s\n", WiFi.macAddress().c_str());
  Serial.println(F("Both MAC lines must match. WRITE THIS MAC DOWN: it is the ESP-NOW receiver address."));

  Serial.println(F("----------------------------------------"));
  Serial.println(F("LED on GPIO2 should now blink. Type anything and press Enter to test echo."));
}

void loop() {
  // ---- Non-blocking blink (millis instead of delay, so echo stays responsive) --
  static unsigned long lastToggle = 0;
  static bool ledOn = false;
  static unsigned long beats = 0;
  if (millis() - lastToggle >= BLINK_MS) {
    lastToggle = millis();
    ledOn = !ledOn;
    digitalWrite(LED_PIN, ledOn ? HIGH : LOW);
    if (ledOn) {
      beats++;
      if (beats % 10 == 0) Serial.printf("[alive] uptime %lu s\n", millis() / 1000);
    }
  }

  // ---- Echo test: proves the PC -> ESP32 direction works ---------------------
  if (Serial.available()) {
    String line = Serial.readStringUntil('\n');
    line.trim();
    if (line.length()) Serial.printf("ECHO: %s\n", line.c_str());
  }
}
