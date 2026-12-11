#!/usr/bin/env python3
"""
apex_mock_bridge.py - WebSocket bridge (ws://127.0.0.1:9092/apex) for QNX Apex-SDV Cockpit.
Supports --offline-mock (host preview without QEMU) or live QNX QEMU SSH polling (/dev/vehicle/state).
QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
"""
import argparse
import asyncio
import base64
import hashlib
import json
import subprocess

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


def ws_accept_key(key: str) -> str:
    digest = hashlib.sha1((key.strip() + GUID).encode("utf-8")).digest()
    return base64.b64encode(digest).decode("ascii")


def encode_ws_text(payload: str) -> bytes:
    data = payload.encode("utf-8")
    n = len(data)
    if n < 126:
        header = bytes([0x81, n])
    elif n < 65536:
        header = bytes([0x81, 126]) + n.to_bytes(2, "big")
    else:
        header = bytes([0x81, 127]) + n.to_bytes(8, "big")
    return header + data


async def read_qnx_vehicle_state(ssh_host: str, ssh_port: int) -> dict | None:
    cmd = [
        "ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=1",
        "-p", str(ssh_port), f"qnxuser@{ssh_host}",
        "cat /dev/vehicle/state 2>/dev/null || true",
    ]
    proc = await asyncio.create_subprocess_exec(
        *cmd, stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.DEVNULL
    )
    out, _ = await proc.communicate()
    text = out.decode("utf-8", errors="ignore").strip()
    if text.startswith("{"):
        try:
            return json.loads(text)
        except json.JSONDecodeError:
            return None
    return None


async def handle_client(reader: asyncio.StreamReader, writer: asyncio.StreamWriter, args: argparse.Namespace) -> None:
    try:
        req = await reader.readuntil(b"\r\n\r\n")
        headers = req.decode("utf-8", errors="ignore").splitlines()
        ws_key = ""
        for h in headers:
            if h.lower().startswith("sec-websocket-key:"):
                ws_key = h.split(":", 1)[1].strip()
        if not ws_key:
            writer.close()
            return

        resp = (
            "HTTP/1.1 101 Switching Protocols\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            f"Sec-WebSocket-Accept: {ws_accept_key(ws_key)}\r\n\r\n"
        )
        writer.write(resp.encode("ascii"))
        await writer.drain()

        tick = 1000
        while True:
            tick += 1
            if not args.offline_mock:
                st = await read_qnx_vehicle_state(args.ssh_host, args.ssh_port)
                if st:
                    st.setdefault("vlm_surface", f"{st.get('surface', 'DRY_TARMAC')} (0.94)")
                    st.setdefault("vlm_latency_ms", 1420)
                    st.setdefault("rt_loop_jitter_us", 135)
                    writer.write(encode_ws_text(json.dumps({"vehicle": st})))
                    await writer.drain()
            else:
                mock_msg = {
                    "vehicle": {
                        "tick_100hz": tick,
                        "speed_kph": 78.0,
                        "surface": "DRY_TARMAC",
                        "slip_ratio": 0.04,
                        "inverter_c": 64.0,
                        "coolant_c": 58.0,
                        "pump_alive": True,
                        "torque_split_front": 0.30,
                        "regen_pct": 0.70,
                        "hvac_kw": 2.4,
                        "headlights_on": True,
                        "limp_active": False,
                        "vlm_surface": "DRY_TARMAC (0.94)",
                        "vlm_latency_ms": 1420,
                        "rt_loop_jitter_us": 136,
                    }
                }
                writer.write(encode_ws_text(json.dumps(mock_msg)))
                await writer.drain()
            await asyncio.sleep(0.5)
    except Exception:
        pass
    finally:
        writer.close()


async def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", type=int, default=9092)
    parser.add_argument("--offline-mock", action="store_true")
    parser.add_argument("--ssh-host", default="127.0.0.1")
    parser.add_argument("--ssh-port", type=int, default=2222)
    args = parser.parse_args()

    server = await asyncio.start_server(lambda r, w: handle_client(r, w, args), "127.0.0.1", args.port)
    print(f"[apex_bridge] ws://127.0.0.1:{args.port}/apex (offline_mock={args.offline_mock})")
    async with server:
        await server.serve_forever()


if __name__ == "__main__":
    asyncio.run(main())
