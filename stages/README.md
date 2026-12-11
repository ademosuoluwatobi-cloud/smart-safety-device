# Progressive Hardware Bring-Up Stages (Stages 1–5)

Before flashing the full production firmware in [`../firmware/`](../firmware/), each subsystem can be brought up and verified independently using these five incremental stages.

| Stage | Folder | Purpose |
|---|---|---|
| **Stage 1** | [`Stage1_Hardware_Tests/`](Stage1_Hardware_Tests/) | 12 standalone bench sketches to test each component individually: WROOM-32 check, S3 Super Mini check, pin finder, NEO-6M GPS, A9 AT commands, I2C scanner, SH1106 OLED, INMP441 level & loud-event detector, analog mic, vibration sensor, and push button |
| **Stage 2** | [`Stage2_Board_Checks/`](Stage2_Board_Checks/) | Bare-board bring-up for both ESP32s (`S2A_WROOM32_Main_Check`, `S2B_S3SuperMini_Controller_Check`) to verify serial echo, PSRAM, ESP-NOW init, and print STA MAC addresses |
| **Stage 3** | [`Stage3_ESPNOW_Link/`](Stage3_ESPNOW_Link/) | Direct peer-to-peer ESP-NOW link verification (`S3A_WROOM32_Receiver`, `S3B_S3SuperMini_Sender`), 20-packet burst tests, RSSI range measurements, and link-loss detection |
| **Stage 4** | [`Stage4_DangerSystem_v0.4.0/`](Stage4_DangerSystem_v0.4.0/) | First complete dual-path danger detection system (Path A: Voice + Vibration within 5 s, Path B: Panic Button), OLED watch UI, and initial PWA |
| **Stage 5** | [`Stage5_Internet_A9_GPRS/`](Stage5_Internet_A9_GPRS/) | `A9_MobileData_Test` sketch to evaluate A9 GPRS mobile data connectivity and HTTPS capability without Wi-Fi |

Each stage folder includes its own detailed `README` with wiring instructions, expected Serial Monitor output, pass criteria, and troubleshooting steps.
