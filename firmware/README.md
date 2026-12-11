# Firmware (v1.2.0 — Current Production Release)

This folder contains the latest production firmware for both ESP32 boards, synchronized on **ESP-NOW Protocol v4**.

| Sketch Folder | Target Hardware | Partition Scheme | Libraries |
|---|---|---|---|
| [`Band_S3/`](Band_S3/) | ESP32-S3 Super Mini (Wearable) | Default (`4MB`) | `U8g2` (oliver) |
| [`Secondary_Unit_WROOM32/`](Secondary_Unit_WROOM32/) | ESP32-WROOM-32 (Carried Secondary Unit) | **No OTA (2MB APP/2MB SPIFFS)** | `TinyGPSPlus` (Mikal Hart) |

## Flashing Steps

1. Install **Arduino-ESP32 core 3.3.x** in Arduino IDE 2.x.
2. Open `Band_S3/Band_S3.ino`:
   - Select **ESP32S3 Dev Module** and set **USB CDC On Boot: Enabled**.
   - Upload and tap **RST**.
3. Open `Secondary_Unit_WROOM32/Secondary_Unit_WROOM32.ino`:
   - Select **ESP32 Dev Module** and set **Partition Scheme: No OTA (2MB APP/2MB SPIFFS)**.
   - Optional: configure your Telegram Bot token directly inside the PWA (**Settings > Internet and Telegram**) after flashing, or copy `Secrets.example.h` into `Secrets.h` locally before compiling. **Never push a real token to GitHub.**
   - Upload.

## Rebuilding the Embedded Web App (`WebAssets.h`)

The Progressive Web App in [`../pwa/`](../pwa/) is compiled into `Secondary_Unit_WROOM32/WebAssets.h` as gzipped PROGMEM arrays so no separate LittleFS uploader is required. After editing any file in `pwa/`, run from the repository root:

```bash
python tools/embed_web.py
python tools/build_preview.py
```

Then re-upload `Secondary_Unit_WROOM32.ino`.

## MAC Address Pairing

Both `Band_S3/Protocol.h` and `Secondary_Unit_WROOM32/Protocol.h` must match and contain the STA MAC addresses of your physical boards:
- Wearable (`BAND_MAC`): `90:DA:72:49:96:A0`
- Secondary Unit (`HUB_MAC`): `90:15:06:70:52:B8`

Use [`../stages/Stage2_Board_Checks/`](../stages/Stage2_Board_Checks/) to inspect the MAC address of any replacement board.
