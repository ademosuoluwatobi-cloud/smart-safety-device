#pragma once
// Offline "nearest town" lookup. Coordinates are town centres (approximate, +-2 km).
// Used only as a readable hint ("NEAR ABUJA"); the exact coordinates are always kept and shown.
#include <math.h>
#include <string.h>
#include <ctype.h>

struct Town { const char *name; float lat, lon; };
static const Town TOWNS[] = {
  {"ABUJA", 9.0765, 7.3986}, {"GWAGWALADA", 8.9408, 7.0832}, {"SULEJA", 9.1806, 7.1794}, {"LAGOS", 6.5244, 3.3792},
  {"IKEJA", 6.6018, 3.3515}, {"IBADAN", 7.3775, 3.9470}, {"OGBOMOSHO", 8.1335, 4.2402}, {"ABEOKUTA", 7.1475, 3.3619},
  {"IJEBU ODE", 6.8194, 3.9173}, {"KANO", 12.0022, 8.5920}, {"PORT HARCOURT", 4.8156, 7.0498}, {"BENIN CITY", 6.3350, 5.6037},
  {"KADUNA", 10.5105, 7.4165}, {"ZARIA", 11.0855, 7.7199}, {"ENUGU", 6.4584, 7.5464}, {"ONITSHA", 6.1413, 6.8029},
  {"AWKA", 6.2104, 7.0719}, {"ABA", 5.1066, 7.3667}, {"UMUAHIA", 5.5250, 7.4922}, {"OWERRI", 5.4836, 7.0333},
  {"JOS", 9.8965, 8.8583}, {"ILORIN", 8.4966, 4.5426}, {"WARRI", 5.5167, 5.7500}, {"ASABA", 6.1980, 6.7319},
  {"UYO", 5.0377, 7.9128}, {"CALABAR", 4.9757, 8.3417}, {"YENAGOA", 4.9267, 6.2676}, {"MAIDUGURI", 11.8311, 13.1510},
  {"SOKOTO", 13.0059, 5.2476}, {"BAUCHI", 10.3158, 9.8442}, {"AKURE", 7.2571, 5.2058}, {"OSOGBO", 7.7827, 4.5418},
  {"ADO-EKITI", 7.6211, 5.2214}, {"MAKURDI", 7.7322, 8.5391}, {"MINNA", 9.5836, 6.5463}, {"LOKOJA", 7.8023, 6.7333},
  {"ABAKALIKI", 6.3249, 8.1137}, {"LAFIA", 8.4939, 8.5150}, {"JALINGO", 8.8833, 11.3667}, {"YOLA", 9.2035, 12.4954},
  {"GOMBE", 10.2897, 11.1673}, {"DAMATURU", 11.7470, 11.9608}, {"DUTSE", 11.7594, 9.3392}, {"KATSINA", 12.9908, 7.6018},
  {"GUSAU", 12.1628, 6.6614}, {"BIRNIN KEBBI", 12.4539, 4.1975},
  {"FERROL", 43.4832, -8.2369}, {"A CORUNA", 43.3623, -8.4115}   // test locations outside Nigeria
};

static float distKm(float la1, float lo1, float la2, float lo2) {   // equirectangular, fine for < 100 km
  const float R = 6371.0f, d = 0.0174533f;
  float x = (lo2 - lo1) * d * cosf((la1 + la2) * 0.5f * d), y = (la2 - la1) * d;
  return R * sqrtf(x * x + y * y);
}

// Named places, checked before towns. Same table and radii as the app (PWA/js/store.js).
// Coordinates from each place's Wikipedia infobox. Short name: LCD, band (13 chars max). Long name: SMS.
struct Place { const char *shortName, *smsName; float lat, lon, radiusKm; };
static const Place PLACES[] = {
  {"UCH IBADAN", "UCH Ibadan", 7.402053, 3.902249, 0.5},
  {"UNI IBADAN", "University of Ibadan", 7.44167, 3.90000, 1.8},
};
static const Place *placeAt(double lat, double lon) {
  for (const Place &p : PLACES) if (distKm(lat, lon, p.lat, p.lon) <= p.radiusKm) return &p;
  return nullptr;
}

// Returns the named place or nearest town within maxKm (upper case, for the LCD and the band), or "" if none.
const char *nearestTown(double lat, double lon, float maxKm = 35) {
  if (const Place *pl = placeAt(lat, lon)) return pl->shortName;
  const char *best = "";
  float bestD = maxKm;
  for (const Town &t : TOWNS) {
    float dd = distKm(lat, lon, t.lat, t.lon);
    if (dd < bestD) { bestD = dd; best = t.name; }
  }
  return best;
}

// The same lookup worded for an SMS: "University of Ibadan", "Ibadan", "Port Harcourt", or "" if none.
void nearestTownSms(double lat, double lon, char *out, size_t n) {
  if (const Place *pl = placeAt(lat, lon)) { strlcpy(out, pl->smsName, n); return; }
  strlcpy(out, nearestTown(lat, lon), n);
  for (int i = 1; out[i]; i++) if (out[i - 1] != ' ' && out[i - 1] != '-') out[i] = tolower(out[i]);   // "BENIN CITY" -> "Benin City"
}
