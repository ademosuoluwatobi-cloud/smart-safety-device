#pragma once
/*
  ============================================================================
  SHARED PROTOCOL  |  Protocol.h
  This file must be IDENTICAL in Sender_S3/ and Receiver_WROOM32/.
  If you change anything here, copy it to both folders and bump PKT_VERSION.
  ============================================================================
*/
#include <Arduino.h>

#define DEVICE_NAME "Smart Safety Device"   // change the name in ONE place (both copies)
#define FW_VERSION  "1.0.0"

const uint32_t PKT_MAGIC      = 0x53534432;  // "SSD2"
const uint8_t  PKT_VERSION    = 3;
const uint8_t  ESPNOW_CHANNEL = 1;           // ESP-NOW and the receiver's Wi-Fi hotspot share this channel

// Board addresses (Wi-Fi STA MAC), measured in Stage 2
static const uint8_t SENDER_MAC[6]   = {0x90, 0xDA, 0x72, 0x49, 0x96, 0xA0};  // ESP32-S3 Super Mini
static const uint8_t RECEIVER_MAC[6] = {0xF0, 0x24, 0xF9, 0x09, 0x70, 0xE4};  // ESP32-WROOM-32

enum MsgType : uint8_t { MSG_STATE = 1, MSG_ACK = 2, MSG_CONFIG = 3 };

enum Trigger : uint8_t { TRIG_NONE = 0, TRIG_VOICE_VIBRATION = 1, TRIG_BUTTON = 2, TRIG_BOTH = 3 };

enum SenderState : uint8_t {
  ST_IDLE = 0,
  ST_VOICE_WAIT_VIB = 1,   // VOICE_DETECTED, WAITING_FOR_VIBRATION
  ST_VIB_WAIT_VOICE = 2,   // VIBRATION_DETECTED, WAITING_FOR_VOICE
  ST_DANGER = 3,           // DANGER_CONFIRMED, alert not yet acknowledged by receiver
  ST_ALERT_SENT = 4,       // receiver confirmed it received and handled the alert
  ST_COOLDOWN = 5          // automatic detection paused after an alert
};

// Sender -> receiver, sent on every change and once per second as a heartbeat
typedef struct __attribute__((packed)) {
  uint32_t magic;
  uint8_t  version;
  uint8_t  msgType;      // MSG_STATE
  uint8_t  voice;        // 1 = voice event within the confirmation window (or latched during danger)
  uint8_t  vibration;    // 1 = vibration within the window (or latched during danger)
  uint8_t  button;       // 1 = manual button contributed to the current danger event
  uint8_t  danger;       // sender's own conclusion
  uint8_t  trigger;      // Trigger
  uint8_t  state;        // SenderState
  uint8_t  sensorsOk;    // bit0 mic, bit1 vibration, bit2 button
  uint8_t  battery;      // 0..100, 255 = not measured
  uint8_t  cfgVersion;   // last config version applied by the sender
  int16_t  micDb10;      // mic level in dBFS x10 (e.g. -623 = -62.3 dBFS)
  uint32_t sessionId;    // random sender boot identity
  uint16_t eventId;      // +1 for every new danger event, 0 = none yet
  uint32_t counter;      // +1 for every packet
  uint32_t uptimeMs;
  uint8_t  checksum;
} StatePacket;

// Receiver -> sender: "I received and handled danger event N"
typedef struct __attribute__((packed)) {
  uint32_t magic;
  uint8_t  version;
  uint8_t  msgType;      // MSG_ACK
  uint32_t sessionId;    // random sender boot identity
  uint16_t eventId;
  uint8_t trigger;      // ACK must match the revision of the event
  uint8_t  checksum;
} AckPacket;

// Receiver -> sender: settings chosen in the PWA
typedef struct __attribute__((packed)) {
  uint32_t magic;
  uint8_t  version;
  uint8_t  msgType;          // MSG_CONFIG
  uint8_t  cfgVersion;       // increments on every change
  uint8_t  voiceThresholdDb; // dB above the noise floor that counts as voice/sound
  uint8_t  vibMinPulses;     // vibration pulses needed within 250 ms
  uint16_t windowMs;         // voice + vibration confirmation window
  uint16_t debounceMs;       // button debounce
  uint16_t cooldownMs;       // pause for automatic detection after an alert
  uint16_t dangerHoldMs;     // how long a danger event stays active
  uint8_t  checksum;
} ConfigPacket;

// XOR checksum over every byte except the last (the checksum field itself)
template <typename T> uint8_t pktChecksum(const T &p) {
  const uint8_t *b = (const uint8_t *)&p;
  uint8_t x = 0;
  for (size_t i = 0; i < sizeof(T) - 1; i++) x ^= b[i];
  return x;
}
template <typename T> void pktSeal(T &p) { p.checksum = pktChecksum(p); }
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
static inline const char *triggerLabel(uint8_t t) {   // human wording for screens
  switch (t) {
    case TRIG_VOICE_VIBRATION: return "VOICE + VIBRATION";
    case TRIG_BUTTON:          return "MANUAL BUTTON";
    case TRIG_BOTH:            return "BOTH PATHWAYS";
    default:                   return "NONE";
  }
}
static inline const char *stateName(uint8_t s) {
  switch (s) {
    case ST_IDLE:           return "IDLE";
    case ST_VOICE_WAIT_VIB: return "VOICE_DETECTED/WAITING_FOR_VIBRATION";
    case ST_VIB_WAIT_VOICE: return "VIBRATION_DETECTED/WAITING_FOR_VOICE";
    case ST_DANGER:         return "DANGER_CONFIRMED";
    case ST_ALERT_SENT:     return "ALERT_SENT";
    case ST_COOLDOWN:       return "COOLDOWN";
    default:                return "UNKNOWN";
  }
}

static_assert(sizeof(StatePacket) == 32, "State packet layout");
static_assert(sizeof(AckPacket) == 14, "ACK packet layout");
static_assert(sizeof(ConfigPacket) == 18, "Config packet layout");
