# Smart Safety Device, firmware 1.1.1

**DESIGN AND IMPLEMENTATION OF A SMART SAFETY DEVICE USING LOCATION INTELLIGENCE**
Department of Computer Science & Artificial Intelligence, Faculty of Computing, University of Ibadan.

Two units work together:

| Unit | Board | Parts | Job |
|---|---|---|---|
| **Wearable** (the band) | ESP32-S3 Super Mini | INMP441 mic, vibration sensor, one button, 1.3" OLED | Detects danger, shows the watch, raises the alarm, turns itself on and off |
| **Secondary unit** (carried) | ESP32-WROOM-32 | A9 GSM/GPRS, GPS (AT6558, sold as NEO-6M), I2C LCD, 2S battery | Sends SMS with location, logs every event, knows places and safe zones, serves the app, uploads to Google Sheets |

The two talk over ESP-NOW (no router needed). The phone app connects to the secondary unit's
hotspot `SmartSafety-XXXX` (http://192.168.4.1), to the unit's address on a shared Wi-Fi, or reads
the Google Sheet from anywhere.

**The A9 has no GPS.** Precise location comes only from the external GPS module. When there is
no GPS fix, the unit can ask the A9 for a cell-tower position, and every screen, SMS and log line
labels it as **approximate (cell tower)**. If neither exists, the SMS says so. No coordinates are invented.

What is new in 1.1.0 (the old name "hub" is now "secondary unit" everywhere):

- Boot screens: University of Ibadan crest (left) and Faculty of Computing seal (right), the
  university and department names, then the project title, on the wearable and on the LCD.
- Wearer registration in the app. The name shows in the app, on the band, on the LCD and in every SMS.
- Switches in the app for the WHERE / STATUS SMS replies and for call-to-locate.
- WHERE replies use the live fix, or the last known one. The last fix is kept through power-off.
- Places and safe zones (geofences): departments, faculties, halls, streets (Agbowo, Orogun, Ojoo,
  Bodija, Sango, Mokola...), named by you, used by the LCD, band, SMS, map and logs.
- Wearable: 6 faces with slide transitions, including **Buddy** (eyes that react to the microphone
  and vibration sensor) and **Profile**, plus a POWER page: the button now turns the band off and on.
- Secondary unit battery reading on GPIO34.

---

## Folder map

```
Band_S3/                   wearable firmware (open Band_S3.ino)
Secondary_Unit_WROOM32/    secondary unit firmware (open Secondary_Unit_WROOM32.ino), app embedded in WebAssets.h
PWA/                       phone app source (also served by the secondary unit)
AppsScript/                Google Sheets backend (Code.gs, appsscript.json)
preview/                   single-file app preview with demo data
tools/                     build scripts (fonts/icons, boot logos, embed app into the unit, preview)
```

The NVS settings namespace is still "ssd-hub", so a unit upgraded from 1.0.0 keeps its contacts,
Wi-Fi and keys.

---

## 1. Wiring

### Wearable (ESP32-S3 Super Mini)

| Part | Pin | S3 GPIO | Power |
|---|---|---|---|
| INMP441 | SCK (BCLK) / WS / SD | **5 / 12 / 6** | VDD 3V3, GND, **L/R to GND** |
| Vibration sensor (3-pin) | DO | 8 | VCC 3V3, GND |
| Button | one leg | 7 | other leg to GND (internal pull-up). GPIO7 can wake the chip, so it is also the power button |
| 1.3" OLED (SH1106) | SDA / SCK | 9 / 10 | VDD 3V3, GND |
| Status LED | on board | 48 | |

The band's battery is not measured (no divider). Its percentage is estimated from on-time, see "Wearable battery" below.

If your OLED is an SSD1306, change the U8g2 constructor in `WatchUI.h` from
`U8G2_SH1106_128X64_NONAME_F_HW_I2C` to `U8G2_SSD1306_128X64_NONAME_F_HW_I2C`.

### Secondary unit (ESP32-WROOM-32)

Power: 2S 18650 pack → **2S BMS** (a TP4056 cannot charge 2S) → switch → XL4015 (set 5.0 V, current
limit 4.5 A) → 5 V rail for the ESP32 (VIN), A9, GPS and LCD. 1000 µF at the A9 VCC, all grounds joined.

| Part | Pin | WROOM GPIO | Notes |
|---|---|---|---|
| GPS | GPS TX → RX2 / GPS RX ← TX2 | 16 / 17 | 5 V, GND, 9600 baud |
| A9 | UTX → ESP | **18** (direct) | 2.8 V output reads as HIGH on the ESP32 |
| A9 | URX ← ESP | **19 through a divider**: GPIO19 → 10k → A9 URX, A9 URX → 10k → 10k → GND | 3.3 V × 20k/30k = 2.2 V at the A9 input |
| I2C LCD (PCF8574) | SDA / SCL | 21 / 22 | 5 V, GND |
| Battery sense | divider midpoint | **34** | BAT+ (after the switch) → 10k → 10k → GPIO34 → 10k → GND, plus 100 nF from GPIO34 to GND |
| Button | on-board BOOT | 0 | short = next LCD page, hold 2 s = acknowledge alert |

Battery divider: use **10 kΩ** resistors (bands brown-black-orange), not 10 Ω (brown-black-black).
Three 10 Ω across the pack would pass about 280 mA and heat each resistor to about 0.8 W, which burns a
1/4 W resistor and drains the pack. Two 10k on top and one 10k at the bottom divides by 3, so a full 2S pack (8.4 V) gives
2.8 V at GPIO34, inside the ADC's range. It draws about 0.28 mA all the time. Three 220 Ω would give the
same ratio but waste about 12.7 mA (roughly 300 mAh a day); three 1k waste about 2.8 mA. With nothing
fitted the unit reports "not measured" (it reads under 1 V at the pin and does not guess).
The scale is 6.6 V = 0 %, 8.3 V = 100 % (a straight-line guide, not a fuel gauge). Below 15 % a
LOW_BATTERY event is logged once.

Do not use TX0/RX0 (GPIO 1/3) for the A9: they carry the USB upload and the Serial Monitor.
Never power the A9 from an ESP32 pin or the ESP32's 3V3 regulator: it draws up to 2 A bursts.

---

## 2. Arduino IDE setup

| | Wearable | Secondary unit |
|---|---|---|
| Board | ESP32S3 Dev Module | ESP32 Dev Module |
| USB CDC On Boot | Enabled | n/a |
| Flash | 4MB | 4MB |
| Partition Scheme | default | **No OTA (2MB APP/2MB SPIFFS)** (the sketch does not fit the default 1.2 MB) |
| Libraries | U8g2 (oliver) | TinyGPSPlus (Mikal Hart) |

Tested with Arduino-ESP32 core 3.3.x. Build sizes of this version: wearable 979 KB (74 %),
secondary unit 1.59 MB (75 % of the 2 MB app partition), RAM 20 %.

MAC addresses are fixed in `Protocol.h` (same file in both folders, protocol v4):
wearable `90:DA:72:49:96:A0`, secondary unit `90:15:06:70:52:B8`. If you swap a board, change both copies.
**Flash both units with this version**: protocol v4 is not compatible with 1.0.0.

---

## 3. Using it

### Boot screens

Wearable (OLED): the University of Ibadan crest slides in from the left and the Faculty of Computing
seal from the right, "UNIVERSITY OF IBADAN" appears between them, then "DEPT. OF COMPUTER SCIENCE",
"& ARTIFICIAL INTELLIGENCE", "FACULTY OF COMPUTING". The next slide is the project title and the
wearer's name, then the link check with the secondary unit.

Secondary unit (16x2 LCD): UNIVERSITY OF / IBADAN → DEPT. OF COMPUT. / SCIENCE & AI → the project title
in pairs of lines → SECONDARY UNIT / wearer's name. A 16x2 character LCD cannot draw pictures, so the
logos appear only on the wearable's OLED.

The logos were converted from the images you supplied with `tools/make_boot_logos.py` (32x40 crest,
34x34 seal). To change them, run it on new images and paste the output into `Band_S3/Logo.h`.

### Wearable button (one button)

| Gesture | Result |
|---|---|
| Short press (under 0.7 s) | **PANIC** (path B) |
| Hold 0.7 s, release | Next watch face (slides in). After the last face comes the POWER page |
| On the POWER page: hold about 1.9 s, release | **Band off** (deep sleep). The screen says "RELEASE: POWER OFF" when you may let go |
| Keep holding to 3 s (any page) | **PANIC** (a frightened grip still raises the alarm) |
| Band off: hold 1.5 s | **Band on**. A short touch does not wake it, so it cannot turn on in a pocket |

The band never turns off during an alert. "Off" is the ESP32-S3 deep sleep: the OLED, mic and vibration
sensor stay on 3V3 and still draw a few mA. For a true zero-current off, add a slide switch in the battery line.

### Wearable battery (estimated from on-time)

The band's cell lasts about 25 to 30 minutes, and the band has no battery-voltage input. So the
percentage is counted from on-time: 100 % at a cold power-up, down in a straight line to 0 % after
30 minutes switched on. From 25 minutes the number flashes and a **RECHARGE BATTERY** card shows for
4 s, then once a minute (never over an alert). The secondary unit logs one LOW_BATTERY event for the band.
The on-time itself is not shown anywhere.

- Switching the band on with the battery switch, or plugging in USB, counts as **freshly charged** (100 %).
  So after charging, switch it off and on once.
- Turning it off and on with the button keeps the count, and so does a crash or brown-out restart
  (the count is saved every minute).
- To change the life (a bigger cell), edit `BAT_LIFE_S` and `BAT_WARN_S` at the top of `Band_S3.ino`.

### Watch faces

Digital (time, seconds bar, date, place), **Buddy**, Analog, Guardian (protection status, path A/B),
Navigator (GPS FIX / CELL AREA / LAST KNOWN with age, place), **Profile** (wearer, unit
battery, safe zone). Changing face slides the new one in (ease-out, about 0.3 s).

Buddy shows two eyes that react to the same signals the danger logic uses:

| Signal | Mood (text under the eyes) |
|---|---|
| Nothing for a while | ALL CALM: slow blinks, glances |
| Sound above the background | LISTENING: eyes widen and lean toward the sound |
| Vibration pulse | FELT A KNOCK: startled, wide eyes |
| One danger signal, waiting for the other | CHECKING...: narrowed, searching |
| After an alert (cooldown) | STAY SAFE |
| Link to the secondary unit just came back | LINKED: happy arches |
| Secondary unit out of range | FINDING UNIT: looking around |
| 2 minutes with no sound or vibration | ALL QUIET: sleepy lids, "z Z" |

During danger, every face is replaced by the alert screen.

### Secondary unit LCD pages (BOOT button cycles)

HOME (status + time), LOCATION (place name or coordinates), NETWORK, BAND, CLOUD, APP, and **WEARER**
(name, unit battery, safe zone). When a safe zone is entered or left, row 2 shows "IN COMP. SCI." or
"LEFT COMP. SCI." for 6 s. During an alert the backlight blinks and the pages rotate alert details.

### SMS format

```
SOS Adaeze Okafor: danger confirmed (panic button) 9:41AM 01/10. GPS acc 6m maps.google.com/?q=7.44430,3.89960 near Department of Computer Science
```

The name is the registered wearer (or the device name if nobody is registered). If a precise GPS fix
appears within 10 minutes of an alert that went out without one, a follow-up SMS is sent. The SMS
never says emergency services were contacted.

### Requests from saved contacts (switch on or off in Settings)

| A saved contact... | The secondary unit replies with |
|---|---|
| texts `WHERE` (or `LOC`, `LOCATION`) | the live GPS position, or "Last known GPS 12min ago ..." when there is no fix, with the place name |
| texts `STATUS` | band link, GPS, signal, alert state |
| calls the SIM | the call is rejected (no charge to the caller) and the WHERE reply is sent by SMS |

After a power-off the last GPS fix is still known (saved on flash every 5 minutes while moving and at
every alert). Until the clock is set again its age is unknown, so the reply says "Last known GPS (before restart)".
Each switch is in the app: **Settings > Alert contacts**. With a switch off, the unit ignores those texts
or lets those calls ring out, and spends no airtime. Other numbers never get a reply. At most one reply
per contact per minute. Every request is logged as LOCATION_REQUESTED.

---

## 4. Places and safe zones (location intelligence)

Open the app's **Map** page, card **Places and safe zones**. Up to 40 places are saved on the
secondary unit's flash.

Add a place in either way:

1. **Stand there** with the secondary unit (GPS fix needed) and tap **Use position now**. With internet,
   the app suggests a name from OpenStreetMap; check it.
2. **Paste coordinates**: in Google Maps, press and hold the spot, tap the coordinates at the top to copy,
   paste into the app. A Google Maps link also works.

Then give a name ("Department of Computer Science"), a short name for the LCD and band (made for you,
13 characters, e.g. "COMP. SCI."), a radius (25 m for a building, 1 km for a neighbourhood such as Agbowo
or Bodija), and tick **Safe zone** if entering and leaving it should be logged.

For many places at once: **Starter list (CSV)** downloads a sheet with the UI faculties, the library,
the main gate, UCH and Agbowo, Orogun, Ojoo, Bodija, Sango, Mokola, with empty coordinates. Fill the
coordinates from Google Maps, then **Import list**. Rows without coordinates are skipped. The app does
not ship coordinates for these places; they come from you, so nothing is guessed.

How the names are used, everywhere (LCD, band, SMS, app, Google Sheets):
saved place that contains the position (smallest one wins) → built-in University of Ibadan / UCH →
nearest town → coordinates. With internet, the app also shows the street address and suburb from OpenStreetMap.

Safe zones (geofences) are checked by the secondary unit on every fresh GPS fix:
- "Inside" when within the radius minus 10 m; "outside" when beyond the radius plus 15 m (or plus the fix
  accuracy if larger). This stops GPS jitter at the edge from producing a stream of events.
- Entering or leaving is logged (ZONE_ENTER / ZONE_EXIT), shown in the app, on the LCD (6 s) and on
  the band (Profile face). **No SMS** is sent for zone changes.
- Starting up outside a zone is not counted as leaving it.

---

## 5. Google Sheets (cloud log)

1. Create a Google Sheet. **Extensions > Apps Script**.
2. Replace `Code.gs` with `AppsScript/Code.gs`. Project Settings > tick "Show appsscript.json",
   replace it with `AppsScript/appsscript.json`.
3. Select `setup`, **Run**, accept permissions. The log prints `DEVICE_KEY` (for the secondary unit)
   and `READ_KEY` (for the phone). They live in Script Properties, not in any code.
   If you used 1.0.0, run `setup` again: it adds the columns Wearer, Unit battery (%) and Safe zone.
4. **Deploy > New deployment > Web app**. Execute as: Me. Who has access: Anyone. Copy the `/exec` URL.
5. In the app (connected to the secondary unit) > Settings: Wi-Fi network, web app URL, DEVICE_KEY. Save.
6. To view from anywhere: open the app on HTTPS hosting, choose Cloud, paste the URL and READ_KEY.

The Apps Script only accepts HTTPS and the A9's AT firmware has no HTTPS, so uploads go over Wi-Fi.

### Opening the app on the hotspot and on the MiFi

The records live in one place: the secondary unit's flash. Both addresses (http://192.168.4.1 on the
unit's hotspot, and its address on the MiFi) read that same flash, so both show the same history.
The browser also keeps a copy on the phone, but it keeps a **separate copy per address** (a browser rule,
the same for every website). That is why one address could look behind the other. In 1.1.1:

- On any address, the app downloads every event the unit still holds (80 at a time) and the Events page
  says "all N events on the unit are on this phone", or "loading x of y". **Reload all** fetches everything again.
- Events logged before the unit's clock was set (after each power-up, until GPS, internet or the phone
  sets it) used to be hidden by the date filter. They now get their time worked out from the unit's uptime
  when any event of the same power-up has a real time, and otherwise show as "time not set", in order.
- No more 400-events-per-day limit; older events load with "Show older events".
- A record half-written during a power cut used to make the whole answer unreadable, so the app showed
  **no events at all**. The unit now skips such a line (counted as `badLines` in /api/state), and the
  app says "Could not read the history from the unit" instead of "No events" if an answer is cut off.
- With Google Sheets set up, the MiFi gives the unit internet and every event also goes to the Sheet,
  which anyone with the read key can open from anywhere.

### Where the records are kept, and how they sync

| Copy | Where | What |
|---|---|---|
| 1. Secondary unit | Its flash (LittleFS), survives power-off | Every event and location point, numbered in order. About 600 KB per log before the oldest is rotated out |
| 2. Each phone that opened the app | Browser storage (IndexedDB) | A copy of the events, route and places, so history and export work when the unit is out of reach |
| 3. Google Sheets (optional) | Your own Sheet | Events, location history and status |

When the unit is turned on and finds Wi-Fi with internet, it uploads everything not yet uploaded,
oldest first, and the Sheet ignores anything it already has (by event ID). The app on a phone fetches
only the records it is missing. So past records stay visible after power-off, offline periods and
phone changes. This is already a small database: numbered append-only logs on the unit, an indexed
store on the phone, and the Sheet as the online copy. A SQL server is not needed for one device; if the
project later needs one, the Sheet's rows map directly to a table.

---

## 6. Phone app

- **On the secondary unit's hotspot**: join `SmartSafety-XXXX`, open http://192.168.4.1. Full control.
- **On a shared Wi-Fi** (phone hotspot with data): set it in Settings > Wi-Fi; the LCD APP page shows the
  unit's address. Street maps and addresses load there.
- **From anywhere (read-only)**: host `PWA/` on any HTTPS site and choose Cloud.

First run on the unit's network: the app asks for the **wearer's full name** (and optionally the first
contact). It is stored on the secondary unit, sent to the band, and shown in the app header, the status
card, the Devices page, reports and every SMS. Change it any time in Settings > Device.

After changing anything in `PWA/`, run `python3 tools/embed_web.py`, then reflash the secondary unit.

The Map page draws the route, the live position, alerts, saved places (dashed circles) and safe zones
(green circles). Without internet on the phone the map is a scaled grid with the same overlays.

---

## 7. Restarts (secondary unit)

The unit now records why it restarted. After an unexpected restart, the LCD shows **LAST RESTART:** and the
cause for 4 s; the cause is also in the SYSTEM_START event ("after BROWNOUT") and on the app's Devices page
with a running count.

| Cause | Meaning | What to do |
|---|---|---|
| BROWNOUT | The ESP32's 3.3 V dipped. Almost always the A9 transmitting (up to 2 A bursts) on the same 5 V rail | Fix the power wiring below |
| POWER ON | Switched on, the **EN** button pressed (on this board EN reports as power-on), or the 5 V fell away completely | If it happens when you press the button, check you are pressing **BOOT (IO0)**, not EN/RST |
| CRASH or WATCHDOG | Software fault | Copy the Serial Monitor text from "Guru Meditation" to the end of "Backtrace" and send it |

Restarts when an SMS is sent (BROWNOUT):

1. Measure first: multimeter on the ESP32 VIN and GND (MIN/MAX mode if it has one), send a Test SMS.
   Below about 4.4 V the ESP32's regulator can no longer hold 3.3 V.
2. Run the A9's VCC and GND as their **own pair of thick, short wires straight from the XL4015 output
   terminals**, not through the perfboard rail shared with the ESP32 and GPS.
3. Put the 1000 µF (and a 100 nF) **at the A9's VCC pins**. A second 1000 to 2200 µF there helps.
4. Feed the ESP32 through a **Schottky diode** (1N5819 or SS14): 5 V rail → diode anode, diode cathode →
   ESP32 VIN, with 470 to 1000 µF from VIN to GND. The diode stops the A9 from draining the ESP32's
   capacitor during a burst. VIN becomes about 4.7 V, which is enough.
5. Check the XL4015 output is 5.0 to 5.1 V **while the A9 sends**, the 2S BMS is rated for at least 3 A,
   and the pack is charged.

Firmware help (already in 1.1.1): the Google Sheets upload pauses while an SMS is queued or sending, and
the ESP32's Wi-Fi transmit power is 15 dBm instead of 19.5 dBm. This lowers the current peaks; it does
not replace the wiring fix.

---

## 8. Tests done in this build

| Test | Result |
|---|---|
| Both firmwares compile (core 3.3.x), no warnings | Wearable 979 KB, secondary unit 1.59 MB |
| Places parser and geofence, host test on the real `Places.h` | 19/19: parsing, 0,0 rejected, name lookup, enter, exit, edge jitter (no flapping), accuracy widening, no fix = no change |
| App against a mock of the unit API (phone and desktop) | Registration, header name, add place by position, by pasted link, CSV import (skips rows without coordinates), zone shown on Status, SMS switches saved, no script errors |
| Boot logos tool | Reproduces `Logo.h` byte for byte from the supplied images |
| Wearable screens | Rendered on the PC with the real U8g2 drawing code (boot, faces, Buddy moods, power, battery %, recharge card) |
| Event times (1.1.1) | 6/6: times recovered per power-up, live run from uptime, unknown times kept in order, an older run never dated from the live uptime |
| App with 250 events over 3 power-ups and a missing number | All 249 shown, 60 under "time not set", completeness note correct, restart cause on Devices, no script errors |

On hardware, still to do: boot screens on both units, power off/on with the button, WHERE and call
replies with each switch on and off, a walk into and out of a safe zone, battery reading after fitting
the divider, and Sheet upload after a period offline.

---

## 9. Known limits

- **Cell location** needs a data bundle and the correct APN; accuracy is unknown, so it is always marked approximate.
- **2G**: the A9 is 2G only.
- **Places** need coordinates from you (on site or from Google Maps). Street and suburb names without saved places need internet on the phone.
- **Band "off"** is deep sleep, not zero current.
- Phone notifications only work when the app is opened over HTTPS. The SMS to contacts is the real alert path.

---

## 10. Deployment checklist

- [ ] 2S BMS, switch, XL4015 at 5.0 V, 1000 µF at the A9, grounds joined
- [ ] A9: UTX → GPIO18, URX ← GPIO19 through the 10k / 20k divider
- [ ] Battery sense: three 10k and 100 nF to GPIO34
- [ ] Flash both units with 1.1.0 (secondary unit with the No OTA partition)
- [ ] Boot screens show on the OLED and the LCD
- [ ] GPS fix outdoors
- [ ] Join hotspot, open app, register the wearer, **change the hotspot password**
- [ ] Contacts in `+234...` format, SMS switches as wanted, **Test SMS** to each
- [ ] Add the places the wearer uses; mark the safe zones
- [ ] Optional: Wi-Fi + Google Sheets; raise a test alert and see the row
- [ ] Mark test alerts as false alarms so the insights stay clean
