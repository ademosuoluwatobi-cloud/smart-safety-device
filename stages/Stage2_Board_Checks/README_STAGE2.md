# Smart Safety Device: Stage 2, Board Checks

Goal: prove both ESP32 boards work on their own and record their MAC addresses before starting ESP-NOW.

**Disconnect every module first.** Only the USB cable should be plugged into each board.

## S2A: ESP32-WROOM-32 (main board, receiver)

**Tools settings:** Board **ESP32 Dev Module**, everything else on defaults. Serial Monitor at 115200.

**Expected output:**
```
 SMART SAFETY DEVICE | STAGE 2 | MAIN BOARD CHECK
Chip model    : ESP32-D0WD-V3 rev 3, 2 cores @ 240 MHz
Flash         : 4 MB
STA MAC       : 24:6F:28:AA:BB:CC
STA MAC (C)   : uint8_t MAIN_MAC[6] = {0x24, 0x6F, 0x28, 0xAA, 0xBB, 0xCC};
Wi-Fi channel : 1
ESP-NOW       : READY (init + deinit OK)
```

**PASS when:** the LED on GPIO2 blinks, typing `hello` prints `ECHO: hello`, and ESP-NOW shows READY.

## S2B: ESP32-S3 Super Mini (controller, sender)

**Tools settings:** Board **ESP32S3 Dev Module**, USB CDC On Boot **Enabled**, USB Mode **Hardware CDC and JTAG**, Flash **4MB**, PSRAM **QSPI PSRAM**. After uploading, tap **RST**, then open the Serial Monitor at 115200.

**PASS when:** the LED lights in Phase A (RGB) or Phase B (plain), echo works, ESP-NOW shows READY, and PSRAM shows about 2048 KB.

## Why the MAC address matters

ESP-NOW sends packets directly from one board to another, with no router and no IP address. The sender addresses the receiver by its **Wi-Fi STA MAC**, the same way you dial a phone number. In Stage 3, the S3 sender needs the WROOM's `MAIN_MAC` line pasted into its code. Both boards must also use the same Wi-Fi channel. Right now both sit on channel 1 because neither is connected to a router.

## Troubleshooting

| Problem | Fix |
|---|---|
| WROOM: no COM port | Install the CP210x or CH340 driver, and use a USB cable that carries data |
| WROOM: upload stuck at "Connecting..." | Hold BOOT until the upload starts |
| S3: no port or upload fails | Hold BOOT, tap RST, release BOOT, then upload |
| S3: Serial Monitor is blank | USB CDC On Boot is not Enabled (the sketch will not compile without it), or you did not tap RST after uploading |
| S3: PSRAM shows 0 KB | Set Tools > PSRAM to QSPI PSRAM |
| MAC is 00:00:00:00:00:00 | You are on core 2.x. Update to core 3.x |
| ESP-NOW FAILED | Re-upload. If it still fails, do Tools > Erase All Flash Before Sketch Upload: Enabled, and upload once |
| Garbled text | Serial Monitor is not set to 115200 |

## Send back

1. `MAIN_MAC` line from S2A
2. `CTRL_MAC` line from S2B
3. Which S3 LED phase lit (A or B)
4. `ESP-NOW : READY` from both boards

Once all 4 pass, next is **Stage 3: ESP-NOW link** (S3 sends TEST, BUTTON and VOICE packets, and the WROOM receives them and confirms delivery).
