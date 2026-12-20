"""FastAPI backend for the BRVD Graphite Automotive Web Console (mayhome: 192.168.1.11:2205)."""
from __future__ import annotations

import base64
import hashlib
import hmac
import json
import time
import unicodedata
import uuid
from datetime import date, datetime, timedelta, timezone
from pathlib import Path
from typing import Any, Optional

from fastapi import Depends, FastAPI, File, Form, Header, HTTPException, Request, Response, UploadFile
from fastapi.responses import FileResponse, HTMLResponse, JSONResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel, Field

from . import config
from .cost_helpers import (
    build_toll_template_csv,
    build_toll_template_xlsx,
    make_toll_dedup_key,
    parse_toll_file,
    validate_attachment,
)
from .db import Database, utc_now_iso
from .health_advisor import evaluate_health
from .parsers import (
    is_safe_log_filename,
    is_valid_version,
    log_has_error,
    parse_esp_app_desc,
    parse_h1_line,
    parse_j1_line,
    redact_vin_text,
)

STATIC_DIR = Path(__file__).resolve().parent / "static"

config.ensure_dirs()
db = Database(config.DB_PATH)
DEVICE_TOKEN = config.get_device_token()
GPS_TOKEN = config.get_gps_token()
ADMIN_PASSWORD = config.get_admin_password()
SESSION_SECRET = config.get_session_secret()

app = FastAPI(title="BRVD Web Console", docs_url=None, redoc_url=None)
app.mount("/static", StaticFiles(directory=str(STATIC_DIR)), name="static")


# ---- Security helpers -------------------------------------------------------------------------
def _sign_session(exp: int) -> str:
    payload = base64.urlsafe_b64encode(json.dumps({"role": "admin", "exp": exp}).encode("utf-8")).decode("ascii")
    sig = hmac.new(SESSION_SECRET.encode("utf-8"), payload.encode("ascii"), hashlib.sha256).hexdigest()
    return f"{payload}.{sig}"


def _verify_session(cookie_val: Optional[str]) -> bool:
    if not cookie_val or "." not in cookie_val:
        return False
    payload, sig = cookie_val.rsplit(".", 1)
    expected = hmac.new(SESSION_SECRET.encode("utf-8"), payload.encode("ascii"), hashlib.sha256).hexdigest()
    if not hmac.compare_digest(sig, expected):
        return False
    try:
        data = json.loads(base64.urlsafe_b64decode(payload.encode("ascii")).decode("utf-8"))
        return data.get("role") == "admin" and int(data.get("exp", 0)) > int(time.time())
    except Exception:
        return False


def require_device(x_brvd_token: Optional[str] = Header(default=None, alias="X-BRVD-Token")) -> None:
    if not x_brvd_token or not hmac.compare_digest(x_brvd_token.strip(), DEVICE_TOKEN):
        raise HTTPException(status_code=401, detail="Invalid or missing X-BRVD-Token")


def require_gps_token(
    request: Request,
    x_brvd_gps_token: Optional[str] = Header(default=None, alias="X-BRVD-GPS-Token"),
    authorization: Optional[str] = Header(default=None, alias="Authorization"),
) -> None:
    candidate = (x_brvd_gps_token or "").strip()
    if not candidate and authorization and authorization.lower().startswith("bearer "):
        candidate = authorization[7:].strip()
    if not candidate:
        candidate = (request.query_params.get("token") or "").strip()
    if not candidate or not hmac.compare_digest(candidate, GPS_TOKEN):
        raise HTTPException(status_code=401, detail="Invalid or missing GPS webhook token")


def require_admin(request: Request) -> None:
    if not _verify_session(request.cookies.get(config.SESSION_COOKIE_NAME)):
        raise HTTPException(status_code=401, detail="Authentication required")


def _safe_child(base: Path, filename: str) -> Path:
    resolved_base = base.resolve()
    target = (resolved_base / filename).resolve()
    if resolved_base not in target.parents:
        raise HTTPException(status_code=400, detail="Invalid path")
    return target


def _clean_vi_label(text: str, max_chars: int = 24, max_bytes: int = 44) -> str:
    """Keep NFC Vietnamese UTF-8 accents, collapse whitespace, and cap safely by UTF-8 bytes."""
    if not text:
        return ""
    s = unicodedata.normalize("NFC", " ".join(text.split()))
    out = ""
    for ch in s[:max_chars]:
        if ord(ch) < 0x20:
            continue
        nxt = out + ch
        if len(nxt.encode("utf-8")) > max_bytes:
            break
        out = nxt
    return out.strip()


def _days_left_vn(due_str: str) -> Optional[int]:
    if not due_str or len(due_str) < 10:
        return None
    try:
        due = date.fromisoformat(due_str[:10])
    except ValueError:
        return None
    today_vn = (datetime.now(timezone.utc) + timedelta(hours=7)).date()
    return (due - today_vn).days


def _build_device_vehicle_config(settings: dict[str, str]) -> dict[str, Any]:
    """Compact offline-safe summary sent back inside /api/v1/ingest (no secrets, no VIN)."""
    trips = db.list_trips(200)
    base_odo = float(settings.get("base_odo_km") or 0)
    brvd_km = sum(int(t.get("distance_m") or 0) for t in trips) / 1000.0
    total_odo = int(round(base_odo + brvd_km))

    k_val = float(settings.get("fuel_factor_k") or 1.0)
    if not (0.2 <= k_val <= 3.0):
        k_val = 1.0
    price_vnd = max(0, int(float(settings.get("fuel_price_vnd") or 0)))

    expenses = db.list_expenses(limit=200)
    insp_due = ""
    ins_due = ""
    for ex in expenses:
        due = str(ex.get("next_due_date") or "").strip()[:10]
        if not due:
            continue
        if ex.get("category") == "inspection" and due > insp_due:
            insp_due = due
        elif ex.get("category") == "insurance" and due > ins_due:
            ins_due = due

    oil_rem = 0
    oil_pct = 0
    tire_rem = 0
    tire_pct = 0
    if total_odo > 0:
        oil_rem = ((total_odo // 5000) + 1) * 5000 - total_odo
        oil_pct = max(0, min(100, round(((5000 - oil_rem) / 5000) * 100)))
        tire_rem = ((total_odo // 10000) + 1) * 10000 - total_odo
        tire_pct = max(0, min(100, round(((10000 - tire_rem) / 10000) * 100)))

    trip_names: dict[str, str] = {}
    for t in trips:
        raw_name = str(t.get("name") or "").strip()
        if not raw_name:
            continue
        vi_name = _clean_vi_label(raw_name, 24, 44)
        if vi_name:
            trip_names[str(t["id"])] = vi_name
            if len(trip_names) >= 8:
                break

    insp_days = _days_left_vn(insp_due)
    ins_days = _days_left_vn(ins_due)
    return {
        "base_odo_km": int(round(base_odo)),
        "total_odo_km": total_odo,
        "fuel_factor_k": round(k_val, 3),
        "fuel_price_vnd": price_vnd,
        "inspection_due": insp_due,
        "inspection_days": insp_days if insp_days is not None else -9999,
        "insurance_due": ins_due,
        "insurance_days": ins_days if ins_days is not None else -9999,
        "oil_rem_km": oil_rem,
        "oil_pct": oil_pct,
        "tire_rem_km": tire_rem,
        "tire_pct": tire_pct,
        "trip_names": trip_names,
    }


def _ota_manifest_payload(current_version: str = "") -> dict[str, Any]:
    settings = db.get_settings()
    pending = db.get_pending_ota()
    ota_mode = settings.get("ota_mode", "confirm")
    if pending and pending["version"] != current_version:
        return {
            "ota_mode": ota_mode,
            "current_version": current_version or settings.get("last_device_version", ""),
            "available": True,
            "version": pending["version"],
            "size_bytes": pending["size_bytes"],
            "sha256": pending["sha256"],
            "idf_ver": pending["idf_ver"],
            "note": pending["note"],
            "download_url": "/api/v1/ota/firmware",
        }
    return {
        "ota_mode": ota_mode,
        "current_version": current_version or settings.get("last_device_version", ""),
        "available": False,
        "version": "",
        "size_bytes": 0,
        "sha256": "",
        "idf_ver": "",
        "note": "",
        "download_url": "",
    }


# ---- Request models ---------------------------------------------------------------------------
class LoginBody(BaseModel):
    password: str


class IngestBody(BaseModel):
    version: str = ""
    slot: str = ""
    source: str = "wifi"
    speed_kmh: Optional[float] = None
    trips: list[str] = Field(default_factory=list)
    health: list[str] = Field(default_factory=list)
    vehicle: Optional[dict[str, Any]] = None


class OtaStatusBody(BaseModel):
    version: str
    event: str
    detail: str = ""
    slot: str = ""


class TripPatchBody(BaseModel):
    name: str = ""
    note: str = ""


class GpsAssignBody(BaseModel):
    start_tst: int = Field(gt=0)
    end_tst: int = Field(gt=0)


class FillupBody(BaseModel):
    date: str
    odo_km: float = Field(default=0, ge=0)
    distance_km: float = Field(default=0, ge=0)
    amount_vnd: Optional[float] = Field(default=None, gt=0)
    actual_l: Optional[float] = Field(default=None, gt=0)
    maf_l: float = Field(default=0, ge=0)
    price_vnd: int = Field(gt=0)
    note: str = ""
    apply_factor: bool = True


class TollImportRow(BaseModel):
    date: str
    date_display: str = ""
    title: str
    amount_vnd: int = Field(gt=0)
    note: str = ""


class TollImportBody(BaseModel):
    rows: list[TollImportRow] = Field(default_factory=list)


class SettingsPatchBody(BaseModel):
    base_odo_km: Optional[float] = None
    fuel_factor_k: Optional[float] = None
    fuel_price_vnd: Optional[int] = None
    log_policy: Optional[str] = None
    ota_mode: Optional[str] = None


# ---- Public & Health --------------------------------------------------------------------------
@app.get("/", response_class=HTMLResponse)
def index() -> FileResponse:
    return FileResponse(str(STATIC_DIR / "index.html"), headers={"Cache-Control": "no-cache"})


@app.get("/api/v1/healthz")
def healthz() -> dict[str, Any]:
    return {"ok": True, "service": "brvd-console", "port": config.PORT}


# ---- Device API (ESP32-P4 via X-BRVD-Token) ---------------------------------------------------
@app.post("/api/v1/ingest", dependencies=[Depends(require_device)])
def device_ingest(body: IngestBody, request: Request) -> dict[str, Any]:
    new_trips = 0
    bad_trips = 0
    for line in body.trips[:500]:
        parsed = parse_j1_line(line)
        if parsed:
            if db.upsert_trip(parsed):
                new_trips += 1
        elif line.strip():
            bad_trips += 1

    new_health = 0
    bad_health = 0
    for line in body.health[:200]:
        parsed = parse_h1_line(line)
        if parsed:
            if db.insert_health(parsed):
                new_health += 1
        elif line.strip():
            bad_health += 1

    now = utc_now_iso()
    client_ip = request.client.host if request.client else ""
    db.set_setting("last_device_sync_at", now)
    if body.version:
        db.set_setting("last_device_version", body.version.strip()[:32])
    if body.slot:
        db.set_setting("last_device_slot", body.slot.strip()[:16])
    db.set_setting("last_device_ip", client_ip[:45])
    db.set_setting("last_sync_source", body.source.strip()[:24] or "wifi")
    if isinstance(body.vehicle, dict):
        allowed_keys = ("coolant_c", "voltage_v", "load_pct", "iat_c", "map_kpa", "baro_kpa", "throttle_pct")
        cleaned: dict[str, Any] = {"updated_at": now}
        for k in allowed_keys:
            v = body.vehicle.get(k)
            if isinstance(v, (int, float)) and not isinstance(v, bool):
                cleaned[k] = round(float(v), 2)
        if len(cleaned) > 1:
            db.set_setting("last_vehicle_snapshot", json.dumps(cleaned))

    settings = db.get_settings()
    manifest = _ota_manifest_payload(body.version.strip())
    return {
        "ok": True,
        "accepted_trips": new_trips,
        "rejected_trips": bad_trips,
        "accepted_health": new_health,
        "rejected_health": bad_health,
        "last_synced_trip_id": db.max_trip_id(),
        "log_policy": settings.get("log_policy", "errors"),
        "ota_mode": manifest["ota_mode"],
        "ota_available": manifest["available"],
        "ota_version": manifest["version"],
        "ota_sha256": manifest["sha256"],
        "ota_size": manifest["size_bytes"],
        "vehicle_config": _build_device_vehicle_config(settings),
    }


@app.post("/api/v1/logs", dependencies=[Depends(require_device)])
async def device_upload_log(
    filename: str = Form(...),
    file: UploadFile = File(...),
) -> dict[str, Any]:
    fname = filename.strip()
    if not is_safe_log_filename(fname):
        raise HTTPException(status_code=400, detail="Tên file log không hợp lệ (chỉ chấp nhận vgate_XXX.log).")
    raw_bytes = await file.read(config.MAX_LOG_BYTES + 1)
    if len(raw_bytes) > config.MAX_LOG_BYTES:
        raise HTTPException(status_code=413, detail="Log vượt quá giới hạn 1 MB.")
    text = raw_bytes.decode("utf-8", errors="replace")
    sanitized = redact_vin_text(text)
    has_err = log_has_error(sanitized)

    policy = db.get_settings().get("log_policy", "errors")
    if policy == "off" or (policy == "errors" and not has_err):
        return {"ok": True, "stored": False, "reason": f"skipped_by_policy:{policy}"}

    target = _safe_child(config.LOGS_DIR, fname)
    encoded = sanitized.encode("utf-8")
    target.write_bytes(encoded)
    db.upsert_raw_log(fname, len(encoded), has_err, fname)
    return {"ok": True, "stored": True, "filename": fname, "size_bytes": len(encoded), "has_error": has_err}


@app.get("/api/v1/ota/manifest", dependencies=[Depends(require_device)])
def device_ota_manifest(current_version: str = "") -> dict[str, Any]:
    return _ota_manifest_payload(current_version.strip())


@app.get("/api/v1/ota/firmware", dependencies=[Depends(require_device)])
def device_ota_firmware() -> FileResponse:
    pending = db.get_pending_ota()
    if not pending:
        raise HTTPException(status_code=404, detail="No pending OTA release")
    target = _safe_child(config.FIRMWARE_DIR, pending["filename"])
    if not target.exists():
        raise HTTPException(status_code=404, detail="Firmware file missing on server")
    return FileResponse(
        str(target),
        media_type="application/octet-stream",
        filename=pending["filename"],
        headers={
            "X-BRVD-Version": pending["version"],
            "X-BRVD-SHA256": pending["sha256"],
            "Cache-Control": "no-store",
        },
    )


@app.post("/api/v1/ota/status", dependencies=[Depends(require_device)])
def device_ota_status(body: OtaStatusBody) -> dict[str, Any]:
    event = body.event.strip().lower()
    ver = body.version.strip()
    db.log_ota_event(ver, event, body.detail)
    if body.slot:
        db.set_setting("last_device_slot", body.slot.strip()[:16])
    if event == "healthy":
        db.set_setting("last_device_version", ver[:32])
        db.set_ota_status(ver, "running")
    elif event in ("failed", "rolled_back"):
        pending = db.get_pending_ota()
        if pending and pending["version"] == ver:
            db.set_ota_status(ver, "previous")
    return {"ok": True}


# ---- Phone GPS Webhook (OwnTracks HTTP mode) --------------------------------------------------
@app.post("/api/v1/gps/owntracks", dependencies=[Depends(require_gps_token)])
async def gps_owntracks_ingest(request: Request) -> list[Any]:
    """Receive OwnTracks HTTP location payloads; returns [] as expected by OwnTracks."""
    try:
        payload = await request.json()
    except Exception:
        raise HTTPException(status_code=400, detail="Invalid JSON")
    if not isinstance(payload, dict) or payload.get("_type") != "location":
        return []
    lat = payload.get("lat")
    lon = payload.get("lon")
    tst = payload.get("tst")
    if not isinstance(lat, (int, float)) or not isinstance(lon, (int, float)) or not isinstance(tst, (int, float)):
        return []
    lat_f, lon_f, tst_i = float(lat), float(lon), int(tst)
    if not (-90.0 <= lat_f <= 90.0 and -180.0 <= lon_f <= 180.0) or tst_i <= 0:
        return []
    acc = payload.get("acc")
    acc_f = float(acc) if isinstance(acc, (int, float)) else None
    if acc_f is not None and acc_f > 100.0:
        return []
    vel = payload.get("vel")
    vel_f = round(float(vel), 1) if isinstance(vel, (int, float)) and float(vel) >= 0 else None
    db.insert_gps_point(tst_i, lat_f, lon_f, vel_kmh=vel_f, acc_m=acc_f, source="owntracks")
    return []


# ---- Web UI Auth ------------------------------------------------------------------------------
@app.get("/api/auth/me")
def auth_me(request: Request) -> dict[str, Any]:
    return {"authenticated": _verify_session(request.cookies.get(config.SESSION_COOKIE_NAME))}


@app.post("/api/auth/login")
def auth_login(body: LoginBody, response: Response, request: Request) -> dict[str, Any]:
    if not hmac.compare_digest(body.password, ADMIN_PASSWORD):
        raise HTTPException(status_code=401, detail="Mật khẩu không đúng.")
    exp = int(time.time()) + config.SESSION_MAX_AGE_SECONDS
    cookie_val = _sign_session(exp)
    is_https = request.headers.get("x-forwarded-proto", "").lower() == "https" or request.url.scheme == "https"
    response.set_cookie(
        key=config.SESSION_COOKIE_NAME,
        value=cookie_val,
        max_age=config.SESSION_MAX_AGE_SECONDS,
        httponly=True,
        samesite="lax",
        secure=is_https,
    )
    return {"ok": True}


@app.post("/api/auth/logout")
def auth_logout(response: Response) -> dict[str, Any]:
    response.delete_cookie(config.SESSION_COOKIE_NAME)
    return {"ok": True}


# ---- Admin Dashboard API ----------------------------------------------------------------------
@app.get("/api/dashboard", dependencies=[Depends(require_admin)])
def get_dashboard() -> dict[str, Any]:
    settings = db.get_settings()
    trips = db.list_trips(200)
    health_rows = db.list_health(50)
    latest_health = health_rows[0] if health_rows else None
    masked_token = DEVICE_TOKEN[:8] + "••••••••••••••••" + DEVICE_TOKEN[-4:] if len(DEVICE_TOKEN) > 12 else "••••"
    masked_gps_token = GPS_TOKEN[:10] + "••••••••••••" + GPS_TOKEN[-4:] if len(GPS_TOKEN) > 14 else "••••"
    gps_status = db.get_gps_status()
    vehicle_raw = settings.get("last_vehicle_snapshot", "")
    vehicle_snapshot: Optional[dict[str, Any]] = None
    if vehicle_raw:
        try:
            parsed_v = json.loads(vehicle_raw)
            if isinstance(parsed_v, dict):
                vehicle_snapshot = parsed_v
        except Exception:
            vehicle_snapshot = None
    return {
        "settings": {
            "base_odo_km": float(settings.get("base_odo_km") or 0),
            "fuel_factor_k": float(settings.get("fuel_factor_k") or 1.0),
            "fuel_price_vnd": int(float(settings.get("fuel_price_vnd") or 21000)),
            "log_policy": settings.get("log_policy", "errors"),
            "ota_mode": settings.get("ota_mode", "confirm"),
            "last_device_sync_at": settings.get("last_device_sync_at", ""),
            "last_device_version": settings.get("last_device_version", ""),
            "last_device_slot": settings.get("last_device_slot", ""),
            "last_device_ip": settings.get("last_device_ip", ""),
            "last_sync_source": settings.get("last_sync_source", ""),
            "masked_token": masked_token,
            "port": config.PORT,
        },
        "gps": {
            **gps_status,
            "masked_token": masked_gps_token,
            "webhook_path": "/api/v1/gps/owntracks",
        },
        "track_counts": db.list_trip_track_counts(),
        "vehicle": vehicle_snapshot,
        "counts": db.counts(),
        "db_size_bytes": db.db_size_bytes(),
        "last_synced_trip_id": db.max_trip_id(),
        "trips": trips,
        "fillups": db.list_fillups(100),
        "expenses": db.list_expenses(limit=200),
        "health_verdict": evaluate_health(latest_health),
        "health_history": health_rows[:12],
        "logs": db.list_raw_logs(50),
        "ota_releases": db.list_ota_releases(),
        "ota_events": db.list_ota_events(20),
    }


@app.get("/api/token", dependencies=[Depends(require_admin)])
def reveal_token() -> dict[str, str]:
    return {"token": DEVICE_TOKEN}


@app.get("/api/gps/token", dependencies=[Depends(require_admin)])
def reveal_gps_token() -> dict[str, str]:
    return {"token": GPS_TOKEN}


@app.get("/api/gps/segments", dependencies=[Depends(require_admin)])
def get_gps_segments(from_tst: Optional[int] = None, to_tst: Optional[int] = None) -> dict[str, Any]:
    return {"segments": db.list_gps_segments(from_tst=from_tst, to_tst=to_tst)}


@app.patch("/api/trips/{trip_id}", dependencies=[Depends(require_admin)])
def patch_trip(trip_id: int, body: TripPatchBody) -> dict[str, Any]:
    if not db.update_trip_meta(trip_id, body.name, body.note):
        raise HTTPException(status_code=404, detail="Không tìm thấy chuyến đi.")
    return {"ok": True}


@app.get("/api/trips/{trip_id}/track", dependencies=[Depends(require_admin)])
def get_trip_track_api(trip_id: int) -> dict[str, Any]:
    return db.get_trip_track(trip_id)


@app.post("/api/trips/{trip_id}/track/assign", dependencies=[Depends(require_admin)])
def assign_trip_track_api(trip_id: int, body: GpsAssignBody) -> dict[str, Any]:
    if body.end_tst < body.start_tst:
        raise HTTPException(status_code=400, detail="Khoảng thời gian không hợp lệ.")
    try:
        res = db.assign_gps_range_to_trip(trip_id, body.start_tst, body.end_tst)
    except KeyError:
        raise HTTPException(status_code=404, detail="Không tìm thấy chuyến đi.")
    except ValueError as exc:
        raise HTTPException(status_code=400, detail=str(exc))
    return {"ok": True, **res}


@app.delete("/api/trips/{trip_id}/track", dependencies=[Depends(require_admin)])
def delete_trip_track_api(trip_id: int) -> dict[str, Any]:
    db.delete_trip_track(trip_id)
    return {"ok": True}


@app.post("/api/fuel/fillups", dependencies=[Depends(require_admin)])
def post_fillup(body: FillupBody) -> dict[str, Any]:
    if body.amount_vnd is not None and body.amount_vnd > 0:
        actual_l = round(body.amount_vnd / body.price_vnd, 3)
    elif body.actual_l is not None and body.actual_l > 0:
        actual_l = round(body.actual_l, 3)
    else:
        raise HTTPException(status_code=400, detail="Vui lòng nhập Số tiền đổ hoặc Số lít thực đổ.")
    fid = db.add_fillup(body.date, body.odo_km, body.distance_km, actual_l, body.maf_l, body.price_vnd, body.note)
    # Persist latest unit price for future Quick Add suggestions; only update factor k when maf_l > 0.
    db.set_setting("fuel_price_vnd", str(body.price_vnd))
    if body.maf_l > 0:
        new_k = round(actual_l / body.maf_l, 4)
        if body.apply_factor:
            db.set_setting("fuel_factor_k", str(new_k))
    else:
        new_k = float(db.get_settings().get("fuel_factor_k") or 1.0)
    return {"ok": True, "id": fid, "actual_l": actual_l, "fuel_factor_k": new_k, "price_vnd": body.price_vnd}


@app.delete("/api/fuel/fillups/{fillup_id}", dependencies=[Depends(require_admin)])
def remove_fillup(fillup_id: int) -> dict[str, Any]:
    if not db.delete_fillup(fillup_id):
        raise HTTPException(status_code=404, detail="Không tìm thấy hóa đơn đổ xăng.")
    return {"ok": True}


_VALID_EXPENSE_CATS = ("toll", "maintenance", "replacement", "inspection", "insurance")
MAX_ATTACHMENTS_PER_EXPENSE = 5


async def _store_attachment(file: UploadFile) -> tuple[str, str, str, int]:
    raw = await file.read(config.MAX_ATTACHMENT_BYTES + 1)
    safe_name, canon_ext, mime = validate_attachment(file.filename or "file", raw)
    stored_name = f"{uuid.uuid4().hex}{canon_ext}"
    target = _safe_child(config.ATTACHMENTS_DIR, stored_name)
    target.write_bytes(raw)
    return safe_name, stored_name, mime, len(raw)


def _file_response_inline(stored_path: str, display_name: str, mime: str) -> FileResponse:
    target = _safe_child(config.ATTACHMENTS_DIR, stored_path)
    if not target.exists():
        raise HTTPException(status_code=404, detail="File đính kèm không còn trên ổ đĩa.")
    return FileResponse(
        str(target),
        media_type=mime or "application/octet-stream",
        headers={
            "Content-Disposition": f'inline; filename="{display_name or target.name}"',
            "X-Content-Type-Options": "nosniff",
            "Cache-Control": "private, max-age=3600",
        },
    )


@app.post("/api/expenses", dependencies=[Depends(require_admin)])
async def post_expense(
    category: str = Form(...),
    date: str = Form(...),
    title: str = Form(...),
    amount_vnd: int = Form(...),
    odo_km: str = Form(default=""),
    next_due_date: str = Form(default=""),
    note: str = Form(default=""),
    files: list[UploadFile] = File(default=[]),
) -> dict[str, Any]:
    cat = category.strip()
    if cat not in _VALID_EXPENSE_CATS:
        raise HTTPException(status_code=400, detail="Nhóm chi phí không hợp lệ.")
    if not title.strip():
        raise HTTPException(status_code=400, detail="Vui lòng nhập nội dung chi phí.")
    if amount_vnd <= 0:
        raise HTTPException(status_code=400, detail="Số tiền phải lớn hơn 0.")
    odo_val: Optional[float] = None
    if odo_km.strip():
        try:
            odo_val = float(odo_km.strip())
        except ValueError:
            raise HTTPException(status_code=400, detail="ODO không hợp lệ.")

    non_empty = [f for f in files if f is not None and (f.filename or "").strip()]
    if len(non_empty) > MAX_ATTACHMENTS_PER_EXPENSE:
        raise HTTPException(status_code=400, detail=f"Tối đa {MAX_ATTACHMENTS_PER_EXPENSE} file cho mỗi mục chi phí.")

    # Validate & store all files before inserting expense; clean up if any later file fails.
    stored: list[tuple[str, str, str, int]] = []
    try:
        for uf in non_empty:
            stored.append(await _store_attachment(uf))
    except ValueError as exc:
        for _, sp, _, _ in stored:
            t = _safe_child(config.ATTACHMENTS_DIR, sp)
            if t.exists():
                t.unlink()
        raise HTTPException(status_code=400, detail=str(exc))

    eid = db.add_expense(cat, date, title, amount_vnd, odo_val, next_due_date, note)
    for name, sp, mime, size in stored:
        db.add_expense_attachment(eid, name, sp, mime, size)
    return {"ok": True, "id": eid, "attachment_count": len(stored)}


@app.post("/api/expenses/{expense_id}/attachments", dependencies=[Depends(require_admin)])
async def upload_expense_attachments(expense_id: int, files: list[UploadFile] = File(...)) -> dict[str, Any]:
    if not db.get_expense(expense_id):
        raise HTTPException(status_code=404, detail="Không tìm thấy khoản chi.")
    non_empty = [f for f in files if f is not None and (f.filename or "").strip()]
    if not non_empty:
        raise HTTPException(status_code=400, detail="Chưa chọn file nào.")
    existing = db.count_expense_attachments(expense_id)
    if existing + len(non_empty) > MAX_ATTACHMENTS_PER_EXPENSE:
        raise HTTPException(
            status_code=400,
            detail=f"Mỗi mục chỉ cho phép tối đa {MAX_ATTACHMENTS_PER_EXPENSE} file (đang có {existing}, còn thêm được {max(0, MAX_ATTACHMENTS_PER_EXPENSE - existing)}).",
        )
    stored: list[tuple[str, str, str, int]] = []
    try:
        for uf in non_empty:
            stored.append(await _store_attachment(uf))
    except ValueError as exc:
        for _, sp, _, _ in stored:
            t = _safe_child(config.ATTACHMENTS_DIR, sp)
            if t.exists():
                t.unlink()
        raise HTTPException(status_code=400, detail=str(exc))
    for name, sp, mime, size in stored:
        db.add_expense_attachment(expense_id, name, sp, mime, size)
    return {"ok": True, "added": len(stored), "total": existing + len(stored)}


@app.get("/api/attachments/{att_id}", dependencies=[Depends(require_admin)])
def view_attachment(att_id: int) -> FileResponse:
    rec = db.get_attachment(att_id)
    if not rec:
        raise HTTPException(status_code=404, detail="Không tìm thấy file đính kèm.")
    return _file_response_inline(rec["stored_path"], rec["filename"], rec["mime"])


@app.delete("/api/attachments/{att_id}", dependencies=[Depends(require_admin)])
def remove_attachment(att_id: int) -> dict[str, Any]:
    deleted, sp = db.delete_attachment(att_id)
    if not deleted:
        raise HTTPException(status_code=404, detail="Không tìm thấy file đính kèm.")
    if sp:
        t = _safe_child(config.ATTACHMENTS_DIR, sp)
        if t.exists():
            t.unlink()
    return {"ok": True}


@app.get("/api/expenses/{expense_id}/attachment", dependencies=[Depends(require_admin)])
def view_expense_attachment_legacy(expense_id: int) -> FileResponse:
    atts = db.list_expense_attachments(expense_id)
    if atts:
        full = db.get_attachment(atts[0]["id"])
        if full:
            return _file_response_inline(full["stored_path"], full["filename"], full["mime"])
    rec = db.get_expense(expense_id)
    if not rec or not rec.get("attachment_path"):
        raise HTTPException(status_code=404, detail="Khoản chi này chưa có file đính kèm.")
    return _file_response_inline(rec["attachment_path"], rec.get("attachment_name", ""), rec.get("attachment_mime", ""))


@app.delete("/api/expenses/{expense_id}", dependencies=[Depends(require_admin)])
def remove_expense(expense_id: int) -> dict[str, Any]:
    deleted, att_paths = db.delete_expense(expense_id)
    if not deleted:
        raise HTTPException(status_code=404, detail="Không tìm thấy khoản chi.")
    for sp in att_paths:
        target = _safe_child(config.ATTACHMENTS_DIR, sp)
        if target.exists():
            target.unlink()
    return {"ok": True}


@app.get("/api/expenses/toll/template", dependencies=[Depends(require_admin)])
def download_toll_template(fmt: str = "csv") -> Response:
    fmt_l = fmt.strip().lower()
    if fmt_l == "xlsx":
        try:
            content = build_toll_template_xlsx()
        except ValueError as exc:
            raise HTTPException(status_code=400, detail=str(exc))
        return Response(
            content=content,
            media_type="application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
            headers={"Content-Disposition": 'attachment; filename="brvd_phi_duong_bo_mau.xlsx"'},
        )
    content = build_toll_template_csv()
    return Response(
        content=content,
        media_type="text/csv; charset=utf-8",
        headers={"Content-Disposition": 'attachment; filename="brvd_phi_duong_bo_mau.csv"'},
    )


@app.post("/api/expenses/toll/preview", dependencies=[Depends(require_admin)])
async def preview_toll_import(file: UploadFile = File(...)) -> dict[str, Any]:
    raw = await file.read(config.MAX_ATTACHMENT_BYTES + 1)
    if len(raw) > config.MAX_ATTACHMENT_BYTES:
        raise HTTPException(status_code=413, detail="File quá lớn (tối đa 10 MB).")
    try:
        rows = parse_toll_file(file.filename or "", raw)
    except ValueError as exc:
        raise HTTPException(status_code=400, detail=str(exc))
    seen_batch: set[str] = set()
    new_count = dup_count = err_count = 0
    for r in rows:
        if r["status"] == "error":
            err_count += 1
        elif r["dedup_key"] in seen_batch or db.expense_dedup_exists(r["dedup_key"]):
            r["status"] = "duplicate"
            dup_count += 1
        else:
            seen_batch.add(r["dedup_key"])
            new_count += 1
    return {"ok": True, "rows": rows, "new_count": new_count, "duplicate_count": dup_count, "error_count": err_count}


@app.post("/api/expenses/toll/import", dependencies=[Depends(require_admin)])
def commit_toll_import(body: TollImportBody) -> dict[str, Any]:
    inserted = skipped = 0
    for r in body.rows[:500]:
        dk = make_toll_dedup_key(r.date_display or r.date, r.title, r.amount_vnd)
        if db.expense_dedup_exists(dk):
            skipped += 1
            continue
        db.add_expense("toll", r.date, r.title, r.amount_vnd, None, "", r.note, dedup_key=dk)
        inserted += 1
    return {"ok": True, "inserted": inserted, "skipped": skipped}


@app.patch("/api/settings", dependencies=[Depends(require_admin)])
def patch_settings(body: SettingsPatchBody) -> dict[str, Any]:
    if body.base_odo_km is not None:
        if body.base_odo_km < 0:
            raise HTTPException(status_code=400, detail="ODO gốc không hợp lệ.")
        db.set_setting("base_odo_km", f"{body.base_odo_km:.1f}")
    if body.fuel_factor_k is not None:
        if body.fuel_factor_k <= 0.2 or body.fuel_factor_k > 3.0:
            raise HTTPException(status_code=400, detail="Hệ số k phải nằm trong khoảng 0.2 - 3.0.")
        db.set_setting("fuel_factor_k", f"{body.fuel_factor_k:.4f}")
    if body.fuel_price_vnd is not None:
        if body.fuel_price_vnd < 1000:
            raise HTTPException(status_code=400, detail="Đơn giá xăng không hợp lệ.")
        db.set_setting("fuel_price_vnd", str(body.fuel_price_vnd))
    if body.log_policy is not None:
        if body.log_policy not in ("off", "errors", "always"):
            raise HTTPException(status_code=400, detail="Chính sách log không hợp lệ.")
        db.set_setting("log_policy", body.log_policy)
    if body.ota_mode is not None:
        if body.ota_mode not in ("confirm", "auto_push"):
            raise HTTPException(status_code=400, detail="Chế độ OTA không hợp lệ.")
        db.set_setting("ota_mode", body.ota_mode)
    return {"ok": True}


@app.get("/api/logs/{filename}", dependencies=[Depends(require_admin)])
def read_raw_log(filename: str) -> JSONResponse:
    if not is_safe_log_filename(filename):
        raise HTTPException(status_code=400, detail="Tên file không hợp lệ.")
    rec = db.get_raw_log(filename)
    if not rec:
        raise HTTPException(status_code=404, detail="Không tìm thấy log.")
    target = _safe_child(config.LOGS_DIR, rec["stored_path"])
    if not target.exists():
        raise HTTPException(status_code=404, detail="File log không còn trên ổ đĩa.")
    content = target.read_text(encoding="utf-8", errors="replace")
    return JSONResponse({"filename": filename, "content": content})


@app.post("/api/ota/upload", dependencies=[Depends(require_admin)])
async def upload_ota(
    file: UploadFile = File(...),
    note: str = Form(default=""),
    version_override: str = Form(default=""),
) -> dict[str, Any]:
    data = await file.read(config.MAX_FIRMWARE_BYTES + 1)
    try:
        meta = parse_esp_app_desc(data, expected_project="brvd")
    except ValueError as exc:
        raise HTTPException(status_code=400, detail=str(exc))

    if version_override.strip():
        if not is_valid_version(version_override.strip()):
            raise HTTPException(status_code=400, detail="Định dạng phiên bản không hợp lệ.")
        meta.version = version_override.strip()

    safe_ver = "".join(c if c.isalnum() or c in ".-_" else "_" for c in meta.version)
    filename = f"brvd-{safe_ver}-{meta.sha256[:8]}.bin"
    target = _safe_child(config.FIRMWARE_DIR, filename)
    target.write_bytes(data)

    db.upsert_ota_release(meta, filename, note, set_pending=True)
    db.log_ota_event(meta.version, "uploaded", f"{meta.size_bytes} bytes sha256={meta.sha256[:12]}")
    return {
        "ok": True,
        "version": meta.version,
        "size_bytes": meta.size_bytes,
        "sha256": meta.sha256,
        "idf_ver": meta.idf_ver,
    }


@app.post("/api/ota/activate/{version}", dependencies=[Depends(require_admin)])
def activate_ota(version: str) -> dict[str, Any]:
    if not db.set_ota_status(version, "pending"):
        raise HTTPException(status_code=404, detail="Không tìm thấy phiên bản.")
    db.log_ota_event(version, "activated", "Queued from Web Console")
    return {"ok": True}


@app.delete("/api/ota/{version}", dependencies=[Depends(require_admin)])
def delete_ota(version: str) -> dict[str, Any]:
    filename = db.delete_ota_release(version)
    if not filename:
        raise HTTPException(status_code=400, detail="Không thể xóa bản đang chạy hoặc không tồn tại.")
    target = _safe_child(config.FIRMWARE_DIR, filename)
    if target.exists():
        target.unlink()
    return {"ok": True}
