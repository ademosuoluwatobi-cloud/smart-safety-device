#pragma once
/*
  ============================================================================
  SMART SAFETY DEVICE  |  SHARED PROTOCOL v4  |  Protocol.h
  IDENTICAL copy in Band_S3/ and Secondary_Unit_WROOM32/. Change both, bump PKT_VERSION.
  ============================================================================
  BAND  (ESP32-S3 Super Mini: mic, vibration, panic button, OLED watch)
     │  StatePacket   every 1 s, every 0.3 s while an alert is unconfirmed
     ▼
  SECONDARY UNIT (ESP32-WROOM-32: A9 GSM, GPS, LCD, Wi-Fi, event log, Telegram messages)
     │  HubStatusPacket every 1 s and on change (time, location, zone, GSM, alert stage, ACK)
     │  ConfigPacket    when settings change
     ▼
  BAND
*/
#include <Arduino.h>

#define PRODUCT_NAME "Smart Safety Device"
#define FW_VERSION   "1.2.0"
#define PROJECT_TITLE "DESIGN AND IMPLEMENTATION OF A SMART SAFETY DEVICE USING LOCATION INTELLIGENCE"

const uint32_t PKT_MAGIC   = 0x53534434;  // "SSD4"
const uint8_t  PKT_VERSION = 4;

// Board addresses (Wi-Fi STA MAC), measured in Stage 2
static const uint8_t BAND_MAC[6] = {0x90, 0xDA, 0x72, 0x49, 0x96, 0xA0};  // ESP32-S3 Super Mini
static const uint8_t HUB_MAC[6]  = {0x90, 0x15, 0x06, 0x70, 0x52, 0xB8};  // ESP32-WROOM-32 secondary unit

enum MsgType : uint8_t { MSG_STATE = 1, MSG_HUB_STATUS = 2, MSG_CONFIG = 3 };
enum Trigger : uint8_t { TRIG_NONE = 0, TRIG_VOICE_VIBRATION = 1, TRIG_BUTTON = 2, TRIG_BOTH = 3 };
enum BandState : uint8_t {
  ST_IDLE = 0, ST_VOICE_WAIT_VIB = 1, ST_VIB_WAIT_VOICE = 2, ST_DANGER = 3, ST_ALERT_SENT = 4, ST_COOLDOWN = 5
};
enum LocSource : uint8_t { LOC_NONE = 0, LOC_GPS = 1, LOC_CELL = 2 };
enum GsmState : uint8_t { GSM_OFF = 0, GSM_NO_SIM = 1, GSM_SEARCHING = 2, GSM_REGISTERED = 3, GSM_ERROR = 4 };
enum AlertStage : uint8_t {
  AS_NONE = 0,        // no alert in progress
  AS_RECEIVED = 1,    // secondary unit received and logged the alert
  AS_SMS_SENDING = 2, // SMS to contacts in progress
  AS_SMS_SENT = 3,    // at least one SMS accepted by the network
  AS_SMS_FAILED = 4,  // no SMS could be sent
  AS_SMS_OFF = 5      // SMS disabled or no contacts configured
};
enum CloudState : uint8_t { CLOUD_OFF = 0, CLOUD_SYNCED = 1, CLOUD_PENDING = 2, CLOUD_OFFLINE = 3, CLOUD_FAILED = 4 };

typedef struct __attribute__((packed)) {
  uint32_t magic;
  uint8_t  version, msgType;     // MSG_STATE
  uint8_t  voice, vibration, button;   // individual states (latched during an alert)
  uint8_t  danger, trigger, state;     // band's conclusion, Trigger, BandState
  uint8_t  sensorsOk;            // bit0 mic, bit1 vibration, bit2 button, bit3 display
  uint8_t  battery;              // 0..100, 255 = not measured
  uint8_t  cfgVersion;
  uint8_t  face;                 // watch face currently shown
  int16_t  micDb10;              // dBFS x10
  uint16_t eventId;              // +1 per new danger event
  uint32_t counter, uptimeMs;
  uint8_t  checksum;
} StatePacket;

typedef struct __attribute__((packed)) {
  uint32_t magic;
  uint8_t  version, msgType;     // MSG_HUB_STATUS
  uint32_t epoch;                // UTC seconds, 0 = clock not set
  int16_t  tzMin;                // local offset from UTC in minutes
  uint8_t  locSource;            // LocSource
  uint8_t  locFresh;             // 1 = current fix, 0 = last known position
  int32_t  latE6, lonE6;         // degrees x 1e6
  uint16_t accM;                 // estimated accuracy in metres (0 = unknown)
  uint16_t locAgeMin;            // minutes since that position was measured
  char     city[14];             // nearest known town, "" if none within range
  uint8_t  gsmState, gsmBars;    // GsmState, 0..4
  uint8_t  alertStage;           // AlertStage for the current event
  uint8_t  smsOk, smsTotal;
  uint16_t ackEventId;           // last band event the secondary unit received and logged
  uint8_t  cloudState;           // CloudState (the Telegram link from fw 1.2.0)
  uint8_t  unitBattery;          // secondary unit battery 0..100, 255 = not measured
  uint8_t  zoneFlags;            // bit0 safe zones are set, bit1 inside one of them
  char     zone[14];             // safe zone the wearer is in (or last left), "" if none
  uint8_t  checksum;
} HubStatusPacket;

typedef struct __attribute__((packed)) {
  uint32_t magic;
  uint8_t  version, msgType;     // MSG_CONFIG
  uint8_t  cfgVersion;
  uint8_t  voiceThresholdDb, vibMinPulses;
  uint16_t windowMs, debounceMs, cooldownMs, dangerHoldMs;
  uint16_t faceHoldMs;           // hold this long, then release = next watch face
  uint16_t sosHoldMs;            // hold this long = emergency (even if the user meant a face change)
  uint8_t  face;                 // watch face chosen in the app (255 = keep)
  char     owner[20];            // registered wearer's name, shown on the band
  uint8_t  checksum;
} ConfigPacket;

template <typename T> uint8_t pktChecksum(const T &p) {
  const uint8_t *b = (const uint8_t *)&p;
  uint8_t x = 0;
  for (size_t i = 0; i < sizeof(T) - 1; i++) x ^= b[i];
  return x;
}
template <typename T> void pktSeal(T &p) {
  p.magic = PKT_MAGIC;
  p.version = PKT_VERSION;
  p.checksum = pktChecksum(p);
}
template <typename T> bool pktValid(const T &p, uint8_t type) {
  return p.magic == PKT_MAGIC && p.version == PKT_VERSION && p.msgType == type && p.checksum == pktChecksum(p);
}

static inline const char *triggerName(uint8_t t) {
  switch (t) {
    case TRIG_VOICE_VIBRATION: return "VOICE_VIBRATION";
    case TRIG_BUTTON:          return "BUTTON";
    case TRIG_BOTH:            return "BOTH";
    default:                   return "NONE";
  }
}
static inline const char *triggerShort(uint8_t t) {   // for small screens
  switch (t) {
    case TRIG_VOICE_VIBRATION: return "VOICE+VIB";
    case TRIG_BUTTON:          return "BUTTON";
    case TRIG_BOTH:            return "BOTH PATHS";
    default:                   return "-";
  }
}
static inline const char *bandStateName(uint8_t s) {
  switch (s) {
    case ST_IDLE:           return "IDLE";
    case ST_VOICE_WAIT_VIB: return "WAITING_FOR_VIBRATION";
    case ST_VIB_WAIT_VOICE: return "WAITING_FOR_VOICE";
    case ST_DANGER:         return "ALERT_PENDING";
    case ST_ALERT_SENT:     return "ALERT_SENT";
    case ST_COOLDOWN:       return "COOLDOWN";
    default:                return "UNKNOWN";
  }
}
static inline const char *locSourceName(uint8_t s) {
  return s == LOC_GPS ? "GPS" : s == LOC_CELL ? "CELL" : "NONE";
}
static inline const char *gsmStateName(uint8_t s) {
  switch (s) {
    case GSM_NO_SIM:     return "NO_SIM";
    case GSM_SEARCHING:  return "SEARCHING";
    case GSM_REGISTERED: return "REGISTERED";
    case GSM_ERROR:      return "ERROR";
    default:             return "OFF";
  }
}
static inline const char *alertStageName(uint8_t s) {
  switch (s) {
    case AS_RECEIVED:    return "RECEIVED";
    case AS_SMS_SENDING: return "SMS_SENDING";
    case AS_SMS_SENT:    return "SMS_SENT";
    case AS_SMS_FAILED:  return "SMS_FAILED";
    case AS_SMS_OFF:     return "SMS_OFF";
    default:             return "NONE";
  }
}
static inline const char *cloudStateName(uint8_t s) {
  switch (s) {
    case CLOUD_SYNCED:  return "SYNCED";
    case CLOUD_PENDING: return "PENDING";
    case CLOUD_OFFLINE: return "OFFLINE";
    case CLOUD_FAILED:  return "FAILED";
    default:            return "OFF";
  }
}
