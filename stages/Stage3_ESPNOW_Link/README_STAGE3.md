# Smart Safety Device: Stage 3, ESP-NOW Link

Goal: prove the two boards can talk to each other directly. There are **no sensors in this stage**, only a USB cable on each board.

| Role | Board | MAC | Sketch |
|---|---|---|---|
| Sender / controller | ESP32-S3 Super Mini | `90:DA:72:49:96:A0` | S3B_S3SuperMini_Sender |
| Receiver / main | ESP32-WROOM-32 | `F0:24:F9:09:70:E4` | S3A_WROOM32_Receiver |

Your MAC addresses are already written into both sketches, so you don't need to edit anything.

## How to run it

1. Upload **S3A** to the WROOM (board **ESP32 Dev Module**).
2. Upload **S3B** to the S3 (board **ESP32S3 Dev Module**, USB CDC On Boot **Enabled**). Tap RST after uploading.
3. Open two Serial Monitors at 115200, one per COM port. The Arduino IDE 2 allows one monitor per window, so open a second IDE window (File > New Sketch) and select the other port there.
4. On the S3 monitor, type `t`, `b` and `v`, then `x`.

## Expected output

**S3 (sender):**
```
Peer    : F0:24:F9:09:70:E4 (ESP32-WROOM-32)   packet 18 bytes
SENT TEST   #1     -> DELIVERED (attempt 1)
SENT BUTTON #6     -> DELIVERED (attempt 1)
SENT VOICE  #8     -> DELIVERED (attempt 1)
BURST: 20 / 20 delivered
[STATS] messages=35 delivered=35 failed=0 radio_sends=35 retries=0 heartbeat=ON
```
**WROOM (receiver):**
```
>>> LINK UP: controller connected
RECEIVED TEST   #1      button=0 voice=0 vib=0  sender_up=1s  RSSI=-38 dBm
RECEIVED BUTTON #6      button=1 voice=0 vib=0  sender_up=11s  RSSI=-39 dBm
RECEIVED VOICE  #8      button=0 voice=1 vib=0  sender_up=15s  RSSI=-40 dBm
[LINK OK  ] good=35 heartbeats=26 dup=0 lost=0 rejected=0 qdrop=0 RSSI=-39 dBm
```

## PASS criteria

1. Every `t`, `b` and `v` on the S3 shows **DELIVERED**, and the matching **RECEIVED** line appears on the WROOM.
2. `x` gives **20 / 20 delivered** at desk distance.
3. Unplug the S3: after 6 s the WROOM prints **LINK LOST**. Plug it back in and you get **LINK UP**.
4. Power off the WROOM, then send `t` from the S3: it shows **FAILED after 3 attempts**. This proves the sender knows when a message did not arrive.
5. Range check: move the boards to opposite ends of a room. RSSI should still be better than about -80 dBm, and `x` still 20 / 20.

## How it works

**MAC addresses.** ESP-NOW has no router and no IP address. The S3 sends to the WROOM's Wi-Fi STA MAC, exactly like dialling a phone number. You found both addresses in Stage 2 and they are fixed in the code as `MAIN_MAC` (in the sender) and `CTRL_MAC` (in the receiver).

**Initialization.** Both sketches do the same four things in order:
1. `WiFi.mode(WIFI_STA)` turns the radio on as a station.
2. `WiFi.disconnect()` makes sure it isn't connected to any router.
3. `esp_wifi_set_channel(1, ...)` fixes the radio on **channel 1**. Both boards must be on the same channel.
4. `esp_now_init()` starts the ESP-NOW driver.

**Peer.** The sender registers the receiver with `esp_now_add_peer()`, giving its MAC, channel 1, and no encryption. ESP-NOW refuses to send to an address that hasn't been added as a peer. The receiver doesn't need a peer entry to receive.

**Callbacks.**
- **Send callback** (on the S3): runs after each send and reports `SUCCESS` only if the WROOM's radio acknowledged the packet. This is how delivery is confirmed.
- **Receive callback** (on the WROOM): runs whenever a packet arrives. It only copies the packet into a small queue. Printing happens in `loop()`, because slow work inside the Wi-Fi task can drop packets.

**Core version note.** ESP-IDF 5.5 (Arduino core 3.3.x) changed the send callback to `(const esp_now_send_info_t*, status)`. Older 3.x cores use `(const uint8_t *mac, status)`. The sketch picks the right one automatically with `#if ESP_IDF_VERSION`. Core 2.x also used an older receive callback signature, so do not use 2.x tutorials with this code.

**Packet structure** (`SafetyPacket`, 18 bytes, `packed`):

| Field | Type | Purpose |
|---|---|---|
| magic | uint32 | `0x53534431` ("SSD1"). Rejects packets from other ESP-NOW devices |
| version | uint8 | Lets us change the packet format later without confusion |
| msgType | uint8 | 1 TEST, 2 BUTTON, 3 VOICE, 4 HEARTBEAT |
| buttonState | uint8 | 1 = pressed (used from Stage 4) |
| voiceEvent | uint8 | 1 = voice/sound trigger (used from Stage 5) |
| vibrationEvent | uint8 | Reserved for Stage 6 |
| counter | uint32 | New number for every new message. Used to detect lost packets and duplicates |
| uptimeMs | uint32 | The sender's clock when the message was created |
| checksum | uint8 | XOR of all bytes before it. Catches corrupted packets |

`packed` removes hidden padding bytes, so both chips lay out the struct identically. **The struct must be exactly the same in both sketches.** If you change it in one, change it in the other and bump `PKT_VERSION`.

**Error handling.**
- **Sender:** it tries up to 3 times, with a short wait between tries, and reports DELIVERED or FAILED. A retry reuses the same counter, so the receiver can spot it as a duplicate.
- **Receiver:** it rejects any packet with the wrong size, an unknown sender, a bad magic number, a wrong version or a bad checksum. It counts duplicates, reports gaps in the counter as lost packets, and prints LINK LOST after 6 s of silence. The heartbeat every 2 s is what keeps the link status up to date.

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| Every send FAILED, receiver shows nothing | The WROOM isn't running S3A, the MAC is wrong, or the boards are on different channels. Check that the receiver prints `My MAC : F0:24:F9:09:70:E4` |
| Sender DELIVERED but receiver prints `[REJECTED] unknown sender` | The S3's MAC differs from `CTRL_MAC`. Check the S3 banner |
| `[REJECTED] wrong size` or `version mismatch` | The two sketches have different `SafetyPacket` definitions. Re-upload both |
| Some FAILED or `lost` rising at close range | USB power noise or a weak laptop port. Try another USB port or cable, and keep the boards about 30 cm apart (not touching) |
| `lost` rising at long range | Normal near the range limit. Check RSSI. Below -85 dBm is weak |
| S3 Serial Monitor blank | USB CDC On Boot is not Enabled, or you didn't tap RST |
| `ESP-NOW init FAILED` | Reset the board. If it keeps failing, enable Tools > Erase All Flash Before Sketch Upload and upload once |

## Send back

Screenshots or pasted text of both monitors showing PASS items 1 to 4, plus the RSSI value from item 5. Next: **Stage 4**, where the real push button on the S3 (GPIO7) sends a BUTTON packet and the WROOM prints **PANIC BUTTON ACTIVATED**.
