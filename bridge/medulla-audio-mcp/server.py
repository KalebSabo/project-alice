"""Restricted MCP bridge on Medulla for Bluetooth headphone TTS audio via Piper + PipeWire.

How it works:
1. Runs on `medulla` bound strictly to the Tailscale interface with Bearer token auth.
2. Exposes only `audio_status` and `audio_say` (no shell execution; text is piped via stdin).
3. Refuses to play if no Bluetooth audio sink (`bluez_output.*`) is connected.
"""
import asyncio
import hmac
import json
import os
import sys
import tempfile
from pathlib import Path

import uvicorn
from mcp.server.mcpserver import MCPServer
from mcp.server.transport_security import TransportSecuritySettings
from starlette.responses import JSONResponse
from starlette.types import ASGIApp, Receive, Scope, Send

MCP_HOST = os.environ.get("AUDIO_MCP_HOST", "100.84.2.70")
MCP_PORT = int(os.environ.get("AUDIO_MCP_PORT", "8767"))
MCP_TOKEN = os.environ.get("AUDIO_MCP_TOKEN", "")
PIPER_BIN = os.environ.get("PIPER_BIN", str(Path.home() / "alice-audio/.venv/bin/piper"))
PIPER_MODEL = os.environ.get("PIPER_MODEL", str(Path.home() / "alice-audio/voices/en_US-amy-medium.onnx"))
XDG_RUNTIME_DIR = os.environ.get("XDG_RUNTIME_DIR", f"/run/user/{os.getuid()}")

if not MCP_TOKEN:
    print("ERROR: AUDIO_MCP_TOKEN must be set", file=sys.stderr)
    sys.exit(1)

_audio_lock = asyncio.Lock()

mcp = MCPServer(
    name="alice-audio-bridge",
    instructions="Restricted Bluetooth TTS audio bridge on Medulla using Piper + PipeWire.",
)


def _sanitize_speech_text(text: str, max_len: int = 500) -> str:
    cleaned = "".join(ch if (32 <= ord(ch) <= 126 or ch in "\n\t") else " " for ch in str(text))
    return " ".join(cleaned.split())[:max_len]


async def _find_bluez_sink() -> str | None:
    env = {**os.environ, "XDG_RUNTIME_DIR": XDG_RUNTIME_DIR}
    proc = await asyncio.create_subprocess_exec(
        "pactl", "list", "sinks", "short",
        stdout=asyncio.subprocess.PIPE,
        stderr=asyncio.subprocess.PIPE,
        env=env,
    )
    stdout, _ = await asyncio.wait_for(proc.communicate(), timeout=5.0)
    for line in stdout.decode("utf-8", errors="replace").splitlines():
        parts = line.split("\t")
        if len(parts) >= 2 and "bluez_output" in parts[1]:
            return parts[1].strip()
    return None


@mcp.tool()
async def audio_status() -> str:
    """Check PipeWire availability and whether Bluetooth headphones are connected."""
    try:
        sink = await _find_bluez_sink()
        return json.dumps({
            "ok": sink is not None,
            "bluez_sink": sink,
            "piper_model": Path(PIPER_MODEL).name,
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

            env = {**os.environ, "XDG_RUNTIME_DIR": XDG_RUNTIME_DIR}
            with tempfile.NamedTemporaryFile(suffix=".wav", delete=False) as tf:
                wav_path = tf.name

            try:
                p_tts = await asyncio.create_subprocess_exec(
                    PIPER_BIN, "--model", PIPER_MODEL, "--output_file", wav_path,
                    stdin=asyncio.subprocess.PIPE,
                    stdout=asyncio.subprocess.PIPE,
                    stderr=asyncio.subprocess.PIPE,
                )
                _, err_tts = await asyncio.wait_for(p_tts.communicate(input=clean.encode("utf-8")), timeout=20.0)
                if p_tts.returncode != 0:
                    return json.dumps({"ok": False, "error": err_tts.decode("utf-8", errors="replace").strip()})

                p_play = await asyncio.create_subprocess_exec(
                    "paplay", f"--device={sink}", wav_path,
                    stdout=asyncio.subprocess.PIPE,
                    stderr=asyncio.subprocess.PIPE,
                    env=env,
                )
                _, err_play = await asyncio.wait_for(p_play.communicate(), timeout=30.0)
                if p_play.returncode != 0:
                    return json.dumps({"ok": False, "error": err_play.decode("utf-8", errors="replace").strip()})

                return json.dumps({"ok": True, "sink": sink, "chars": len(clean)})
            finally:
                try:
                    os.unlink(wav_path)
                except OSError:
                    pass
        except Exception as e:
            return json.dumps({"ok": False, "error": str(e)})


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
