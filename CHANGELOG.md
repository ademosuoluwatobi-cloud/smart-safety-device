# Changelog & Engineering Evolution

All notable development stages, hardware revisions, and firmware releases for the **Smart Safety Device Using Location Intelligence** are documented below in chronological order.

Every historical milestone is preserved in [`stages/`](stages/) and [`releases/`](releases/) while the latest production build lives at the repository root in [`firmware/`](firmware/), [`pwa/`](pwa/), [`places/`](places/), [`tools/`](tools/), and [`cloud/`](cloud/).

---

## Production Release Track (Latest at Root)

### v1.2.0 — Telegram Cloud & Clean Telemetry (2026-11-24) — *Current Production Release*
- **Telegram Bot integration replaces Google Sheets (`Telegram.h`, `Secrets.h`)**: When the Secondary Unit connects to Wi-Fi with internet, it automatically dispatches alerts (with map pins), improved GPS updates, acknowledgements, false-alarm cancellations, safe-zone entry/exit events, and unit boot diagnostics to up to **3 Telegram chats**.
- **Offline catch-up queue**: Events logged while offline are delivered oldest-first once Wi-Fi returns; sync cursors persist in NVS so nothing is duplicated across restarts.
- **In-app Telegram provisioning**: Added `Settings > Internet and Telegram` with `Find chat ID` discovery and `Send test message`. Tokens are stored on-device only and never echoed back to the UI or Serial Monitor.
- **Battery UI cleanup complete**: Removed remaining battery placeholders from the Secondary Unit LCD (`BAND` page now shows `ARMED`, `COOLDOWN`, or `ALERT ACTIVE`) and from `STATUS` SMS replies.
- **Protocol v4 compatibility**: Band packets did not change from v1.1.2; reflashing `Band_S3` is optional (only updates the displayed version string to `1.2.0`).

### v1.1.2 — Battery Display Removal & University of Ibadan Places (2026-11-18)
*Archived in [`releases/v1.1.2_battery_cleanup_places/`](releases/v1.1.2_battery_cleanup_places/)*
- Removed unreliable battery percentage displays from both the Wearable OLED, Secondary Unit LCD, and PWA (protocol retains byte `255` = "not measured").
- Alert SMS truncation improved to break cleanly on word boundaries before the 160-character GSM limit.
- Added curated University of Ibadan starter place lists in `places/ui_ibadan_places.csv` and `places/ui_ibadan_places_sources.csv`.

### v1.1.1 — Event Sync Reliability & Brownout Diagnostics (2026-11-11 / 2026-11-18)
*Archived in [`releases/v1.1.1_sync_and_brownout/`](releases/v1.1.1_sync_and_brownout/)*
- **Paginated history sync**: PWA downloads all retained LittleFS events (80 per batch) with completeness indicators and a `Reload all` control, fixing browser per-origin history discrepancies between hotspot (`192.168.4.1`) and shared Wi-Fi.
- **Power-up clock recovery**: Events recorded before GPS/NTP/phone clock sync now derive timestamps from uptime within the same boot cycle or display cleanly in sequence as `time not set`.
- **Corrupt-line resilience**: Half-written JSONL lines from sudden power loss are safely skipped (`badLines` counter in `/api/state`) instead of breaking event history loading.
- **Restart & brownout diagnostics**: Secondary Unit records and displays `LAST RESTART` cause (`BROWNOUT`, `POWER ON`, `CRASH/WATCHDOG`) on the LCD, in `SYSTEM_START` events, and on the PWA Devices page.
- **Peak current mitigation**: Wi-Fi TX power lowered to `15 dBm` and cloud uploads automatically pause while an SMS is queued or transmitting.

### v1.1.0 — Secondary Unit Redesign, Geofencing & Buddy Watch Face (2026-11-10)
*Archived in [`releases/v1.1.0_secondary_unit_geofence/`](releases/v1.1.0_secondary_unit_geofence/)*
- Renamed "Hub" to **Secondary Unit** (`Secondary_Unit_WROOM32`) across firmware, LCD, and PWA.
- **Institutional boot screens**: Animated University of Ibadan crest and Faculty of Computing seal on the Wearable OLED (`tools/make_boot_logos.py`), plus multi-slide institutional text on the 16x2 LCD.
- **Wearer registration**: Wearer's full name stored in NVS, synced to the Band, and shown on the OLED, LCD, PWA header, reports, and every outgoing SMS.
- **Places & Safe Zones (Location Intelligence)**: Up to 40 user-defined places and geofences saved in flash with hysteresis edge protection (`radius - 10 m` enter / `radius + 15 m` exit), CSV starter template, and OpenStreetMap reverse-geocoding when online.
- **Wearable UX upgrade**: 6 watch faces with smooth ease-out slide transitions — Digital, **Buddy** (animated eyes reacting to mic, vibration, link state, and quiet time), Analog, Guardian, Navigator, and **Profile** — plus a dedicated **POWER** deep-sleep control page.
- **Interactive SMS & Call controls**: App switches for `WHERE`/`STATUS` SMS replies and call-to-locate (auto-rejects call and replies with live or persistent last-known GPS fix).

### v1.0.0-A9 — Hardware Pin Reassignment & 2.2 V Divider (2026-11-05)
*Archived in [`releases/v1.0.0_a9_divider_pins/`](releases/v1.0.0_a9_divider_pins/)*
- Moved A9 GSM UART to **GPIO 18 (RX) / GPIO 19 (TX)** with a three-10kΩ resistor voltage divider (3.3 V → 2.2 V for A9 URX; see [`hardware/schematics/wiring-diagrams/A9_RX_Voltage_Divider_Perfboard.png`](hardware/schematics/wiring-diagrams/A9_RX_Voltage_Divider_Perfboard.png)).
- Added automatic A9 baud-rate probing (115200 → 9600 baud) with persistent baud memory.
- Updated ESP32-WROOM-32 MAC address to `90:15:06:70:52:B8` and INMP441 pins to GPIO `5 / 12 / 6`.

### v1.0.0-GPSfix — GPS Reliability & Leaflet Offline/Online Map (2026-10-31)
*Archived in [`releases/v1.0.0_gpsfix_leaflet/`](releases/v1.0.0_gpsfix_leaflet/)*
- Hardened NMEA parsing and GPS fix handling for AT6558 / NEO-6M receivers.
- Bundled `Leaflet.js` (`pwa/vendor/`) for rich route mapping with automatic fallback to a scaled coordinate grid when offline.

### v1.0.0-Location — Location Intelligence Refinements (2026-10-30)
*Archived in [`releases/v1.0.0_location_update/`](releases/v1.0.0_location_update/)*
- Enhanced nearest-city lookup, coordinate formatting, and MAC update for the assembled hardware units.

---

## Parallel Integration & Hardware Verification Branch (Oct 6 – Oct 10, 2026)

> **Note on version numbering:** During early October 2026, a parallel engineering integration track was developed alongside KiCad Schematic Rev A and reached its own `v1.2.0` tag before the November hardware redesign (`v1.1.0` → `v1.2.0` Telegram). Both branches are preserved cleanly in `releases/` and `tests/` so no work or host tests are lost.

### v1.2.0-Oct10 — Buzzer, Multi-WiFi Failover & Stage 5 GPRS Test (2026-10-10)
*Archived in [`releases/v1.2.0_oct10_buzzer_multiwifi/`](releases/v1.2.0_oct10_buzzer_multiwifi/), [`stages/Stage5_Internet_A9_GPRS/`](stages/Stage5_Internet_A9_GPRS/), and [`tests/buzzer-and-integration/`](tests/buzzer-and-integration/)*
- Added Hub buzzer controller (`Buzzer.h` on GPIO 25) with Discreet, Siren, and Silent modes.
- Added failover across up to 3 saved Wi-Fi networks for Google Sheets uploads.
- Added `Stage5_Internet/A9_MobileData_Test` sketch to evaluate A9 GPRS HTTPS capability.
- Added C++/Python host unit tests (`test_buzzer.cpp`, `run_tests.py`).
- Matches **Schematic Rev A** (`hardware/schematics/kicad-revA/` and `proteus-style-revA/`).

### v1.1.1-Integrated (Proto v4) — Integrated Revision & Commissioning Docs (2026-10-07)
*Archived in [`releases/v1.1.1_integrated_proto4/`](releases/v1.1.1_integrated_proto4/)*
- Upgraded ESP-NOW framing to Protocol v4, added `START_HERE.md` commissioning checklist and `VALIDATION.md`.

### v1.0.0-GPS-SMS Edition (Proto v3) — First GPS + A9 Integration & Host Tests (2026-10-06)
*Archived in [`releases/v1.0.0_gps_sms_edition/`](releases/v1.0.0_gps_sms_edition/) and [`tests/communications/`](tests/communications/)*
- First integration of NEO-6M GPS and Ai-Thinker A9 SMS onto the Stage 4 Receiver (`LocationSms.h`), accompanied by C++ and JS host communication unit tests.

### v1.0.0 — Initial Band + Hub Split Architecture (2026-10-01)
*Archived in [`releases/v1.0.0_initial_band_hub/`](releases/v1.0.0_initial_band_hub/)*
- Moved the 1.3" OLED onto the wearable `Band_S3` and added a 16x2 I2C LCD, LittleFS logging, PWA, and Google Apps Script (`Code.gs`) backend to `Hub_WROOM32`.

---

## Hardware Bring-Up Stages (Sep 30 – Oct 1, 2026)

*All preserved in [`stages/`](stages/)*
- **Stage 4 (`Stage4_DangerSystem_v0.4.0`)**: Dual-path danger detection state machine (Voice + Vibration within 5 s, or Panic Button), ESP-NOW ACK/CONFIG bidirectional link, 3 OLED watch faces, and initial PWA.
- **Stage 3 (`Stage3_ESPNOW_Link`)**: Direct ESP-NOW peer-to-peer link verification, burst delivery tests (20/20), RSSI range checks, and heartbeat loss detection.
- **Stage 2 (`Stage2_Board_Checks`)**: Standalone ESP32-WROOM-32 and ESP32-S3 Super Mini board verification and STA MAC address discovery.
- **Stage 1 (`Stage1_Hardware_Tests`)**: 12 standalone bench test sketches covering board checks, pin finder, NEO-6M GPS, A9 AT commands, I2C scanner, SH1106 OLED, INMP441 I2S microphone, analog mic, vibration sensor, and button input.
