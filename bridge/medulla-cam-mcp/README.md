# Medulla Camera MCP Bridge

Restricted HTTP MCP server designed to run on the backpack Raspberry Pi gateway (`medulla`) and bridge on-demand snapshot requests over Tailscale to the wearable **Seeed XIAO ESP32S3 Sense** camera node.

## Tools

- `cam_status()` — Checks camera reachability, Wi-Fi RSSI, and free heap/PSRAM.
- `cam_capture(size="svga")` — Captures a fresh JPEG snapshot from `/capture`.
- `cam_led(state="blink")` — Blinks or toggles the wearable's onboard indicator LED.
