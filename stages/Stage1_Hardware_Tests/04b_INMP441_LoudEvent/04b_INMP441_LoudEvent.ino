/*
  ============================================================================
  SMART SAFETY DEVICE  |  STAGE 1  |  TEST 04b (OPTIONAL)  |  INMP441 LOUD SOUND EVENT
  ============================================================================
  BOARD:        ESP32-S3 Super Mini ("ESP32S3 Dev Module", USB CDC On Boot = Enabled)
  LIBRARY:      ESP_I2S (built into core 3.x)
  WIRING:       identical to test 04a (SCK=GPIO4, WS=GPIO5, SD=GPIO6, L/R=GND)

  RUN ONLY AFTER TEST 04a PASSES.

  WHAT THIS IS, AND WHAT IT IS NOT
    This detects a SOUND EVENT: "the level rose clearly above the background
    for long enough". A shout, a clap, a bang or a dropped object will all
    trigger it. It does NOT understand words. Word recognition comes in Stage 5.

  HOW IT DECIDES
    1. Calibration: for 2 s at start it measures the background noise floor.
    2. Every 16 ms block it computes the level in dBFS.
    3. EVENT when level > floor + THRESHOLD_DB for at least HOLD_BLOCKS blocks
       in a row, and the level is also above ABS_MIN_DBFS.
    4. After an event, COOLDOWN_MS must pass before the next one.
    5. While no event is active, the floor slowly follows the background.

  SERIAL COMMANDS (line ending "Newline")
    t 15    set threshold to 15 dB above floor
    h 3     set hold to 3 blocks (3 x 16 ms = 48 ms)
    c       recalibrate the noise floor (stay quiet)
    v       toggle live level printing
  ============================================================================
*/

#include <ESP_I2S.h>
#include <math.h>

#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "Wrong board. This test is for the ESP32-S3 Super Mini (ESP32S3 Dev Module)."
#endif
#if !ARDUINO_USB_CDC_ON_BOOT
#error "Set Tools > USB CDC On Boot = Enabled."
#endif

const int PIN_BCLK = 4, PIN_WS = 5, PIN_SD = 6;
const uint32_t SAMPLE_RATE = 16000;
const int FRAMES = 256;                 // 256 samples at 16 kHz = 16 ms per block
int32_t buf[FRAMES];

// ---- Tunable settings (also changeable over Serial) ------------------------------
float THRESHOLD_DB = 18.0;              // how far above the floor counts as "loud"
int   HOLD_BLOCKS  = 3;                 // consecutive loud blocks needed (rejects clicks)
const float ABS_MIN_DBFS = -65.0;       // ignore anything quieter than this, whatever the floor
const unsigned long COOLDOWN_MS = 1500; // minimum gap between two events

I2SClass i2s;
float noiseFloor = -80;                 // dBFS, set by calibration
bool verbose = false;
int loudRun = 0;                        // current count of consecutive loud blocks
bool inEvent = false;
unsigned long eventStart = 0, lastEventEnd = 0;
float eventPeak = -120;
uint32_t eventCount = 0;

// Read one block and return its level in dBFS (DC removed)
float readBlockDb() {
  size_t got = i2s.readBytes((char *)buf, sizeof(buf));
  int n = got / 4;
  if (n == 0) return -120;
  double sum = 0, sumSq = 0;
  for (int i = 0; i < n; i++) {
    double s = buf[i] >> 8;             // 32-bit slot -> 24-bit sample
    sum += s;
    sumSq += s * s;
  }
  double mean = sum / n;
  double var = sumSq / n - mean * mean;
  double rms = var > 1 ? sqrt(var) : 1;
  return 20.0 * log10(rms / 8388608.0);
}

void calibrate() {
  Serial.println(F("Calibrating noise floor for 2 s. Please stay quiet..."));
  double acc = 0;
  int n = 0;
  unsigned long t0 = millis();
  while (millis() - t0 < 2000) { acc += readBlockDb(); n++; }
  noiseFloor = acc / n;
  Serial.printf("Noise floor = %.1f dBFS. Trigger level = %.1f dBFS (floor + %.0f dB, min %.0f).\n",
                noiseFloor, max(noiseFloor + THRESHOLD_DB, ABS_MIN_DBFS), THRESHOLD_DB, ABS_MIN_DBFS);
}

void handleSerial() {
  if (!Serial.available()) return;
  String s = Serial.readStringUntil('\n');
  s.trim();
  if (s.startsWith("t ")) { THRESHOLD_DB = s.substring(2).toFloat(); Serial.printf("Threshold = %.1f dB above floor\n", THRESHOLD_DB); }
  else if (s.startsWith("h ")) { HOLD_BLOCKS = max(1L, s.substring(2).toInt()); Serial.printf("Hold = %d blocks (%d ms)\n", HOLD_BLOCKS, HOLD_BLOCKS * 16); }
  else if (s == "c") calibrate();
  else if (s == "v") { verbose = !verbose; Serial.printf("Verbose %s\n", verbose ? "ON" : "OFF"); }
}

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 5000) delay(10);
  Serial.println();
  Serial.println(F("=== SMART SAFETY TEST 04b: LOUD SOUND EVENT (not word recognition) ==="));

  i2s.setPins(PIN_BCLK, PIN_WS, -1, PIN_SD);
  // MONO + LEFT slot: matches L/R tied to GND. If 04a said "RIGHT slot", change to I2S_STD_SLOT_RIGHT.
  if (!i2s.begin(I2S_MODE_STD, SAMPLE_RATE, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT)) {
    Serial.println(F("I2S begin FAILED."));
    while (true) delay(1000);
  }
  for (int i = 0; i < 10; i++) readBlockDb();   // discard start-up junk
  calibrate();
  Serial.println(F("Ready. Clap or shout near the mic. Commands: t <dB>, h <blocks>, c, v"));
}

void loop() {
  handleSerial();
  float db = readBlockDb();
  float trigger = max(noiseFloor + THRESHOLD_DB, ABS_MIN_DBFS);
  bool loud = db > trigger;

  if (verbose) Serial.printf("level %6.1f dBFS  floor %6.1f  trigger %6.1f %s\n", db, noiseFloor, trigger, loud ? "LOUD" : "");

  if (!inEvent) {
    loudRun = loud ? loudRun + 1 : 0;
    // Start an event only if loud long enough AND the cooldown has passed
    if (loudRun >= HOLD_BLOCKS && millis() - lastEventEnd > COOLDOWN_MS) {
      inEvent = true;
      eventStart = millis();
      eventPeak = db;
      eventCount++;
      Serial.printf("*** LOUD SOUND EVENT #%lu ***  level %.1f dBFS (%.1f dB above floor)\n",
                    (unsigned long)eventCount, db, db - noiseFloor);
    }
    // Let the floor slowly follow the background (only when not loud)
    if (!loud) noiseFloor = 0.98f * noiseFloor + 0.02f * db;
  } else {
    if (db > eventPeak) eventPeak = db;
    // End the event when the level drops back below the trigger
    if (!loud) {
      inEvent = false;
      loudRun = 0;
      lastEventEnd = millis();
      Serial.printf("    event ended: duration %lu ms, peak %.1f dBFS\n", lastEventEnd - eventStart, eventPeak);
    }
  }
}
