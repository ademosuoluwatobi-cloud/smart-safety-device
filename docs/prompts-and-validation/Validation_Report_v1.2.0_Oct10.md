# Validation, revision 1.2.0

## 1.2.0 (buzzer, multiple Wi-Fi networks, mobile data test)

Compiled here with Arduino-ESP32 core 3.3.12 (real Arduino ctags, all warnings on):

| Sketch | Board | Result |
|---|---|---|
| Hub_WROOM32 | ESP32 Dev Module, No OTA | 1,508,960 bytes (71%), no warnings in project code |
| Hub_WROOM32, `BUZZER_PASSIVE=1` | same | 1,518,367 bytes (72%), no warnings |
| Band_S3 | ESP32S3 Dev Module, CDC on | 962,971 bytes (73%), no warnings |
| A9_MobileData_Test | ESP32 Dev Module | 778,228 bytes (59%), no warnings |

The 1.1.1 sketches as received also compiled cleanly for both boards here (the note below said they had not been).

`python3 -I tests/run_tests.py`: all original checks pass, plus the buzzer engine in all three
wiring variants (active-high, active-low, passive): pattern lengths, mode rules (Discreet never
sirens, Off is silent except Test), priorities (SMS beeps never cut a siren), mute, siren time
limit, millis() rollover. App: JavaScript syntax, and Settings and Devices pages rendered at phone
width with no console errors and no sideways scroll.

Not tested here: real buzzer loudness, joining a real phone hotspot, and the A9 PPP data call.

---

# Validation, integration revision 1.1.1

## Passed here

`python3 tests/run_tests.py` compiles and executes production GPS/GSM functions and the band state/acknowledgement functions on the host using simulated serial, time, GPS values and hardware interfaces. It checks:

- GPS coordinates copied before TinyGPSPlus clears the update flag; equator/meridian positions; stale satellite data, old position and no-fix quality.
- Fragmented AT final responses; CMGS plus complete OK before accepting submission.
- Missing/partial SMS final reply recorded as uncertain with no automatic resubmission; explicit modem errors recorded separately.
- Cancellation before the prompt and after submission; no premature reuse of the active job slot.
- Old SMS results retain their original alert reference and do not alter a newer alert.
- Queue capacity, job expiry, AT input validation and 32-bit timer rollover.
- Failed initialization cannot silently advance to ready; SIM readiness requires exact READY and SMS submission requires a numeric CMGS reference.
- Boot-session/event/trigger acknowledgement matching; delayed acknowledgement during BOTH upgrade; panic during cooldown; event counter rollover.
- Immediate radio-send failures, channel recovery without callbacks, failed channel changes, and no channel hopping while linked.
- Protocol copies identical and packets fit receive buffers.
- JavaScript syntax for the phone app and service worker.

The embedded app assets and single-file demo preview were regenerated from the updated app source.

## Not verified here

**Neither complete sketch was compiled for ESP32 in this revision.** The toolchain was absent and download failed: the configured network proxy was unreachable, and direct DNS access was unavailable. Host compilation is not a substitute for Arduino preprocessing, ESP32 APIs, linking, flash size or memory checks.

No physical board upload, integrated hardware run, power test, real SIM SMS delivery, display render, radio range test, GPS NMEA parser run or deployed Google Apps Script test was performed. Previous standalone GPS success and A9 communication/registration were reported by the owner, not repeated here.

SMS jobs remain RAM-only. Power loss may discard pending SMS; hub reboot while the band continues an alert may submit it again. Logs are bounded by flash rotation. No delivery receipts, ESP-NOW encryption, or automatic emergency service dispatch are implemented.

## Reproduce target builds

Install Arduino CLI, Espressif core 3.3.12, TinyGPSPlus and U8g2. From the Final directory:

```sh
arduino-cli core update-index --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core install esp32:esp32@3.3.12 --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli lib install TinyGPSPlus U8g2
arduino-cli compile --fqbn esp32:esp32:esp32:PartitionScheme=no_ota Hub_WROOM32
arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=4M,PSRAM=enabled Band_S3
```

Alternatively use Arduino IDE with the settings in README. Match PSRAM to your actual S3 board. Record compile output and complete START_HERE hardware acceptance before treating this as a commissioned device.
