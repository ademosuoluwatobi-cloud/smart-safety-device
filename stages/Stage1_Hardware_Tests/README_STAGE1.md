# Smart Safety Device: Stage 1 Test Kit

Every sketch compiles on **Arduino-ESP32 core 3.3.12**. If you pick the wrong board, the sketch refuses to compile and tells you which board to choose.

## 0. One-time setup

1. Arduino IDE 2.x > File > Preferences > Additional Boards Manager URLs:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
2. Boards Manager > search **esp32 by Espressif Systems** > install **3.x**. If you have 2.x, update it. The I2S and MAC code needs 3.x.
3. Library Manager (Ctrl+Shift+I): install **TinyGPSPlus** (Mikal Hart) and **U8g2** (oliver). Nothing else is needed. `Wire`, `WiFi` and `ESP_I2S` come with the core.
4. Board settings:

| Board | Tools > Board | Other settings |
|---|---|---|
| ESP32-WROOM-32 | ESP32 Dev Module | Defaults |
| ESP32-S3 Super Mini | ESP32S3 Dev Module | **USB CDC On Boot: Enabled**, USB Mode: Hardware CDC and JTAG, Flash 4MB, PSRAM: QSPI PSRAM |

5. To upload: select the port, click Upload, then open the Serial Monitor at **115200 baud**.
   - WROOM: if the upload stalls at "Connecting...", hold **BOOT** until it starts.
   - S3 Super Mini: if the port is missing, hold **BOOT**, tap **RST**, release BOOT, then upload. After uploading, tap **RST**.

## Pin map (fixed for the whole project, so nothing gets rewired later)

**ESP32-WROOM-32 (main board)**

| GPIO | Used by | Why this pin |
|---|---|---|
| 16 / 17 | NEO-6M GPS (UART2 RX / TX) | Default UART2 pins, free on WROOM |
| 26 / 27 | A9 (UART1 RX / TX) | Free pins, not strapping pins |
| 21 / 22 | I2C SDA / SCL (OLED, later the LCD) | Default I2C pins |
| 33 | Vibration DO | ADC1 pin, supports interrupts |
| 34 | Vibration AO (if present) | ADC1, input only. ADC2 stops working while Wi-Fi/ESP-NOW runs |
| 2 | On-board LED | Output only |

Pins avoided: 0, 2 (inputs), 5, 12, 15 (strapping pins), 6 to 11 (flash), 1 / 3 (USB serial).

**ESP32-S3 Super Mini (controller)**

| GPIO | Used by |
|---|---|
| 4 / 5 / 6 | INMP441 SCK(BCLK) / WS / SD |
| 7 | Button |
| 48 | On-board LED |

Pins avoided: 0, 3, 45, 46 (strapping pins), 19 / 20 (USB), 26 to 32 (flash/PSRAM), 43 / 44 (UART0).

## Test order

Test the boards first. If a board is dead, every component test would fail and you would blame the wrong part.

| # | Sketch | Board | Pass criterion |
|---|---|---|---|
| 00a | WROOM32_BoardCheck | WROOM | Chip info shown, the two MAC lines match, LED blinks, typed text echoes back |
| 00b | S3SuperMini_BoardCheck | S3 | Same checks as 00a. Also note whether the LED lights in Phase A (RGB) or Phase B (plain) |
| 00c | S3SuperMini_PinFinder | S3 | Every pad label is mapped to a GPIO number, and 4, 5, 6, 7 are confirmed |
| 01 | NEO6M_GPS | WROOM | `LINK : OK`, and outdoors `FIX : YES` with a valid latitude and longitude |
| 02 | A9_AT_Test | WROOM | `MODULE IS ALIVE` and `BASIC RESULT: PASS` |
| 03a | I2C_Scanner | WROOM | Device found at 0x3C (or 0x3D) |
| 03b | OLED_Test | WROOM | Text is readable and the frame is complete on all 4 edges |
| 04a | INMP441_Level | S3 | `OK (mic on LEFT slot)`. Talking raises dBFS by 15 dB or more, clapping by 30 dB or more |
| 04b | INMP441_LoudEvent (optional) | S3 | A clap gives `LOUD SOUND EVENT`. Silence gives none |
| 05 | Vibration | WROOM | Tapping gives `VIBRATION DETECTED`. Holding still gives only `[idle]` lines |
| 06 | Button | S3 | One press gives exactly one PRESSED and one RELEASED line |

Write down both MAC addresses from 00a and 00b. ESP-NOW sends to a specific MAC address. The S3 needs the WROOM's MAC to reach it, so Stage 3 cannot start without them.

---

## 00. Boards

**Expected 00a output**
```
Chip model      : ESP32-D0WD-V3
Flash size      : 4 MB
Wi-Fi STA MAC (eFuse)  : 24:6F:28:AA:BB:CC
Wi-Fi STA MAC (driver) : 24:6F:28:AA:BB:CC
[alive] uptime 10 s
```
**Troubleshooting**
- No COM port: install the CP210x or CH340 driver, and use a USB cable that carries data (some are charge-only).
- Garbled text: the Serial Monitor is not set to 115200.
- LED does not blink: some boards have no LED on GPIO2. This is fine if the serial output works.
- On the S3, nothing appears: USB CDC On Boot is not Enabled (the sketch will not compile without it), or you did not tap RST after upload.
- MAC shows 00:00:...: you are on core 2.x or an old sketch. In core 3.x, `WiFi.mode()` must run before `WiFi.macAddress()`.

**00c PinFinder:** plug one jumper into GND. Touch its other end to each pad in turn and write down the GPIO number that prints. Pressing BOOT should show GPIO0. Never touch 5V or 3V3 to a pad during this test.

---

## 01. NEO-6M GPS (WROOM)

It receives satellite signals and outputs NMEA text sentences at 9600 baud over UART.

| GPS pin | ESP32 pin | Purpose |
|---|---|---|
| VCC | 5V / VIN | Power. The module has its own 3.3 V regulator, and its TX is 3.3 V logic |
| GND | GND | Common ground |
| TX | GPIO16 | GPS talks, ESP32 listens (RX2) |
| RX | GPIO17 | ESP32 talks, GPS listens (TX2) |

**Why TX goes to RX:** each UART wire has one talker and one listener. TX means "I talk here", so it must connect to the other side's "I listen here" pin (RX).

**Expected output:** raw lines like `$GPGGA,...`, `$GPRMC,...`, and every 5 s a status block:
```
LINK : OK (valid NMEA sentences received)
FIX  : YES  (GGA quality=1, GSA type=3 ...)
SATS : used in fix = 7, in view = 11
LAT  : 9.057900
LON  : 7.495100
ALT  : 476.3 m above sea level
```
Commands: `r` toggles the raw NMEA view, `s` shows statistics.

**Troubleshooting**
- `NO DATA`: TX and RX are swapped, the GND is missing, or the module has no power (its red LED should be on).
- `GARBAGE` / many failed checksums: wrong baud (try 4800 or 38400), or loose jumpers.
- Data arrives but no fix: move outside with a clear view of the sky. Cold start takes 30 s to 5 min, sometimes up to 15 min the first time. Indoors it may never get a fix. Check that the antenna is plugged in firmly. Once the fix LED blinks every 1 s, the module has a fix.
- `$GPGGA,,,,,,0` with empty fields: this is normal before a fix. The link is working.

---

## 02. A9 / A9G (WROOM)

**Which variant do you have?** Read the metal shield: **A9** is GSM/GPRS only (calls, SMS, data). **A9G** is GSM/GPRS plus GPS. The `#id` command also checks this: if `AT+GPS?` is accepted, you have an A9G. Both are 2G only (850/900/1800/1900 MHz). 2G is available on MTN, Airtel, Glo and 9mobile in Nigeria, so a normal Nigerian SIM works.

**Power (important):** each GSM transmit burst draws up to about **2 A**.
- Never power the A9 from the ESP32 3V3 pin or a GPIO.
- Use the A9 board's 5V/USB input with a **5 V 2 A** supply, or a 3.7 V Li-ion cell on VBAT.
- Put a 470 to 1000 µF capacitor across the A9 supply pins.
- Connect **A9 GND to ESP32 GND**. Without a common ground, UART does not work.
- If the module resets while registering or sending an SMS, the supply is too weak.

| A9 pin | ESP32 pin | Purpose |
|---|---|---|
| GND | GND | Common ground |
| UTX / TX | GPIO26 | A9 talks, ESP32 listens |
| URX / RX | GPIO27 through a 1k / 2k divider | ESP32 talks, A9 listens. A9 logic is 2.8 V, and the divider drops 3.3 V to 2.2 V |
| PWR_KEY | (onboard button for now) | Hold about 3 s to switch the module on |

Use the main UART pins. Do not use GPS_TX or HST.

**Serial Monitor:** 115200 baud, line ending **Both NL & CR**.
- **Basic hardware test (no SIM):** the sketch auto-probes the baud rate at startup, then you run `#basic`.
  ```
  Trying 115200 baud ... OK  -> MODULE IS ALIVE
  >> AT+GSN
  86xxxxxxxxxxxxx
  BASIC RESULT: PASS
  ```
- **Optional network test (SIM in, antenna on, SIM PIN disabled):** `#net`. Look for `+CPIN: READY`, `+CSQ: 15,99` (10 to 31 is usable), and `+CREG: 0,1` (registered).
- **Optional SMS test:** `#sms +2348031234567` sends one harmless text to your own phone. It passes when you see `SMS RESULT: SENT`.
- **Optional A9G GPS test:** `#gps` streams NMEA every 5 s. `#gpsoff` stops it.

**Troubleshooting**
- No answer at any baud: the module is not switched on (hold PWR), TX and RX are swapped, the GND is missing, or you wired the wrong UART header.
- Resets or reboots: the power supply is too weak (see above).
- `+CPIN: SIM PIN`: disable the PIN in a phone first. `+CME ERROR: 10`: no SIM, or the SIM is inserted the wrong way.
- `+CSQ: 99,99`: no antenna or no coverage. `+CREG: 0,2` for a long time: the network does not allow 2G for this SIM, or the signal is weak.

---

## 03. 1.3" OLED (WROOM)

The pins SDA / SCK / VDD / GND mean this is **I2C**. SCK is its name for SCL. A 1.3" 128x64 module is almost always an **SH1106** at **0x3C**. The 0.96" modules are SSD1306.

| OLED pin | ESP32 pin | Purpose |
|---|---|---|
| VDD | 3V3 | Power. The module's pull-up resistors pull to VDD, so 3.3 V keeps SDA and SCL safe |
| GND | GND | Ground |
| SCK | GPIO22 | I2C clock (SCL) |
| SDA | GPIO21 | I2C data |

1. **03a scanner** expected output: `FOUND device at 0x3C -> OLED (SH1106 / SSD1306)`.
2. **03b OLED test:** the screen shows `SMART SAFETY DEVICE`, driver/address, uptime, free heap, `GPS:-- LINK:--`, and a moving block. The test starts in SH1106 mode.
   - **How to tell which controller you have:** the sketch draws a frame on the exact screen edges. If all 4 edges are clean, the driver is right. If the right edge is missing, there is a strip of random dots, or the image is shifted 2 px, type `d` + Enter to switch to SSD1306. Whichever mode gives a clean frame is your controller. SH1106 has 132 columns of memory and SSD1306 has 128, which is what causes the offset.

**Troubleshooting:** if the scanner finds nothing, check the wiring and swap SDA/SCK. If the screen is blank but the scanner found it, press `d`. If it scans at 0x3D, that is also fine: the sketch detects it automatically. In Stage 7 the LCD will appear at 0x27 or 0x3F, so there is no address conflict with the OLED.

---

## 04. INMP441 microphone (S3)

**How to identify the INMP441:** a round board with 6 pins labelled **VDD GND SD L/R WS SCK**, and a sound hole under the mic. Other mics you might have instead:

| Pins you see | What it is | Works with these sketches? |
|---|---|---|
| VDD GND SD L/R WS SCK (round) | INMP441 | Yes |
| Same 6 pins, rectangular board | MSM261S4030H0 (a clone) | Yes, same code |
| 3V BCLK LRCL DOUT SEL GND | SPH0645 | Mostly. Use SEL in place of L/R |
| OUT VCC GND (+ gain pot) | MAX9814 / MAX4466 (analog) | No. Tell me and I'll send an ADC version |
| CLK DATA only | PDM mic | No. Needs PDM mode |

| INMP441 pin | S3 pin | Purpose |
|---|---|---|
| VDD | 3V3 | 1.8 to 3.3 V. **Never 5 V** |
| GND | GND | Ground |
| SCK | GPIO4 | Bit clock (BCLK), generated by the ESP32 |
| WS | GPIO5 | Word select (LRCLK). Marks left or right samples |
| SD | GPIO6 | Audio data out of the mic |
| L/R | GND | GND puts the audio on the LEFT slot. Never leave it floating |

**04a expected output** (4 lines per second):
```
L: rms=    120 pk=     610  -76.9 dBFS |#####                    | R: ... => OK (mic on LEFT slot ...)
L: rms=   5400 pk=   31000  -43.8 dBFS |################         | ...   (talking)
```
The mic passes when a quiet room reads roughly -85 to -70 dBFS, the numbers move a little instead of staying frozen, and talking or clapping pushes the level up clearly. The verdict about which slot the mic uses is only reliable while you talk. To estimate sound level: approximate dB SPL = dBFS + 120 (uncalibrated).

**04b (optional):** the sketch measures the noise floor for 2 s, then prints `*** LOUD SOUND EVENT ***` whenever the level stays 18 dB above that floor for 48 ms. Commands: `t 15` (threshold), `h 3` (hold), `c` (recalibrate), `v` (live levels). This test only detects sound. It does **not** recognise words: that is Stage 5.

**Troubleshooting**
- `NO DATA`: check that SD goes to GPIO6, VDD is 3.3 V, GND is connected, and L/R is tied to GND. Check that SCK and WS are not swapped. Confirm the pad numbers with 00c.
- Level frozen at one value: SCK or WS is not connected.
- Right slot is louder than left: L/R is high or floating. Tie it to GND.
- Huge constant noise: the jumpers are too long. Keep the I2S wires under 15 cm.

---

## 05. Vibration sensor (WROOM)

**How to identify it:** a 3-pin module (VCC GND DO) with an LM393 chip and a blue potentiometer is a **SW-420**, which gives a digital output only. A 4-pin module (VCC GND DO AO) gives both digital and analog outputs. A 2-wire piezo disc is analog only; tell me if that is what you have.

| Sensor pin | ESP32 pin | Purpose |
|---|---|---|
| VCC | 3V3 | Keeps DO at 3.3 V. At 5 V, DO would put 5 V into the ESP32 |
| GND | GND | Ground |
| DO | GPIO33 | Digital output (the sketch counts every change on it) |
| AO | GPIO34 | Only on 4-pin modules. Set `HAS_AO = true` |

**Expected output:**
```
[idle] DO=0, events so far=0
VIBRATION DETECTED  (event #1)
   6 pulse(s) in last 50 ms, DO now = 1
VIBRATION ENDED: duration 180 ms, total pulses 14
```
**Troubleshooting:** no events when you tap: turn the potentiometer slowly until the DO LED flickers when tapped and stays steady when still. Constant events with no touching: turn the pot the other way, or put the sensor on something softer. Which level (0 or 1) means "still" varies between modules. The code does not depend on it.

---

## 06. Push button (S3)

| Button | S3 pin | Purpose |
|---|---|---|
| Leg 1 | GPIO7 | Input with the internal pull-up |
| Leg 2 | GND | A press pulls GPIO7 LOW |

For a 4-leg button, use two diagonal legs.

- **INPUT_PULLUP vs external resistor:** the chip's internal pull-up (about 45 kΩ) holds the pin HIGH, so no resistor is needed. Use an external 10 kΩ pull-up only if the wires are long or the environment is electrically noisy.
- **Debounce:** metal contacts bounce for 1 to 20 ms and create several fake edges. The sketch accepts a new level only after it has been stable for 30 ms.

**Expected output:**
```
BUTTON PRESSED   (#1, raw edges so far 3)
BUTTON RELEASED  (held 240 ms, raw edges so far 6)
```
The "raw edges" count going up by more than 1 per press is the bounce that the code filters out. The test passes when each press gives exactly one PRESSED and one RELEASED.

**Troubleshooting:** reads LOW while not pressed: you used two legs that are always connected, so use the diagonal pair. Nothing happens: confirm the GPIO7 pad with 00c.

---

## Send me back

1. Both MAC addresses (from 00a and 00b)
2. The GPS status block with a fix
3. The A9 `#basic` output (and `#id`)
4. Which OLED driver gave a clean frame, and its address
5. The 04a verdict and your quiet vs talking dBFS values
6. Whether your vibration module has 3 or 4 pins
7. Whether the S3 LED lit in Phase A or Phase B

When all of these pass, we move to **Stage 3: ESP-NOW**.
