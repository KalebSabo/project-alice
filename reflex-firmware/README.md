# reflex-firmware

ESP-IDF v5.3.2 (FreeRTOS C++) firmware for **Reflex** — an ESP32 + SSD1306 128x64 I2C OLED HTTP bridge compatible with `medulla_oled`.

## Hardware

- **MCU**: Generic ESP32
- **Display**: SSD1306 128x64 I2C OLED
  - `SCL`: GPIO22
  - `SDA`: GPIO21
  - `Frequency`: 400 kHz
  - `I2C Address`: `0x3C`

## Configuration

`main/secrets.hpp` is gitignored and contains WiFi and optional Bearer auth settings. A placeholder `main/secrets.hpp` is provided so the project compiles out of the box; update it (or copy from `main/secrets.hpp.example`) before flashing:

```cpp
inline constexpr const char* WIFI_SSID = "YOUR_SSID";
inline constexpr const char* WIFI_PASSWORD = "YOUR_PASSWORD";
inline constexpr const char* AUTH_TOKEN = "";  // empty = auth disabled
```

## Build & Flash (ESP-IDF v5.3.2)

```bash
idf.py set-target esp32
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

## HTTP API (Port 8080)

If `AUTH_TOKEN` is non-empty, all endpoints require `Authorization: Bearer <AUTH_TOKEN>`.

- `GET /status` -> `{"ok":true,"name":"reflex","platform":"esp-idf","machine":"esp32","ip":"...","rssi":-55}`
- `POST /clear` -> Clears OLED -> `{"ok":true,"status":"cleared"}`
- `POST /test` -> Renders `"Hello, World!"` (`y=16`), `hline(0,28,128)`, `"SzaboMakes"` (`y=32`) -> `{"ok":true,"status":"test_pattern_ok"}`
- `POST /text` -> Body `{"title":"...","lines":[...],"invert":false}` (ASCII 32..126, max 16 chars/line, max 5 lines with title or 6 without)
- `POST /bitmap` -> Body `{"bitmap_b64":"...","invert":false}` (base64-encoded 1024-byte `128x64` `MONO_HLSB` bitmap)
