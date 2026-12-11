# Smart Safety Device, firmware 1.0.0

Two units that work together:

| Unit | Board | Parts | Job |
|---|---|---|---|
| **Band** (worn) | ESP32-S3 Super Mini | INMP441 mic, vibration sensor, panic button, 1.3" OLED | Detects danger, shows the watch, raises the alarm |
| **Hub** (carried) | ESP32-WROOM-32 | A9 GSM/GPRS, GPS (AT6558, sold as NEO-6M), I2C LCD | Sends SMS with location, logs every event, serves the app, uploads to Google Sheets |

The band and hub talk over ESP-NOW (no router needed). The phone app connects to the hub's
hotspot `SmartSafety-XXXX` (http://192.168.4.1) or reads the Google Sheet from anywhere.

**The A9 has no GPS.** Precise location comes only from the external GPS module. When there is
no GPS fix, the hub asks the A9 for a cell-tower position and every screen, SMS and log line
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
| GPS | TX / RX | 16 / 17 | 5V (or 3V3 if the board allows), GND |
| A9 | UTX to ESP | **18** (direct) | The A9's 2.8 V output reads as HIGH on the ESP32 |
| A9 | URX from ESP | **19 through a divider**: GPIO19 → 10k → A9 URX, and A9 URX → 10k → 10k → GND | 3.3 V × 20k/30k = 2.2 V at the A9 input (2.8 V logic). Uses three 10k resistors |
| A9 | VCC | none | 5 V rail from the XL4015, 1000 µF capacitor at the A9 VCC, **common GND with the ESP32** |

Do not use TX0/RX0 (GPIO 1/3) for the A9: they carry the USB upload and the Serial Monitor. The hub
tries the A9 at 115200 baud, then 9600, and remembers the speed that answered.
| I2C LCD (PCF8574) | SDA / SCL | 21 / 22 | 5V, GND (backpack pull-ups go to 5 V; the ESP32 pins tolerate this in practice, a level shifter is the clean fix) |
| Button | on-board BOOT | 0 | short = next LCD page, hold 2 s = acknowledge alert |

Never power the A9 from an ESP32 pin or the ESP32's 3V3 regulator. It draws up to 2 A bursts when
transmitting, which is the most common cause of resets and SMS failures.

Optional A9 power control: an NPN transistor (base via 1k to a GPIO, collector to A9 PWR_KEY,
emitter to GND). Set `A9_PWR_PIN` in `Gsm.h` to that GPIO. Otherwise press the A9's own power
button once after power-up (the hub keeps probing for 30 tries).

---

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

Tested with Arduino-ESP32 core **3.3.12**. Both sketches compile with zero warnings:
band 961 KB (73%), hub 1.50 MB (71%), hub RAM 18%.

The MAC addresses are fixed in `Protocol.h` (same file in both folders):
band `90:DA:72:49:96:A0`, hub `90:15:06:70:52:B8`. If you swap boards, change both copies.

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

Home row icons, left to right: antenna = mobile network (signal bars, `-` = A9 not answering / not fitted,
X = fault), pin = location (tick = GPS fix), watch = band link, Wi-Fi = internet Wi-Fi (tick = connected,
`.` = connecting, `-` = not set). Google Sheets status is on the CLOUD page.


HOME (status + time), LOCATION, NETWORK (GSM bars, operator), BAND (link, last seen),
CLOUD (synced / pending / offline), APP (hotspot name and address).
During an alert the LCD backlight blinks and rotates: trigger, SMS progress, place, time,
until someone acknowledges (hub button hold, or the app).

### SMS format

```
SOS Smart Safety: danger confirmed (panic button) 9:41AM 01/10. GPS acc 6m maps.google.com/?q=9.05740,7.49508 near Abuja
SOS Smart Safety: danger confirmed (voice+vibration) 9:41AM 01/10. APPROX (cell tower) maps.google.com/?q=9.0612,7.4890 near Abuja
SOS Smart Safety: danger confirmed (panic button) 9:41AM 01/10. Location unavailable.
```

If a precise GPS fix appears within 10 minutes of an alert that went out with an approximate or
no location, a follow-up "update: better location" SMS is sent. If the owner marks a false alarm
after SMS went out, contacts get a short cancel notice (setting, on by default).
The SMS never says emergency services were contacted.

### Requests from saved contacts (SMS and calls)

| A saved contact... | The hub replies with |
|---|---|
| texts `WHERE` (or `LOC`, `LOCATION`) | `Smart Safety Dev location: GPS acc 5m maps.google.com/?q=7.44167,3.90000 near University of Ibadan` |
| texts `STATUS` | `Smart Safety Dev status 4:15 PM: band linked; GPS fix 8 sats; signal 17/31; alert none.` |
| calls the hub's SIM | The call is rejected (the caller is not charged) and the WHERE reply is sent by SMS |

Numbers are matched on their last 10 digits, so `+2347089236189` and `07089236189` are the same contact.
Texts from other numbers and other words get no reply. At most one reply per contact per minute.
Each reply is one SMS from the hub's airtime. Every request is logged as LOCATION_REQUESTED.

**Delivery reports.** Each SMS asks the network for a delivery report. The app shows "delivered"
only when a report with status 0 arrives (SMS_DELIVERED in the log). A permanent failure report is
logged as SMS_FAILED. Without a report the SMS stays "sent" (accepted by the network).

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
accepts HTTPS. So upload happens over Wi-Fi when available. Events are always kept on the hub's
flash first and sent later; nothing is lost while offline.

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
map, insights (alert counts by path, SMS time, response time, delivery rate, link and network losses,
per-day and per-hour charts with table view), CSV / JSON export with date and type filters, a
printable report, device page, settings.

After changing anything in `PWA/`, run `python3 tools/embed_web.py` to rebuild
`Hub_WROOM32/WebAssets.h`, then reflash the hub.

### Location: what the app shows

The Map page uses **Leaflet 1.9.4** (BSD 2-Clause), stored in the hub's firmware (`PWA/vendor/`), so the map
itself always loads, even with no internet. Drag, pinch and mouse-wheel zoom work as in any web map.

**GPS reading rule (fixed in this version).** In TinyGPSPlus, reading `gps.location.lat()` or `lng()` clears
the "updated" flag. The hub therefore asks `gps.location.isUpdated()` first and reads the position once per
loop. The earlier code read `lat()` first, so the real fix was never stored and the route logger saved
0,0 points (the Gulf of Guinea). On the first start of this version the hub deletes those 0,0 points from
its flash, and the app deletes them from the phone. A point is now saved only from a stored GPS fix.

**GPS check (Devices page).** Shows, every 2 s: whether data arrives, good and corrupted sentences, fix
quality, satellites, HDOP, the position the module reports (with a Google Maps link), whether the hub uses
it and why not, and the raw `$GxRMC` / `$GxGGA` / `$GxGSA` sentences. The same line prints on the Serial
Monitor every 10 s.

The Map page shows the **position now**, live from the hub every second, on top of the recorded route:

| What you see | Meaning |
|---|---|
| Blue dot with a pulse and a pale circle | Current GPS fix. The circle is the estimated accuracy (HDOP x 4 m). |
| Orange dot | No GPS fix right now (indoors, antenna covered). This is where the last fix was, with its age. |
| Dashed orange ring | Cell-tower estimate from the A9 (only when cell location is on and GPS has no fix). General area only. |

The **Position now** card gives the place name, the street address (when the phone has internet),
the exact coordinates in decimal and degrees-minutes-seconds, a Copy button, and links to Google Maps
and OpenStreetMap. Named places checked first (both in the app and on the hub, for the LCD, the band
and the SMS): University of Ibadan (within 1.8 km of 7.44167 N, 3.90000 E) and UCH Ibadan (within
0.5 km of 7.402053 N, 3.902249 E), coordinates from each place's Wikipedia page. Beyond these, the
nearest of the 48 towns within 35 km is used. Outside every listed town the app shows the coordinates.

A route point is saved every 15 m of movement (at most every 5 s) and every `trackIntervalS`
while standing still, so a walk across a campus follows the paths taken.

**GPS needs open sky.** Inside buildings the fix is usually lost; the app then says so and shows the
last fix with its age. It never moves the dot to a position that was not measured.

### Street map and street address need internet on the phone

Map images (OpenStreetMap) and the street address (OpenStreetMap Nominatim) come from the internet.
The hub's own hotspot has no internet, so on `SmartSafety-XXXX` the map shows a grid, the route and the
position to scale, plus a note. To see streets:

1. Turn on the **personal hotspot** of a phone that has mobile data.
2. In the app (on the hub hotspot), **Settings > Wi-Fi**: enter that hotspot's name and password, Save.
3. The hub joins it. The LCD home row shows a tick next to the Wi-Fi icon, and page **APP** alternates
   between the hotspot address and **APP ON WIFI: <IP>**.
4. On the phone that shares the hotspot (or any device joined to it), open **http://<that IP>**.
   The street map and addresses now load, the hub syncs the clock (NTP), and Google Sheets upload works.

The band follows the hub to the new Wi-Fi channel automatically (it scans channels 1 to 13).
The hub's own hotspot stays on, so http://192.168.4.1 keeps working too.

### Where the data is kept

| Copy | Where | What |
|---|---|---|
| 1. The hub | Its flash memory (LittleFS), survives power loss | Every event and every location point, about 600 KB per log before the oldest is rotated out |
| 2. Each phone that opens the app | The browser's storage (IndexedDB) | A copy of the events and route, so history and export work when the hub is out of reach |
| 3. Google Sheets (optional) | Your own Google Sheet, through `AppsScript/Code.gs` | Events, location history and device status, uploaded by the hub whenever it has Wi-Fi with internet |

There is no other server. "Cloud" in the app means only the optional Google Sheet in section 4.

---

## 6. End-to-end tests

"Here" = verified in software in this build. "On hardware" = you must do it with the real devices.

| # | Test | Here | On hardware |
|---|---|---|---|
| 1 | Both boards boot, logo and boot checks show | OLED render checked | Power both, watch boot screens |
| 2 | Band links to hub | Protocol and channel-follow logic | LCD BAND page shows "linked", watch shows ARMED |
| 3 | Short press = panic | 13 button scenarios on the real band code | Press once, alert within 1 s |
| 4 | Hold = next face, long hold = panic | Same | Hold 1 s release; hold 3 s |
| 5 | Voice + vibration = danger | Stage 4 + this build | Shout and tap the sensor within 5 s |
| 6 | Only one of the two = no alert | Same | Shout only; tap only |
| 7 | Upgrade to BOTH, no duplicate alert | Same | Shout+tap, then press |
| 8 | SMS with GPS link | SMS text builder checked | Outdoors with GPS fix, check the phone |
| 9 | SMS with cell location when no GPS | Labelled APPROX | Indoors, unplug GPS |
| 10 | No location: says so | Checked | Unplug GPS, no data plan |
| 11 | Hub acknowledges, band shows it | Logic | Watch shows SMS SENT, ACK |
| 12 | False alarm: cancel notice, sheet row shows CANCELLED | Apps Script mock: 10/10 | Mark in app |
| 13 | Events logged, survive reboot, sequence never repeats | Logic | Reboot hub, compare /api/events |
| 14 | Offline then Wi-Fi: pending events upload once | Apps Script dedupe mock | Turn router off, raise alert, turn on |
| 15 | App on phone: all pages, export, no layout break | 8 screenshots, phone and desktop, light and dark, no console errors | Open on your phone |
| 16 | Band out of range: hub logs disconnect, band shows NO HUB | Logic | Walk away about 50 m |

---

## 7. Known limits and open items

- **SMS "+CMS ERROR: 500"** seen in Stage 1 is not yet resolved on hardware. Check in order:
  airtime balance on the SIM, power supply (2 A, capacitor), `AT+CSCA?` returns a message-centre number
  (if empty, copy the centre number from a phone's SMS settings with the same SIM and set it with
  `AT+CSCA="<number>",145`), and that the SIM can send
  SMS from a phone. Use the app's **Test SMS** button; the result is logged.
- **Cell location** depends on Ai-Thinker's lookup server through the A9's GPRS. It needs a data
  bundle and the correct APN (default MTN: `web.gprs.mtnnigeria.net`). Accuracy is unknown
  (hundreds of metres to a few km), so it is always marked approximate.
- **2G coverage**: the A9 is 2G only. MTN Nigeria still runs 2G, but other countries are
  switching it off; check before travelling.
- **Battery** is not measured until the divider is fitted.
- **Microphone**: the build assumes INMP441 (I2S). If your "HW 906CD" board is actually an analog
  mic module, set `MIC_IS_ANALOG 1` in Band_S3.ino and wire its output to GPIO 1.
- Notifications on the phone only show while the app is open on HTTPS. The SMS to contacts is
  the real alert path; the app never claims a notification was delivered.

---

## 8. Deployment checklist

- [ ] A9 on the 5 V rail with 1000 µF capacitor, grounds joined, UTX to GPIO18, URX from GPIO19 through the 10k/20k divider
- [ ] SIM: active, airtime and data bundle, PIN disabled
- [ ] Flash band (ESP32S3 Dev Module, CDC on) and hub (ESP32 Dev Module, No OTA partition)
- [ ] OLED type correct (SH1106 vs SSD1306), image clean
- [ ] Hub LCD shows boot rows, then HOME
- [ ] GPS fix outdoors (LOCATION page shows satellites and accuracy). First fix can take several minutes
- [ ] Join hotspot, open app, **change hotspot password**
- [ ] Settings: device name, up to 3 contacts in `+234...` format, APN, time zone
- [ ] **Test SMS** to each contact succeeds
- [ ] Optional: Wi-Fi + Google Sheets URL + DEVICE_KEY; raise a test alert and see the row appear
- [ ] Run tests 3 to 12 above
- [ ] Mark the test alerts as false alarms so insights stay clean
- [ ] Tell contacts what the SMS looks like and that it comes from this SIM number
