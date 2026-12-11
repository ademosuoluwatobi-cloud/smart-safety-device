/*
  ============================================================================
  SMART SAFETY DEVICE  |  STAGE 1  |  TEST 00c  |  ESP32-S3 SUPER MINI PIN FINDER
  ============================================================================
  BOARD:        ESP32-S3 Super Mini
  ARDUINO MENU: "ESP32S3 Dev Module", USB CDC On Boot = Enabled (see test 00b)

  WHY THIS TEST EXISTS
    "ESP32-S3 Super Mini" is a name used by several manufacturers. The silkscreen
    labels, and which GPIOs are brought out to the headers, are not guaranteed
    to match other S3 boards or even other Super Mini batches. Before wiring the
    microphone and button, we PROVE which header pad is which GPIO.

  HOW IT WORKS
    Every safe candidate GPIO is set to INPUT_PULLUP, so it reads HIGH (1).
    You take ONE jumper wire, plug one end into a GND pin, and briefly touch the
    other end to each header pin. The sketch prints the GPIO number that went
    LOW. Write it next to the label printed on the board.

  THIS IS SAFE: pins are inputs with weak (~45 kOhm) pull-ups. Touching one to
  GND only pulls a few tens of microamps. NEVER touch 5V or 3V3 to a pin here.

  PINS DELIBERATELY NOT SCANNED
    GPIO19, GPIO20      : native USB D-/D+ (would kill the Serial Monitor)
    GPIO26 .. GPIO32    : internal flash / PSRAM bus
  ============================================================================
*/

#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "Wrong board selected. Choose Tools > Board > esp32 > ESP32S3 Dev Module."
#endif
#if !ARDUINO_USB_CDC_ON_BOOT
#error "Set Tools > USB CDC On Boot = Enabled."
#endif

// Candidate GPIOs. On a quad-PSRAM chip (ESP32-S3FH4R2) GPIO33..37 are free.
const int PINS[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18,
                     21, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48 };
const int N = sizeof(PINS) / sizeof(PINS[0]);
int lastState[N];

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 5000) delay(10);

  // NOTE: GPIO43/44 are UART0 TX/RX. Because USB CDC is enabled, Serial uses USB,
  // so we can safely turn 43/44 into inputs for this scan.
  for (int i = 0; i < N; i++) {
    pinMode(PINS[i], INPUT_PULLUP);
  }
  delay(50);

  Serial.println();
  Serial.println(F("=== SMART SAFETY TEST 00c: S3 SUPER MINI PIN FINDER ==="));
  Serial.println(F("Idle state (1 = pulled HIGH, normal). Pins reading 0 at idle are tied to something on the board:"));
  for (int i = 0; i < N; i++) {
    lastState[i] = digitalRead(PINS[i]);
    if (lastState[i] == LOW) Serial.printf("  GPIO%d reads LOW at idle (on-board part attached, e.g. LED)\n", PINS[i]);
  }
  Serial.println(F("Now touch a GND wire to each header pin, one at a time."));
  Serial.println(F("Tip: press the BOOT button, you should see GPIO0 go LOW."));
  Serial.println(F("--------------------------------------------------"));
}

void loop() {
  for (int i = 0; i < N; i++) {
    int s = digitalRead(PINS[i]);
    if (s != lastState[i]) {
      lastState[i] = s;
      if (s == LOW) Serial.printf(">>> GPIO%-2d  went LOW   (this pad is GPIO%d)\n", PINS[i], PINS[i]);
      else          Serial.printf("    GPIO%-2d  released\n", PINS[i]);
    }
  }
  delay(5);  // simple 5 ms scan rate, enough for a hand-held jumper
}
