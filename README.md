# Smart Safety Device Using Location Intelligence

**Design and Implementation of a Smart Safety Device Using Location Intelligence**  
*Department of Computer Science & Artificial Intelligence, Faculty of Computing, University of Ibadan*

![Firmware](https://img.shields.io/badge/Firmware-v1.2.0-0D9488?style=flat-square)
![Platform](https://img.shields.io/badge/Hardware-ESP32--S3%20%2B%20ESP32--WROOM--32-1E293B?style=flat-square)
![Link](https://img.shields.io/badge/Wireless-ESP--NOW%20v4%20%7C%20Wi--Fi%20%7C%202G%20GSM-2563EB?style=flat-square)
![Alerts](https://img.shields.io/badge/Alerts-SMS%20%2B%20Telegram%20Bot%20%2B%20PWA-DC2626?style=flat-square)
![License](https://img.shields.io/badge/License-MIT-16A34A?style=flat-square)

A two-unit wearable personal safety and location-intelligence prototype combining **dual-path danger detection** (automated acoustic + vibration fusion and manual panic trigger), **offline-first ESP-NOW communication**, **multi-tier positioning** (GNSS GPS + cellular tower fallback + persistent last-known coordinates), **custom geofencing (Places & Safe Zones)**, an **embedded Progressive Web App (PWA)**, **GSM SMS alerting**, and **Telegram Bot cloud notifications**.

---

## Table of Contents

1. [System Architecture](#1-system-architecture)
2. [Visual Showcase (Hardware, OLED, App & Field Tests)](#2-visual-showcase)
3. [Key Features & Danger Detection Logic](#3-key-features--danger-detection-logic)
4. [Location Intelligence & Geofencing](#4-location-intelligence--geofencing)
5. [Hardware & Wiring Reference](#5-hardware--wiring-reference)
6. [Quick Start: Flashing & Setup](#6-quick-start-flashing--setup)
7. [Telegram Cloud & SMS Configuration](#7-telegram-cloud--sms-configuration)
8. [Wearable Controls, Watch Faces & LCD Pages](#8-wearable-controls-watch-faces--lcd-pages)
9. [Phone PWA & Build Pipeline](#9-phone-pwa--build-pipeline)
10. [Power Supply & Brownout Troubleshooting](#10-power-supply--brownout-troubleshooting)
11. [Repository Structure](#11-repository-structure)
12. [Version History & Verification](#12-version-history--verification)
13. [Known Limitations & Deployment Checklist](#13-known-limitations--deployment-checklist)

---

## 1. System Architecture

Two custom-enclosed ESP32 units operate together with zero dependence on external routers for core alerting:

| Unit | Microcontroller | Key Modules | Primary Responsibilities |
|---|---|---|---|
| **Wearable (Band)** | ESP32-S3 Super Mini | INMP441 I2S MEMS microphone, 3-pin vibration sensor, single multi-gesture button, 1.3" SH1106 OLED | Runs dual-path danger detection, displays 6 watch faces + Buddy companion, raises SOS alerts, handles deep-sleep power control |
| **Secondary Unit (Carried)** | ESP32-WROOM-32 | AT6558/NEO-6M GPS, Ai-Thinker A9 GSM/GPRS, 16x2 I2C LCD (PCF8574), 2S 18650 battery + BMS + XL4015 buck | Dispatches GSM SMS with location, logs events & routes to LittleFS, tracks 40 Places & Safe Zones, serves embedded PWA, pushes Telegram Bot alerts |

```text
┌───────────────────────────────────────────────────────────┐
│               WEARABLE BAND (ESP32-S3 Super Mini)         │
│  INMP441 Mic + Vibration Sensor ──► Path A (Voice + Vib)  │
│  Multi-Gesture Push Button      ──► Path B (Manual SOS)   │
│  1.3" SH1106 OLED (6 Watch Faces, Buddy Eyes, UI Crest)   │
└──────────────────────────┬────────────────────────────────┘
                           │ ESP-NOW (Protocol v4, peer-to-peer)
                           │ Alerts every 0.3 s until ACK; Heartbeat 1 s
                           ▼
┌───────────────────────────────────────────────────────────┐
│            SECONDARY UNIT (ESP32-WROOM-32)                │
│  AT6558/NEO-6M GPS ──► Precise Fix + 40 Places/Safe Zones │
│  Ai-Thinker A9 GSM ──► SOS SMS, WHERE/STATUS, Cell Area   │
│  LittleFS Flash    ──► Persistent Event & Route History   │
│  16x2 I2C LCD      ──► 7 Live Status Pages + Restart Log  │
│  Wi-Fi AP + STA    ──► Embedded PWA (192.168.4.1) + Cloud │
└──────────────┬───────────────────────────┬────────────────┘
               │                           │
               ▼                           ▼
   ┌───────────────────────┐   ┌───────────────────────────┐
   │  Phone / Desktop PWA  │   │  Remote Alert Channels    │
   │  • Live Status & Map  │   │  • GSM SMS (works offline)│
   │  • Places & Geofences │   │  • Telegram Bot + Map Pin │
   │  • Event Sync & Export│   │    (up to 3 chats, queued)│
   └───────────────────────┘   └───────────────────────────┘
```

<p align="center">
  <img src="docs/diagrams/SmartSafetyDevice_BlockDiagram.png" alt="Smart Safety Device Block Diagram" width="85%">
</p>

> **Honest Location Guarantee:** The Ai-Thinker A9 module has **no GPS**. Precise coordinates come strictly from the external GPS receiver. When no GPS fix is available, optional A9 cell-tower lookup is explicitly labeled as **approximate (cell tower)** on every screen, SMS, and log entry. If neither is available, the alert states so — no coordinates are ever fabricated.

---

## 2. Visual Showcase

### Hardware Build & University of Ibadan Field Testing

| Component Spread & Bench Setup | Enclosed Wearable & Secondary Unit | Outdoor Campus Field Test (UI) |
|---|---|---|
| ![Workstation Coding](media/hardware-build/02-workstation-coding/IMG_20260929_192858_989.jpg) | ![Enclosure Assembly](media/hardware-build/05-enclosure-and-3d-print/IMG_20261030_001320_261.jpg) | ![Outdoor Campus Field Test](media/field-testing/IMG_20261105_131425_595.jpg) |

| Dual-Unit Live Sync Test | Active System Field Test Summary |
|---|---|
| ![Live Sync OLED & LCD](media/field-testing/IMG_20261105_135827_441.jpg) | ![Active System Field Test Overview](media/field-testing/Active_System_Field_Test_Overview.png) |

### Wearable OLED Interface, Embedded PWA & Live SMS Alerts

| Wearable OLED Screens (All Faces & Buddy Moods) | Real SOS SMS Alerts Received on Phone |
|---|---|
| ![Wearable OLED Screens Preview](media/app-and-alerts/Wearable_OLED_Screens_Preview.png) | ![Real SOS SMS Alert Capture](media/app-and-alerts/Real_SOS_SMS_Alert_Capture.jpg) |

| PWA — Danger Confirmed View | PWA — Location & Safe Zones | PWA — Event History & Insights |
|---|---|---|
| ![PWA Danger Confirmed](media/app-and-alerts/PWA_01_Danger_Confirmed_Status.png) | ![PWA Dashboard Demo](media/app-and-alerts/PWA_06_Dashboard_Demo.png) | ![PWA Safety Insights](media/app-and-alerts/PWA_04_Safety_Insights.png) |

> Browse all **44 build & field-testing photographs**, module close-ups, 3D printing shots, and app captures in [`media/README.md`](media/README.md).

---

## 3. Key Features & Danger Detection Logic

### Dual-Path Trigger Fusion
```text
PATH A (Automatic) : Sustained Voice/Sound + Physical Vibration within 5 s  ──►  DANGER
PATH B (Manual)    : Panic Button Press (short press < 0.7 s OR 3 s grip)   ──►  DANGER
BOTH PATHWAYS      : Path A and Path B trigger during the same incident     ──►  DANGER + BOTH PATHWAYS
```
- **False-alarm protection**: Sustained noise alone or vibration alone **never** raises an alarm.
- **Guaranteed delivery**: The Wearable retransmits danger packets every `0.3 s` over ESP-NOW until the Secondary Unit returns a matching `ACK` for that event ID and trigger pathway.
- **Follow-up location upgrades**: If an alert is dispatched without a GPS lock and a fresh GPS fix arrives within **10 minutes**, a follow-up location update is automatically sent via SMS and Telegram.

### SMS Format & On-Demand Contact Queries
Example alert SMS (automatically truncated at word boundaries before 160 characters):
```text
SOS Adaeze Okafor: danger confirmed (panic button) 9:41AM 01/10. GPS acc 6m maps.google.com/?q=7.44430,3.89960 near Department of Computer Science
```

Saved emergency contacts can query the Secondary Unit (each toggleable in **Settings > Alert contacts**):

| Contact Action | Secondary Unit Response |
|---|---|
| Texts `WHERE`, `LOC`, or `LOCATION` | Replies with live GPS link + place name, or persistent last-known GPS with age (`Last known GPS 12min ago ...`) |
| Texts `STATUS` | Replies with Band link status, GPS state, GSM signal quality, and alert state |
| Calls the device SIM | Auto-rejects call (zero call charge) and sends a `WHERE` SMS reply |

Non-saved phone numbers are always ignored. Rate-limited to at most 1 reply per contact per minute; every query logs a `LOCATION_REQUESTED` event.

---

## 4. Location Intelligence & Geofencing

Open the PWA **Map** tab → **Places and safe zones**. Up to **40 places** are stored in the Secondary Unit's flash:

1. **Stand on site** with a GPS fix and tap **Use position now** (with internet, OpenStreetMap suggests the street/building name).
2. **Paste coordinates or a Google Maps link** copied directly from Google Maps.
3. **Bulk CSV import**: Export the **Starter list (CSV)** (pre-populated with University of Ibadan faculties, halls, UCH, and surrounding neighbourhoods like Agbowo, Orogun, Ojoo, Bodija, Sango, Mokola — also available in [`places/ui_ibadan_places.csv`](places/ui_ibadan_places.csv)), fill coordinates, and tap **Import list**.

**Place resolution hierarchy** (consistent across LCD, Wearable OLED, SMS, PWA, and Telegram):
1. Smallest matching user-saved place containing the coordinate
2. Built-in University of Ibadan / UCH reference zones
3. Nearest Nigerian city (`Cities.h`)
4. Raw latitude/longitude coordinates

**Geofence anti-flapping hysteresis:**
- Enters a Safe Zone when within `radius - 10 m`.
- Exits a Safe Zone when beyond `radius + max(15 m, fix_accuracy)`.
- Logs `ZONE_ENTER` / `ZONE_EXIT`, displays on LCD (6 s), Wearable Profile face, PWA, and Telegram (**no SMS airtime spent on zone crossings**).

---

## 5. Hardware & Wiring Reference

> Full KiCad Rev A verified schematics (32/32 nets checked), PCB workspace, Proteus-style drawings, Cirkit Designer wiring diagrams, and BOM are located in [`hardware/`](hardware/).

### Wearable Unit (ESP32-S3 Super Mini)

| Component | Module Pin | ESP32-S3 GPIO | Power / Notes |
|---|---|---|---|
| **INMP441 I2S Mic** | `SCK` / `WS` / `SD` | **5 / 12 / 6** | `VDD` → 3.3 V, `GND` → GND, **`L/R` → GND** |
| **Vibration Sensor (3-pin)** | `DO` | **8** | `VCC` → 3.3 V, `GND` → GND |
| **Push Button** | One leg | **7** | Other leg → GND (internal pull-up; RTC deep-sleep wake capable) |
| **1.3" OLED (SH1106)** | `SDA` / `SCK` | **9 / 10** | `VDD` → 3.3 V, `GND` → GND (`0x3C`) |
| **Status LED** | On-board | **48** | Built-in indicator |

*If using an SSD1306 OLED instead of SH1106, change the U8g2 constructor in `firmware/Band_S3/WatchUI.h` from `U8G2_SH1106_128X64_NONAME_F_HW_I2C` to `U8G2_SSD1306_128X64_NONAME_F_HW_I2C`.*

### Secondary Unit (ESP32-WROOM-32)

**Power rail:** `2S 18650 Pack` → **2S BMS (≥ 3 A)** → `Power Switch` → **XL4015 Buck (5.0 V, 4.5 A limit)** → 5 V rail feeding ESP32 `VIN`, A9 GSM, GPS, and LCD. Place **1000 µF + 100 nF** directly at A9 `VCC`/`GND` and join all grounds.

| Component | Module Pin | WROOM-32 GPIO | Notes |
|---|---|---|---|
| **GPS (AT6558 / NEO-6M)** | `TX` → RX2 / `RX` ← TX2 | **16 / 17** | 5 V, GND, 9600 baud |
| **Ai-Thinker A9 GSM** | `UTX` → ESP RX1 | **18** (direct) | 2.8 V logic HIGH reads cleanly on ESP32 |
| **Ai-Thinker A9 GSM** | `URX` ← ESP TX1 | **19 via divider** | `GPIO19 → 10kΩ → A9 URX → 10kΩ → 10kΩ → GND` (3.3 V → 2.2 V) |
| **16x2 I2C LCD (PCF8574)** | `SDA` / `SCL` | **21 / 22** | 5 V, GND |
| **Control Button** | On-board `BOOT` | **0** | Short press = next LCD page; Hold 2 s = acknowledge alert |

> **Warning:** Never connect A9 to `TX0/RX0` (GPIO 1/3) and never power A9 from an ESP32 pin or its 3.3 V regulator (GSM transmit bursts reach 2 A). See the exact perfboard layout in [`hardware/schematics/wiring-diagrams/A9_RX_Voltage_Divider_Perfboard.png`](hardware/schematics/wiring-diagrams/A9_RX_Voltage_Divider_Perfboard.png).

---

## 6. Quick Start: Flashing & Setup

### Prerequisites
1. Install **Arduino IDE 2.x** and add the Espressif Boards Manager URL:  
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
2. Install **esp32 by Espressif Systems (core 3.3.x)** — *core 2.x is not supported*.
3. Install required libraries via Library Manager:
   - **`U8g2`** (by oliver) — Wearable
   - **`TinyGPSPlus`** (by Mikal Hart) — Secondary Unit

### Board Configuration

| Setting | Wearable (`firmware/Band_S3/Band_S3.ino`) | Secondary Unit (`firmware/Secondary_Unit_WROOM32/Secondary_Unit_WROOM32.ino`) |
|---|---|---|
| **Board** | `ESP32S3 Dev Module` | `ESP32 Dev Module` |
| **USB CDC On Boot** | **Enabled** | N/A |
| **Flash Size** | `4MB` | `4MB` |
| **Partition Scheme** | `Default` | **`No OTA (2MB APP/2MB SPIFFS)`** *(required — sketch is ~1.60 MB)* |

### MAC Address Pairing
STA MAC addresses are configured in both copies of `Protocol.h` (ESP-NOW Protocol v4):
- Wearable: `90:DA:72:49:96:A0`
- Secondary Unit: `90:15:06:70:52:B8`

If you replace either board, run [`stages/Stage2_Board_Checks/`](stages/Stage2_Board_Checks/) to print its STA MAC address and update both `firmware/Band_S3/Protocol.h` and `firmware/Secondary_Unit_WROOM32/Protocol.h`.

---

## 7. Telegram Cloud & SMS Configuration

From **v1.2.0**, Telegram replaces Google Sheets as the real-time cloud channel (legacy Apps Script files remain archived in [`cloud/apps-script-legacy/`](cloud/apps-script-legacy/)). Step-by-step bot creation instructions are in [`cloud/telegram/How_to_Create_a_Telegram_Bot_API_Key.pdf`](cloud/telegram/How_to_Create_a_Telegram_Bot_API_Key.pdf).

### Option A — Configure in the Phone App *(Recommended, no reflash)*
1. Create a bot via `@BotFather` and copy the Bot Token.
2. Each recipient opens the bot in Telegram and presses **Start** (for a group, add the bot and send `/start@yourbot`).
3. Connect to `SmartSafety-XXXX`, open `http://192.168.4.1`, go to **Settings > Internet and Telegram**.
4. Enter your Wi-Fi/MiFi SSID & password → **Save to device** (wait until LCD `APP` page shows `APP ON WIFI`).
5. Paste the Bot Token → press **Find chat ID** → click **Add** next to each recipient (up to 3) → **Save to device** → **Send test message**.

### Option B — Compile-Time Fallback (`Secrets.h`)
Open `firmware/Secondary_Unit_WROOM32/Secrets.h` (or copy from `Secrets.example.h`) and paste your token before flashing. **Never commit a real token to GitHub.** An in-app token always overrides `Secrets.h`.

---

## 8. Wearable Controls, Watch Faces & LCD Pages

### Single-Button Gestures (Wearable)

| Button Action | Behavior |
|---|---|
| **Short press (< 0.7 s)** | **PANIC SOS** (Path B) |
| **Hold 0.7 s, release** | Slides to next watch face (cycles through 6 faces + `POWER` page) |
| **On `POWER` page: hold ~1.9 s, release** | **Band Off** (ESP32-S3 deep sleep; displays `RELEASE: POWER OFF`) |
| **Hold continuously to 3 s (any page)** | **PANIC SOS** (frightened grip always triggers help) |
| **While off: hold 1.5 s** | **Band On** (ignores accidental pocket taps) |

### Watch Faces (Ease-Out Slide Transitions)
1. **Digital** — Time, seconds progress bar, date, and current place name.
2. **Buddy** — Expressive animated eyes reacting in real time (`ALL CALM`, `LISTENING`, `FELT A KNOCK`, `CHECKING...`, `STAY SAFE`, `LINKED`, `FINDING UNIT`, `ALL QUIET z Z`).
3. **Analog** — Classic clock dial with date and link/GPS indicators.
4. **Guardian** — Armed status and Path A / Path B live indicators.
5. **Navigator** — Live GPS fix accuracy / Cell area / Last known fix + place name.
6. **Profile** — Registered wearer name, active Safe Zone, unit link, and firmware version.

### Secondary Unit LCD Pages (`BOOT` Button Cycles)
`HOME` → `LOCATION` → `NETWORK` → `BAND` → `TELEGRAM` → `APP` → `WEARER`  
During an alert, the LCD backlight flashes and pages automatically rotate alert details. Hold `BOOT` for 2 s to acknowledge.

---

## 9. Phone PWA & Build Pipeline

- **Offline Hotspot Mode**: Connect to `SmartSafety-XXXX` → open `http://192.168.4.1`. Full control, scaled coordinate grid map, Places, Events, and CSV/JSON export.
- **Shared Wi-Fi Mode**: Configure a phone hotspot or MiFi in Settings; visit the IP shown on the LCD `APP` page to unlock live OpenStreetMap tiles and street address lookup.
- **Standalone Browser Demo**: Open [`preview/smart-safety-app.html`](preview/smart-safety-app.html) directly in any browser to test the full PWA UI with sample data — no hardware needed.

### Rebuilding Embedded Web Assets
After editing any file inside [`pwa/`](pwa/), regenerate the gzipped C header and standalone preview:
```bash
python tools/embed_web.py
python tools/build_preview.py
```
Then reflash `firmware/Secondary_Unit_WROOM32/Secondary_Unit_WROOM32.ino`.

---

## 10. Power Supply & Brownout Troubleshooting

The Secondary Unit records every reset reason (`BROWNOUT`, `POWER ON`, `CRASH / WATCHDOG`) on the LCD (`LAST RESTART:`), in `SYSTEM_START` logs, and in the PWA Devices view.

If the Secondary Unit resets during SMS transmission (`BROWNOUT`):
1. Run A9 `VCC` and `GND` via **dedicated thick, short wires directly from the XL4015 output terminals** (not shared perfboard tracks).
2. Solder **1000 µF + 100 nF** capacitors directly across A9 `VCC`/`GND` (adding a second 1000–2200 µF further stabilizes 2 A bursts).
3. Feed ESP32 `VIN` through a **Schottky diode (1N5819 or SS14)** with a **470–1000 µF** buffer capacitor from `VIN` to `GND` so GSM bursts cannot drain the ESP32 rail.
4. Verify XL4015 holds `5.0–5.1 V` under transmit load and that the 2S BMS is rated for at least `3 A`.

---

## 11. Repository Structure

```text
smart-safety-device/
├── README.md                        # Project documentation (this file)
├── CHANGELOG.md                     # Complete chronological evolution (Stage 1 → v1.2.0)
├── LICENSE                          # MIT License
├── .gitignore                       # Build artifacts, KiCad backups, and secrets hygiene
│
├── firmware/                        # Latest production firmware (v1.2.0)
│   ├── Band_S3/                     # ESP32-S3 Super Mini wearable firmware
│   ├── Secondary_Unit_WROOM32/      # ESP32-WROOM-32 secondary unit firmware
│   └── README.md                    # Detailed flashing & configuration guide
│
├── pwa/                             # Progressive Web App source (HTML/CSS/JS/Leaflet/icons/fonts)
├── preview/                         # Single-file interactive PWA demo + OLED screen previews
├── places/                          # University of Ibadan geofence starter CSV datasets
├── tools/                           # Python scripts (embed_web.py, build_preview.py, boot logo tools)
│
├── cloud/                           # Cloud backends
│   ├── telegram/                    # Telegram Bot API setup guide (v1.2.0)
│   └── apps-script-legacy/          # Google Sheets Apps Script backend (v1.0.0 – v1.1.2)
│
├── hardware/                        # Verified KiCad Rev A schematic, PCB project, Proteus-style PDF/SVG, Cirkit wiring, BOM
├── stages/                          # Progressive hardware bring-up sketches (Stage 1 → Stage 5)
├── tests/                           # Automated host C++, Python, and JS unit tests
├── releases/                        # Complete archive of all 10 historical firmware releases
├── docs/                            # Academic thesis reports, Chapter 3 figures, defense slides, validation docs
└── media/                           # 44 hardware build & campus field-test photos, PWA screenshots, SMS captures
```

---

## 12. Version History & Verification

- Full version comparison and history: [`CHANGELOG.md`](CHANGELOG.md) & [`releases/README.md`](releases/README.md)
- Automated host tests (buzzer, protocol, communications, geofence, transport): [`tests/README.md`](tests/README.md)

### Verified Tests in v1.2.0
| Test Suite | Result |
|---|---|
| **ESP32-S3 & ESP32-WROOM-32 Builds (Core 3.3.x)** | Clean compile, zero warnings — Wearable `979 KB` (74%), Secondary Unit `1.60 MB` (75% of 2 MB app partition), RAM 20% |
| **Telegram API & Settings Integration** | Token stored write-only, `Find chat ID` discovery, Add/Save/Test message, LCD/PWA status rows verified |
| **Places Parser & Geofence Engine (`Places.h`)** | **19/19 passed** — coordinate parsing, `(0,0)` rejection, smallest-zone lookup, hysteresis anti-flapping, accuracy widening |
| **PWA End-to-End Mock Verification** | Registration, Places CRUD, CSV import, SMS switches, 250-event paginated sync across 3 power-ups, zero JS errors |
| **Event Clock Recovery** | **6/6 passed** — per-boot uptime timestamp recovery and chronological ordering without cross-boot contamination |
| **Boot Logos & OLED Render Verification** | Byte-for-byte `Logo.h` reproduction and U8g2 desktop rendering of all boot, watch, Buddy, and alert screens |

---

## 13. Known Limitations & Deployment Checklist

### Known Limitations
- **Prototype notice**: This system is an academic engineering prototype, not a certified emergency dispatch service.
- **2G GSM**: The Ai-Thinker A9 operates on 2G networks only; cell-tower positioning requires an active data bundle and correct APN and is always approximate.
- **Wearable "Off" mode**: Uses ESP32-S3 deep sleep (peripherals on 3.3 V draw a few mA); add a physical battery slide switch for true zero-current storage.
- **Telegram requires Wi-Fi internet**: GSM SMS requires no internet and remains the primary offline alert channel.

### Pre-Deployment Checklist
- [ ] Verify 2S BMS, power switch, XL4015 tuned to `5.0 V`, `1000 µF` capacitor at A9 `VCC`, and common ground
- [ ] Verify A9 wiring: `UTX → GPIO 18`, `URX ← GPIO 19` via the 10k / 20k voltage divider
- [ ] Flash Secondary Unit with `v1.2.0` (`No OTA 2MB APP/2MB SPIFFS`) and Wearable with `v1.2.0`
- [ ] Confirm institutional boot screens appear on both OLED and 16x2 LCD
- [ ] Acquire outdoor GPS fix and verify map alignment
- [ ] Join `SmartSafety-XXXX`, register wearer name, and **change the default hotspot password**
- [ ] Add emergency contacts in international format (`+234...`) and send a **Test SMS** to each
- [ ] Configure saved **Places** and **Safe Zones** (or import `places/ui_ibadan_places.csv`)
- [ ] Configure Wi-Fi + **Telegram Bot** (`Find chat ID` → `Save` → `Send test message`)
- [ ] Trigger a full end-to-end test alert, verify SMS + Telegram delivery, then mark as false alarm to keep insights clean
