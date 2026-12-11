# Validation and commissioning

## Automated verification

Tested on 6 October 2026:

- Arduino-ESP32 **3.3.12**, TinyGPSPlus **1.0.3**, U8g2 **2.36.19**.
- Receiver compiled for `esp32:esp32:esp32:PartitionScheme=default`.
- Sender compiled for `esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=4M,PSRAM=enabled`.
- Both firmware images fit the default application partition.
- `python tests/run_tests.py` passed. These tests execute the production communications header and actual sender/receiver decision functions with simulated hardware.

Regression coverage includes:

| Area | Cases checked |
|---|---|
| Danger detection | Sound alone, vibration alone, expired window, paired signals, manual button, BOTH |
| Radio acknowledgement | Missing ACK retains danger; an old trigger ACK cannot confirm BOTH |
| Receiver | Cooldown suppression, duplicate packet rejection, acknowledged screen remains cleared, new sender boot recognised |
| SMS | International-number validation, duplicate-event suppression, prompt handling, +CMGS and OK requirement, explicit-failure retries, no automatic retry after an uncertain submission |
| Outbox | Queue full, flash-write failure, expired messages when modem is off, pending/in-flight restart policy |
| GPS | Missing fix, stale fix, explicit GGA no-fix, fresh fix and follow-up SMS |
| PWA | JavaScript syntax, literal DOM references, demo acknowledgement and BOTH upgrade, simulated SMS |
| Packaging | Identical shared protocol headers; each embedded gzip asset matches its PWA source |

These are software checks. No physical ESP32, GPS antenna, GSM modem or SIM was attached to this build environment. No actual SMS was sent. The phone UI has source/logic checks; it has not been visually tested on every phone/browser.

## Hardware acceptance checklist

Use a willing test contact and tell them when you are testing. SMS charges may apply.

1. **Power:** confirm the A9 stays on during transmission, with a suitable external supply, antenna and common ground. Confirm ESP32 GPIO inputs are not exposed to 5 V.
2. **Startup:** upload both boards, reboot, and confirm the receiver sees the sender. Confirm the phone connects to the hotspot and the OLED responds to BOOT short/long presses.
3. **GPS:** take the receiver/GPS outdoors. Confirm a real location appears and the map is correct. Disconnect GPS TX and verify the location becomes unavailable after ten seconds instead of remaining current.
4. **GSM:** with a working 2G SMS-capable SIM, confirm GSM registered. Save a real number, enable SMS, submit a TEST and verify receipt on the phone. Repeat with GPS available and unavailable.
5. **Manual alert:** press the S3 button. Confirm radio acknowledgement, OLED danger, an event entry and one initial SMS. Wait through repeated heartbeats and verify no duplicate initial SMS.
6. **Automatic alert:** produce sustained sound and vibration within the window; confirm the alert and correct SMS source. Sound alone, vibration alone and signals outside the window must not generate an alert.
7. **BOTH:** start a manual alert, then trigger sound and vibration. Confirm a BOTH upgrade, fresh radio acknowledgement and an update SMS. Check the reverse order too.
8. **Cooldown:** after the hold ends, sound plus vibration must not raise another alert during cooldown. A new button press must still trigger after its minimum gap.
9. **No fix at alert:** trigger without a fix. Confirm the initial unavailable-location SMS. Obtain a fix within five minutes and verify one location update for that alert. If a newer no-fix alert occurs, its follow-up takes priority.
10. **Network failure:** remove network availability while leaving power stable. Local alerts and dashboard must still work. Pending SMS should wait and then expire after ten minutes if the network does not recover.
11. **Modem response loss:** during a controlled test, interrupt modem UART after submission. The receiver must label the result uncertain and avoid an automatic resend. Check the contact's phone manually.
12. **Receiver restart:** reboot with a pending/in-flight test. Confirm pending jobs are cancelled and in-flight jobs are uncertain, with no automatic stale replay. An already submitted event must not be resubmitted merely because the receiver reboots while it remains active.
13. **Sender restart:** reboot the S3, create a new alert and confirm its event is treated as new even if the visible event number repeats.
14. **Disconnects:** remove sender power and then receiver power. Verify the OLED retains outstanding alerts with link-loss wording, and the phone marks cached data as last known/offline.
15. **Disable SMS:** disable it while a job is pending. Confirm pending work is cancelled. A submission already sent to the modem cannot be recalled.
16. **Endurance:** run the assembled battery/supply arrangement for several hours with periodic agreed test alerts. Check resets, false triggers, hotspot responsiveness and radio range under real carrying conditions.

Do not rely on the device for real emergencies until these checks pass on the assembled hardware. SMS submission is not a guarantee of recipient receipt or response.

## Reproduce the build

Install the dependencies listed in README, then from the project folder:

```sh
python tools/embed_web.py
python tools/build_preview.py
python tests/run_tests.py
arduino-cli compile --fqbn esp32:esp32:esp32:PartitionScheme=default Receiver_WROOM32
arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=4M,PSRAM=enabled Sender_S3
```

The host tests use fake UART, flash storage and GPS objects; they do not replace board compilation or the physical checks above. Build outputs are intentionally not included: upload through Arduino IDE with the settings and actual ports for your boards.

## Compiler resource report

```text
Receiver
Sketch uses 1142558 bytes (87%) of program storage space. Maximum is 1310720 bytes.
Global variables use 57204 bytes (17%) of dynamic memory, leaving 270476 bytes for local variables. Maximum is 327680 bytes.

Sender
Sketch uses 908615 bytes (69%) of program storage space. Maximum is 1310720 bytes.
Global variables use 46884 bytes (14%) of dynamic memory, leaving 280796 bytes for local variables. Maximum is 327680 bytes.
```
