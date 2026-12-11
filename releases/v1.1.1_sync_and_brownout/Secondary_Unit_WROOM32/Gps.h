#pragma once
// External GPS (your board: AT6558 chip, "$GN" sentences, 9600 baud) on UART2.
// A fix is used only when the module reports one and it passes the checks in gpsTask(); /api/gps shows why not.
#include <TinyGPSPlus.h>
#include <sys/time.h>
#include "HubState.h"
#include "Storage.h"
#include "Cities.h"

const int PIN_GPS_RX = 16, PIN_GPS_TX = 17;     // ESP32 RX <- GPS TX, ESP32 TX -> GPS RX
HardwareSerial GPSSerial(2);
TinyGPSPlus gps;
TinyGPSCustom ggaQualityGN(gps, "GNGGA", 6), ggaQualityGP(gps, "GPGGA", 6);

const unsigned long GPS_FRESH_MS = 3000;        // position older than this is not "current"
const float GPS_MAX_HDOP = 6.0;
Location lastTracked;
bool gpsWired();

void gpsBegin() { GPSSerial.begin(9600, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX); }

uint16_t gpsAccuracyM() {                       // rough estimate: HDOP x 4 m (typical receiver error)
  float h = gps.hdop.isValid() ? gps.hdop.hdop() : 9.9f;
  return (uint16_t)constrain((int)(h * 4.0f + 0.5f), 3, 999);
}

// ---------------- diagnostics (shown in the app: Devices > GPS check, and at /api/gps) ----------------
struct GpsDiag {
  char rmc[100] = "", gga[100] = "", gsa[100] = "";   // last raw sentences, exactly as the module sent them
  unsigned long rmcAt = 0, ggaAt = 0;
  uint8_t quality = 0;                                // GGA fix quality: 0 none, 1 GPS, 2 DGPS, 6 estimated
  bool accepted = false;                              // last fix passed every check below
  char reason[48] = "waiting for data";               // why the last fix was not used
  uint32_t jumpsRejected = 0, pointsSaved = 0;
  bool modValid = false; double modLat = 0, modLon = 0; unsigned long modAt = 0;   // last position the module reported
} gpsDiag;
static char gpsLine[100];
static uint8_t gpsLineLen = 0;

static void gpsKeepLine() {                          // remember the last RMC / GGA / GSA sentence
  gpsLine[gpsLineLen] = 0;
  if (gpsLineLen < 7 || gpsLine[0] != '$') return;
  const char *t = gpsLine + 3;                        // skip "$GP" / "$GN" / "$BD"
  if (!strncmp(t, "RMC", 3)) { strlcpy(gpsDiag.rmc, gpsLine, sizeof(gpsDiag.rmc)); gpsDiag.rmcAt = millis(); }
  else if (!strncmp(t, "GGA", 3)) { strlcpy(gpsDiag.gga, gpsLine, sizeof(gpsDiag.gga)); gpsDiag.ggaAt = millis(); }
  else if (!strncmp(t, "GSA", 3)) strlcpy(gpsDiag.gsa, gpsLine, sizeof(gpsDiag.gsa));
}

static uint8_t ggaQuality() {                        // from whichever talker ($GN or $GP) spoke last
  TinyGPSCustom &c = ggaQualityGN.age() <= ggaQualityGP.age() ? ggaQualityGN : ggaQualityGP;
  return c.isValid() && c.age() < GPS_FRESH_MS ? (uint8_t)atoi(c.value()) : 0;
}

// Sudden-jump guard: a fix more than 1 km from the last accepted one within 2 minutes is held back
// until 5 fixes in a row agree with each other (within 50 m). One bad sentence never becomes a position.
static double jumpLat = 0, jumpLon = 0;
static uint8_t jumpAgree = 0;
static bool passesJumpGuard(double la, double lo) {
  if (!gpsLoc.src || millis() - gpsLoc.atMs > 120000) return true;
  if (distKm(gpsLoc.lat, gpsLoc.lon, la, lo) < 1.0f) { jumpAgree = 0; return true; }
  if (jumpAgree && distKm(jumpLat, jumpLon, la, lo) < 0.05f) { if (++jumpAgree >= 5) { jumpAgree = 0; return true; } }
  else { jumpLat = la; jumpLon = lo; jumpAgree = 1; gpsDiag.jumpsRejected++; }
  strlcpy(gpsDiag.reason, "sudden jump, waiting for 5 agreeing fixes", sizeof(gpsDiag.reason));
  return false;
}

void gpsTask() {
  while (GPSSerial.available()) {
    char c = GPSSerial.read();
    gps.encode(c);
    gpsChars++;
    gpsLastCharMs = millis();
    if (c == '\n' || c == '\r') { if (gpsLineLen) gpsKeepLine(); gpsLineLen = 0; }
    else if (gpsLineLen < sizeof(gpsLine) - 1) gpsLine[gpsLineLen++] = c;
  }
  gpsDiag.quality = ggaQuality();
  // READ ORDER MATTERS. In TinyGPSPlus, lat() and lng() clear the "updated" flag, so isUpdated() is asked
  // FIRST, then the position is read exactly once per loop and only the copies (la, lo) are used below.
  // (The earlier code read lat() first, so isUpdated() was always false, the real fix was never stored,
  // and the route logger kept saving the empty 0,0 position.)
  const bool newPos = gps.location.isUpdated();
  const bool posValid = gps.location.isValid();
  const double la = posValid ? gps.location.lat() : 0, lo = posValid ? gps.location.lng() : 0;
  if (posValid) { gpsDiag.modValid = true; gpsDiag.modLat = la; gpsDiag.modLon = lo; gpsDiag.modAt = millis() - gps.location.age(); }

  // A fix is used only when ALL of these hold: the module reports a fix (RMC "A" / GGA quality >= 1),
  // it is recent, at least 4 satellites, HDOP <= 6, coordinates in range and not 0,0.
  const char *why = nullptr;
  if (!gpsWired()) why = "no data from the GPS (TX -> GPIO16?)";
  else if (!posValid) why = "module reports no fix yet";
  else if (gps.location.age() >= GPS_FRESH_MS) why = "fix is older than 3 s";
  else if (gpsDiag.quality < 1) why = "GGA fix quality 0";
  else if (!gps.satellites.isValid() || gps.satellites.value() < 4) why = "fewer than 4 satellites";
  else if (!gps.hdop.isValid() || gps.hdop.hdop() > GPS_MAX_HDOP) why = "HDOP too high (poor geometry)";
  else if (fabs(la) > 90 || fabs(lo) > 180) why = "coordinates out of range";
  else if (fabs(la) < 0.0001 && fabs(lo) < 0.0001) why = "0,0 (not a real fix)";
  if (why) strlcpy(gpsDiag.reason, why, sizeof(gpsDiag.reason));

  if (!why && newPos && passesJumpGuard(la, lo)) {   // a new, valid position: store it
    gpsDiag.reason[0] = 0;
    gpsLoc.src = LOC_GPS;
    gpsLoc.lat = la;
    gpsLoc.lon = lo;
    gpsLoc.accM = gpsAccuracyM();
    gpsLoc.sats = gps.satellites.value();
    gpsLoc.hdop = gps.hdop.hdop();
    gpsLoc.speedKmh = gps.speed.isValid() ? gps.speed.kmph() : 0;
    gpsLoc.atMs = millis();
    gpsLoc.epoch = nowEpoch();
  }
  // "Fresh fix" = the checks pass AND a stored GPS position from the last 3 s exists. Nothing else counts.
  bool fix = !why && gpsLoc.src == LOC_GPS && millis() - gpsLoc.atMs < GPS_FRESH_MS;
  gpsDiag.accepted = fix;

  static unsigned long lastReport = 0;                // one status line every 10 s on the Serial Monitor
  if (millis() - lastReport > 10000) {
    lastReport = millis();
    Serial.printf("[GPS] chars %lu, checksum ok %lu / failed %lu, quality %u, sats %s, hdop %s, %s",
                  (unsigned long)gpsChars, (unsigned long)gps.passedChecksum(), (unsigned long)gps.failedChecksum(), gpsDiag.quality,
                  gps.satellites.isValid() ? String(gps.satellites.value()).c_str() : "-", gps.hdop.isValid() ? String(gps.hdop.hdop(), 1).c_str() : "-",
                  gpsDiag.accepted ? "FIX USED" : "no fix used");
    if (gpsDiag.modValid) Serial.printf(", module position %.6f, %.6f", gpsDiag.modLat, gpsDiag.modLon);
    Serial.printf("%s%s\n", gpsDiag.accepted ? "" : " (", gpsDiag.accepted ? "" : (String(gpsDiag.reason) + ")").c_str());
    if (gpsDiag.rmc[0]) Serial.printf("[GPS] %s\n", gpsDiag.rmc);
    if (gpsDiag.gga[0]) Serial.printf("[GPS] %s\n", gpsDiag.gga);
  }

  // GPS time is UTC: use it when no better clock (NTP / phone) has been set
  if (!clockSet() && gps.date.isValid() && gps.time.isValid() && gps.date.year() >= 2025 && gps.time.age() < 1500) {
    struct tm t = {};
    t.tm_year = gps.date.year() - 1900; t.tm_mon = gps.date.month() - 1; t.tm_mday = gps.date.day();
    t.tm_hour = gps.time.hour(); t.tm_min = gps.time.minute(); t.tm_sec = gps.time.second();
    setenv("TZ", "UTC0", 1); tzset();
    struct timeval tv = {mktime(&t), 0};
    settimeofday(&tv, nullptr);
    clockSource = "GPS";
    logEvent(EV_CLOCK_SET, [] { HubEvent e; strcpy(e.note, "from GPS"); return e; }());
  }

  static bool wasFresh = false;
  static unsigned long freshSince = 0, staleSince = 0;
  gpsFresh = fix;
  if (fix) { staleSince = 0; if (!freshSince) freshSince = millis(); }
  else { freshSince = 0; if (!staleSince) staleSince = millis(); }
  // Hysteresis: report a fix after 5 s of steady fix, a loss after 20 s without one
  if (!wasFresh && fix && millis() - freshSince > 5000) {
    wasFresh = true;
    HubEvent e; snprintf(e.note, sizeof(e.note), "%u satellites", gpsLoc.sats);
    logEvent(EV_GPS_FIX, e);
  }
  if (wasFresh && !fix && staleSince && millis() - staleSince > 20000) { wasFresh = false; logEvent(EV_GPS_LOST); }

  // Location history: every 15 m of movement (at most every 5 s, so walking routes follow the paths),
  // or every trackIntervalS while standing still with a good fix. Moves smaller than the fix accuracy are ignored.
  if (fix && gpsLoc.src == LOC_GPS) {                 // only a stored, real GPS position is ever saved
    float moved = lastTracked.src ? distKm(lastTracked.lat, lastTracked.lon, gpsLoc.lat, gpsLoc.lon) * 1000 : 1e9;
    unsigned long since = millis() - lastTracked.atMs;
    float minMove = max(15.0f, (float)gpsLoc.accM);
    static unsigned long lastSaveMs = 0;
    bool due = !lastTracked.src || (moved >= minMove && since > 5000) || since >= max<uint32_t>(30, settings.trackIntervalS) * 1000UL;
    if (due && (lastSaveMs == 0 || millis() - lastSaveMs >= 5000)) {   // hard limit: never more than one point every 5 s
      lastSaveMs = millis();
      lastTracked = gpsLoc;
      gpsDiag.pointsSaved++;
      logTrack(gpsLoc);
      storeSavedFix(gpsLoc);                        // last known position survives a power-off
    }
  }
}

bool gpsWired() { return gpsChars > 50 && millis() - gpsLastCharMs < 5000; }
