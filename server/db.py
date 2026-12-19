"""SQLite WAL persistence layer for the BRVD Web Console."""
from __future__ import annotations

from contextlib import contextmanager
import math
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
    "last_vehicle_snapshot": "",
}


def utc_now_iso() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def haversine_km(lat1: float, lon1: float, lat2: float, lon2: float) -> float:
    r = 6371.0
    p1, p2 = math.radians(lat1), math.radians(lat2)
    dp = math.radians(lat2 - lat1)
    dl = math.radians(lon2 - lon1)
    a = math.sin(dp / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl / 2) ** 2
    return 2 * r * math.asin(min(1.0, math.sqrt(a)))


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

                CREATE TABLE IF NOT EXISTS vehicle_expenses (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    category TEXT NOT NULL,
                    date TEXT NOT NULL,
                    title TEXT NOT NULL,
                    amount_vnd INTEGER NOT NULL,
                    odo_km REAL,
                    next_due_date TEXT NOT NULL DEFAULT '',
                    note TEXT NOT NULL DEFAULT '',
                    attachment_name TEXT NOT NULL DEFAULT '',
                    attachment_path TEXT NOT NULL DEFAULT '',
                    attachment_mime TEXT NOT NULL DEFAULT '',
                    attachment_size INTEGER NOT NULL DEFAULT 0,
                    dedup_key TEXT NOT NULL DEFAULT '',
                    created_at TEXT NOT NULL
                );

                CREATE TABLE IF NOT EXISTS expense_attachments (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    expense_id INTEGER NOT NULL,
                    filename TEXT NOT NULL,
                    stored_path TEXT NOT NULL,
                    mime TEXT NOT NULL,
                    size_bytes INTEGER NOT NULL,
                    uploaded_at TEXT NOT NULL,
                    FOREIGN KEY (expense_id) REFERENCES vehicle_expenses(id) ON DELETE CASCADE
                );

                CREATE TABLE IF NOT EXISTS gps_points (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    tst INTEGER NOT NULL,
                    lat REAL NOT NULL,
                    lon REAL NOT NULL,
                    vel_kmh REAL,
                    acc_m REAL,
                    source TEXT NOT NULL DEFAULT 'owntracks',
                    created_at TEXT NOT NULL,
                    UNIQUE(tst, lat, lon)
                );
                CREATE INDEX IF NOT EXISTS idx_gps_points_tst ON gps_points(tst);

                CREATE TABLE IF NOT EXISTS trip_points (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    trip_id INTEGER NOT NULL,
                    seq INTEGER NOT NULL,
                    lat REAL NOT NULL,
                    lon REAL NOT NULL,
                    tst INTEGER NOT NULL DEFAULT 0,
                    vel_kmh REAL,
                    UNIQUE(trip_id, seq),
                    FOREIGN KEY (trip_id) REFERENCES trips(id) ON DELETE CASCADE
                );
                """
            )
            # Non-destructive column upgrades for existing brvd.db created before attachments/import
            existing_cols = {
                row["name"] for row in conn.execute("PRAGMA table_info(vehicle_expenses)").fetchall()
            }
            for col_name, col_def in (
                ("attachment_name", "TEXT NOT NULL DEFAULT ''"),
                ("attachment_path", "TEXT NOT NULL DEFAULT ''"),
                ("attachment_mime", "TEXT NOT NULL DEFAULT ''"),
                ("attachment_size", "INTEGER NOT NULL DEFAULT 0"),
                ("dedup_key", "TEXT NOT NULL DEFAULT ''"),
            ):
                if col_name not in existing_cols:
                    conn.execute(f"ALTER TABLE vehicle_expenses ADD COLUMN {col_name} {col_def}")
            # Migrate any legacy single-file attachment into expense_attachments (idempotent)
            legacy_rows = conn.execute(
                "SELECT id, attachment_name, attachment_path, attachment_mime, attachment_size, created_at "
                "FROM vehicle_expenses WHERE attachment_path != ''"
            ).fetchall()
            for lr in legacy_rows:
                has_any = conn.execute(
                    "SELECT 1 FROM expense_attachments WHERE expense_id = ? LIMIT 1", (lr["id"],)
                ).fetchone()
                if not has_any:
                    conn.execute(
                        "INSERT INTO expense_attachments (expense_id, filename, stored_path, mime, size_bytes, uploaded_at) "
                        "VALUES (?, ?, ?, ?, ?, ?)",
                        (lr["id"], lr["attachment_name"] or "file", lr["attachment_path"], lr["attachment_mime"] or "application/octet-stream", int(lr["attachment_size"] or 0), lr["created_at"]),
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

    def add_expense(
        self,
        category: str,
        date: str,
        title: str,
        amount_vnd: int,
        odo_km: Optional[float] = None,
        next_due_date: str = "",
        note: str = "",
        attachment_name: str = "",
        attachment_path: str = "",
        attachment_mime: str = "",
        attachment_size: int = 0,
        dedup_key: str = "",
    ) -> int:
        with self.connect() as conn:
            cur = conn.execute(
                """
                INSERT INTO vehicle_expenses (
                    category, date, title, amount_vnd, odo_km, next_due_date, note,
                    attachment_name, attachment_path, attachment_mime, attachment_size,
                    dedup_key, created_at
                ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                """,
                (
                    category.strip(),
                    date.strip()[:20],
                    title.strip()[:120],
                    int(amount_vnd),
                    odo_km,
                    next_due_date.strip()[:20],
                    note.strip()[:240],
                    attachment_name.strip()[:160],
                    attachment_path.strip()[:120],
                    attachment_mime.strip()[:80],
                    int(attachment_size),
                    dedup_key.strip()[:48],
                    utc_now_iso(),
                ),
            )
            return int(cur.lastrowid)

    def get_expense(self, expense_id: int) -> Optional[dict[str, Any]]:
        with self.connect() as conn:
            row = conn.execute("SELECT * FROM vehicle_expenses WHERE id = ?", (expense_id,)).fetchone()
        return dict(row) if row else None

    def set_expense_attachment(
        self,
        expense_id: int,
        name: str,
        path: str,
        mime: str,
        size: int,
    ) -> Optional[str]:
        with self.connect() as conn:
            old = conn.execute("SELECT attachment_path FROM vehicle_expenses WHERE id = ?", (expense_id,)).fetchone()
            if not old:
                return None
            conn.execute(
                """
                UPDATE vehicle_expenses
                SET attachment_name = ?, attachment_path = ?, attachment_mime = ?, attachment_size = ?
                WHERE id = ?
                """,
                (name.strip()[:160], path.strip()[:120], mime.strip()[:80], int(size), expense_id),
            )
            return str(old["attachment_path"] or "")

    def expense_dedup_exists(self, dedup_key: str) -> bool:
        if not dedup_key:
            return False
        with self.connect() as conn:
            row = conn.execute(
                "SELECT 1 FROM vehicle_expenses WHERE dedup_key = ? LIMIT 1", (dedup_key,)
            ).fetchone()
        return row is not None

    def add_expense_attachment(
        self,
        expense_id: int,
        filename: str,
        stored_path: str,
        mime: str,
        size_bytes: int,
    ) -> int:
        with self.connect() as conn:
            cur = conn.execute(
                """
                INSERT INTO expense_attachments (expense_id, filename, stored_path, mime, size_bytes, uploaded_at)
                VALUES (?, ?, ?, ?, ?, ?)
                """,
                (expense_id, filename.strip()[:160], stored_path.strip()[:120], mime.strip()[:80], int(size_bytes), utc_now_iso()),
            )
            return int(cur.lastrowid)

    def count_expense_attachments(self, expense_id: int) -> int:
        with self.connect() as conn:
            row = conn.execute("SELECT COUNT(*) FROM expense_attachments WHERE expense_id = ?", (expense_id,)).fetchone()
        return int(row[0]) if row else 0

    def list_expense_attachments(self, expense_id: int) -> list[dict[str, Any]]:
        with self.connect() as conn:
            rows = conn.execute(
                "SELECT id, expense_id, filename, mime, size_bytes, uploaded_at "
                "FROM expense_attachments WHERE expense_id = ? ORDER BY id ASC",
                (expense_id,),
            ).fetchall()
        return [dict(r) for r in rows]

    def get_attachment(self, att_id: int) -> Optional[dict[str, Any]]:
        with self.connect() as conn:
            row = conn.execute("SELECT * FROM expense_attachments WHERE id = ?", (att_id,)).fetchone()
        return dict(row) if row else None

    def delete_attachment(self, att_id: int) -> tuple[bool, str]:
        with self.connect() as conn:
            row = conn.execute("SELECT stored_path FROM expense_attachments WHERE id = ?", (att_id,)).fetchone()
            if not row:
                return False, ""
            conn.execute("DELETE FROM expense_attachments WHERE id = ?", (att_id,))
            return True, str(row["stored_path"] or "")

    def list_expenses(self, category: Optional[str] = None, limit: int = 200) -> list[dict[str, Any]]:
        with self.connect() as conn:
            if category:
                rows = conn.execute(
                    "SELECT id, category, date, title, amount_vnd, odo_km, next_due_date, note, "
                    "attachment_name, attachment_mime, attachment_size, created_at "
                    "FROM vehicle_expenses WHERE category = ? ORDER BY date DESC, id DESC LIMIT ?",
                    (category, limit),
                ).fetchall()
            else:
                rows = conn.execute(
                    "SELECT id, category, date, title, amount_vnd, odo_km, next_due_date, note, "
                    "attachment_name, attachment_mime, attachment_size, created_at "
                    "FROM vehicle_expenses ORDER BY date DESC, id DESC LIMIT ?",
                    (limit,),
                ).fetchall()
            out = [dict(r) for r in rows]
            if out:
                ids = [r["id"] for r in out]
                placeholders = ",".join("?" for _ in ids)
                att_rows = conn.execute(
                    f"SELECT id, expense_id, filename, mime, size_bytes, uploaded_at "
                    f"FROM expense_attachments WHERE expense_id IN ({placeholders}) ORDER BY id ASC",
                    ids,
                ).fetchall()
                by_exp: dict[int, list[dict[str, Any]]] = {}
                for ar in att_rows:
                    by_exp.setdefault(ar["expense_id"], []).append(dict(ar))
                for r in out:
                    r["attachments"] = by_exp.get(r["id"], [])
            return out

    def delete_expense(self, expense_id: int) -> tuple[bool, list[str]]:
        with self.connect() as conn:
            row = conn.execute("SELECT attachment_path FROM vehicle_expenses WHERE id = ?", (expense_id,)).fetchone()
            if not row:
                return False, []
            paths: list[str] = []
            if row["attachment_path"]:
                paths.append(str(row["attachment_path"]))
            for ar in conn.execute("SELECT stored_path FROM expense_attachments WHERE expense_id = ?", (expense_id,)).fetchall():
                if ar["stored_path"] and str(ar["stored_path"]) not in paths:
                    paths.append(str(ar["stored_path"]))
            conn.execute("DELETE FROM vehicle_expenses WHERE id = ?", (expense_id,))
            return True, paths

    def delete_fillup(self, fillup_id: int) -> bool:
        with self.connect() as conn:
            cur = conn.execute("DELETE FROM fuel_fillups WHERE id = ?", (fillup_id,))
            return cur.rowcount > 0

    def insert_gps_point(
        self,
        tst: int,
        lat: float,
        lon: float,
        vel_kmh: Optional[float] = None,
        acc_m: Optional[float] = None,
        source: str = "owntracks",
    ) -> bool:
        """Idempotent insert for a raw phone GPS point."""
        now = utc_now_iso()
        with self.connect() as conn:
            cur = conn.execute(
                """
                INSERT OR IGNORE INTO gps_points (tst, lat, lon, vel_kmh, acc_m, source, created_at)
                VALUES (?, ?, ?, ?, ?, ?, ?)
                """,
                (int(tst), round(float(lat), 6), round(float(lon), 6), vel_kmh, acc_m, source[:24], now),
            )
            return cur.rowcount > 0

    def get_gps_status(self) -> dict[str, Any]:
        with self.connect() as conn:
            cnt = int(conn.execute("SELECT COUNT(*) FROM gps_points").fetchone()[0])
            latest = conn.execute("SELECT tst, created_at FROM gps_points ORDER BY tst DESC LIMIT 1").fetchone()
            return {
                "point_count": cnt,
                "latest_tst": int(latest["tst"]) if latest else 0,
                "latest_at": latest["created_at"] if latest else "",
            }

    def list_gps_segments(
        self,
        from_tst: Optional[int] = None,
        to_tst: Optional[int] = None,
        gap_s: int = 300,
        min_points: int = 2,
        limit: int = 30,
    ) -> list[dict[str, Any]]:
        """Group raw gps_points into contiguous movement segments split by gap_s seconds."""
        clauses: list[str] = []
        params: list[Any] = []
        if from_tst is not None:
            clauses.append("tst >= ?")
            params.append(int(from_tst))
        if to_tst is not None:
            clauses.append("tst <= ?")
            params.append(int(to_tst))
        where = f"WHERE {' AND '.join(clauses)}" if clauses else ""
        with self.connect() as conn:
            rows = conn.execute(
                f"SELECT tst, lat, lon, vel_kmh FROM gps_points {where} ORDER BY tst ASC",
                params,
            ).fetchall()

        if not rows:
            return []

        raw_segments: list[list[sqlite3.Row]] = []
        cur: list[sqlite3.Row] = [rows[0]]
        for r in rows[1:]:
            if int(r["tst"]) - int(cur[-1]["tst"]) > gap_s:
                if len(cur) >= min_points:
                    raw_segments.append(cur)
                cur = [r]
            else:
                cur.append(r)
        if len(cur) >= min_points:
            raw_segments.append(cur)

        out: list[dict[str, Any]] = []
        for seg in reversed(raw_segments[-limit:]):
            dist_km = 0.0
            max_kmh = 0.0
            for i in range(1, len(seg)):
                dist_km += haversine_km(
                    float(seg[i - 1]["lat"]),
                    float(seg[i - 1]["lon"]),
                    float(seg[i]["lat"]),
                    float(seg[i]["lon"]),
                )
            for p in seg:
                v = p["vel_kmh"]
                if v is not None and float(v) > max_kmh:
                    max_kmh = float(v)
            start_tst = int(seg[0]["tst"])
            end_tst = int(seg[-1]["tst"])
            out.append(
                {
                    "start_tst": start_tst,
                    "end_tst": end_tst,
                    "duration_s": max(0, end_tst - start_tst),
                    "point_count": len(seg),
                    "distance_km": round(dist_km, 2),
                    "max_kmh": round(max_kmh, 1),
                }
            )
        return out

    def assign_gps_range_to_trip(self, trip_id: int, start_tst: int, end_tst: int) -> dict[str, Any]:
        """Copy raw gps_points within [start_tst, end_tst] into trip_points (idempotent overwrite)."""
        with self.connect() as conn:
            exists = conn.execute("SELECT id FROM trips WHERE id = ?", (trip_id,)).fetchone()
            if not exists:
                raise KeyError("trip_not_found")
            pts = conn.execute(
                "SELECT tst, lat, lon, vel_kmh FROM gps_points WHERE tst >= ? AND tst <= ? ORDER BY tst ASC",
                (int(start_tst), int(end_tst)),
            ).fetchall()
            if len(pts) < 2:
                raise ValueError("Cần ít nhất 2 điểm GPS trong khoảng thời gian đã chọn.")
            conn.execute("DELETE FROM trip_points WHERE trip_id = ?", (trip_id,))
            conn.executemany(
                "INSERT INTO trip_points (trip_id, seq, lat, lon, tst, vel_kmh) VALUES (?, ?, ?, ?, ?, ?)",
                [(trip_id, i, float(p["lat"]), float(p["lon"]), int(p["tst"]), p["vel_kmh"]) for i, p in enumerate(pts)],
            )
        dist_km = sum(
            haversine_km(float(pts[i - 1]["lat"]), float(pts[i - 1]["lon"]), float(pts[i]["lat"]), float(pts[i]["lon"]))
            for i in range(1, len(pts))
        )
        return {"point_count": len(pts), "distance_km": round(dist_km, 2)}

    def get_trip_track(self, trip_id: int) -> dict[str, Any]:
        with self.connect() as conn:
            rows = conn.execute(
                "SELECT seq, lat, lon, tst, vel_kmh FROM trip_points WHERE trip_id = ? ORDER BY seq ASC",
                (trip_id,),
            ).fetchall()
        pts = [
            {
                "lat": float(r["lat"]),
                "lon": float(r["lon"]),
                "tst": int(r["tst"]),
                "vel_kmh": float(r["vel_kmh"]) if r["vel_kmh"] is not None else None,
            }
            for r in rows
        ]
        dist_km = sum(
            haversine_km(pts[i - 1]["lat"], pts[i - 1]["lon"], pts[i]["lat"], pts[i]["lon"])
            for i in range(1, len(pts))
        )
        return {"trip_id": trip_id, "points": pts, "point_count": len(pts), "distance_km": round(dist_km, 2)}

    def delete_trip_track(self, trip_id: int) -> bool:
        with self.connect() as conn:
            cur = conn.execute("DELETE FROM trip_points WHERE trip_id = ?", (trip_id,))
            return cur.rowcount > 0

    def list_trip_track_counts(self) -> dict[int, int]:
        with self.connect() as conn:
            rows = conn.execute("SELECT trip_id, COUNT(*) AS cnt FROM trip_points GROUP BY trip_id").fetchall()
            return {int(r["trip_id"]): int(r["cnt"]) for r in rows}

    def db_size_bytes(self) -> int:
        return self.db_path.stat().st_size if self.db_path.exists() else 0

    def counts(self) -> dict[str, int]:
        with self.connect() as conn:
            return {
                "trips": int(conn.execute("SELECT COUNT(*) FROM trips").fetchone()[0]),
                "health": int(conn.execute("SELECT COUNT(*) FROM health_snapshots").fetchone()[0]),
                "fillups": int(conn.execute("SELECT COUNT(*) FROM fuel_fillups").fetchone()[0]),
                "expenses": int(conn.execute("SELECT COUNT(*) FROM vehicle_expenses").fetchone()[0]),
                "logs": int(conn.execute("SELECT COUNT(*) FROM raw_logs").fetchone()[0]),
                "releases": int(conn.execute("SELECT COUNT(*) FROM ota_releases").fetchone()[0]),
                "gps_points": int(conn.execute("SELECT COUNT(*) FROM gps_points").fetchone()[0]),
                "trip_points": int(conn.execute("SELECT COUNT(*) FROM trip_points").fetchone()[0]),
            }
