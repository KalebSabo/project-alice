# Medulla Audio MCP Bridge

Restricted HTTP MCP server for `medulla` that provides two-way Bluetooth headphone voice via local **Piper TTS**, **PipeWire**, and **faster-whisper**.

## Tools

- `audio_status()` — Verifies PipeWire and checks whether a `bluez_output` sink / `bluez_card` is connected.
- `audio_say(text)` — Sanitizes text (max 500 chars), synthesizes WAV via Piper (`stdin`), and plays to the Bluetooth sink only.
- `audio_listen(seconds=5)` — Plays a `"Listening."` audio cue, switches the headset to `headset-head-unit` (mSBC), records via `parecord`, restores `a2dp-sink`, and transcribes locally with `faster-whisper`.
