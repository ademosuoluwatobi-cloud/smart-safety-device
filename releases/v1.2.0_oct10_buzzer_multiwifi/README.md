# Smart Safety Device, firmware 1.2.0

## New in 1.2.0

- **Buzzer on the hub** (GPIO 25). Three modes chosen in the app: Discreet beeps (default),
  Loud siren until acknowledged, or Silent. Short press on the hub button silences a siren.
- **Internet anywhere**: the hub now tries up to 3 saved Wi-Fi networks in turn. Save your
  phone's hotspot as one of them and the hub uploads to Google Sheets wherever your phone has data.
- **Mobile data test** (`../Stage5_Internet/A9_MobileData_Test`): checks whether the A9 can carry
  HTTPS for the ESP32 over GPRS, so uploads work with no Wi-Fi at all. Run it before we integrate it.
- Settings upgrade safely: the new settings live in a separate NVS block, so contacts and keys
  saved by 1.1.1 are kept. Only the hub needs reflashing for 1.2.0 (protocol unchanged, still v4).

**Start with `START_HERE.md` for this integration revision and `VALIDATION.md` for what was actually tested. Flash BOTH boards: protocol v4 is incompatible with the original v3.**

Two units that work together:

| Unit | Board | Parts | Job |
|---|---|---|---|
| **Band** (worn) | ESP32-S3 Super Mini | INMP441 mic, vibration sensor, panic button, 1.3" OLED | Detects danger, shows the watch, raises the alarm |
| **Hub** (carried) | ESP32-WROOM-32 | A9 GSM/GPRS, GPS (AT6558, sold as NEO-6M), I2C LCD | Sends SMS with location, logs every event, serves the app, uploads to Google Sheets |

The band and hub talk over ESP-NOW (no router needed). The phone app connects to the hub's
hotspot `SmartSafety-XXXX` (http://192.168.4.1) or reads the Google Sheet from anywhere.

**The A9 has no GPS.** Precise location comes only from the external GPS module. When there is
no GPS fix and optional cell lookup is enabled, the hub asks the A9 for a cell-tower position and every screen, SMS and log line
labels it as **approximate (cell tower)**. If neither exists, the SMS says "Location unavailable".
No coordinates are ever invented.

---

## Folder map

```
Band_S3/        wearable firmware (open Band_S3.ino)
Hub_WROOM32/    portable hub firmware (open Hub_WROOM32.ino), app embedded in WebAssets.h
PWA/            phone app source (also served by the hub)
AppsScript/     Google Sheets backend (Code.gs, appsscript.json)
preview/        single-file app preview with demo data
tools/          build scripts (fonts/icons, logo, embed app into hub, preview)
```

---

## 1. Wiring

### Band (ESP32-S3 Super Mini)

| Part | Pin | S3 GPIO | Power |
|---|---|---|---|
| INMP441 | SCK / WS / SD | 4 / 5 / 6 | VDD 3V3, GND, **L/R to GND** |
| Vibration sensor (3-pin) | DO | 8 | VCC 3V3, GND |
| Panic button | one leg | 7 | other leg to GND (internal pull-up) |
| 1.3" OLED (SH1106) | SDA / SCK | 9 / 10 | VDD 3V3, GND |
| Battery sense (optional) | divider midpoint | 2 | 100k from BAT+ to GPIO2, 100k from GPIO2 to GND |
| Status LED | on board | 48 | |

To enable battery reading: fit the divider, then change `#define BAT_ADC_PIN -1` to `2` in Band_S3.ino.
Until then the band shows no battery icon (it does not pretend to know).

If your OLED is an SSD1306 (0.96" style controller), change the U8g2 constructor in `WatchUI.h`
from `U8G2_SH1106_128X64_NONAME_F_HW_I2C` to `U8G2_SSD1306_128X64_NONAME_F_HW_I2C`.
Symptom of the wrong choice: a 2-pixel garbage stripe at the edge.

### Hub (ESP32-WROOM-32)

| Part | Pin | WROOM GPIO | Power |
|---|---|---|---|
| GPS | TX / RX | 16 / 17 | Use the supply voltage specified for your GPS breakout, GND; UART must be 3.3 V compatible |
| A9 | UTX to ESP | 26 | |
| A9 | URX from ESP | 27 via UART level conversion matched to the A9 board (bare A9 UART is 2.8 V logic) | |
| A9 | VCC | none | Dedicated supply rated for 2 A transmit bursts; 5 V ONLY at a breakout input explicitly rated 5 V, never bare A9 VBAT. Add suitable bulk capacitance and common GND |
| I2C LCD (PCF8574) | SDA / SCL | 21 / 22 | 5V LCD side, common GND; bidirectional I2C level shifter to ESP32 3.3V side. Do not connect 5V pull-ups directly to ESP32 GPIO |
| Button | on-board BOOT | 0 | short = next LCD page (during an alert: silence the siren), hold 2 s = acknowledge alert |
| Buzzer | S / I/O | 25 | see "Buzzer wiring" below |

Never power the A9 from an ESP32 pin or the ESP32's 3V3 regulator. It draws up to 2 A bursts when
transmitting, which is the most common cause of resets and SMS failures.

Optional A9 power control: an NPN transistor (base via 1k to a GPIO, collector to A9 PWR_KEY,
emitter to GND). Set `A9_PWR_PIN` in `Gsm.h` to that GPIO. Otherwise press the A9's own power
button once after power-up (the hub keeps probing for 30 tries).

---

### Buzzer wiring (hub)

| Your buzzer | Wire it | Set in `Hub_WROOM32/Buzzer.h` |
|---|---|---|
| 3-pin **active** buzzer module (beeps on its own with power) | S/I/O to GPIO 25, VCC 3V3 (or 5V if the module says so), GND | defaults (`BUZZER_PASSIVE 0`, `BUZZER_ACTIVE_LOW 0`) |
| Module marked "low level trigger" (PNP transistor on board) | same | `BUZZER_ACTIVE_LOW 1` |
| **Passive** buzzer module or bare piezo disc (needs a tone) | S to GPIO 25, GND | `BUZZER_PASSIVE 1` |
| Bare 5 V magnetic buzzer, louder | NPN (S8050 or 2N2222): 1k from GPIO 25 to base, emitter to GND, collector to buzzer minus, buzzer plus to 5V, diode across the buzzer | defaults |

How to tell active from passive: put it on 3V3 and GND. If it beeps by itself, it is active.
After flashing, use **Settings > Test buzzer** in the app: one beep then a short siren.
If it is silent at power-up but stays on constantly after the boot beep, switch `BUZZER_ACTIVE_LOW`.

| Sound | Meaning |
|---|---|
| 1 short chirp at start-up | hub started, log OK |
| 1 long low tone | fault: log storage error, or A9 / SIM not answering (at most every 10 min) |
| 3 quick high beeps | danger confirmed (Discreet mode) |
| Hi-lo siren | danger confirmed (Siren mode); stops on acknowledge, false alarm, hub button press, or the time limit |
| 2 short high beeps | SMS accepted by the network |
| 2 long low tones | SMS failed or uncertain |
| 1 long beep | alert acknowledged |
| falling 3 tones | alert marked as a false alarm |
| 3 low beeps | band out of range (can be turned off) |
| 2 rising notes | band back in range |

## 2. Arduino IDE setup

| | Band | Hub |
|---|---|---|
| Board | ESP32S3 Dev Module | ESP32 Dev Module |
| USB CDC On Boot | Enabled | n/a |
| USB Mode | Hardware CDC and JTAG | n/a |
| Flash | 4MB | 4MB |
| PSRAM | QSPI PSRAM | n/a |
| Partition Scheme | default | **No OTA (2MB APP/2MB SPIFFS)** |
| Libraries | U8g2 (oliver) | TinyGPSPlus (Mikal Hart) |

Build target: Arduino-ESP32 core **3.3.12**, with TinyGPSPlus and U8g2 installed.
This revision has passed the host tests in `tests/`; target compilation has NOT been run because the toolchain download was unavailable. See `VALIDATION.md`. The original build sizes do not validate this revision.

The MAC addresses are fixed in `Protocol.h` (same file in both folders):
band `90:DA:72:49:96:A0`, hub `F0:24:F9:09:70:E4`. If you swap boards, change both copies.

---

## 3. Using it

### Band button (one button, three gestures)

| Gesture | Result |
|---|---|
| Short press (under 0.7 s) | **PANIC** (path B) |
| Hold 0.7 s, release | Next watch face. The screen shows "RELEASE: NEXT FACE / KEEP HOLDING: SOS" with a bar |
| Keep holding to 3 s | **PANIC** (a frightened person who grips the button still raises the alarm) |

Double press was not added: it would delay every single press by about 400 ms while the band
waits to see if a second press follows, and in an emergency the first press must count at once.

### Danger logic (unchanged from Stage 4)

- **Path A**: voice (mic over threshold) and vibration within 5 s of each other.
- **Path B**: panic button.
- **Both**: A and B in the same event. The alert is upgraded, not duplicated.
- The band stays in DANGER, resending, until the hub confirms it (ACK). If the hub misses the
  start but sees `danger=1` later, it raises the alert anyway (fail-safe).

### Watch faces

Digital (big 12-hour time, AM/PM, day, date, nearest town), Analog, Guardian (protection status,
path A/B indicators, last alert), Navigator (GPS FIX / CELL AREA / LAST KNOWN / NO FIX with accuracy).
Time comes from the hub (GPS or internet time). Until the hub has set the clock the band shows "--:--".

### Hub LCD pages (BOOT button cycles)

HOME (status + time), LOCATION, NETWORK (GSM bars, operator), BAND (link, last seen),
CLOUD (synced / pending / offline), APP (hotspot name and address).
During an alert the LCD backlight blinks and rotates: trigger, SMS progress, place, time,
until someone acknowledges (hub button hold, or the app).

### SMS format

```
SOS Smart Safety: danger confirmed (panic button) 9:41AM 01/10. GPS est 6m maps.google.com/?q=9.05740,7.49508 near Abuja
SOS Smart Safety: danger confirmed (voice+vibration) 9:41AM 01/10. APPROX (cell tower) maps.google.com/?q=9.0612,7.4890 near Abuja
SOS Smart Safety: danger confirmed (panic button) 9:41AM 01/10. Location unavailable.
```

If a precise GPS fix appears within 10 minutes of an alert that went out with an approximate or
no location, a follow-up "update: better location" SMS is sent. If the owner marks a false alarm
after SMS went out, contacts get a short cancel notice (setting, on by default).
The SMS never says emergency services were contacted.

---

## 4. Google Sheets (cloud log)

1. Create a new Google Sheet. **Extensions > Apps Script**.
2. Replace `Code.gs` with `AppsScript/Code.gs`. Project Settings > tick "Show appsscript.json",
   replace it with `AppsScript/appsscript.json`.
3. Select `setup` in the function list, **Run**, accept permissions. The log prints two keys:
   `DEVICE_KEY` (for the hub) and `READ_KEY` (for the phone). They live in Script Properties,
   not in any code.
4. **Deploy > New deployment > Web app**. Execute as: Me. Who has access: Anyone. Copy the `/exec` URL.
5. In the app (connected to the hub) > Settings: enter the hub's Wi-Fi network, the web app URL
   and the DEVICE_KEY. Save.
6. To view from anywhere: open the app on HTTPS hosting (step 5 below), choose Cloud, paste the
   URL and the READ_KEY.

The sheet gets three tabs: **Events** (one row per event, alert rows are updated with status and
response time), **Location history**, **Device status**. Duplicate uploads are ignored by event ID.

Why the hub uploads and not the A9: the A9's AT firmware has no HTTPS, and Apps Script only
accepts HTTPS. So upload happens over Wi-Fi when available.

### Getting the hub online

| Option | Cost | Works where | Status |
|---|---|---|---|
| Home or office Wi-Fi (Wi-Fi 1 and 2) | none | at those places | ready |
| **Phone hotspot** (Wi-Fi 3) | phone data | anywhere the phone has signal | ready. Turn on the phone hotspot; the hub joins within about a minute. The LCD APP page then shows the hub's address on that hotspot, so the app still works from the same phone |
| A9 mobile data (PPP) | SIM data bundle | anywhere with 2G | **test first** with `Stage5_Internet/A9_MobileData_Test`. If it prints PASS, the hub can upload over GPRS with no Wi-Fi |
| 4G module with built-in TLS (A7670E / SIM7600 family) | new module | anywhere with 4G/2G | hardware upgrade; also future-proofs against 2G switch-off |

The hub never searches for Wi-Fi during an alert (scanning would move the radio off the band's channel). Events are always kept on the hub's
flash first and sent later; local logs retain a bounded history while offline; older records are rotated out when storage fills.

## 5. Phone app

- **On the hub hotspot**: join `SmartSafety-XXXX` (password from Settings, default
  `safety1234`, change it), open http://192.168.4.1 (or http://safety.local). Full control:
  acknowledge, false alarm, settings, test SMS, exports.
- **From anywhere (read-only)**: host the `PWA/` folder on any HTTPS site (GitHub Pages is free:
  new repo, upload the folder contents, Settings > Pages). Open it, choose Cloud. Installing to
  the home screen and notifications work only on HTTPS; browsers block them on the hotspot's plain HTTP.
- **Demo**: choose Demo on the welcome screen to explore with 14 days of sample data. Demo data
  is kept in memory only and never mixed with real data.

Features: status plate with clear CONFIRMED / ACKNOWLEDGED / CANCELLED state, event history grouped
by day with expandable details and sync state (Synced, Pending, Offline, Failed), location history
map, insights (alert counts by path, SMS time, response time, submission acceptance rate, link and network losses,
per-day and per-hour charts with table view), CSV / JSON export with date and type filters, a
printable report, device page, settings.

After changing anything in `PWA/`, run `python3 tools/embed_web.py` to rebuild
`Hub_WROOM32/WebAssets.h`, then reflash the hub.

---

## 6. End-to-end tests

Run the acceptance steps in `START_HERE.md`. The reproducible host regression suite and its limits are in `VALIDATION.md`. No assembled-device, phone layout, cloud deployment, range, or SMS delivery test is claimed for this revision.

---

## 7. Known limits and open items

- **SIM/SMS**: your standalone test established modem communication and network registration. You identified the earlier SMS error as a SIM issue. Verify an actual received test SMS with the working SIM before enabling emergency contacts.
- **SMS queue** is in RAM (12 jobs, 15-minute expiry); it does not survive hub power loss. Rebooting during an alert can lose pending jobs or cause the still-alerting band to trigger a new submission. Keep power stable and check the recipient before repeating a test.
- **SMS accepted** means the A9 returned `+CMGS` and final `OK`; it does not confirm delivery to the recipient. A missing final reply is `SMS_UNKNOWN`, with no automatic retry after submission.
- **Radio**: source-MAC checking and checksum detect basic mistakes; ESP-NOW encryption is not configured in this prototype.
- **Location accuracy** is an HDOP-derived estimate, not a measured error bound. The position belongs to the carried hub, not independently to the band.
- **Cell location** depends on Ai-Thinker's lookup server through the A9's GPRS. It needs a data
  bundle and the correct APN (default MTN: `web.gprs.mtnnigeria.net`). Accuracy is unknown
  (may be far from the device), so it is always marked approximate.
- **2G coverage**: the A9 is 2G only. Confirm that the chosen SIM and operator provide compatible 2G service where you use it.
- **Detection** uses sound level plus vibration, or the panic button. It is not an AI speech or danger classifier; calibrate the microphone in the expected environment.
- **Battery** is not measured until the divider is fitted.
- **Microphone**: the build assumes INMP441 (I2S). If your "HW 906CD" board is actually an analog
  mic module, set `MIC_IS_ANALOG 1` in Band_S3.ino and wire its output to GPIO 1.
- Notifications on the phone only show while the app is open on HTTPS. The SMS to contacts is
  the real alert path; the app never claims a notification was delivered.

---

## 8. Deployment checklist

- [ ] A9 on a dedicated, correctly rated board supply with 2 A burst capability and bulk capacitance; grounds joined; UART/I2C voltage conversion checked
- [ ] SIM: active with SMS service and PIN disabled; data required only for optional cell lookup
- [ ] Flash band (ESP32S3 Dev Module, CDC on) and hub (ESP32 Dev Module, No OTA partition)
- [ ] OLED type correct (SH1106 vs SSD1306), image clean
- [ ] Hub LCD shows boot rows, then HOME
- [ ] GPS fix outdoors (LOCATION page shows satellites and accuracy). First fix can take several minutes
- [ ] Join hotspot, open app, **change hotspot password**
- [ ] Settings: device name, up to 3 contacts in `+234...` format, APN, time zone
- [ ] **Test SMS** to each contact succeeds
- [ ] Optional: Wi-Fi + Google Sheets URL + DEVICE_KEY; raise a test alert and see the row appear
- [ ] Run every acceptance step in START_HERE.md
- [ ] Mark the test alerts as false alarms so insights stay clean
- [ ] Tell contacts what the SMS looks like and that it comes from this SIM number
