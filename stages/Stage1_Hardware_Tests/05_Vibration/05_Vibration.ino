/*
  ============================================================================
  SMART SAFETY DEVICE  |  STAGE 1  |  TEST 05  |  VIBRATION SENSOR
  ============================================================================
  BOARD:        ESP32-WROOM-32  (Tools > Board > esp32 > "ESP32 Dev Module")
  LIBRARIES:    none

  IDENTIFY YOUR MODULE FIRST (see guide section 05)
    3 pins  VCC GND DO        -> digital only (e.g. SW-420 with LM393 + blue pot)
    4 pins  VCC GND DO AO     -> digital + analog
    2 pins / bare piezo disc  -> analog only, needs a 1 MOhm resistor (not covered here)

  WIRING (module  ->  ESP32-WROOM-32)
    VCC -> 3V3      use 3.3 V so DO swings 0..3.3 V. At 5 V, DO would be 5 V
                    and could damage the ESP32 input.
    GND -> GND
    DO  -> GPIO33   digital output of the comparator
    AO  -> GPIO34   ONLY if your module has AO. Then set HAS_AO to true below.

  WHY GPIO33/34: both are on ADC1. ADC2 pins stop working for analogRead when
  Wi-Fi (and so ESP-NOW) is running, and this sensor will live on the main
  board next to ESP-NOW. GPIO34 is input-only, which is fine for AO.

  The code does not assume whether "vibration" makes DO go HIGH or LOW
  (it differs between modules). It counts EVERY change on DO. A shaking
  switch produces a burst of changes; a still sensor produces none.
  ============================================================================
*/

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "Wrong board. This test is for ESP32-WROOM-32 (ESP32 Dev Module)."
#endif

const int PIN_DO = 33;
const int PIN_AO = 34;
const bool HAS_AO = false;             // set true if your module has an AO pin wired to GPIO34

const unsigned long QUIET_END_MS = 500; // event ends after this long with no pulses

volatile uint32_t edgeCount = 0;        // changed inside the interrupt, so "volatile"

// Interrupt routine: runs on every DO change. Keep it tiny. IRAM_ATTR keeps it in fast RAM.
void IRAM_ATTR onEdge() { edgeCount = edgeCount + 1; }

bool inEvent = false;
unsigned long eventStart = 0, lastPulseMs = 0;
uint32_t eventPulses = 0, eventCount = 0;
int aoIdle = 0, aoPeak = 0;

void setup() {
  Serial.begin(115200);
  delay(1000);
  pinMode(PIN_DO, INPUT);               // module drives DO itself (LM393 has its own pull-up)
  attachInterrupt(digitalPinToInterrupt(PIN_DO), onEdge, CHANGE);

  Serial.println();
  Serial.println(F("=== SMART SAFETY TEST 05: VIBRATION SENSOR on ESP32-WROOM-32 ==="));
  Serial.printf("DO=GPIO%d  AO=%s\n", PIN_DO, HAS_AO ? "GPIO34" : "not used");
  Serial.printf("Idle DO level = %d (keep the sensor still). Remember this value.\n", digitalRead(PIN_DO));
  if (HAS_AO) {
    long acc = 0;
    for (int i = 0; i < 50; i++) { acc += analogReadMilliVolts(PIN_AO); delay(2); }
    aoIdle = acc / 50;
    Serial.printf("Idle AO = %d mV\n", aoIdle);
  }
  Serial.println(F("Tap the table or the sensor. Adjust the blue pot if nothing happens."));
}

void loop() {
  // Take the pulse count out of the interrupt counter safely
  noInterrupts();
  uint32_t pulses = edgeCount;
  edgeCount = 0;
  interrupts();

  if (HAS_AO) {
    int mv = analogReadMilliVolts(PIN_AO);
    if (abs(mv - aoIdle) > aoPeak) aoPeak = abs(mv - aoIdle);
  }

  if (pulses > 0) {
    lastPulseMs = millis();
    if (!inEvent) {
      inEvent = true;
      eventStart = millis();
      eventPulses = 0;
      aoPeak = 0;
      eventCount++;
      Serial.printf("VIBRATION DETECTED  (event #%lu)\n", (unsigned long)eventCount);
    }
    eventPulses += pulses;
    Serial.printf("   %lu pulse(s) in last 50 ms, DO now = %d\n", (unsigned long)pulses, digitalRead(PIN_DO));
  }

  if (inEvent && millis() - lastPulseMs > QUIET_END_MS) {
    inEvent = false;
    Serial.printf("VIBRATION ENDED: duration %lu ms, total pulses %lu",
                  lastPulseMs - eventStart, (unsigned long)eventPulses);
    if (HAS_AO) Serial.printf(", max AO swing %d mV", aoPeak);
    Serial.println();
  }

  // Heartbeat every 5 s so you know the sketch is alive while nothing happens
  static unsigned long hb = 0;
  if (!inEvent && millis() - hb > 5000) {
    hb = millis();
    Serial.printf("[idle] DO=%d, events so far=%lu\n", digitalRead(PIN_DO), (unsigned long)eventCount);
  }
  delay(50);
}
