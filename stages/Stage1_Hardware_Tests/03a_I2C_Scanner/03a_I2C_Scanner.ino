/*
  ============================================================================
  SMART SAFETY DEVICE  |  STAGE 1  |  TEST 03a  |  I2C BUS SCANNER
  ============================================================================
  BOARD:        ESP32-WROOM-32  (Tools > Board > esp32 > "ESP32 Dev Module")
  LIBRARIES:    Wire (built in)

  WIRING (OLED  ->  ESP32-WROOM-32)
    VDD  -> 3V3        use 3.3 V so the module's pull-up resistors pull to 3.3 V
    GND  -> GND
    SCK  -> GPIO22     "SCK" on this OLED is the I2C clock, i.e. SCL
    SDA  -> GPIO21     I2C data

  GPIO21/22 are the default I2C pins of the ESP32-WROOM-32. The same bus will
  later carry the I2C LCD too, so keep this sketch: it is the tool for finding
  and resolving address conflicts in Stage 7.

  SERIAL MONITOR: 115200 baud. Scans every 5 s so you can plug/unplug devices.
  ============================================================================
*/

#include <Wire.h>

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "Wrong board. This test is for ESP32-WROOM-32 (ESP32 Dev Module)."
#endif

const int I2C_SDA = 21;
const int I2C_SCL = 22;

// Friendly hints for addresses we expect in this project
const char *guess(uint8_t a) {
  switch (a) {
    case 0x3C: return "OLED (SH1106 / SSD1306), most common";
    case 0x3D: return "OLED with address jumper moved";
    case 0x27: return "I2C LCD backpack (PCF8574T)";
    case 0x3F: return "I2C LCD backpack (PCF8574AT)";
    default:
      if (a >= 0x20 && a <= 0x27) return "PCF8574T range (LCD backpack with A0-A2 jumpers)";
      if (a >= 0x38 && a <= 0x3F) return "PCF8574AT range (LCD backpack with A0-A2 jumpers)";
      return "unknown device";
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Wire.begin(I2C_SDA, I2C_SCL);   // begin(SDA, SCL): pick the pins explicitly
  Wire.setClock(100000);          // 100 kHz standard mode: slowest, most tolerant of long wires
  Serial.println();
  Serial.println(F("=== SMART SAFETY TEST 03a: I2C SCANNER (SDA=GPIO21, SCL=GPIO22) ==="));
}

void loop() {
  int found = 0;
  Serial.println(F("Scanning 0x01 .. 0x7E ..."));
  for (uint8_t addr = 1; addr < 0x7F; addr++) {
    Wire.beginTransmission(addr);
    uint8_t err = Wire.endTransmission();   // 0 = device acknowledged its address
    if (err == 0) {
      Serial.printf("  FOUND device at 0x%02X  -> %s\n", addr, guess(addr));
      found++;
    } else if (err == 4) {
      Serial.printf("  Unknown bus error at 0x%02X (check wiring)\n", addr);
    }
  }
  if (found == 0) {
    Serial.println(F("  NO DEVICES. Check VDD=3V3, GND, SDA=21, SCL(SCK)=22, loose jumpers."));
  } else {
    Serial.printf("Scan done: %d device(s).\n", found);
  }
  Serial.println();
  delay(5000);
}
