# pi-oled-mcp-cpp

C++17 MCP Streamable HTTP server for a Raspberry Pi (`aarch64` Ubuntu Server), bridging MCP `POST /mcp` JSON-RPC 2.0 tool calls to the ESP32 SSD1306 OLED HTTP controller.

## Dependencies

- `g++` (C++17, tested for g++ 15.2)
- `cmake` (>= 3.20)
- `ninja-build`
- `libcurl4-openssl-dev`

Fetched automatically via CMake `FetchContent`:
- `nlohmann/json` (`v3.11.3`)
- `yhirose/cpp-httplib` (`v0.18.3`)

## Build

```bash
cmake -B build -G Ninja && cmake --build build
```

Binary output: `build/pi-oled-mcp`

## Environment Variables

| Variable | Required | Default | Description |
| --- | --- | --- | --- |
| `OLED_MCP_TOKEN` | Yes | — | Bearer token required on `/mcp` (exits with code `1` if empty) |
| `OLED_MCP_HOST` | No | `127.0.0.1` | Bind address for the HTTP server |
| `OLED_MCP_PORT` | No | `8765` | Listen port for the HTTP server |
| `ESP32_OLED_URL` | No | `http://esp32.local:8080` | Base URL for the ESP32 OLED HTTP API |
| `ESP32_OLED_TOKEN` | No | `""` | Optional Bearer token sent to the ESP32 |

## Run

```bash
export OLED_MCP_TOKEN="your-secret-token"
./build/pi-oled-mcp
```

## MCP Endpoint & Tools

- `POST /mcp` — Requires `Authorization: Bearer <OLED_MCP_TOKEN>` (constant-time comparison).
  - JSON-RPC 2.0 methods: `initialize`, `notifications/initialized`, `ping`, `tools/list`, `tools/call`.
- `GET /health` — Returns `{"status":"ok"}`.

Exposed tools (ESP32 calls serialized via `std::mutex` over `libcurl`):
- `oled_status` -> `GET /status`
- `oled_clear` -> `POST /clear`
- `oled_test_pattern` -> `POST /test`
- `oled_show_text` (`lines: list[str]`, `title?: str`, `invert?: bool`) -> `POST /text`
- `oled_show_bitmap` (`bitmap_b64: str`, `invert?: bool`) -> `POST /bitmap`
