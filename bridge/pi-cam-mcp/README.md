# Pi Camera MCP Bridge

Restricted HTTP MCP server designed to run on the backpack Raspberry Pi gateway (`pi`) and bridge on-demand snapshot requests over Tailscale to the wearable **ESP32-S3 Camera** node.

## Tools

- `cam_status()` — Checks camera reachability, Wi-Fi RSSI, and free heap/PSRAM.
- `cam_capture(size="svga")` — Captures a fresh JPEG snapshot from `/capture`.
- `cam_led(state="blink")` — Blinks or toggles the wearable's onboard indicator LED.
