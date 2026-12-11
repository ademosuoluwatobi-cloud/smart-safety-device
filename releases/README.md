# Historical Firmware Releases Archive

Every prior milestone from the development of the Smart Safety Device is preserved here in chronological order. For the **latest production build (`v1.2.0`)**, use [`../firmware/`](../firmware/), [`../pwa/`](../pwa/), and [`../tools/`](../tools/) at the repository root.

> To keep the repository clean and avoid duplication, shared hardware test kits (`Stage1`–`Stage5`) have been consolidated once in [`../stages/`](../stages/).

## Release Matrix

| Release Folder | Date | Branch / Track | Key Milestones & Changes |
|---|---|---|---|
| [`v1.0.0_initial_band_hub/`](v1.0.0_initial_band_hub/) | 2026-10-01 | Mainline | First Band (`Band_S3` + OLED) & Hub (`Hub_WROOM32` + 16x2 LCD + GPS + A9 + LittleFS + PWA + Google Sheets) architecture |
| [`v1.0.0_gps_sms_edition/`](v1.0.0_gps_sms_edition/) | 2026-10-06 | Integration Track | Integrated NEO-6M GPS & A9 SMS (`LocationSms.h`) onto Stage 4 Receiver + Protocol v3 + `VALIDATION.md` |
| [`v1.1.1_integrated_proto4/`](v1.1.1_integrated_proto4/) | 2026-10-07 | Integration Track | Protocol v4 upgrade, `START_HERE.md` commissioning guide, and `VALIDATION.md` |
| [`v1.2.0_oct10_buzzer_multiwifi/`](v1.2.0_oct10_buzzer_multiwifi/) | 2026-10-10 | Integration Track | Added GPIO 25 buzzer (`Buzzer.h`, 3 modes), 3-network Wi-Fi failover, and paired with Schematic Rev A + host tests |
| [`v1.0.0_location_update/`](v1.0.0_location_update/) | 2026-10-30 | Production Track | Location intelligence refinements and updated hardware board MAC address |
| [`v1.0.0_gpsfix_leaflet/`](v1.0.0_gpsfix_leaflet/) | 2026-10-31 | Production Track | Hardened GPS fix parsing + bundled `Leaflet.js` map engine in PWA |
| [`v1.0.0_a9_divider_pins/`](v1.0.0_a9_divider_pins/) | 2026-11-05 | Production Track | Reassigned A9 UART to GPIO 18/19 with 10k/20k divider + automatic 115200/9600 baud probing |
| [`v1.1.0_secondary_unit_geofence/`](v1.1.0_secondary_unit_geofence/) | 2026-11-10 | Production Track | Renamed Hub → Secondary Unit, added UI crest/seal boot logos, wearer registration, 40 Places & Safe Zones, Buddy watch face, and deep-sleep power page |
| [`v1.1.1_sync_and_brownout/`](v1.1.1_sync_and_brownout/) | 2026-11-11 / 11-18 | Production Track | Paginated 80-event PWA sync, per-boot clock recovery, corrupt JSONL line resilience, brownout restart diagnostics, 15 dBm Wi-Fi TX |
| [`v1.1.2_battery_cleanup_places/`](v1.1.2_battery_cleanup_places/) | 2026-11-18 | Production Track | Removed unreliable battery UI, added word-boundary 160-char SMS truncation, added University of Ibadan `places/` CSVs |
| **`../firmware/` (`v1.2.0` Final)** | **2026-11-24** | **Production Latest** | **Telegram Bot replaces Google Sheets (map pins, offline catch-up queue, up to 3 chats, in-app chat ID finder) + final battery UI cleanup** |

See [`../CHANGELOG.md`](../CHANGELOG.md) for detailed release notes.
