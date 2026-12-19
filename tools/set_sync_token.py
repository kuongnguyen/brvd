#!/usr/bin/env python3
"""Safely provisions X-BRVD-Token into ESP32-P4 NVS (namespace 'brvd_sync') over USB serial
without erasing Wi-Fi credentials, BLE bonds, brightness, sleep, or alert settings.

Usage:
  python tools/set_sync_token.py --port COM6 --token brvd_...
  # or read token interactively (hidden from shell history):
  python tools/set_sync_token.py --port COM6
"""
from __future__ import annotations

import argparse
import getpass
import sys
import time


def main() -> int:
    parser = argparse.ArgumentParser(description="Provision BRVD X-BRVD-Token over serial (non-destructive).")
    parser.add_argument("--port", default="COM6", help="Serial port (default: COM6)")
    parser.add_argument("--baud", type=int, default=115200, help="Baud rate (default: 115200)")
    parser.add_argument("--token", default="", help="X-BRVD-Token (omit to prompt securely)")
    parser.add_argument("--timeout", type=float, default=6.0, help="Seconds to wait for confirmation")
    args = parser.parse_args()

    token = args.token.strip() or getpass.getpass("Paste X-BRVD-Token from /var/lib/brvd-console/.device_token: ").strip()
    if len(token) < 16 or len(token) >= 96 or any(ch.isspace() for ch in token):
        print("ERROR: Token length must be 16..95 characters with no whitespace.", file=sys.stderr)
        return 2

    try:
        import serial  # type: ignore
    except ImportError:
        print("ERROR: pyserial is required (run with ESP-IDF venv python or `pip install pyserial`).", file=sys.stderr)
        return 2

    print(f"Opening {args.port} @ {args.baud}...")
    with serial.Serial(args.port, args.baud, timeout=0.25) as ser:
        time.sleep(0.3)
        ser.reset_input_buffer()
        ser.write(f"BRVD_SET_TOKEN {token}\n".encode("ascii"))
        ser.flush()

        deadline = time.time() + args.timeout
        while time.time() < deadline:
            raw = ser.readline()
            if not raw:
                continue
            line = raw.decode("utf-8", errors="replace").strip()
            if "SYNC_TOKEN SAVED" in line:
                print("SUCCESS: Token saved to NVS (brvd_sync/token) and immediate sync queued.")
                return 0
            if "SYNC_TOKEN INVALID" in line:
                print(f"ERROR: Device rejected token: {line}", file=sys.stderr)
                return 1

    print("WARNING: Timed out waiting for SYNC_TOKEN SAVED. Make sure UX6 firmware is booted and serial monitor is closed.", file=sys.stderr)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
