# Project ALICE — Wearable Camera Node (`Seeed XIAO ESP32S3 Sense`)

ESP-IDF (v5.3+) C++ firmware for an untethered, wearable **Seeed Studio XIAO ESP32S3 Sense** camera node. It connects over Wi-Fi to the backpack Raspberry Pi gateway (`medulla`) and exposes Bearer-token-authenticated HTTP endpoints for on-demand JPEG snapshots.

> **Note on Bluetooth Audio:** The ESP32-S3 supports **Bluetooth Low Energy (BLE 5.0) only** (no Bluetooth Classic A2DP/HFP). For wireless headphone mic/speaker TTS/STT, pair the headphones directly to the backpack Raspberry Pi (`medulla`) over Bluetooth Classic, while the XIAO ESP32S3 Sense handles the lightweight untethered camera over Wi-Fi.

## Endpoints

All endpoints require `Authorization: Bearer <ALICE_CAM_BEARER_TOKEN>`:

- `GET /health` — Returns JSON with board status, IP, Wi-Fi RSSI, free heap, and free PSRAM.
- `GET /capture?size=svga` — Captures and returns a fresh `image/jpeg` (`size`: `vga`, `svga`, `xga`, `hd`, `uxga`).
- `POST /led?state=blink` — Controls the onboard user LED (`on`, `off`, `blink`).

## Build & Flash (ESP-IDF v5.3+)

1. Copy credentials template and fill in your Wi-Fi + token:
   ```bash
   cp main/secrets.hpp.example main/secrets.hpp
   ```
2. Source ESP-IDF, set target to `esp32s3`, build, and flash:
   ```bash
   . ~/esp/esp-idf/export.sh
   idf.py set-target esp32s3
   idf.py build
   idf.py -p /dev/ttyACM0 flash monitor
   ```
