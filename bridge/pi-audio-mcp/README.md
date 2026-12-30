# Pi Audio MCP Bridge

Restricted HTTP MCP server for `pi` (Raspberry Pi) that provides two-way Bluetooth headphone voice via local **Piper TTS**, **PipeWire**, **faster-whisper**, and **AVRCP** earbud button triggers.

## Tools

- `audio_status()` — Verifies PipeWire, Bluetooth headset card/sink, and AVRCP button listener.
- `audio_say(text)` — Sanitizes text (max 500 chars), synthesizes WAV via Piper (`stdin`), and plays to the Bluetooth sink only.
- `audio_listen(seconds=5)` — Plays a `"Listening."` audio cue, switches the headset to `headset-head-unit` (mSBC), records via `parecord`, restores `a2dp-sink`, and transcribes locally with `faster-whisper`.
- `audio_get_voice_command(wait_seconds=0)` — Returns the latest earbud-button (`KEY_PLAYCD` / `KEY_PAUSECD`) triggered transcript, or waits up to 60s for a press.
