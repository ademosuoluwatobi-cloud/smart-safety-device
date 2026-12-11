/*
  ============================================================================
  SMART SAFETY DEVICE  |  STAGE 1  |  TEST 06  |  PUSH BUTTON WITH DEBOUNCE
  ============================================================================
  BOARD:        ESP32-S3 Super Mini ("ESP32S3 Dev Module", USB CDC On Boot = Enabled)
                (The button lives on the S3 in the final design, so we test it there.)
  LIBRARIES:    none

  WIRING (button  ->  ESP32-S3 Super Mini)      confirm the pad with test 00c
    Leg 1 -> GPIO7
    Leg 2 -> GND
    No resistor needed: the internal pull-up (INPUT_PULLUP) holds GPIO7 HIGH.
    Pressed = pin pulled to GND = LOW.
    4-leg tactile button: use two DIAGONAL legs, they are always on opposite
    sides of the switch.

  WHY GPIO7: plain GPIO, not strapping (0/3/45/46), not USB (19/20), not
  flash/PSRAM (26-32), and not used by the microphone (4/5/6).

  DEBOUNCE: a metal contact bounces for 1 to 20 ms, creating many fake edges.
  The pin must stay at the new level for DEBOUNCE_MS before we accept it.
  The sketch also prints how many raw edges it ignored, so you SEE the bounce.
  ============================================================================
*/

#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "Wrong board. This test is for the ESP32-S3 Super Mini (ESP32S3 Dev Module)."
#endif
#if !ARDUINO_USB_CDC_ON_BOOT
#error "Set Tools > USB CDC On Boot = Enabled."
#endif

const int BUTTON_PIN = 7;
const unsigned long DEBOUNCE_MS = 30;   // accept a new level only after 30 ms of stability

int stableState = HIGH;        // debounced state (HIGH = released because of pull-up)
int lastRaw = HIGH;            // last raw reading
unsigned long lastChangeMs = 0;
unsigned long pressStartMs = 0;
uint32_t rawEdges = 0;         // every raw change, including bounces
uint32_t pressCount = 0;

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 5000) delay(10);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  delay(10);
  stableState = lastRaw = digitalRead(BUTTON_PIN);
  Serial.println();
  Serial.println(F("=== SMART SAFETY TEST 06: PUSH BUTTON on ESP32-S3 Super Mini (GPIO7) ==="));
  Serial.printf("Idle level = %s (expected HIGH)\n", stableState == HIGH ? "HIGH" : "LOW");
  if (stableState == LOW) Serial.println(F("WARNING: reads LOW while not pressed. Wrong legs or short to GND?"));
}

void loop() {
  int raw = digitalRead(BUTTON_PIN);

  // Any raw change restarts the stability timer
  if (raw != lastRaw) {
    lastRaw = raw;
    lastChangeMs = millis();
    rawEdges++;
  }

  // Accept the new level only after it has been stable for DEBOUNCE_MS
  if ((millis() - lastChangeMs) >= DEBOUNCE_MS && raw != stableState) {
    stableState = raw;
    if (stableState == LOW) {
      pressCount++;
      pressStartMs = millis();
      Serial.printf("BUTTON PRESSED   (#%lu, raw edges so far %lu)\n", (unsigned long)pressCount, (unsigned long)rawEdges);
    } else {
      Serial.printf("BUTTON RELEASED  (held %lu ms, raw edges so far %lu)\n",
                    millis() - pressStartMs, (unsigned long)rawEdges);
    }
  }
}
