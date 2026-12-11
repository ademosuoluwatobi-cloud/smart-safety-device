# Smart Safety Device: Danger Detection System (v0.4.0)

Two ESP32 boards, two independent danger pathways, an OLED watch, and a phone app.

```
PATH A   VOICE + VIBRATION (within 5 s of each other)  ->  DANGER
PATH B   BUTTON                                        ->  DANGER
BOTH     A and B during the same event                 ->  DANGER + BOTH PATHWAYS
Voice alone or vibration alone NEVER declares danger.
```

The device name lives in one place: `#define DEVICE_NAME` in `Protocol.h` (both copies). The PWA name can also be changed in Settings.

---

## 1. Architecture

```
SENDER  ESP32-S3 Super Mini (worn / held)
├── INMP441 microphone ......... voice / sound event
├── Vibration sensor ........... physical shaking
├── Push button ................ manual emergency
├── Danger state machine ....... decides PATH A / PATH B / BOTH
└── ESP-NOW .................... state every 1 s, danger every 0.3 s until confirmed
          │   ESP-NOW, channel 1        ▲ ACK (alert received) + CONFIG (settings)
          ▼                             │
RECEIVER  ESP32-WROOM-32 (main unit)
├── Packet validation .......... size, sender MAC, magic, version, checksum
├── Decision check ............. danger = (voice && vibration) || button
├── 1.3" OLED .................. boot animation, 3 watch faces, emergency screen
├── BOOT button ................ short = status / acknowledge, long = next face
├── Event history .............. last 40 events in RAM
└── Wi-Fi hotspot + web server . PWA at http://192.168.4.1, JSON API
          │   Wi-Fi (hotspot "SmartSafety-XXXX")
          ▼
RECEIVER PWA (phone browser)
├── Status ..................... system status, both pathways, recent events
├── Events ..................... full timeline
├── Device ..................... link, signal, uptime, firmware, sensors
└── Settings ................... name, watch face, thresholds, window, cooldown, theme
```

**Hardware change from Stage 1:** the vibration sensor moves from the WROOM to the S3 sender (GPIO8), because your new design puts all three danger inputs on the sender.

## 2. Communication method: ESP-NOW

ESP-NOW is the simplest reliable link for this prototype:
- **It needs no router.** It works anywhere, which matters for a device carried outside.
- **It's fast.** A packet arrives in a few milliseconds.
- **It's already proven on your boards.** Stage 3 delivered 188 of 188 packets.
- **It's built into the ESP32**, so there's nothing extra to buy and no pairing step.

On top of the radio-level confirmation, the receiver now sends an **application ACK** for every danger packet. The sender only enters `ALERT_SENT` when the receiver has actually handled the alert, and until then it repeats the danger every 0.3 s.

**Keeping it modular:**
- **Sender:** only `sendState()` and `onRecv()` touch ESP-NOW. To move to LoRa, rewrite those two.
- **PWA:** talks to a transport object (`transport.js`). Today that is `HttpTransport` (polling the receiver) or `DemoTransport` (simulation). A cloud or Bluetooth transport can be added later without touching the UI.

## 3. Wiring

### Sender: ESP32-S3 Super Mini
| Component | Pin | S3 GPIO | Purpose |
|---|---|---|---|
| INMP441 | VDD / GND | 3V3 / GND | Power (never 5 V) |
| INMP441 | SCK | GPIO4 | I2S bit clock |
| INMP441 | WS | GPIO5 | I2S word select |
| INMP441 | SD | GPIO6 | Audio data in |
| INMP441 | L/R | GND | Left channel |
| Vibration (3-pin) | VCC / GND | 3V3 / GND | 3.3 V keeps DO safe |
| Vibration | DO | **GPIO8** | Pulses counted by interrupt |
| Push button | leg 1 / leg 2 | GPIO7 / GND | Internal pull-up, pressed = LOW |
| Status LED | on-board | GPIO48 | Green idle, amber waiting, red blinking danger, red solid alert sent, blue cooldown |

If your mic turns out to be analog (HW-906CD, see Stage 1 test 04c): set `#define MIC_IS_ANALOG 1` in the sender sketch and wire AO to GPIO1.

### Receiver: ESP32-WROOM-32
| Component | Pin | WROOM GPIO | Purpose |
|---|---|---|---|
| 1.3" OLED | VDD / GND | 3V3 / GND | Power |
| 1.3" OLED | SCK / SDA | GPIO22 / GPIO21 | I2C |
| Watch-face button | on-board BOOT | GPIO0 | No wiring |
| Reserved for later | GPS 16/17, A9 26/27, LCD on I2C | | Stages for GPS and GSM |

**Why the watch faces use the BOOT button and not the emergency button:** the emergency button must mean one thing only. If it also switched watch faces, a frightened user holding it down would get a face change instead of an alarm. The BOOT button on the receiver costs nothing and keeps the two jobs apart. If an alert is showing, a long press does nothing, so an alert can never be hidden by accident.

## 4. Upload

| Board | Sketch folder | Tools menu |
|---|---|---|
| S3 Super Mini | `Sender_S3` | ESP32S3 Dev Module, USB CDC On Boot **Enabled**, Flash 4MB, PSRAM QSPI |
| WROOM-32 | `Receiver_WROOM32` | ESP32 Dev Module, Partition **Default 4MB with spiffs** |

Libraries: **U8g2** (already installed in Stage 1). Nothing else to install.

Each sketch folder contains several tabs (`Protocol.h`, `AppState.h`, `Display.h`, `WebApi.h`, `Logo.h`, `WebAssets.h`). Keep them together. `Protocol.h` must be identical in both folders.

## 5. Packet structure (`Protocol.h`)

**StatePacket** (sender to receiver, 28 bytes):

| Field | Meaning |
|---|---|
| magic, version | `SSD2`, version 2. Rejects foreign or outdated packets |
| voice, vibration, button | Individual states. During a danger event they are latched to show what contributed |
| danger | The sender's own conclusion |
| trigger | NONE, VOICE_VIBRATION, BUTTON, BOTH |
| state | Sender state machine state |
| sensorsOk | bit0 mic produces signal, bit1 vibration, bit2 button not stuck |
| battery | 0 to 100, 255 = not measured (no battery sensor yet) |
| cfgVersion | Which settings version the sender applied |
| micDb10 | Microphone level in dBFS x10 |
| eventId | +1 per new danger event |
| counter, uptimeMs | Packet number, sender clock |
| checksum | XOR of all bytes |

As JSON (this is what `/api/state` gives the PWA):
```json
{ "voice": true, "vibration": true, "button": false, "danger": true,
  "trigger": "VOICE_VIBRATION", "system": "DANGER", "link": "CONNECTED", "...": "..." }
```

**AckPacket** (receiver to sender): "event N received". **ConfigPacket** (receiver to sender): thresholds, window, debounce, cooldown and hold time from the PWA settings. These are stored in the sender's flash.

## 6. Danger state machine (sender)

```
            voice                       vibration
 IDLE ─────────────► VOICE_DETECTED       ◄───────────── IDLE
   ▲                 WAITING_FOR_VIBRATION                │ vibration
   │                        │ vibration within 5 s        ▼
   │ window expires         ▼                      VIBRATION_DETECTED
   ├──────────────── DANGER_CONFIRMED ◄──────────  WAITING_FOR_VOICE
   │                 (source recorded)    voice within 5 s
   │   button (any time) ──►    │  receiver ACK
   │                            ▼
   │                       ALERT_SENT ── other pathway confirms too ──► source = BOTH (re-confirmed)
   │                            │ hold time (30 s) passed AND confirmed
   │                            ▼
   └──── cooldown (10 s) ── COOLDOWN ── button (2 s after the last button alert) ──► new DANGER
```

**The rules, as coded:**
- **PATH A:** `voiceRecent && vibrationRecent`. Each one counts as recent for `windowMs` (5 s), in either order.
- **PATH B:** a debounced button press. It doesn't need the microphone or the vibration sensor.
- **BOTH:** both paths in the same loop, or the second path confirming while the event is active. The trigger becomes `BOTH`, and the receiver must confirm the upgrade again.
- **Cooldown:** it pauses voice + vibration only. The **button is never blocked for more than 2 s**. Debounce and edge detection already stop one press from creating repeated alerts.
- **Danger is never dropped silently:** if the receiver never confirms an alert, the sender stays in DANGER and keeps resending.
- **What "voice" means in this version:** sustained sound at least 18 dB above the background for 150 ms. That separates voice-like sound from clicks, but **it is not word recognition**. Recognising a specific spoken phrase needs an on-device keyword model (for example Espressif ESP-SR WakeNet/MultiNet, or a TensorFlow Lite Micro or Edge Impulse keyword model) on the S3. That is a later stage, and it plugs into `micTask()` without changing the state machine.

**The receiver double-checks the decision:** `danger = (voice && vibration) || button`. If its result disagrees with the sender's, it logs `STATE_MISMATCH` and fails safe: it shows danger if either side says danger.

I tested the sender's state machine code on its own against 17 scenarios. All pass: voice alone, vibration alone, the 5 s window, BOTH in both orders, cooldown, the button during cooldown, and a missing receiver confirmation.

## 7. Boot logo and animation

The concept is called **"Guardian Signal"**: a shield (protection, reliability) with a person dot and two signal arcs (communication, technology). It is one geometry in `tools/make_logo.py`, which produces:
- `PWA/icons/logo.svg`, the vector master for docs, the favicon and the splash screen
- the app icons `icon-192.png`, `icon-512.png` and `maskable-512.png`
- `Receiver_WROOM32/Logo.h`, a 32x32 OLED bitmap drawn pixel by pixel so it stays crisp

**Boot sequence** (about 3 to 8 s): the logo reveals from the top, then the name, then `INITIALIZING...`, then the three checks.
- **● SYSTEM** fills when the display and storage are OK.
- **● LINK** fills when the sender connects. It waits up to 5 s, then shows `--` and continues; a missing sender never blocks the receiver.
- **● SENSORS** fills when the sender reports its mic and button OK.

Then it shows `READY`.

## 8. Watch faces (OLED 128x64)

```
FACE 1 MINIMAL            FACE 2 SAFETY MONITOR      FACE 3 SYSTEM MONITOR
┌──────────────────────┐  ┌──────────────────────┐   ┌──────────────────────┐
│                  ▂▄▆ │  │12:45             ▂▄▆ │   │12:45:07  LINK OK -38dBm│
│        12:45         │  │VOICE        ○ NO     │   │──────────────────────│
│                      │  │VIBRATION    ○ NO     │   │VOICE   -             │
│ Smart Safety Device  │  │BUTTON       ○ NO     │   │VIBRAT. -             │
│     SYSTEM READY     │  │──────────────────────│   │BUTTON  -             │
│                      │  │STATUS: SAFE          │   │SYSTEM  SAFE          │
└──────────────────────┘  └──────────────────────┘   │SENDER  IDLE          │
                                                     │BAT N/A          UP 42m│
EMERGENCY (overrides all faces)                      └──────────────────────┘
┌──────────────────────┐
│▲ DANGER CONFIRMED    │  header inverts every 0.5 s; the words are always there
│VOICE     ✓  TRIGGER: │
│VIBRATION ✓  VOICE +  │
│BUTTON    ○  VIBRATION│
│──────────────────────│
│12:45:32     ACTIVE   │
└──────────────────────┘
```

A tick means detected and a hollow circle means not detected. A manual-button alert shows only the BUTTON row and `MANUAL BUTTON`. When there's no link, every face says so (`SENDER NOT CONNECTED`, `NO LINK`) instead of showing stale states. The clock shows `--:--` until a phone opens the app, because the app sets the receiver's clock from the phone.

## 9. Short press and long press

On the receiver's BOOT button (GPIO0):
- **Debounce:** 30 ms.
- **Long press:** `longPressMs` (default 800 ms, changeable in the app). It fires **while you are still holding**, switches to the next face and saves it in flash (NVS), so it survives a reboot. A small `FACE 2/3` label confirms the switch.
- **Short press:** released before the long-press time. It acknowledges an alert on screen, or otherwise shows a 3-second status popup (link, signal, system, last event, app address).

## 10. PWA architecture and folder

```
PWA/
├── index.html        app shell: header, 4 views, bottom tabs
├── app.css           design tokens (light + dark), components
├── transport.js      HttpTransport (device) | DemoTransport (simulation)
├── app.js            state, rendering, events, settings, notifications, routing
├── sw.js             service worker: caches the shell, never caches /api
├── manifest.json     installable app metadata
└── icons/            logo.svg, icon-192.png, icon-512.png, maskable-512.png
tools/
├── make_logo.py      regenerates every logo asset from one geometry
├── embed_web.py      packs PWA/ into Receiver_WROOM32/WebAssets.h (gzip, ~70 KB)
└── build_preview.py  single-file demo for previewing in any browser
```

The receiver serves the PWA itself, so you don't need SPIFFS or a file-upload tool: the files are compiled into the firmware. **After editing anything in `PWA/`, run `python tools/embed_web.py` and re-upload the receiver.**

**API endpoints:**

| Endpoint | Purpose |
|---|---|
| `GET /api/state` | Live state, polled every 1 s |
| `GET /api/events?after=N` | New history entries |
| `POST /api/time` | Sets the receiver clock and time zone from the phone |
| `GET/POST /api/settings` | Read or change settings |
| `POST /api/ack` | Acknowledge the alert screen |

**Live, offline and last-known state:**
- **Connected:** the receiver answers and the sender is linked.
- **Sender lost:** the receiver answers but the sender is silent for more than 3.5 s. Sensor states are shown as unknown.
- **OFFLINE:** two failed polls in a row. A banner shows `OFFLINE · Last received 12:45:32`, the status panel is greyed and tagged `LAST KNOWN STATE`, and the app never shows "Connected".

**Limits of this version (stated plainly in the app too):**
- **Install and offline cache:** browsers allow service workers and notifications only on HTTPS pages. The receiver's hotspot serves plain HTTP, so on the hotspot the app runs fully but can't be installed with offline caching or show notifications. You can still use "Add to Home Screen" as a shortcut. The service worker and notification code is ready and activates wherever the app is served over HTTPS, which is the planned next step once the receiver forwards data to an HTTPS server.
- **No emergency service:** none is connected. The app says so on the alert screen, and acknowledging only clears the screen.
- **Battery:** not measured. It shows "Not measured" instead of a made-up number.

## 11. Opening the app

1. Power the receiver. On your phone, join the Wi-Fi **SmartSafety-XXXX** (the last 4 characters of the receiver's MAC). The password is **safety1234**.
2. Open **http://192.168.4.1**. Some Android phones also accept http://safety.local
3. Android may warn "no internet on this Wi-Fi". Choose to stay connected.
4. To see the app with no hardware, open `preview/smart-safety-demo.html` in any browser. It runs a 64-second simulated story.

## 12. Testing procedure (one stage at a time)

Use the sender Serial Monitor test keys at any stage: `v` simulates voice, `m` vibration, `b` the button, and `s` prints the status. With these you can test all the logic before the sensors are even wired.

| Your stage | Test | Pass |
|---|---|---|
| 1 Microphone | Wire the INMP441 only. Talk, then clap | `VOICE DETECTED` lines; `[MIC] floor ... OK` at boot |
| 2 Vibration | Wire DO to GPIO8. Tap the sensor | `VIBRATION DETECTED (n pulses)`. Adjust the blue pot if none |
| 3 Button | Wire GPIO7 to GND through the button | Exactly one `BUTTON PRESSED` and one `BUTTON RELEASED` per press |
| 4 Voice + vibration | Talk, then tap within 5 s | `STATE -> VOICE_DETECTED/WAITING_FOR_VIBRATION`, then `DANGER CONFIRMED SOURCE: VOICE + VIBRATION` |
| 4 negative | Talk only, wait 6 s. Tap only, wait 6 s. Talk, wait 6 s, tap | **No** danger in all three |
| 5 Button pathway | Press the button | `DANGER CONFIRMED SOURCE: MANUAL BUTTON`, with no mic or vibration involved |
| 6 OR logic | Repeat 4 and 5 separately, 15 s apart | Each one alone confirms danger |
| 7 BOTH | Press the button, then talk and tap within the event | `SOURCE -> BOTH PATHWAYS`. Also try all three at once |
| 7 cooldown | After an alert, talk and tap during the blue LED | No new alert. The button still creates one after 2 s |
| 8 Transmission | Upload the receiver. Trigger each pathway | Receiver prints `DANGER CONFIRMED`. Sender shows `ALERT SENT: receiver confirmed` |
| 8 no receiver | Power off the receiver, press the button | Sender stays in DANGER and prints `alert not confirmed... still retrying` |
| 9 Individual states | Watch the receiver Serial log | `VOICE: DETECTED / NOT DETECTED`, `VIBRATION`, `BUTTON`, `COMMUNICATION`, `SYSTEM` lines |
| 10 Boot | Reset the receiver with the sender on, then off | Logo animation, then ● SYSTEM ● SENSORS ● LINK READY. With the sender off: LINK `--` |
| 11 Faces | Long press BOOT (0.8 s) three times | Minimal, then Safety monitor, then System monitor. A reboot keeps the face |
| 12 Short / long | Short press: status popup. Trigger danger, short press | The alert is acknowledged and the face returns. A long press during an alert does nothing |
| 13 PWA | Join the hotspot and open 192.168.4.1 | Status, Events, Device and Settings load. The clock on the OLED becomes correct |
| 14 Live link | Trigger each pathway | The status panel turns to DANGER with the correct source within about 1 s. The Acknowledge button clears the OLED |
| 15 Offline | Walk out of Wi-Fi range or power off the receiver | Within about 3 s: `OFFLINE` banner, `LAST KNOWN STATE`, last received time. Never "Connected" |

**Mic tuning:** if voice triggers too easily, raise **Voice sensitivity** in Settings (more dB). If it never triggers, lower it. The sender's Serial line `VOICE DETECTED (-41.0 dBFS, 24.3 dB above floor)` shows the actual margin.
