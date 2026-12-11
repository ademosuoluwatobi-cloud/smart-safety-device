/*
  ============================================================================
  SMART SAFETY DEVICE  |  STAGE 1  |  TEST 01  |  NEO-6M GPS
  ============================================================================
  BOARD:        ESP32-WROOM-32  (Tools > Board > esp32 > "ESP32 Dev Module")
  LIBRARY:      TinyGPSPlus by Mikal Hart (Library Manager: "TinyGPSPlus")

  WIRING (GPS module  ->  ESP32-WROOM-32)
    VCC  -> 5V (VIN) pin   the GY-NEO6MV2 board has its own 3.3 V regulator
    GND  -> GND
    TX   -> GPIO16         GPS transmits, ESP32 receives   (ESP32 UART2 RX)
    RX   -> GPIO17         ESP32 transmits, GPS receives   (ESP32 UART2 TX)

  WHY TX -> RX:
    A UART line has one talker and one listener. The GPS "TX" pin is where the
    GPS talks, so it must go to the pin where the ESP32 listens (RX). Joining
    TX to TX puts two talkers on one wire and nobody hears anything.

  WHY GPIO16/17:
    They are the default UART2 pins on the ESP32-WROOM-32, not strapping pins,
    not flash pins, and not used by USB (GPIO1/3). Note: on WROVER modules
    GPIO16/17 are used by PSRAM, but you have a WROOM, so they are free.

  SERIAL MONITOR: 115200 baud, line ending "Newline".
  COMMANDS:  r = raw NMEA on/off   s = statistics   g = enable satellite list (clone chips)
  ============================================================================
*/

#include <TinyGPSPlus.h>

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "Wrong board. This test is for ESP32-WROOM-32 (ESP32 Dev Module)."
#endif

// ---- Pin and UART settings ----------------------------------------------------
const int GPS_RX_PIN = 16;       // ESP32 RX  <- GPS TX
const int GPS_TX_PIN = 17;       // ESP32 TX  -> GPS RX
const uint32_t GPS_BAUD = 9600;  // NEO-6M factory default

HardwareSerial GPSSerial(2);     // use hardware UART2 (UART0 is the USB Serial Monitor)
TinyGPSPlus gps;                 // the NMEA parser

// Extra fields TinyGPSPlus does not decode by default:
// GPGGA field 6 = fix quality (0 = none, 1 = GPS, 2 = DGPS)
// GPGSA field 2 = fix type    (1 = none, 2 = 2D, 3 = 3D)
// Genuine u-blox NEO-6M uses the "GP" prefix. Many clone boards (and multi-GNSS chips)
// use "GN". TinyGPSPlus core handles both; custom fields need one object per prefix.
TinyGPSCustom fixQualityGP(gps, "GPGGA", 6), fixQualityGN(gps, "GNGGA", 6);
TinyGPSCustom fixTypeGP(gps, "GPGSA", 2),    fixTypeGN(gps, "GNGSA", 2);
TinyGPSCustom satsInViewGP(gps, "GPGSV", 3);  // GSV normally keeps "GP" even on GN chips
TinyGPSCustom *fixQuality = &fixQualityGP, *fixType = &fixTypeGP, *satsInView = &satsInViewGP;
String talker = "";  // "GP" or "GN", detected from the stream

bool showRaw = true;             // start with raw NMEA visible, so you see the data stream
unsigned long lastReport = 0;
unsigned long bootMs = 0;

void printStats() {
  Serial.println(F("---- GPS link statistics ----"));
  Serial.printf("Characters received      : %lu\n", (unsigned long)gps.charsProcessed());
  Serial.printf("Sentences with a fix     : %lu\n", (unsigned long)gps.sentencesWithFix());
  Serial.printf("Checksum passed          : %lu\n", (unsigned long)gps.passedChecksum());
  Serial.printf("Checksum FAILED          : %lu\n", (unsigned long)gps.failedChecksum());
  Serial.println(F("-----------------------------"));
}

void printReport() {
  Serial.println();
  Serial.println(F("================ GPS STATUS ================"));

  // 1) Link check: are ANY bytes arriving?
  if (gps.charsProcessed() < 10) {
    Serial.println(F("LINK : NO DATA from GPS. Check GPS TX -> GPIO16, power, GND, baud 9600."));
    Serial.println(F("============================================"));
    return;
  }
  // 2) Data check: are the bytes valid NMEA? (many checksum failures = wrong baud/noise)
  if (gps.passedChecksum() == 0 && gps.failedChecksum() > 5) {
    Serial.println(F("LINK : data arrives but is GARBAGE. Wrong baud rate or noisy wiring."));
    Serial.println(F("============================================"));
    return;
  }
  Serial.println(F("LINK : OK (valid NMEA sentences received)"));

  // 3) Fix status
  if (fixQualityGN.isValid()) fixQuality = &fixQualityGN;
  if (fixTypeGN.isValid())    fixType = &fixTypeGN;
  if (talker.length()) Serial.printf("TYPE : talker $%s (%s)\n", talker.c_str(),
      talker == "GP" ? "GPS only, typical genuine NEO-6M" : "GPS + BeiDou, clone chip such as AT6558 / ATGM336H");
  const char *fq = fixQuality->isValid() ? fixQuality->value() : "?";
  const char *ft = fixType->isValid() ? fixType->value() : "?";
  bool hasFix = gps.location.isValid() && gps.location.age() < 3000;
  Serial.printf("FIX  : %s  (GGA quality=%s, GSA type=%s -> 1 none / 2 = 2D / 3 = 3D)\n",
                hasFix ? "YES" : "NO", fq, ft);

  // 4) Satellites
  Serial.printf("SATS : used in fix = %s, in view = %s\n",
                gps.satellites.isValid() ? String(gps.satellites.value()).c_str() : "?",
                satsInView->isValid() ? satsInView->value() : "not reported");

  // 5) Position
  if (gps.location.isValid()) {
    Serial.printf("LAT  : %.6f\n", gps.location.lat());
    Serial.printf("LON  : %.6f\n", gps.location.lng());
    Serial.printf("AGE  : %lu ms since last position update\n", (unsigned long)gps.location.age());
    Serial.printf("MAP  : https://maps.google.com/?q=%.6f,%.6f\n", gps.location.lat(), gps.location.lng());
  } else {
    Serial.println(F("LAT/LON : not valid yet (waiting for fix)"));
  }

  // 6) Altitude and accuracy hint
  if (gps.altitude.isValid()) Serial.printf("ALT  : %.1f m above sea level\n", gps.altitude.meters());
  else                        Serial.println(F("ALT  : not valid yet"));
  if (gps.hdop.isValid())     Serial.printf("HDOP : %.2f (below 2 is good, above 5 is poor)\n", gps.hdop.hdop());

  // 7) UTC time/date from satellites (valid even before a position fix, sometimes)
  // Time arrives from the first satellite heard, before a position fix.
  // Year 2000 means the date field was still empty.
  if (gps.date.isValid() && gps.time.isValid() && gps.date.year() > 2000) {
    Serial.printf("UTC  : %04d-%02d-%02d %02d:%02d:%02d\n", gps.date.year(), gps.date.month(), gps.date.day(),
                  gps.time.hour(), gps.time.minute(), gps.time.second());
  }
  if (!hasFix) {
    Serial.printf("WAIT : %lu s since boot. Cold start outdoors usually takes 30 s to 5 min.\n",
                  (millis() - bootMs) / 1000);
  }
  Serial.println(F("============================================"));
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  bootMs = millis();

  // begin(baud, frame format, RX pin, TX pin): core 3.x keeps this same signature.
  GPSSerial.begin(GPS_BAUD, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);

  Serial.println();
  Serial.println(F("=== SMART SAFETY TEST 01: NEO-6M GPS on ESP32-WROOM-32 ==="));
  Serial.printf("UART2  RX=GPIO%d (from GPS TX)  TX=GPIO%d (to GPS RX)  baud=%lu\n",
                GPS_RX_PIN, GPS_TX_PIN, (unsigned long)GPS_BAUD);
  Serial.println(F("Commands: r = raw NMEA on/off, s = statistics, g = show satellites. Put the antenna near a window or outside."));
}

void loop() {
  // ---- Read every byte from the GPS, feed the parser, optionally echo it -------
  while (GPSSerial.available()) {
    char c = GPSSerial.read();
    gps.encode(c);                 // TinyGPSPlus builds sentences byte by byte
    if (showRaw) Serial.write(c);  // raw NMEA passthrough, e.g. $GPGGA,...
    // Detect talker prefix: the 2 characters after '$'
    // Only trust the prefix of a GGA sentence (boot banners use $GPTXT even on GN chips)
    static int pos = -1; static char hdr[6] = {0};
    if (c == '$') pos = 0;
    else if (pos >= 0 && pos < 5) {
      hdr[pos++] = c;
      if (pos == 5 && strncmp(hdr + 2, "GGA", 3) == 0) talker = String(hdr).substring(0, 2);
    }
  }

  // ---- Summary every 5 seconds ----------------------------------------------
  if (millis() - lastReport >= 5000) {
    lastReport = millis();
    printReport();
  }

  // ---- Keyboard commands -------------------------------------------------------
  if (Serial.available()) {
    char cmd = Serial.read();
    if (cmd == 'r') { showRaw = !showRaw; Serial.printf("\n[RAW NMEA %s]\n", showRaw ? "ON" : "OFF"); }
    if (cmd == 's') printStats();
    if (cmd == 'g') {
      // Clone chips (AT6558 / ATGM336H family, "$GN" talker) hide satellite lists by default.
      // $PCAS03 turns on GGA, GSA, GSV, RMC, VTG so we can see each satellite's signal (SNR).
      // A genuine u-blox ignores this line (it already sends GSV).
      GPSSerial.print("$PCAS03,1,0,1,1,1,1,0,0*03\r\n");
      Serial.println(F("\n[sent $PCAS03: GSA + GSV enabled. Look for $GPGSV / $BDGSV lines]"));
    }
  }
}
