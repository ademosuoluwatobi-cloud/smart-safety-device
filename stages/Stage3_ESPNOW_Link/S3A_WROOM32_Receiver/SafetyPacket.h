#pragma once
/*
  SMART SAFETY DEVICE  |  SHARED PACKET DEFINITION  |  SafetyPacket.h
  This file must be IDENTICAL in the sender and receiver sketch folders.
  If you change it, copy it to both folders and bump PKT_VERSION.
  (Keeping types in a .h file also stops the Arduino IDE from placing its
  auto-generated function declarations above the struct definitions.)
*/
#include <Arduino.h>

const uint32_t PKT_MAGIC      = 0x53534431;  // "SSD1": marks our packets, rejects strangers
const uint8_t  PKT_VERSION    = 1;
const uint8_t  ESPNOW_CHANNEL = 1;           // both boards must use the same channel

enum MsgType : uint8_t { MSG_TEST = 1, MSG_BUTTON = 2, MSG_VOICE = 3, MSG_HEARTBEAT = 4 };

typedef struct __attribute__((packed)) {  // packed: no hidden padding, same layout on both chips
  uint32_t magic;           // PKT_MAGIC
  uint8_t  version;         // PKT_VERSION
  uint8_t  msgType;         // MsgType
  uint8_t  buttonState;     // 1 = pressed (used from Stage 4)
  uint8_t  voiceEvent;      // 1 = voice/sound trigger (used from Stage 5)
  uint8_t  vibrationEvent;  // reserved for Stage 6
  uint32_t counter;         // new number for every NEW message; retries keep the same number
  uint32_t uptimeMs;        // sender's millis() when the message was created
  uint8_t  checksum;        // XOR of all bytes before this field
} SafetyPacket;

static inline uint8_t calcChecksum(const SafetyPacket &p) {
  const uint8_t *b = (const uint8_t *)&p;
  uint8_t x = 0;
  for (size_t i = 0; i < sizeof(SafetyPacket) - 1; i++) x ^= b[i];
  return x;
}

static inline const char *typeName(uint8_t t) {
  switch (t) {
    case MSG_TEST:      return "TEST";
    case MSG_BUTTON:    return "BUTTON";
    case MSG_VOICE:     return "VOICE";
    case MSG_HEARTBEAT: return "HEARTBEAT";
    default:            return "UNKNOWN";
  }
}
