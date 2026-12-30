# Medulla Audio MCP Bridge

Restricted HTTP MCP server for `medulla` that speaks text to connected Bluetooth headphones using local **Piper TTS** and **PipeWire** (`paplay`).

## Tools

- `audio_status()` — Verifies PipeWire and checks whether a `bluez_output` sink is connected.
- `audio_say(text)` — Sanitizes text (max 500 chars), synthesizes WAV via Piper (`stdin`), and plays to the Bluetooth sink only.
