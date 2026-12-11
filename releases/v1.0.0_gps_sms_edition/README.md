# Smart Safety Device — integrated GPS + A9 SMS edition

Version 1.0.0 · ESP-NOW protocol 3 · 6 October 2026

This package replaces the Stage 4 firmware on **both boards**. It integrates the NEO-6M GPS and Ai-Thinker A9/A9G GSM module into the ESP32-WROOM-32 receiver. The S3 still detects sustained sound, vibration and the emergency button. The receiver displays alerts, hosts the phone dashboard and submits SMS alerts to one configured contact.

**Start here:** upload both sketches, connect the modules, then save your contact number and enable SMS in the phone dashboard. GPS and GSM start automatically in firmware; SMS defaults to disabled because no recipient has been supplied. The A9 itself must be powered and switched on.

The implementation is a prototype, not a certified emergency service. See `VALIDATION.md` for exactly what was tested and the hardware acceptance checks still required.

## 1. What happens during an alert

1. Sustained sound and vibration within five seconds, in either order, create an automatic alert. A button press creates an alert independently.
2. The S3 transmits until the receiver acknowledges that event and trigger. This acknowledgement means **the receiver handled the alert**, not that an SMS was delivered.
3. If SMS is enabled, the receiver queues one message to the saved contact. A current GPS fix adds a Google Maps link. Without a current fix, the message explicitly says that GPS is unavailable; the initial alert never waits for satellites.
4. If a fresh fix becomes available within five minutes after an alert without location, the receiver queues one location update for the most recent such alert. A newer alert replaces this follow-up watch.
5. If the second danger pathway joins the same event, the receiver queues a BOTH PATHWAYS update and the sender requires a matching new acknowledgement.
6. The OLED and dashboard continue updating while the modem works. Clearing the alert screen does not cancel queued SMS or end the sender's event.

**Location means the receiver's location.** The GPS is physically wired to the WROOM. If the wearer carries only the S3 while the WROOM remains at home, the SMS points to the WROOM, not the wearer. Carry the receiver/GPS with the wearer if wearer location is required.

“Voice” still means sustained sound above a learned noise floor, not speech or keyword recognition. GPS and GSM integration does not change that detector.

## 2. Wiring

Power off before changing wiring. All modules and the receiver must share ground.

### WROOM receiver

| Component connection | WROOM connection | Notes |
|---|---|---|
| GPS TX | GPIO16 (UART2 RX) | NMEA at 9600 baud |
| GPS RX | GPIO17 (UART2 TX) | Optional for receive-only operation; firmware does not configure the GPS |
| GPS GND | GND | Common ground |
| GPS power | Supply rated for your breakout | A regulated GY-NEO6MV2 breakout may accept 5 V; do not put 5 V into a bare 3.3 V GPS module |
| A9 UTX / TX | GPIO26 (UART1 RX) | Use the main AT UART, not GPS_TX or HST |
| A9 URX / RX | GPIO27 through suitable level conversion | ESP32 output is 3.3 V; A9 UART logic is 2.8 V. Use a suitable level shifter |
| A9 GND | WROOM GND | Required even with separate supplies |
| A9 power | Its correctly rated external supply | Use the development board's regulated 5 V input only if provided. Never put 5 V into VBAT |
| OLED SDA | GPIO21 | I2C |
| OLED SCL / SCK | GPIO22 | I2C |
| OLED VDD / GND | 3V3 / GND | SH1106 default, normally 0x3C |
| Watch-face control | Onboard BOOT / GPIO0 | Short = acknowledge/status; long = change face |

**A9 power matters:** use a supply capable of the module's approximately 2 A transmit bursts; do not power it from the ESP32 3V3 pin. Keep supply wires short and add 470–1000 µF near the module if appropriate to your board. Fit the GSM antenna, insert an SMS-capable SIM with sufficient credit and its PIN lock disabled, and switch the module on using its power key. This firmware does not wire or drive PWR_KEY.

A9/A9G uses 2G GSM. Confirm that your SIM and operator still support 2G SMS where you will use it. No APN or mobile-data plan is required for SMS. This code uses the external NEO-6M even if your modem is an A9G with its own GPS.

### S3 sender

| Component connection | S3 GPIO |
|---|---|
| INMP441 BCLK / SCK | 4 |
| INMP441 WS | 5 |
| INMP441 SD | 6 |
| INMP441 L/R | GND |
| INMP441 VDD / GND | 3V3 / GND |
| Emergency button | 7 to GND; internal pull-up |
| Vibration DO | 8 |
| Vibration VCC / GND | 3V3 / GND |
| RGB status LED | Onboard GPIO48 |

For an analog microphone, set `MIC_IS_ANALOG` to `1` in `Sender_S3.ino` and connect its analog output to GPIO1. Leave it at `0` for INMP441.

## 3. Install and upload

In Arduino IDE 2, install **esp32 by Espressif Systems 3.3.12**, **TinyGPSPlus** and **U8g2**. The remaining libraries ship with the ESP32 core.

Board manager URL:
`https://espressif.github.io/arduino-esp32/package_esp32_index.json`

| Board | Sketch to open | Board settings |
|---|---|---|
| ESP32-WROOM-32 | `Receiver_WROOM32/Receiver_WROOM32.ino` | ESP32 Dev Module; 4 MB flash; Default 4MB with spiffs partition |
| ESP32-S3 Super Mini | `Sender_S3/Sender_S3.ino` | ESP32S3 Dev Module; USB CDC On Boot enabled; USB Mode Hardware CDC and JTAG; Flash 4MB; QSPI PSRAM |

Keep all headers beside their sketch. **Upload both boards**: this packet format is incompatible with Stage 3 and Stage 4 v0.4.0.

The existing measured MAC addresses are retained in both `Protocol.h` files:

- S3: `90:DA:72:49:96:A0`
- WROOM: `F0:24:F9:09:70:E4`

If you use different boards, update both copies. Both radios use channel 1. Set `OLED_IS_SH1106` to `0` in `Display.h` for an SSD1306. If the OLED uses 0x3D, call `oled.setI2CAddress(0x3D * 2);` immediately before `oled.begin()` in receiver setup.

The receiver stores settings separately from its communications settings. SMS starts disabled with an empty contact number. Existing face/detection settings with a matching structure size are retained. Erasing flash clears all settings and the SMS ledger.

## 4. Enable and verify SMS

1. Power the receiver, GPS and A9. Switch the A9 on. Put the GPS antenna outdoors with a clear sky view.
2. Join **SmartSafety-70E4** (or the suffix of your receiver MAC), password **safety1234**.
3. Open **http://192.168.4.1**. Stay connected if the phone warns that this Wi-Fi has no internet.
4. Open **Settings → Emergency SMS**. Enter your chosen contact in international format, for example `+2348012345678` (replace this example with the actual number).
5. Select **Enable automatic SMS alerts**, then **Save to device**.
6. Check Status → Location and SMS. Wait for GSM to register. GPS may need several minutes outdoors.
7. Click **Send a test SMS to saved contact**. The test is explicitly labelled TEST. Confirm receipt on the contact's phone; an on-screen submission result alone does not prove receipt.
8. Press the real S3 emergency button. Confirm the OLED alert, SMS receipt, event history and map location.

Settings are saved in flash. Once configured, automatic SMS does not require your phone or the dashboard to stay connected. Changing the recipient while SMS is queued is blocked to prevent messages unexpectedly changing destination. Disabling SMS cancels pending jobs and stops a prompt-stage transaction; a message already submitted to the modem cannot be recalled.

The SMS button uses the **saved** number, not unsaved form text. Test requests are limited to one per minute with no other message queued. No SMS has been sent as part of building this package.

The hotspot password can be changed in `WebApi.h` before uploading. The API has no separate login: anyone joined to this hotspot can view location and change settings. Treat hotspot access as trusted access. ESP-NOW is not encrypted in this prototype.

## 5. GPS and modem behaviour

- GPS continuously parses UART2 using TinyGPSPlus. A fix older than ten seconds is not presented or sent as current. A recent GGA no-fix status also invalidates the current fix. No `0,0` fallback location is invented.
- Fresh GPS UTC can set the receiver clock without a phone. Local time defaults to UTC+1. Opening the dashboard updates time and time-zone offset from the phone.
- A9 auto-probes 115200, 9600, 57600, 38400 and 19200 baud, three attempts each, and keeps probing if the module is off.
- GSM initialisation configures text SMS, GSM character set and standard SMS parameters. SIM status, network registration and signal are polled every ten seconds.
- Each message waits for the `>` prompt before body text and Ctrl+Z. Both `+CMGS` and a final `OK` are required to report submission.
- Explicit send failures or missing prompts allow at most three attempts with a 15-second backoff. A queued message expires after ten minutes without a successful attempt.
- If the response is lost **after Ctrl+Z**, the outcome is uncertain. It is not automatically resent, avoiding an uncontrolled duplicate SMS. Check the recipient's phone before intentionally generating another alert.
- The eight-slot outbox and bounded duplicate ledger are persisted. Completed records are reused circularly. On receiver restart, in-flight jobs become uncertain; pending jobs are cancelled rather than sending stale alerts later. The dashboard reports that condition. A fresh emergency requires a new sender event after the existing event ends, or a test message for checking the modem.
- Location follow-up monitoring is RAM-only and is lost on receiver restart. Event history holds 40 entries in receiver RAM and up to 300 in the browser. This is not a permanent incident archive.

### Common SMS statuses

| Status | Meaning |
|---|---|
| NOT_CONFIGURED / DISABLED | Save a valid contact and enable SMS |
| QUEUED | Waiting for the modem/network or another message |
| WAITING_FOR_PROMPT | A9 has been asked to begin an SMS |
| SUBMITTING | Body and Ctrl+Z sent; awaiting the result |
| SUBMITTED_NOT_DELIVERY_CONFIRMED | Modem returned +CMGS and OK; confirm receipt separately |
| RETRY_PENDING | Explicit failure or no prompt; another bounded attempt is scheduled |
| UNCERTAIN_DO_NOT_AUTO_RESEND | Submission result was lost; receipt unknown |
| EXPIRED_NO_NETWORK / FAILED | Message was not successfully submitted within the allowed policy |
| QUEUE_FULL / STORAGE_ERROR | Cannot safely enqueue; investigate the receiver |

The radio ACK remains separate from SMS: it confirms receiver handling even when SMS is disabled or unavailable. The screen does not claim that emergency services were contacted.

## 6. Detection controls and fixes

The existing thresholds, time window, debounce, hold duration and cooldown remain configurable. Cooldown suppresses automatic sound+vibration detection while allowing the manual button after its minimum gap. Voice/vibration output flags are suppressed during cooldown so they cannot accidentally retrigger the receiver.

ACKs now identify sender boot session, event and trigger, so a delayed pre-upgrade ACK cannot confirm a BOTH upgrade. Receiver packet counters reject repeats/out-of-order packets within the current sender boot. The minimal OLED face retains a danger indication after acknowledgement while the sender still reports danger. Link loss preserves an outstanding alert and labels its live state unknown. Cached browser data is not labelled live before the first fresh response.

Serial test commands on the S3 (115200 baud, newline): `v` sound, `m` vibration, `b` button, `s` status and `c` microphone recalibration. **With SMS enabled, simulated danger also sends real SMS.** Disable SMS when testing detection without notifying your contact.

## 7. Source layout and rebuilding

- `Sender_S3/`: sensor acquisition, state machine, protocol.
- `Receiver_WROOM32/LocationSms.h`: GPS parser, modem engine and persistent SMS outbox.
- `Receiver_WROOM32/WebApi.h`: hotspot, JSON API, settings and SMS test endpoint.
- `Receiver_WROOM32/AppState.h`, `Display.h`: receiver state and OLED.
- `PWA/`: phone dashboard source; `preview/smart-safety-demo.html` is a simulation and never sends SMS.
- `tools/`: asset builders; `tests/`: hardware-free regression tests.

After editing PWA files:

```sh
python tools/embed_web.py
python tools/build_preview.py
python tests/run_tests.py
```

Then compile and upload the receiver again. The PWA is embedded in firmware; there is no separate filesystem upload. The hotspot uses plain HTTP, so service-worker installation and web notifications require a separate HTTPS deployment. SMS runs independently of browser notifications.

API: GET `/api/state`, GET `/api/events?after=N`, GET/POST `/api/settings`, POST `/api/time`, POST `/api/ack`, POST `/api/sms/test`. POST bodies use form encoding. Settings add `smsPhone` and `smsEnabled` (`1` or `0`). `/api/state` adds `gps` and `gsm` objects. The API intentionally does not report SMS recipient delivery confirmation.

## Reference documentation

- Espressif Arduino UART API: https://docs.espressif.com/projects/arduino-esp32/en/latest/api/serial.html
- TinyGPSPlus source and examples: https://github.com/mikalhart/TinyGPSPlus
- DFRobot A9G AT command handbook (A9/A9G SMS flow): https://wiki.dfrobot.com/tel0134/docs/22150
- Ai-Thinker A9 specification: https://docs.ai-thinker.com/_media/b100ps01a3_a9_product_specification.pdf

Use the electrical specifications for your exact breakout board when choosing its supply and level conversion.
