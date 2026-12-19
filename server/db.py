"""SQLite WAL persistence layer for the BRVD Web Console."""
from __future__ import annotations

from contextlib import contextmanager
import sqlite3
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Iterator, Optional

from .parsers import FirmwareMeta, HealthData, TripData

DEFAULT_SETTINGS = {
    "base_odo_km": "0",
    "fuel_factor_k": "1.0",
    "fuel_price_vnd": "21000",
    "log_policy": "errors",       # off | errors | always
    "ota_mode": "confirm",        # confirm | auto_push
    "last_device_sync_at": "",
    "last_device_version": "",
    "last_device_slot": "",
    "last_device_ip": "",
    "last_sync_source": "",
}


def utc_now_iso() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


class Database:
    def __init__(self, db_path: Path) -> None:
        self.db_path = Path(db_path)
        self.db_path.parent.mkdir(parents=True, exist_ok=True)
        self.init_schema()

    @contextmanager
    def connect(self) -> Iterator[sqlite3.Connection]:
        conn = sqlite3.connect(str(self.db_path), timeout=10.0)
        conn.row_factory = sqlite3.Row
        conn.execute("PRAGMA journal_mode=WAL;")
        conn.execute("PRAGMA foreign_keys=ON;")
        conn.execute("PRAGMA busy_timeout=5000;")
        try:
            with conn:
                yield conn
        finally:
            conn.close()

    def init_schema(self) -> None:
        with self.connect() as conn:
            conn.executescript(
                """
                CREATE TABLE IF NOT EXISTS settings (
                    key TEXT PRIMARY KEY,
                    value TEXT NOT NULL,
                    updated_at TEXT NOT NULL
                );

                CREATE TABLE IF NOT EXISTS trips (
                    id INTEGER PRIMARY KEY,
                    distance_m INTEGER NOT NULL,
                    engine_s INTEGER NOT NULL,
                    moving_s INTEGER NOT NULL,
                    fuel_ml INTEGER NOT NULL,
                    fuel_distance_m INTEGER NOT NULL,
                    max_speed_dkmh INTEGER NOT NULL,
                    max_rpm INTEGER NOT NULL,
                    peak_coolant_c INTEGER NOT NULL,
                    flags INTEGER NOT NULL,
                    name TEXT NOT NULL DEFAULT '',
                    note TEXT NOT NULL DEFAULT '',
                    recorded_at TEXT NOT NULL,
                    raw_line TEXT NOT NULL
                );

                CREATE TABLE IF NOT EXISTS health_snapshots (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    dedup_key TEXT NOT NULL UNIQUE,
                    uptime_s INTEGER NOT NULL,
                    source TEXT NOT NULL,
                    mil TEXT NOT NULL,
                    dtc_count TEXT NOT NULL,
                    dtc_status TEXT NOT NULL,
                    dtc_codes TEXT NOT NULL,
                    readiness TEXT NOT NULL,
                    warmups TEXT NOT NULL,
                    dist_clear_km TEXT NOT NULL,
                    dist_mil_km TEXT NOT NULL,
                    fuel_system TEXT NOT NULL,
                    stft_pct TEXT NOT NULL,
                    ltft_pct TEXT NOT NULL,
                    recorded_at TEXT NOT NULL,
                    raw_line TEXT NOT NULL
                );

                CREATE TABLE IF NOT EXISTS fuel_fillups (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    date TEXT NOT NULL,
                    odo_km REAL NOT NULL,
                    distance_km REAL NOT NULL,
                    actual_l REAL NOT NULL,
                    maf_l REAL NOT NULL,
                    price_vnd INTEGER NOT NULL,
                    note TEXT NOT NULL DEFAULT '',
                    created_at TEXT NOT NULL
                );

                CREATE TABLE IF NOT EXISTS raw_logs (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    filename TEXT NOT NULL UNIQUE,
                    size_bytes INTEGER NOT NULL,
                    has_error INTEGER NOT NULL DEFAULT 0,
                    uploaded_at TEXT NOT NULL,
                    stored_path TEXT NOT NULL
                );

                CREATE TABLE IF NOT EXISTS ota_releases (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    version TEXT NOT NULL UNIQUE,
                    filename TEXT NOT NULL,
                    size_bytes INTEGER NOT NULL,
                    sha256 TEXT NOT NULL,
                    idf_ver TEXT NOT NULL,
                    project_name TEXT NOT NULL,
                    note TEXT NOT NULL DEFAULT '',
                    status TEXT NOT NULL DEFAULT 'previous',
                    uploaded_at TEXT NOT NULL
                );

                CREATE TABLE IF NOT EXISTS ota_events (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    version TEXT NOT NULL,
                    event TEXT NOT NULL,
                    detail TEXT NOT NULL DEFAULT '',
                    created_at TEXT NOT NULL
                );
                """
            )
            now = utc_now_iso()
            for key, value in DEFAULT_SETTINGS.items():
                conn.execute(
                    "INSERT OR IGNORE INTO settings (key, value, updated_at) VALUES (?, ?, ?)",
                    (key, value, now),
                )

    def get_settings(self) -> dict[str, str]:
        with self.connect() as conn:
            rows = conn.execute("SELECT key, value FROM settings").fetchall()
        out = dict(DEFAULT_SETTINGS)
        for r in rows:
            out[r["key"]] = r["value"]
        return out

    def set_setting(self, key: str, value: str) -> None:
        now = utc_now_iso()
        with self.connect() as conn:
            conn.execute(
                """
                INSERT INTO settings (key, value, updated_at) VALUES (?, ?, ?)
                ON CONFLICT(key) DO UPDATE SET value=excluded.value, updated_at=excluded.updated_at
                """,
                (key, str(value), now),
            )

    def upsert_trip(self, t: TripData) -> bool:
        """Idempotent upsert keeping any user-edited `name` and `note`."""
        now = utc_now_iso()
        with self.connect() as conn:
            existing = conn.execute("SELECT id FROM trips WHERE id = ?", (t.id,)).fetchone()
            conn.execute(
                """
                INSERT INTO trips (
                    id, distance_m, engine_s, moving_s, fuel_ml, fuel_distance_m,
                    max_speed_dkmh, max_rpm, peak_coolant_c, flags, recorded_at, raw_line
                ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                ON CONFLICT(id) DO UPDATE SET
                    distance_m=excluded.distance_m,
                    engine_s=excluded.engine_s,
                    moving_s=excluded.moving_s,
                    fuel_ml=excluded.fuel_ml,
                    fuel_distance_m=excluded.fuel_distance_m,
                    max_speed_dkmh=excluded.max_speed_dkmh,
                    max_rpm=excluded.max_rpm,
                    peak_coolant_c=excluded.peak_coolant_c,
                    flags=excluded.flags,
                    raw_line=excluded.raw_line
                """,
                (
                    t.id, t.distance_m, t.engine_s, t.moving_s, t.fuel_ml, t.fuel_distance_m,
                    t.max_speed_dkmh, t.max_rpm, t.peak_coolant_c, t.flags, now, t.raw_line,
                ),
            )
            return existing is None

    def update_trip_meta(self, trip_id: int, name: str, note: str) -> bool:
        with self.connect() as conn:
            cur = conn.execute(
                "UPDATE trips SET name = ?, note = ? WHERE id = ?",
                (name.strip()[:80], note.strip()[:240], trip_id),
            )
            return cur.rowcount > 0

    def list_trips(self, limit: int = 200) -> list[dict[str, Any]]:
        with self.connect() as conn:
            rows = conn.execute(
                "SELECT * FROM trips ORDER BY id DESC LIMIT ?", (limit,)
            ).fetchall()
        return [dict(r) for r in rows]

    def max_trip_id(self) -> int:
        with self.connect() as conn:
            row = conn.execute("SELECT COALESCE(MAX(id), 0) AS m FROM trips").fetchone()
        return int(row["m"]) if row else 0

    def insert_health(self, h: HealthData) -> bool:
        now = utc_now_iso()
        with self.connect() as conn:
            cur = conn.execute(
                """
                INSERT OR IGNORE INTO health_snapshots (
                    dedup_key, uptime_s, source, mil, dtc_count, dtc_status, dtc_codes,
                    readiness, warmups, dist_clear_km, dist_mil_km, fuel_system,
                    stft_pct, ltft_pct, recorded_at, raw_line
                ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                """,
                (
                    h.dedup_key(), h.uptime_s, h.source, h.mil, h.dtc_count, h.dtc_status,
                    h.dtc_codes, h.readiness, h.warmups, h.dist_clear_km, h.dist_mil_km,
                    h.fuel_system, h.stft_pct, h.ltft_pct, now, h.raw_line,
                ),
            )
            return cur.rowcount > 0

    def list_health(self, limit: int = 50) -> list[dict[str, Any]]:
        with self.connect() as conn:
            rows = conn.execute(
                "SELECT * FROM health_snapshots ORDER BY id DESC LIMIT ?", (limit,)
            ).fetchall()
        return [dict(r) for r in rows]

    def add_fillup(
        self,
        date: str,
        odo_km: float,
        distance_km: float,
        actual_l: float,
        maf_l: float,
        price_vnd: int,
        note: str = "",
    ) -> int:
        with self.connect() as conn:
            cur = conn.execute(
                """
                INSERT INTO fuel_fillups (date, odo_km, distance_km, actual_l, maf_l, price_vnd, note, created_at)
                VALUES (?, ?, ?, ?, ?, ?, ?, ?)
                """,
                (date.strip()[:20], odo_km, distance_km, actual_l, maf_l, int(price_vnd), note.strip()[:200], utc_now_iso()),
            )
            return int(cur.lastrowid)

    def list_fillups(self, limit: int = 100) -> list[dict[str, Any]]:
        with self.connect() as conn:
            rows = conn.execute(
                "SELECT * FROM fuel_fillups ORDER BY id DESC LIMIT ?", (limit,)
            ).fetchall()
        return [dict(r) for r in rows]

    def upsert_raw_log(self, filename: str, size_bytes: int, has_error: bool, stored_path: str) -> None:
        now = utc_now_iso()
        with self.connect() as conn:
            conn.execute(
                """
                INSERT INTO raw_logs (filename, size_bytes, has_error, uploaded_at, stored_path)
                VALUES (?, ?, ?, ?, ?)
                ON CONFLICT(filename) DO UPDATE SET
                    size_bytes=excluded.size_bytes,
                    has_error=excluded.has_error,
                    uploaded_at=excluded.uploaded_at,
                    stored_path=excluded.stored_path
                """,
                (filename, size_bytes, 1 if has_error else 0, now, stored_path),
            )

    def list_raw_logs(self, limit: int = 50) -> list[dict[str, Any]]:
        with self.connect() as conn:
            rows = conn.execute(
                "SELECT id, filename, size_bytes, has_error, uploaded_at FROM raw_logs ORDER BY id DESC LIMIT ?",
                (limit,),
            ).fetchall()
        return [dict(r) for r in rows]

    def get_raw_log(self, filename: str) -> Optional[dict[str, Any]]:
        with self.connect() as conn:
            row = conn.execute("SELECT * FROM raw_logs WHERE filename = ?", (filename,)).fetchone()
        return dict(row) if row else None

    def upsert_ota_release(self, meta: FirmwareMeta, filename: str, note: str, set_pending: bool = True) -> None:
        now = utc_now_iso()
        with self.connect() as conn:
            if set_pending:
                conn.execute("UPDATE ota_releases SET status = 'previous' WHERE status = 'pending'")
            status = "pending" if set_pending else "previous"
            conn.execute(
                """
                INSERT INTO ota_releases (
                    version, filename, size_bytes, sha256, idf_ver, project_name, note, status, uploaded_at
                ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)
                ON CONFLICT(version) DO UPDATE SET
                    filename=excluded.filename,
                    size_bytes=excluded.size_bytes,
                    sha256=excluded.sha256,
                    idf_ver=excluded.idf_ver,
                    project_name=excluded.project_name,
                    note=excluded.note,
                    status=excluded.status,
                    uploaded_at=excluded.uploaded_at
                """,
                (
                    meta.version, filename, meta.size_bytes, meta.sha256,
                    meta.idf_ver, meta.project_name, note.strip()[:240], status, now,
                ),
            )

    def list_ota_releases(self) -> list[dict[str, Any]]:
        with self.connect() as conn:
            rows = conn.execute("SELECT * FROM ota_releases ORDER BY id DESC").fetchall()
        return [dict(r) for r in rows]

    def get_pending_ota(self) -> Optional[dict[str, Any]]:
        with self.connect() as conn:
            row = conn.execute(
                "SELECT * FROM ota_releases WHERE status = 'pending' ORDER BY id DESC LIMIT 1"
            ).fetchone()
        return dict(row) if row else None

    def set_ota_status(self, version: str, status: str) -> bool:
        with self.connect() as conn:
            if status in ("pending", "running"):
                conn.execute("UPDATE ota_releases SET status = 'previous' WHERE status = ?", (status,))
            cur = conn.execute("UPDATE ota_releases SET status = ? WHERE version = ?", (status, version))
            return cur.rowcount > 0

    def delete_ota_release(self, version: str) -> Optional[str]:
        with self.connect() as conn:
            row = conn.execute("SELECT filename, status FROM ota_releases WHERE version = ?", (version,)).fetchone()
            if not row or row["status"] == "running":
                return None
            conn.execute("DELETE FROM ota_releases WHERE version = ?", (version,))
            return str(row["filename"])

    def log_ota_event(self, version: str, event: str, detail: str = "") -> None:
        with self.connect() as conn:
            conn.execute(
                "INSERT INTO ota_events (version, event, detail, created_at) VALUES (?, ?, ?, ?)",
                (version[:48], event[:48], detail[:240], utc_now_iso()),
            )

    def list_ota_events(self, limit: int = 30) -> list[dict[str, Any]]:
        with self.connect() as conn:
            rows = conn.execute(
                "SELECT * FROM ota_events ORDER BY id DESC LIMIT ?", (limit,)
            ).fetchall()
        return [dict(r) for r in rows]

    def db_size_bytes(self) -> int:
        return self.db_path.stat().st_size if self.db_path.exists() else 0

    def counts(self) -> dict[str, int]:
        with self.connect() as conn:
            return {
                "trips": int(conn.execute("SELECT COUNT(*) FROM trips").fetchone()[0]),
                "health": int(conn.execute("SELECT COUNT(*) FROM health_snapshots").fetchone()[0]),
                "fillups": int(conn.execute("SELECT COUNT(*) FROM fuel_fillups").fetchone()[0]),
                "logs": int(conn.execute("SELECT COUNT(*) FROM raw_logs").fetchone()[0]),
                "releases": int(conn.execute("SELECT COUNT(*) FROM ota_releases").fetchone()[0]),
            }
