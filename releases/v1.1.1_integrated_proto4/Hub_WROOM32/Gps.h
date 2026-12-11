#pragma once
// External GPS (your board: AT6558 chip, "$GN" sentences, 9600 baud) on UART2.
// A fix is only "fresh" when it is recent, has >= 4 satellites and a sane HDOP.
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

void gpsBegin() { GPSSerial.setRxBufferSize(2048); GPSSerial.begin(9600, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX); }

uint16_t gpsAccuracyM() {                       // rough estimate: HDOP x 4 m (typical receiver error)
  float h = gps.hdop.isValid() ? gps.hdop.hdop() : 9.9f;
  return (uint16_t)constrain((int)(h * 4.0f + 0.5f), 3, 999);
}

void gpsTask() {
  while (GPSSerial.available()) {
    gps.encode(GPSSerial.read());
    gpsChars++;
    gpsLastCharMs = millis();
  }
  // TinyGPSPlus lat()/lng() clear isUpdated(): snapshot it BEFORE reading coordinates.
  const bool positionUpdated = gps.location.isUpdated();
  TinyGPSCustom &quality = ggaQualityGN.isValid() &&
      (!ggaQualityGP.isValid() || ggaQualityGN.age() <= ggaQualityGP.age()) ? ggaQualityGN : ggaQualityGP;
  bool fix = quality.isValid() && quality.age() < GPS_FRESH_MS && atoi(quality.value()) > 0 &&
             gps.location.isValid() && gps.location.age() < GPS_FRESH_MS &&
             gps.satellites.isValid() && gps.satellites.age() < GPS_FRESH_MS && gps.satellites.value() >= 4 &&
             gps.hdop.isValid() && gps.hdop.age() < GPS_FRESH_MS && gps.hdop.hdop() <= GPS_MAX_HDOP;

  if (fix && positionUpdated) {
    gpsLoc.src = LOC_GPS;
    gpsLoc.lat = gps.location.lat();
    gpsLoc.lon = gps.location.lng();
    gpsLoc.accM = gpsAccuracyM();
    gpsLoc.sats = gps.satellites.value();
    gpsLoc.hdop = gps.hdop.hdop();
    gpsLoc.speedKmh = gps.speed.isValid() && gps.speed.age() < GPS_FRESH_MS ? gps.speed.kmph() : 0;
    gpsLoc.atMs = millis() - gps.location.age();
    gpsLoc.epoch = nowEpoch();
  }

  // GPS time is UTC: use it when no better clock (NTP / phone) has been set
  if (!clockSet() && gps.date.isValid() && gps.date.age() < GPS_FRESH_MS && gps.time.isValid() && gps.date.year() >= 2025 && gps.time.age() < 1500) {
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

  // Location history: on 30 m moves, or every trackIntervalS while the fix is good
  if (fix) {
    float moved = lastTracked.src ? distKm(lastTracked.lat, lastTracked.lon, gpsLoc.lat, gpsLoc.lon) * 1000 : 1e9;
    unsigned long since = millis() - lastTracked.atMs;
    if (!lastTracked.src || (moved >= 30 && since > 15000) || since >= settings.trackIntervalS * 1000UL) {
      lastTracked = gpsLoc;
      logTrack(gpsLoc);
    }
  }
}

bool gpsWired() { return gpsChars > 50 && millis() - gpsLastCharMs < 5000; }
