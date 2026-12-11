#pragma once
#include "Arduino.h"
struct GPSValue {
 bool valid=false,updated=false; uint32_t ageMs=0; double v=0,lon=0;
 bool isValid(){return valid;} bool isUpdated(){return updated;} uint32_t age(){return ageMs;}
 uint32_t value(){updated=false;return v;} double lat(){updated=false;return v;} double lng(){updated=false;return lon;}
 double hdop(){return v;} double kmph(){return v;}
 int year(){return 2026;}int month(){return 10;}int day(){return 6;}int hour(){return 12;}int minute(){return 0;}int second(){return 0;}
};
struct TinyGPSPlus {GPSValue location,date,time,satellites,hdop,speed;bool encode(char){return false;}};
struct TinyGPSCustom {bool valid=false;uint32_t ageMs=0;const char*text="1";TinyGPSCustom(TinyGPSPlus&,const char*,int){}bool isValid(){return valid;}uint32_t age(){return ageMs;}const char*value(){return text;}};
