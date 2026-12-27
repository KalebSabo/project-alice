"""Restricted MCP bridge on Medulla for the wearable XIAO ESP32S3 Sense camera.

How it works:
1. This script runs on the Raspberry Pi gateway (`medulla`) inside the backpack.
2. It exposes 3 safe, scoped MCP tools (`cam_status`, `cam_capture`, `cam_led`) over HTTP.
3. Hermes Agent (ALICE) connects to this MCP server over Tailscale using a Bearer token,
   and this bridge forwards only those specific camera requests to the XIAO ESP32S3 over Wi-Fi.
"""
import hmac
import json
import os
import sys
import time
from pathlib import Path

import httpx
import uvicorn
from mcp.server.mcpserver import MCPServer
from mcp.server.transport_security import TransportSecuritySettings
from starlette.responses import JSONResponse
from starlette.types import ASGIApp, Receive, Scope, Send

# Read configuration from environment variables (set in systemd EnvironmentFile or .env)
CAM_BASE_URL = os.environ.get("ALICE_CAM_BASE_URL", "http://192.168.4.2").rstrip("/")
CAM_TOKEN = os.environ.get("ALICE_CAM_BEARER_TOKEN", "")
MCP_HOST = os.environ.get("CAM_MCP_HOST", "127.0.0.1")
MCP_PORT = int(os.environ.get("CAM_MCP_PORT", "8766"))
MCP_TOKEN = os.environ.get("CAM_MCP_TOKEN", "")
CAPTURE_DIR = Path(os.environ.get("CAM_CAPTURE_DIR", str(Path.home() / "alice-cam-captures")))

# Fail closed: refuse to start if either auth token is missing
if not MCP_TOKEN or not CAM_TOKEN:
    print("ERROR: CAM_MCP_TOKEN and ALICE_CAM_BEARER_TOKEN must be set", file=sys.stderr)
    sys.exit(1)

# Create the folder where captured JPEG snapshots will be saved
CAPTURE_DIR.mkdir(parents=True, exist_ok=True)

# Define the MCP server instance; @mcp.tool() functions below become callable by ALICE
mcp = MCPServer(
    name="alice-cam-bridge",
    instructions="Restricted hardware bridge for the wearable XIAO ESP32S3 Sense camera.",
)


@mcp.tool()
async def cam_status() -> str:
    """Check reachability, Wi-Fi RSSI, and memory stats of the XIAO ESP32S3 Sense camera."""
    try:
        # Async HTTP client prevents blocking other requests while waiting on Wi-Fi
        async with httpx.AsyncClient(timeout=5.0) as client:
            r = await client.get(
                f"{CAM_BASE_URL}/health",
                headers={"Authorization": f"Bearer {CAM_TOKEN}"},
            )
            return json.dumps({"ok": r.status_code == 200, "status_code": r.status_code, "body": r.json()})
    except Exception as e:
        return json.dumps({"ok": False, "error": str(e)})


@mcp.tool()
async def cam_capture(size: str = "svga") -> str:
    """Capture an on-demand JPEG snapshot from the wearable XIAO ESP32S3 Sense camera."""
    # Allowlist valid sizes so invalid inputs never reach the microcontroller
    allowed = {"vga", "svga", "xga", "hd", "uxga"}
    if size not in allowed:
        return json.dumps({"ok": False, "error": f"Invalid size '{size}'. Choose from {sorted(allowed)}"})
    try:
        async with httpx.AsyncClient(timeout=15.0) as client:
            r = await client.get(
                f"{CAM_BASE_URL}/capture",
                params={"size": size},
                headers={"Authorization": f"Bearer {CAM_TOKEN}"},
            )
            if r.status_code != 200:
                return json.dumps({"ok": False, "status_code": r.status_code, "error": r.text})
            # Save the JPEG with a Unix timestamp filename
            out_path = CAPTURE_DIR / f"capture_{int(time.time())}.jpg"
            out_path.write_bytes(r.content)
            return json.dumps({"ok": True, "path": str(out_path), "bytes": len(r.content), "size": size})
    except Exception as e:
        return json.dumps({"ok": False, "error": str(e)})


@mcp.tool()
async def cam_led(state: str = "blink") -> str:
    """Control the onboard user LED on the XIAO ESP32S3 Sense ('on', 'off', or 'blink')."""
    if state not in {"on", "off", "blink"}:
        return json.dumps({"ok": False, "error": "state must be on, off, or blink"})
    try:
        async with httpx.AsyncClient(timeout=5.0) as client:
            r = await client.post(
                f"{CAM_BASE_URL}/led",
                params={"state": state},
                headers={"Authorization": f"Bearer {CAM_TOKEN}"},
            )
            return json.dumps({"ok": r.status_code == 200, "status_code": r.status_code})
    except Exception as e:
        return json.dumps({"ok": False, "error": str(e)})


class BearerAuthMiddleware:
    """ASGI middleware that checks 'Authorization: Bearer <MCP_TOKEN>' on every HTTP request."""

    def __init__(self, app: ASGIApp, token: str):
        self.app = app
        self.token = token

    async def __call__(self, scope: Scope, receive: Receive, send: Send) -> None:
        if scope["type"] == "http":
            headers = dict(scope.get("headers", []))
            auth_val = headers.get(b"authorization", b"").decode("utf-8", errors="ignore")
            # Constant-time comparison avoids timing leaks on the secret token
            if not hmac.compare_digest(auth_val, f"Bearer {self.token}"):
                resp = JSONResponse({"error": "Unauthorized"}, status_code=401)
                await resp(scope, receive, send)
                return
        await self.app(scope, receive, send)


def create_app() -> ASGIApp:
    # Restrict which Host headers are accepted (protects against DNS-rebinding attacks)
    security = TransportSecuritySettings(
        enable_dns_rebinding_protection=True,
        allowed_hosts=[f"{MCP_HOST}:*", "medulla:*", "127.0.0.1:*", "localhost:*"],
    )
    # Build the Starlette web app for MCP's Streamable HTTP transport at /mcp
    inner = mcp.streamable_http_app(
        streamable_http_path="/mcp",
        stateless_http=True,
        transport_security=security,
        host=MCP_HOST,
    )
    # Wrap it with Bearer token authentication
    return BearerAuthMiddleware(inner, MCP_TOKEN)


app = create_app()

if __name__ == "__main__":
    uvicorn.run(app, host=MCP_HOST, port=MCP_PORT, log_level="info")
