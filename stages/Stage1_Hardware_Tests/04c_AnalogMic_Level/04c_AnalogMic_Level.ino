/*
  ============================================================================
  SMART SAFETY DEVICE  |  STAGE 1  |  TEST 04c  |  ANALOG MIC / SOUND SENSOR MODULE
  ============================================================================
  USE THIS ONLY IF YOUR MIC BOARD IS *NOT* I2S.
    I2S mic  = 6 pins: VDD GND SD L/R WS SCK      -> use 04a instead
    Analog   = 3 or 4 pins: VCC GND AO/OUT (+ DO) -> use THIS sketch

  BOARD:        ESP32-S3 Super Mini ("ESP32S3 Dev Module", USB CDC On Boot = Enabled)
  LIBRARIES:    none

  WIRING (mic module  ->  ESP32-S3 Super Mini)
    VCC (+)     -> 3V3      3.3 V keeps AO and DO inside the ESP32's 0..3.3 V range
    GND (G)     -> GND
    AO / OUT    -> GPIO1    ADC1 channel 0 (ADC1 keeps working with Wi-Fi / ESP-NOW on)
    DO          -> GPIO2    only if the module has a DO pin (comparator output)

  WHAT IT SHOWS (4 lines per second)
    DC   = resting voltage of AO (the "middle" the audio swings around)
    RMS  = average size of the audio swing, in mV   (goes up when you talk)
    P-P  = biggest swing, peak to peak, in mV       (jumps when you clap)
    DO   = number of comparator triggers in that period
  ============================================================================
*/

#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "Wrong board. This test is for the ESP32-S3 Super Mini (ESP32S3 Dev Module)."
#endif
#if !ARDUINO_USB_CDC_ON_BOOT
#error "Set Tools > USB CDC On Boot = Enabled."
#endif

const int PIN_AO = 1;
const int PIN_DO = 2;
const int N = 2000;          // samples per report (about 0.1 to 0.2 s of audio)
uint16_t s[N];

volatile uint32_t doEdges = 0;
void IRAM_ATTR onDo() { doEdges = doEdges + 1; }

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 5000) delay(10);
  analogReadResolution(12);                  // 0..4095
  analogSetPinAttenuation(PIN_AO, ADC_11db); // full 0..3.3 V input range
  pinMode(PIN_DO, INPUT_PULLUP);             // pull-up so an unconnected DO reads a steady HIGH
  attachInterrupt(digitalPinToInterrupt(PIN_DO), onDo, CHANGE);
  Serial.println();
  Serial.println(F("=== SMART SAFETY TEST 04c: ANALOG MIC on ESP32-S3 (AO=GPIO1, DO=GPIO2) ==="));
  Serial.println(F("Stay quiet, then talk, then clap. Watch RMS and P-P."));
}

void loop() {
  unsigned long tStart = micros();
  for (int i = 0; i < N; i++) s[i] = analogReadMilliVolts(PIN_AO);   // calibrated mV reading
  unsigned long us = micros() - tStart;

  // Mean (DC level), then RMS and peak-to-peak of the swing around it
  double sum = 0;
  uint16_t mn = 65535, mx = 0;
  for (int i = 0; i < N; i++) { sum += s[i]; if (s[i] < mn) mn = s[i]; if (s[i] > mx) mx = s[i]; }
  double mean = sum / N, acc = 0;
  for (int i = 0; i < N; i++) { double d = s[i] - mean; acc += d * d; }
  double rms = sqrt(acc / N);

  noInterrupts(); uint32_t e = doEdges; doEdges = 0; interrupts();

  int bars = constrain((int)(rms / 4), 0, 30);    // 1 '#' per 4 mV RMS
  Serial.printf("DC=%4.0f mV  RMS=%6.1f mV  P-P=%4u mV  DO=%3lu  rate=%4lu Hz |",
                mean, rms, mx - mn, (unsigned long)e, (unsigned long)(N * 1000000UL / us));
  for (int i = 0; i < 30; i++) Serial.print(i < bars ? '#' : ' ');
  Serial.print('|');
  if (mean < 50)        Serial.print("  => AO near 0 V: not connected or no power");
  else if (mean > 3200) Serial.print("  => AO stuck at 3.3 V: wrong pin or module fault");
  Serial.println();
  delay(100);
}
