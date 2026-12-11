#pragma once
// Shared receiver state: everything the display, the web API and the link logic read or write.
#include <Arduino.h>
#include <time.h>
#include "Protocol.h"

enum SystemStatus : uint8_t { SYS_SAFE = 0, SYS_WAITING = 1, SYS_DANGER = 2, SYS_NO_LINK = 3 };

enum EventType : uint8_t {
  EV_BOOT, EV_LINK_UP, EV_LINK_LOST, EV_VOICE, EV_VIBRATION, EV_BUTTON, EV_DANGER, EV_UPGRADE,
  EV_ALERT_RECEIVED, EV_DANGER_ENDED, EV_ACKNOWLEDGED, EV_SETTINGS, EV_MISMATCH, EV_TIME_SET, EV_SMS_QUEUED, EV_SMS_SUBMITTED, EV_SMS_FAILED, EV_SMS_UNKNOWN
};

struct Event {
  uint32_t seq;        // 1, 2, 3 ... (never reused while running)
  time_t   epoch;      // UTC seconds, 0 if the clock was not set yet
  uint32_t upMs;       // receiver uptime when it happened
  uint8_t  type;       // EventType
  uint8_t  source;     // Trigger (for danger events)
  uint8_t  confirmed;  // 1 = danger confirmed by the rules
};

struct ReceiverSettings {           // stored in NVS (Preferences)
  char     deviceName[32] = DEVICE_NAME;
  uint8_t  face = 0;                // 0 Minimal, 1 Safety Monitor, 2 System Monitor
  uint16_t longPressMs = 800;
  int16_t  tzOffsetMin = 60;        // local time offset from UTC (Nigeria = +60)
  // forwarded to the sender:
  uint8_t  cfgVersion = 1;
  uint8_t  voiceThresholdDb = 18;
  uint8_t  vibMinPulses = 3;
  uint16_t windowMs = 5000;
  uint16_t debounceMs = 30;
  uint16_t cooldownMs = 10000;
  uint16_t dangerHoldMs = 30000;
};

struct AppState {
  // link
  bool     linkUp = false;
  bool     everLinked = false;
  unsigned long lastRxMs = 0;
  int      rssi = 0;
  uint32_t packets = 0, rejected = 0;
  StatePacket last = {};            // last valid packet from the sender
  // decision (receiver's own evaluation of the received flags)
  bool     voice = false, vibration = false, button = false;
  bool     danger = false;
  uint8_t  trigger = TRIG_NONE;
  uint8_t  system = SYS_NO_LINK;
  // emergency screen
  bool     emergencyActive = false; // shown until acknowledged
  bool     emergencyLive = false;   // sender still reports danger
  uint32_t emergencySessionId = 0;
  uint16_t emergencyEventId = 0;
  uint8_t  emergencyTrigger = TRIG_NONE;
  bool     emVoice = false, emVib = false, emButton = false;
  time_t   emergencyEpoch = 0;
  uint32_t emergencyUpMs = 0;
  // events
  static const int MAX_EVENTS = 40;
  Event    events[MAX_EVENTS];
  int      evCount = 0;
  uint32_t evSeq = 0;
};

AppState app;
ReceiverSettings settings;

bool clockSet() { return time(nullptr) > 1700000000; }

void addEvent(uint8_t type, uint8_t source = TRIG_NONE, bool confirmed = false) {
  Event e;
  e.seq = ++app.evSeq;
  e.epoch = clockSet() ? time(nullptr) : 0;
  e.upMs = millis();
  e.type = type;
  e.source = source;
  e.confirmed = confirmed;
  if (app.evCount < AppState::MAX_EVENTS) app.events[app.evCount++] = e;
  else { memmove(app.events, app.events + 1, sizeof(Event) * (AppState::MAX_EVENTS - 1)); app.events[AppState::MAX_EVENTS - 1] = e; }
}

const char *eventName(uint8_t t) {
  switch (t) {
    case EV_SMS_QUEUED: return "SMS_QUEUED";
    case EV_SMS_SUBMITTED: return "SMS_SUBMITTED";
    case EV_SMS_FAILED: return "SMS_FAILED";
    case EV_SMS_UNKNOWN: return "SMS_UNCERTAIN";
    case EV_BOOT: return "SYSTEM_STARTED";
    case EV_LINK_UP: return "SENDER_CONNECTED";
    case EV_LINK_LOST: return "SENDER_DISCONNECTED";
    case EV_VOICE: return "VOICE_DETECTED";
    case EV_VIBRATION: return "VIBRATION_DETECTED";
    case EV_BUTTON: return "BUTTON_PRESSED";
    case EV_DANGER: return "DANGER_CONFIRMED";
    case EV_UPGRADE: return "BOTH_PATHWAYS_CONFIRMED";
    case EV_ALERT_RECEIVED: return "ALERT_RECEIVED_BY_RECEIVER";
    case EV_DANGER_ENDED: return "DANGER_EVENT_ENDED";
    case EV_ACKNOWLEDGED: return "ALERT_ACKNOWLEDGED";
    case EV_SETTINGS: return "SETTINGS_CHANGED";
    case EV_MISMATCH: return "STATE_MISMATCH";
    case EV_TIME_SET: return "CLOCK_SET";
    default: return "UNKNOWN";
  }
}

const char *systemName(uint8_t s) {
  switch (s) {
    case SYS_SAFE: return "SAFE";
    case SYS_WAITING: return "WAITING";
    case SYS_DANGER: return "DANGER";
    default: return "NO LINK";
  }
}

// Local time as "HH:MM" or "HH:MM:SS"; "--:--" until the PWA sets the clock
void localTimeStr(char *out, size_t n, bool seconds, time_t when = 0) {
  if (!clockSet() && when == 0) { snprintf(out, n, seconds ? "--:--:--" : "--:--"); return; }
  time_t t = (when ? when : time(nullptr)) + (time_t)settings.tzOffsetMin * 60;
  struct tm tmv;
  gmtime_r(&t, &tmv);
  if (seconds) snprintf(out, n, "%02d:%02d:%02d", tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
  else snprintf(out, n, "%02d:%02d", tmv.tm_hour, tmv.tm_min);
}
