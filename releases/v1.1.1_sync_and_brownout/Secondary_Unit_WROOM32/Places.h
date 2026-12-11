#pragma once
// Named places and safe zones (geofences), saved on the secondary unit's flash.
//
// Places are added in the app: "Save this place" while standing there (GPS position), or by pasting
// coordinates copied from Google Maps. Each place has a radius. A place marked as a SAFE ZONE is a
// geofence: leaving it or entering it is logged (ZONE_EXIT / ZONE_ENTER), shown in the app, on the LCD
// and on the band. No SMS is sent for zone changes (no airtime cost).
//
// File /places.txt, one place per line:  name|short|lat|lon|radius_m|zone(0/1)
//   short = up to 13 characters, upper case, for the LCD, the band and the SMS place hint.
#include <LittleFS.h>
#include "HubState.h"
#include "Storage.h"
#include "Cities.h"

struct UserPlace {
  char name[32];
  char shortName[14];
  float lat, lon;
  uint16_t radiusM;
  bool zone;
};
const int MAX_PLACES = 40;
UserPlace places[MAX_PLACES];
int placeCount = 0;
const char *PLACES_FILE = "/places.txt";

static void cleanField(char *s) {                    // no separators or line breaks inside a field
  for (char *p = s; *p; p++) if (*p == '|' || *p == '\n' || *p == '\r') *p = ' ';
}

// Parses the text format above (used for the file and for POST /api/places). Returns places read.
int placesParse(const String &text, UserPlace *out, int maxN) {
  int n = 0, start = 0;
  while (start < (int)text.length() && n < maxN) {
    int end = text.indexOf('\n', start);
    if (end < 0) end = text.length();
    String line = text.substring(start, end);
    start = end + 1;
    line.trim();
    if (line.length() < 7) continue;
    char buf[128];
    strlcpy(buf, line.c_str(), sizeof(buf));
    char *f[6] = {nullptr};
    int k = 0;
    for (char *p = buf, *tok = buf; k < 6; p++) {
      if (*p == '|' || *p == 0) { bool last = *p == 0; *p = 0; f[k++] = tok; tok = p + 1; if (last) break; }
    }
    if (k < 5) continue;
    UserPlace pl = {};
    strlcpy(pl.name, f[0], sizeof(pl.name));
    strlcpy(pl.shortName, f[1][0] ? f[1] : f[0], sizeof(pl.shortName));
    for (char *p = pl.shortName; *p; p++) *p = toupper((unsigned char)*p);
    pl.lat = atof(f[2]); pl.lon = atof(f[3]);
    pl.radiusM = (uint16_t)constrain(atoi(f[4]), 10, 5000);
    pl.zone = k > 5 && f[5][0] == '1';
    cleanField(pl.name); cleanField(pl.shortName);
    if (!pl.name[0] || fabs(pl.lat) > 90 || fabs(pl.lon) > 180 || (fabs(pl.lat) < 0.0001 && fabs(pl.lon) < 0.0001)) continue;
    out[n++] = pl;
  }
  return n;
}

String placesText() {
  String s;
  for (int i = 0; i < placeCount; i++) {
    const UserPlace &p = places[i];
    char line[128];
    snprintf(line, sizeof(line), "%s|%s|%.6f|%.6f|%u|%d\n", p.name, p.shortName, p.lat, p.lon, p.radiusM, p.zone ? 1 : 0);
    s += line;
  }
  return s;
}

void placesLoad() {
  placeCount = 0;
  if (!fsOk) return;
  xSemaphoreTake(fsLock, portMAX_DELAY);
  File f = LittleFS.open(PLACES_FILE, FILE_READ);
  String text = f ? f.readString() : String();
  if (f) f.close();
  xSemaphoreGive(fsLock);
  placeCount = placesParse(text, places, MAX_PLACES);
  Serial.printf("[PLACES] %d places loaded\n", placeCount);
}

bool placesSave() {
  if (!fsOk) return false;
  xSemaphoreTake(fsLock, portMAX_DELAY);
  File f = LittleFS.open(PLACES_FILE, FILE_WRITE);
  bool ok = f && f.print(placesText()) >= 0;
  if (f) f.close();
  xSemaphoreGive(fsLock);
  return ok;
}

// Nearest saved place that contains the position (smallest distance relative to its radius), or null
const UserPlace *userPlaceAt(double lat, double lon) {
  const UserPlace *best = nullptr;
  float bestRatio = 1.0f;
  for (int i = 0; i < placeCount; i++) {
    float d = distKm(lat, lon, places[i].lat, places[i].lon) * 1000;
    float ratio = d / places[i].radiusM;
    if (ratio <= bestRatio) { bestRatio = ratio; best = &places[i]; }
  }
  return best;
}

// Place name for the LCD / band (short, upper case): saved places first, then the built-in ones, then towns
const char *placeShort(double lat, double lon) {
  if (const UserPlace *p = userPlaceAt(lat, lon)) return p->shortName;
  return nearestTown(lat, lon);
}
// Place name for an SMS: "Faculty of Technology", "University of Ibadan", "Ibadan"
void placeSms(double lat, double lon, char *out, size_t n) {
  if (const UserPlace *p = userPlaceAt(lat, lon)) { strlcpy(out, p->name, n); return; }
  nearestTownSms(lat, lon, out, n);
}

// ---------------- geofence ----------------
// Evaluated only on a fresh GPS fix. Hysteresis: "inside" when within radius - 10 m (at least 75 % of
// the radius), "outside" when beyond radius + max(15 m, fix accuracy), so GPS jitter at the edge does
// not produce a stream of enter/exit events.
uint8_t zoneState[MAX_PLACES];                      // 0 unknown, 1 inside, 2 outside
char lastZone[14] = "";                             // zone the wearer is in, or last left
bool insideAnyZone = false;
int zoneCount() { int n = 0; for (int i = 0; i < placeCount; i++) if (places[i].zone) n++; return n; }

void zonesReset() { memset(zoneState, 0, sizeof(zoneState)); lastZone[0] = 0; insideAnyZone = false; }

// Returns true when something changed (for the band status and the LCD banner)
bool zonesTask(char *banner, size_t bn) {
  if (!gpsFresh || gpsLoc.src != LOC_GPS || !zoneCount()) { if (!zoneCount()) insideAnyZone = false; return false; }
  bool changed = false, any = false;
  for (int i = 0; i < placeCount; i++) {
    if (!places[i].zone) continue;
    float d = distKm(gpsLoc.lat, gpsLoc.lon, places[i].lat, places[i].lon) * 1000;
    float rin = max(places[i].radiusM - 10.0f, places[i].radiusM * 0.75f);
    float rout = places[i].radiusM + max(15.0f, (float)gpsLoc.accM);
    uint8_t now = d <= rin ? 1 : d > rout ? 2 : zoneState[i];
    if (now == 1) any = true;
    if (now == zoneState[i] || now == 0) continue;
    bool first = zoneState[i] == 0;
    zoneState[i] = now;
    strlcpy(lastZone, places[i].shortName, sizeof(lastZone));
    changed = true;
    if (first && now == 2) continue;                 // starting outside a zone is not an "exit"
    HubEvent e;
    snprintf(e.note, sizeof(e.note), "%s", places[i].name);
    logEvent(now == 1 ? EV_ZONE_ENTER : EV_ZONE_EXIT, e);
    snprintf(banner, bn, "%s %s", now == 1 ? "IN" : "LEFT", places[i].shortName);
    Serial.printf("[ZONE] %s %s (%.0f m from centre)\n", now == 1 ? "entered" : "left", places[i].name, d);
  }
  if (any != insideAnyZone) changed = true;
  insideAnyZone = any;
  if (any) for (int i = 0; i < placeCount; i++) if (places[i].zone && zoneState[i] == 1) { strlcpy(lastZone, places[i].shortName, sizeof(lastZone)); break; }
  return changed;
}
