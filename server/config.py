"""Configuration for the BRVD Web Console server (mayhome: 192.168.1.11:2205)."""
from __future__ import annotations

import os
import secrets
from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent
DATA_DIR = Path(os.environ.get("BRVD_DATA_DIR", str(BASE_DIR / "data"))).resolve()
DB_PATH = Path(os.environ.get("BRVD_DB_PATH", str(DATA_DIR / "brvd.db"))).resolve()
FIRMWARE_DIR = DATA_DIR / "firmware"
LOGS_DIR = DATA_DIR / "logs"
ATTACHMENTS_DIR = DATA_DIR / "attachments"

HOST = os.environ.get("BRVD_HOST", "0.0.0.0")
PORT = int(os.environ.get("BRVD_PORT", "2205"))

MAX_FIRMWARE_BYTES = 3 * 1024 * 1024   # Option A dual-bank slot size: 3 MB (ota_0 / ota_1)
MAX_LOG_BYTES = 1024 * 1024            # 1 MB cap per uploaded Vgate session log
MAX_ATTACHMENT_BYTES = 10 * 1024 * 1024  # 10 MB cap per receipt/invoice/policy file
SESSION_COOKIE_NAME = "brvd_session"
SESSION_MAX_AGE_SECONDS = 30 * 24 * 3600


def ensure_dirs() -> None:
    DATA_DIR.mkdir(parents=True, exist_ok=True)
    FIRMWARE_DIR.mkdir(parents=True, exist_ok=True)
    LOGS_DIR.mkdir(parents=True, exist_ok=True)
    ATTACHMENTS_DIR.mkdir(parents=True, exist_ok=True)


def _read_or_create_secret(filename: str, env_name: str, generator) -> str:
    env_val = os.environ.get(env_name, "").strip()
    if env_val:
        return env_val
    ensure_dirs()
    path = DATA_DIR / filename
    if path.exists():
        val = path.read_text(encoding="utf-8").strip()
        if val:
            return val
    val = generator()
    path.write_text(val + "\n", encoding="utf-8")
    try:
        os.chmod(path, 0o600)
    except OSError:
        pass
    return val


def get_device_token() -> str:
    return _read_or_create_secret(".device_token", "BRVD_DEVICE_TOKEN", lambda: "brvd_" + secrets.token_hex(24))


def get_admin_password() -> str:
    return _read_or_create_secret(".admin_password", "BRVD_ADMIN_PASSWORD", lambda: secrets.token_urlsafe(12))


def get_session_secret() -> str:
    return _read_or_create_secret(".session_secret", "BRVD_SESSION_SECRET", lambda: secrets.token_hex(32))


def get_gps_token() -> str:
    return _read_or_create_secret(".gps_token", "BRVD_GPS_TOKEN", lambda: "brvd_gps_" + secrets.token_hex(20))
