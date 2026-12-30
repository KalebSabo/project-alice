"""Restricted MCP bridge on Medulla for Bluetooth headphone TTS & STT via Piper, PipeWire, and faster-whisper.

How it works:
1. Runs on `medulla` bound strictly to the Tailscale interface with Bearer token auth.
2. Exposes `audio_status`, `audio_say`, and `audio_listen` (no shell execution).
3. Refuses to play/record if no Bluetooth audio device (`bluez_*`) is connected.
"""
import asyncio
import hmac
import json
import os
import sys
import tempfile
import wave
from pathlib import Path

import numpy as np
import uvicorn
from faster_whisper import WhisperModel
from mcp.server.mcpserver import MCPServer
from mcp.server.transport_security import TransportSecuritySettings
from starlette.responses import JSONResponse
from starlette.types import ASGIApp, Receive, Scope, Send

MCP_HOST = os.environ.get("AUDIO_MCP_HOST", "100.84.2.70")
MCP_PORT = int(os.environ.get("AUDIO_MCP_PORT", "8767"))
MCP_TOKEN = os.environ.get("AUDIO_MCP_TOKEN", "")
PIPER_BIN = os.environ.get("PIPER_BIN", str(Path.home() / "alice-audio/.venv/bin/piper"))
PIPER_MODEL = os.environ.get("PIPER_MODEL", str(Path.home() / "alice-audio/voices/en_US-amy-medium.onnx"))
WHISPER_MODEL = os.environ.get("WHISPER_MODEL", "tiny.en")
XDG_RUNTIME_DIR = os.environ.get("XDG_RUNTIME_DIR", f"/run/user/{os.getuid()}")
LISTENING_WAV = Path(os.environ.get("LISTENING_WAV", str(Path.home() / "alice-audio/listening.wav")))

if not MCP_TOKEN:
    print("ERROR: AUDIO_MCP_TOKEN must be set", file=sys.stderr)
    sys.exit(1)

_audio_lock = asyncio.Lock()
_whisper_model: WhisperModel | None = None

mcp = MCPServer(
    name="alice-audio-bridge",
    instructions="Restricted Bluetooth TTS & STT audio bridge on Medulla using Piper, PipeWire, and faster-whisper.",
)


def _get_whisper() -> WhisperModel:
    global _whisper_model
    if _whisper_model is None:
        _whisper_model = WhisperModel(WHISPER_MODEL, device="cpu", compute_type="int8")
    return _whisper_model


def _sanitize_speech_text(text: str, max_len: int = 500) -> str:
    cleaned = "".join(ch if (32 <= ord(ch) <= 126 or ch in "\n\t") else " " for ch in str(text))
    return " ".join(cleaned.split())[:max_len]


async def _run_pactl(*args: str, timeout: float = 5.0) -> tuple[int, str, str]:
    env = {**os.environ, "XDG_RUNTIME_DIR": XDG_RUNTIME_DIR}
    proc = await asyncio.create_subprocess_exec(
        "pactl", *args,
        stdout=asyncio.subprocess.PIPE,
        stderr=asyncio.subprocess.PIPE,
        env=env,
    )
    stdout, stderr = await asyncio.wait_for(proc.communicate(), timeout=timeout)
    return (
        proc.returncode or 0,
        stdout.decode("utf-8", errors="replace"),
        stderr.decode("utf-8", errors="replace"),
    )


async def _find_bluez_sink() -> str | None:
    _, out, _ = await _run_pactl("list", "sinks", "short")
    for line in out.splitlines():
        parts = line.split("\t")
        if len(parts) >= 2 and "bluez_output" in parts[1]:
            return parts[1].strip()
    return None


async def _find_bluez_source() -> str | None:
    _, out, _ = await _run_pactl("list", "sources", "short")
    for line in out.splitlines():
        parts = line.split("\t")
        if len(parts) >= 2 and "bluez_input" in parts[1]:
            return parts[1].strip()
    return None


async def _find_bluez_card() -> str | None:
    _, out, _ = await _run_pactl("list", "cards", "short")
    for line in out.splitlines():
        parts = line.split("\t")
        if len(parts) >= 2 and "bluez_card" in parts[1]:
            return parts[1].strip()
    return None


async def _synthesize_wav(text: str, wav_path: str) -> tuple[bool, str]:
    p_tts = await asyncio.create_subprocess_exec(
        PIPER_BIN, "--model", PIPER_MODEL, "--output_file", wav_path,
        stdin=asyncio.subprocess.PIPE,
        stdout=asyncio.subprocess.PIPE,
        stderr=asyncio.subprocess.PIPE,
    )
    _, err_tts = await asyncio.wait_for(p_tts.communicate(input=text.encode("utf-8")), timeout=20.0)
    if p_tts.returncode != 0:
        return False, err_tts.decode("utf-8", errors="replace").strip()
    return True, ""


async def _play_wav(sink: str, wav_path: str) -> tuple[bool, str]:
    env = {**os.environ, "XDG_RUNTIME_DIR": XDG_RUNTIME_DIR}
    p_play = await asyncio.create_subprocess_exec(
        "paplay", f"--device={sink}", wav_path,
        stdout=asyncio.subprocess.PIPE,
        stderr=asyncio.subprocess.PIPE,
        env=env,
    )
    _, err_play = await asyncio.wait_for(p_play.communicate(), timeout=30.0)
    if p_play.returncode != 0:
        return False, err_play.decode("utf-8", errors="replace").strip()
    return True, ""


@mcp.tool()
async def audio_status() -> str:
    """Check PipeWire availability and whether Bluetooth headphones are connected."""
    try:
        sink = await _find_bluez_sink()
        card = await _find_bluez_card()
        return json.dumps({
            "ok": sink is not None or card is not None,
            "bluez_card": card,
            "bluez_sink": sink,
            "piper_model": Path(PIPER_MODEL).name,
            "whisper_model": WHISPER_MODEL,
            "model_exists": Path(PIPER_MODEL).exists(),
        })
    except Exception as e:
        return json.dumps({"ok": False, "error": str(e)})


@mcp.tool()
async def audio_say(text: str) -> str:
    """Synthesize speech with Piper TTS and play it to the connected Bluetooth headphones."""
    clean = _sanitize_speech_text(text)
    if not clean:
        return json.dumps({"ok": False, "error": "Empty text after sanitization"})
    if not Path(PIPER_MODEL).exists():
        return json.dumps({"ok": False, "error": f"Piper model missing: {PIPER_MODEL}"})

    async with _audio_lock:
        try:
            sink = await _find_bluez_sink()
            if not sink:
                return json.dumps({"ok": False, "error": "No Bluetooth audio sink connected"})

            with tempfile.NamedTemporaryFile(suffix=".wav", delete=False) as tf:
                wav_path = tf.name

            try:
                ok, err = await _synthesize_wav(clean, wav_path)
                if not ok:
                    return json.dumps({"ok": False, "error": err})
                ok, err = await _play_wav(sink, wav_path)
                if not ok:
                    return json.dumps({"ok": False, "error": err})
                return json.dumps({"ok": True, "sink": sink, "chars": len(clean)})
            finally:
                try:
                    os.unlink(wav_path)
                except OSError:
                    pass
        except Exception as e:
            return json.dumps({"ok": False, "error": str(e)})


@mcp.tool()
async def audio_listen(seconds: int = 5) -> str:
    """Play a 'Listening' prompt, record from the Bluetooth headset mic, and transcribe locally."""
    dur = max(1, min(int(seconds), 20))

    async with _audio_lock:
        card = await _find_bluez_card()
        if not card:
            return json.dumps({"ok": False, "error": "No Bluetooth headset card connected"})

        with tempfile.NamedTemporaryFile(suffix=".wav", delete=False) as tf:
            rec_wav = tf.name

        try:
            # 1. Play crisp "Listening." cue while still in A2DP playback mode
            sink = await _find_bluez_sink()
            if sink and LISTENING_WAV.exists():
                await _play_wav(sink, str(LISTENING_WAV))

            # 2. Switch to HFP/mSBC headset mode so the mic is active
            rc, _, err = await _run_pactl("set-card-profile", card, "headset-head-unit")
            if rc != 0:
                return json.dumps({"ok": False, "error": f"Failed to switch to headset-head-unit: {err.strip()}"})
            await asyncio.sleep(0.8)

            src = await _find_bluez_source()
            if not src:
                await _run_pactl("set-card-profile", card, "a2dp-sink")
                return json.dumps({"ok": False, "error": "Bluetooth mic source not found after profile switch"})

            # 3. Record 16 kHz mono 16-bit PCM WAV using parecord
            env = {**os.environ, "XDG_RUNTIME_DIR": XDG_RUNTIME_DIR}
            p_rec = await asyncio.create_subprocess_exec(
                "parecord",
                f"--device={src}",
                "--rate=16000",
                "--channels=1",
                "--format=s16le",
                "--file-format=wav",
                rec_wav,
                stdout=asyncio.subprocess.PIPE,
                stderr=asyncio.subprocess.PIPE,
                env=env,
            )
            try:
                await asyncio.wait_for(p_rec.communicate(), timeout=float(dur))
            except asyncio.TimeoutError:
                p_rec.terminate()
                try:
                    await asyncio.wait_for(p_rec.wait(), timeout=2.0)
                except asyncio.TimeoutError:
                    p_rec.kill()

            # 4. Restore high-fidelity A2DP playback
            await _run_pactl("set-card-profile", card, "a2dp-sink")

            # 5. Transcribe in thread pool via wave + numpy + faster-whisper
            def _transcribe() -> tuple[str, float]:
                with wave.open(rec_wav, "rb") as wf:
                    frames = wf.readframes(wf.getnframes())
                audio = np.frombuffer(frames, dtype=np.int16).astype(np.float32) / 32768.0
                duration_s = len(audio) / 16000.0
                if duration_s < 0.2:
                    return "", duration_s
                model = _get_whisper()
                segments, _ = model.transcribe(audio, beam_size=1)
                return " ".join(s.text.strip() for s in segments).strip(), duration_s

            transcript, audio_dur = await asyncio.to_thread(_transcribe)
            return json.dumps({
                "ok": True,
                "source": src,
                "duration_s": round(audio_dur, 2),
                "transcript": transcript,
            })
        except Exception as e:
            try:
                await _run_pactl("set-card-profile", card, "a2dp-sink")
            except Exception:
                pass
            return json.dumps({"ok": False, "error": str(e)})
        finally:
            try:
                os.unlink(rec_wav)
            except OSError:
                pass


class BearerAuthMiddleware:
    def __init__(self, app: ASGIApp, token: str):
        self.app = app
        self.token = token

    async def __call__(self, scope: Scope, receive: Receive, send: Send) -> None:
        if scope["type"] == "http":
            headers = dict(scope.get("headers", []))
            auth_val = headers.get(b"authorization", b"").decode("utf-8", errors="ignore")
            if not hmac.compare_digest(auth_val, f"Bearer {self.token}"):
                resp = JSONResponse({"error": "Unauthorized"}, status_code=401)
                await resp(scope, receive, send)
                return
        await self.app(scope, receive, send)


def create_app() -> ASGIApp:
    security = TransportSecuritySettings(
        enable_dns_rebinding_protection=True,
        allowed_hosts=[f"{MCP_HOST}:*", "medulla:*", "127.0.0.1:*", "localhost:*"],
    )
    inner = mcp.streamable_http_app(
        streamable_http_path="/mcp",
        stateless_http=True,
        transport_security=security,
        host=MCP_HOST,
    )
    return BearerAuthMiddleware(inner, MCP_TOKEN)


app = create_app()

if __name__ == "__main__":
    uvicorn.run(app, host=MCP_HOST, port=MCP_PORT, log_level="info")
