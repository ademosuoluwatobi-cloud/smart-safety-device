/*
  ============================================================================
  SMART SAFETY DEVICE  |  STAGE 1  |  TEST 03b  |  1.3" OLED (SH1106 or SSD1306)
  ============================================================================
  BOARD:        ESP32-WROOM-32  (Tools > Board > esp32 > "ESP32 Dev Module")
  LIBRARY:      U8g2 by oliver (Library Manager: "U8g2")
                Chosen because ONE library drives both SH1106 and SSD1306.

  WIRING: same as test 03a
    VDD -> 3V3    GND -> GND    SCK -> GPIO22 (SCL)    SDA -> GPIO21

  HOW TO FIND YOUR CONTROLLER (no re-upload needed)
    The sketch draws a 1-pixel frame exactly on the screen edges.
      - Frame complete on all 4 sides, no noise   -> the selected driver is RIGHT
      - Right edge missing / a 2-4 px column of random dots / image shifted
                                                  -> WRONG driver, press 'd'
    Type 'd' + Enter in the Serial Monitor to swap SH1106 <-> SSD1306 live.
    1.3" 128x64 modules are usually SH1106. 0.96" modules are usually SSD1306.
    (SH1106 has 132 columns of memory, SSD1306 has 128: that 4-column
    difference is exactly what causes the shifted image and noise strip.)

  SERIAL MONITOR: 115200 baud, line ending "Newline".
  ============================================================================
*/

#include <Wire.h>
#include <U8g2lib.h>

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "Wrong board. This test is for ESP32-WROOM-32 (ESP32 Dev Module)."
#endif

const int I2C_SDA = 21;
const int I2C_SCL = 22;

// Two driver objects, one per possible controller. "F" = full frame buffer (1 KB each).
// Arguments: rotation, reset pin (none), clock (SCL) pin, data (SDA) pin.
U8G2_SH1106_128X64_NONAME_F_HW_I2C  oledSH1106(U8G2_R0, U8X8_PIN_NONE, I2C_SCL, I2C_SDA);
U8G2_SSD1306_128X64_NONAME_F_HW_I2C oledSSD1306(U8G2_R0, U8X8_PIN_NONE, I2C_SCL, I2C_SDA);

U8G2 *oled = &oledSH1106;     // start with SH1106, the usual 1.3" controller
bool usingSH1106 = true;
uint8_t oledAddr = 0;         // 7-bit I2C address, found at startup

// Returns true if a device acknowledges at this address
bool i2cPresent(uint8_t a) {
  Wire.beginTransmission(a);
  return Wire.endTransmission() == 0;
}

void startDisplay() {
  oled = usingSH1106 ? (U8G2 *)&oledSH1106 : (U8G2 *)&oledSSD1306;
  oled->setI2CAddress(oledAddr * 2);  // U8g2 expects the 8-bit form (address shifted left by 1)
  oled->begin();
  oled->setContrast(200);
  Serial.printf("Driver now: %s at 0x%02X. Check the frame edges on the screen.\n",
                usingSH1106 ? "SH1106" : "SSD1306", oledAddr);
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Wire.begin(I2C_SDA, I2C_SCL);
  Serial.println();
  Serial.println(F("=== SMART SAFETY TEST 03b: 1.3in OLED on ESP32-WROOM-32 ==="));

  // Find the OLED: the only two addresses these displays use.
  if (i2cPresent(0x3C)) oledAddr = 0x3C;
  else if (i2cPresent(0x3D)) oledAddr = 0x3D;
  if (!oledAddr) {
    Serial.println(F("NO OLED at 0x3C or 0x3D. Run test 03a (I2C scanner) and check wiring."));
    while (true) delay(1000);
  }
  Serial.printf("OLED answered at 0x%02X\n", oledAddr);
  Serial.println(F("Type 'd' + Enter to swap driver SH1106 <-> SSD1306."));
  startDisplay();
}

void loop() {
  // ---- Driver swap command ----------------------------------------------------
  if (Serial.available()) {
    String s = Serial.readStringUntil('\n');
    s.trim();
    if (s == "d") {
      oled->clearDisplay();
      usingSH1106 = !usingSH1106;
      startDisplay();
    }
  }

  // ---- Redraw about 5 times per second ----------------------------------------
  static unsigned long last = 0;
  if (millis() - last < 200) return;
  last = millis();

  unsigned long up = millis() / 1000;
  static int x = 2, dir = 2;         // small moving block: proves the screen refreshes
  x += dir;
  if (x < 2 || x > 118) dir = -dir;

  oled->clearBuffer();
  oled->drawFrame(0, 0, 128, 64);    // edge test: all 4 sides must be visible

  oled->setFont(u8g2_font_6x10_tf);  // 6 px wide: 19 characters = 114 px, fits in 128
  oled->drawStr(7, 11, "SMART SAFETY DEVICE");
  oled->drawHLine(0, 14, 128);

  char line[32];
  snprintf(line, sizeof(line), "DRV : %s @0x%02X", usingSH1106 ? "SH1106" : "SSD1306", oledAddr);
  oled->drawStr(4, 25, line);
  snprintf(line, sizeof(line), "UP  : %lus", up);
  oled->drawStr(4, 35, line);
  snprintf(line, sizeof(line), "HEAP: %luk", (unsigned long)(ESP.getFreeHeap() / 1024));
  oled->drawStr(4, 45, line);
  oled->drawStr(4, 55, "GPS:--  LINK:--");  // placeholders for later stages
  oled->drawBox(x, 58, 6, 4);        // moving block along the bottom

  oled->sendBuffer();                // push the whole frame to the display

  static unsigned long lastLog = 0;
  if (millis() - lastLog > 5000) {
    lastLog = millis();
    Serial.printf("[oled] frame OK, driver=%s, uptime=%lus\n", usingSH1106 ? "SH1106" : "SSD1306", up);
  }
}
