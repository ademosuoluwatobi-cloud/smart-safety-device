# Assemble and commission the integrated device

## 1. Use the Final firmware

Open `Band_S3/Band_S3.ino` for the wearable and `Hub_WROOM32/Hub_WROOM32.ino` for the carried hub. Upload BOTH. Keep each sketch's `.h` files in its sketch directory. The earlier Stage folders are preserved for reference and individual tests.

Use the Arduino board/library settings in README section 2. Use **No OTA (2MB APP/2MB SPIFFS)** on the hub. The app is already embedded; no separate filesystem upload is required. This revised source still requires a successful ESP32 target build and the physical acceptance tests below.

Verify the actual boards match the STA MAC addresses in both identical `Protocol.h` files:

- Band: `90:DA:72:49:96:A0`
- Hub: `F0:24:F9:09:70:E4`

Change both copies if either board has been replaced. The S3 PSRAM setting must match the fitted board; disable PSRAM if it has none. This program does not require PSRAM for its control logic.

## 2. Wire with power disconnected

| Component | Connections |
|---|---|
| INMP441 on S3 | SCK GPIO4; WS GPIO5; SD GPIO6; L/R GND; power 3.3V |
| Vibration sensor on S3 | DO GPIO8; power 3.3V |
| Panic button on S3 | GPIO7 to GND |
| SH1106 OLED on S3 | SDA GPIO9; SCL GPIO10; power 3.3V |
| GPS on WROOM | GPS TX → GPIO16; GPS RX ← GPIO17; 9600 baud |
| A9 on WROOM | A9 UTX → GPIO26; A9 URX ← GPIO27; 115200 baud |
| PCF8574 LCD on WROOM | SDA GPIO21; SCL GPIO22 through suitable bidirectional I2C level shifting |
| Grounds | Join signal grounds on each assembly and the A9 supply ground to the hub ground |

Use the voltage specified for each exact breakout. Bare A9 VBAT is not a 5V input. A regulated development board may have a designated 5V input; use it only if rated accordingly. Give the A9 a dedicated supply capable of 2A transmit bursts and suitable bulk capacitance close to its supply terminals. Never power it from ESP32 3V3. Fit its antenna before transmitting.

Bare A9 UART uses 2.8V logic. Use suitable UART level conversion unless your development board already provides it. ESP32 GPIO is not 5V tolerant. A 5V LCD backpack typically needs level shifting so its pull-ups cannot raise ESP32 SDA/SCL above 3.3V.

Default LCD size is 16×2; edit `LCD_COLS` and `LCD_ROWS` in `Lcd.h` for a 20×4 unit. Default OLED is SH1106; see README for SSD1306. For an analog microphone instead of INMP441, change `MIC_IS_ANALOG` and use GPIO1.

## 3. First startup without outgoing alerts

1. Power the hub and switch on the A9. Open Serial Monitor at 115200 baud.
2. Power the band in a quiet environment for microphone calibration. Check the OLED and hub LCD.
3. On the phone, join `SmartSafety-XXXX`, initially password `safety1234`. Stay connected if the phone warns there is no internet. Open **http://192.168.4.1**.
4. Change the hotspot password. Leave contacts empty or disable SMS during sensor tests.
5. Check band linked, GPS receiving, and A9 registered in the app. Take the hub outdoors until the GPS has a fresh fix, then compare its map position with your actual location.
6. Keep optional cell location OFF initially. GPS + SMS do not need GPRS, a data bundle, Google Sheets, or a router. If old settings were saved, turn cell location off explicitly in the app.

## 4. Verify the complete alert path

Use contacts who know you are testing. These actions can send real SMS once SMS is enabled and contacts are configured.

| Test | Required observation |
|---|---|
| Short button press and release | One alert on both screens and in app history |
| Hold about 1 second and release | Next watch face; no panic |
| Hold at least 3 seconds | Panic while still held |
| Loud sound only, then vibration only outside the 5-second window | No combined alert |
| Loud sound + vibration within 5 seconds | One combined alert; adjust thresholds if necessary |
| Press button during the combined alert | Same event upgrades to BOTH |
| Hub off temporarily, then on | Band keeps an unconfirmed alert and reconnects; inspect logs and recipient before retrying |
| Working SIM, one configured contact, app Test SMS | Actual SMS appears on the recipient phone |
| Panic with fresh GPS | SMS contains the correct map link; compare location |
| Panic without a fresh fix | SMS labels last known/approximate location or says unavailable |
| Acknowledge via app or BOOT hold | Alert acknowledgement appears; acknowledgement alone does not cancel pending SMS |
| Mark false alarm | Unsent jobs for that event stop; a submitted SMS cannot be recalled |
| Band temporarily out of range | Lost link is shown; reconnect restores status |

`SMS accepted`/`SMS SENT` means the modem accepted submission, not proof the phone received it. `SMS UNCERTAIN` means the final reply was missing: check the recipient before manually repeating. Do not turn power off during a pending test. The RAM SMS queue is not retained across hub reboot.

The hub's location represents the band only while you carry them together. Check the usable radio range in the actual enclosure and environment.

## 5. Add optional services last

After local alerts and SMS work, configure Wi-Fi and the Google Apps Script backend using README section 4. Check an event appears once in the sheet, including after a temporary router outage. Keep the hub nearby while its radio changes channel to join Wi-Fi.

Cell positioning is optional, approximate, and depends on the modem's lookup service and SIM data/APN. Enabling it can hold the modem in a command for up to 40 seconds before SMS can start. It is disabled by default in new settings.

## Additional checks on the re-upload

The re-uploaded original ZIP was successfully read and compared byte-for-byte with the previous original. This revision retains its full component set and the earlier integration fixes. It also adds timed radio-channel recovery independent of callbacks, handles immediate ESP-NOW send errors, checks the exact SIM READY response, and requires a numeric SMS submission reference.

## What changed in the integration revision

- Fixed TinyGPSPlus coordinate update handling and no-fix/freshness checks; valid equator and meridian coordinates are accepted.
- Added boot-session and trigger-specific acknowledgements, duplicate packet filtering, and event-counter rollover handling.
- Fixed SMS job ownership, expiration, queue-full reporting and cancellation of active work; old alert results cannot change a newer alert's counters.
- Require complete AT response lines, a CMGS response and final OK for SMS acceptance. Failed initialization cannot become ready; lost submission replies are not automatically retried.
- Added SMS uncertainty to both displays, the app, exports and cloud event handling.
- Kept sensor processing active during radio discovery and removed blocking Serial Monitor line reads from normal operation.
- Updated electrical guidance and removed inherited claims of validation that were not repeated for this revision.

## Reference documentation

- TinyGPSPlus source: https://github.com/mikalhart/TinyGPSPlus
- ESP32 UART API: https://docs.espressif.com/projects/arduino-esp32/en/latest/api/serial.html
- A9 product specification: https://docs.ai-thinker.com/_media/b100ps01a3_a9_product_specification.pdf

Use your exact development board's schematic for its power-input and level-conversion details.
