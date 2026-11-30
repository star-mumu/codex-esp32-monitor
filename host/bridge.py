#!/usr/bin/env python3
"""Forward Codex account limit snapshots to the dashboard over USB."""
import argparse
import json
import queue
import shutil
import subprocess
import sys
import threading
import time
import datetime
import urllib.request
from pathlib import Path

try:
    import serial
except ImportError:
    sys.exit("Missing pyserial. Install it with: python3 -m pip install pyserial")


class AppServer:
    def __init__(self, executable):
        self.proc = subprocess.Popen([executable, "app-server"], stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, text=True, bufsize=1)
        self.messages = queue.Queue()
        self.next_id = 0
        threading.Thread(target=self._read, daemon=True).start()
        try:
            self.request("initialize", {"clientInfo": {"name": "codex_usb_dashboard",
                         "title": "Codex USB dashboard", "version": "1.0.0"}})
            self.send({"method": "initialized"})
        except Exception:
            self.close()
            raise

    def _read(self):
        for line in self.proc.stdout:
            try:
                self.messages.put(json.loads(line))
            except json.JSONDecodeError:
                continue
        self.messages.put(None)

    def send(self, message):
        self.proc.stdin.write(json.dumps(message, separators=(",", ":")) + "\n")
        self.proc.stdin.flush()

    def request(self, method, params=None):
        self.next_id += 1
        request_id = self.next_id
        message = {"id": request_id, "method": method}
        if params is not None:
            message["params"] = params
        self.send(message)
        deadline = time.monotonic() + 15
        while True:
            try:
                msg = self.messages.get(timeout=max(0.01, deadline - time.monotonic()))
            except queue.Empty as exc:
                raise TimeoutError(f"{method} timed out") from exc
            if msg is None:
                raise RuntimeError("Codex app-server exited")
            if msg.get("id") == request_id:
                if "error" in msg:
                    raise RuntimeError(f"{method}: {msg['error'].get('message', 'failed')}")
                return msg.get("result", {})

    def close(self):
        self.proc.terminate()
        try:
            self.proc.wait(timeout=3)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()


def window(value):
    if not isinstance(value, dict):
        return None
    used, minutes = value.get("usedPercent"), value.get("windowDurationMins")
    if isinstance(used, (int, float)) and isinstance(minutes, (int, float)):
        return {"used": round(used), "minutes": int(minutes)}
    return None


def approval_observed(path):
    """Return whether an observed turn requested permission and has not ended.

    PostToolUse is deliberately not a resolution event: another concurrent tool
    in the same turn can finish while an approval is still pending.
    """
    pending = set()
    try:
        with path.open(encoding="utf-8") as events:
            for line in events:
                try:
                    event = json.loads(line)
                except json.JSONDecodeError:
                    continue
                key = (event.get("session_id"), event.get("turn_id"))
                if not all(isinstance(part, str) and part for part in key):
                    continue
                if event.get("event") == "PermissionRequest":
                    pending.add(key)
                elif event.get("event") in ("Stop", "Interrupt"):
                    pending.discard(key)
        return bool(pending)
    except OSError:
        return None


def loaded_status(server):
    ids, cursor = [], None
    while True:
        params = {"cursor": cursor} if cursor else {}
        page = server.request("thread/loaded/list", params)
        ids.extend(page.get("data", []))
        cursor = page.get("nextCursor")
        if not cursor:
            break
    if not ids:
        return "No loaded sessions"
    states = []
    for thread_id in ids:
        thread = server.request("thread/read", {"threadId": thread_id}).get("thread", {})
        states.append(thread.get("status", {}))
    if any("waitingOnApproval" in state.get("activeFlags", []) for state in states):
        return "Waiting for approval"
    if any(state.get("type") == "systemError" for state in states):
        return "Session error"
    if any(state.get("type") == "active" for state in states):
        return "Codex working"
    if all(state.get("type") == "idle" for state in states):
        return "Codex idle"
    return "Status unavailable"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="USB serial port, e.g. /dev/cu.usbmodem1101")
    parser.add_argument("--monitor", default="http://127.0.0.1:4201/api/snapshot")
    parser.add_argument("--interval", type=int, default=1)
    parser.add_argument("--hook-log", type=Path, default=Path(__file__).with_name("hook-probe.jsonl"))
    args = parser.parse_args()
    if args.interval < 1:
        parser.error("--interval must be at least 1 second")
    with serial.Serial(args.port, 115200, timeout=1, write_timeout=2) as device:
        while True:
            try:
                with urllib.request.urlopen(args.monitor, timeout=4) as response:
                    data = json.load(response)
                sessions = data["activeSessions"]
                if not isinstance(sessions, list):
                    raise ValueError("invalid active sessions")
                starts = []
                for session in sessions:
                    value = session.get("lastTurnStartedAt")
                    if value:
                        try:
                            starts.append(datetime.datetime.fromisoformat(value.replace("Z", "+00:00")).timestamp())
                        except (ValueError, AttributeError):
                            pass
                limits = data.get("codexUsage", {}).get("primaryLimit") or {}
                snapshot = {"primary": window(limits.get("primary")),
                            "secondary": window(limits.get("secondary")),
                            "active": len(sessions),
                            "elapsed": max(0, int(time.time() - min(starts))) if starts else None}
            except (OSError, ValueError, KeyError, TypeError) as error:
                print(f"Monitor unavailable: {error}", file=sys.stderr)
                snapshot = {"primary": None, "secondary": None, "active": None, "elapsed": None}
            snapshot["approval"] = approval_observed(args.hook_log)
            device.write((json.dumps(snapshot, separators=(",", ":")) + "\n").encode())
            time.sleep(args.interval)


if __name__ == "__main__":
    main()
