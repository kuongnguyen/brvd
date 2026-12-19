"""Strict parsers for BRVD J1 journeys, H1 health snapshots, VIN redaction, and ESP32-P4 OTA binaries."""
from __future__ import annotations

import hashlib
import re
import struct
from dataclasses import dataclass
from typing import Optional

# ESP-IDF image header & esp_app_desc_t layout:
# - Offset 0x00: esp_image_header_t (24 bytes), magic = 0xE9
# - Offset 0x18: esp_image_segment_header_t (8 bytes)
# - Offset 0x20: esp_app_desc_t (256 bytes), magic_word = 0xABCD5432
ESP_IMAGE_MAGIC = 0xE9
ESP_APP_DESC_MAGIC = 0xABCD5432
ESP_APP_DESC_OFFSET = 0x20
ESP_APP_DESC_SIZE = 256
MAX_OTA_SLOT_BYTES = 3 * 1024 * 1024  # 3 MB (Option A)

_VIN_HEX_RE = re.compile(r"\b(?:49\s*02|09\s*02)\b", re.IGNORECASE)
_VIN_LABEL_RE = re.compile(r"\bVIN\s*[=:]\s*[A-HJ-NPR-Z0-9]{11,17}\b", re.IGNORECASE)
_SAFE_LOG_NAME_RE = re.compile(r"^vgate_\d{3,6}\.log$")
_SAFE_VERSION_RE = re.compile(r"^[vV]?\d+\.\d+\.\d+(?:[-+][A-Za-z0-9._-]+)?$")
_LOG_ERROR_RE = re.compile(r"\b(ERR|ERROR|FAIL|FAILED|TIMEOUT|PANIC|ABORT|DISCONNECT)\b", re.IGNORECASE)


@dataclass
class TripData:
    id: int
    distance_m: int
    engine_s: int
    moving_s: int
    fuel_ml: int
    fuel_distance_m: int
    max_speed_dkmh: int
    max_rpm: int
    peak_coolant_c: int
    flags: int
    raw_line: str


@dataclass
class HealthData:
    uptime_s: int
    source: str
    mil: str
    dtc_count: str
    dtc_status: str
    dtc_codes: str
    readiness: str
    warmups: str
    dist_clear_km: str
    dist_mil_km: str
    fuel_system: str
    stft_pct: str
    ltft_pct: str
    raw_line: str

    def dedup_key(self) -> str:
        payload = f"{self.uptime_s}|{self.source}|{self.mil}|{self.dtc_count}|{self.dtc_codes}|{self.readiness}|{self.dist_clear_km}|{self.ltft_pct}"
        return hashlib.sha256(payload.encode("utf-8")).hexdigest()[:24]


@dataclass
class FirmwareMeta:
    version: str
    project_name: str
    idf_ver: str
    build_date: str
    build_time: str
    size_bytes: int
    sha256: str


def parse_j1_line(line: str) -> Optional[TripData]:
    """Parse one `J1,id,dist_m,engine_s,moving_s,fuel_ml,fuel_dist_m,vmax_dkmh,max_rpm,coolant_c,flags` record."""
    if not line:
        return None
    s = line.strip()
    if not s.startswith("J1,"):
        return None
    parts = s.split(",")
    if len(parts) != 11:
        return None
    try:
        vals = [int(p.strip()) for p in parts[1:]]
    except ValueError:
        return None
    trip_id, dist_m, eng_s, mov_s, fuel_ml, fuel_dist_m, vmax_dkmh, max_rpm, coolant_c, flags = vals
    if trip_id <= 0 or flags < 0 or flags > 7 or coolant_c < -100 or coolant_c > 300:
        return None
    for v in vals[:8]:
        if v < 0 or v > 4_000_000_000:
            return None
    return TripData(
        id=trip_id,
        distance_m=dist_m,
        engine_s=eng_s,
        moving_s=mov_s,
        fuel_ml=fuel_ml,
        fuel_distance_m=fuel_dist_m,
        max_speed_dkmh=vmax_dkmh,
        max_rpm=max_rpm,
        peak_coolant_c=coolant_c,
        flags=flags,
        raw_line=s,
    )


def parse_h1_line(line: str) -> Optional[HealthData]:
    """Parse one `H1,uptime_s,source,mil,dtc_count,dtc_status,dtc_codes,readiness,warmups,dist_clear_km,dist_mil_km,fuel_system,stft_pct,ltft_pct` record."""
    if not line:
        return None
    s = line.strip()
    if not s.startswith("H1,"):
        return None
    parts = s.split(",")
    if len(parts) != 14:
        return None
    try:
        uptime_s = int(parts[1].strip())
    except ValueError:
        return None
    if uptime_s < 0:
        return None
    fields = [p.strip() for p in parts[2:]]
    return HealthData(
        uptime_s=uptime_s,
        source=fields[0],
        mil=fields[1],
        dtc_count=fields[2],
        dtc_status=fields[3],
        dtc_codes=fields[4],
        readiness=fields[5],
        warmups=fields[6],
        dist_clear_km=fields[7],
        dist_mil_km=fields[8],
        fuel_system=fields[9],
        stft_pct=fields[10],
        ltft_pct=fields[11],
        raw_line=s,
    )


def redact_vin_text(text: str) -> str:
    """Defense-in-depth scrubbing of any VIN payloads before persisting raw logs."""
    out_lines = []
    for raw in text.splitlines():
        if _VIN_HEX_RE.search(raw) or _VIN_LABEL_RE.search(raw):
            out_lines.append("[BRVD_LOG] [VIN_REDACTED]")
        else:
            out_lines.append(raw)
    return "\n".join(out_lines) + ("\n" if text.endswith("\n") else "")


def log_has_error(text: str) -> bool:
    return bool(_LOG_ERROR_RE.search(text))


def is_safe_log_filename(name: str) -> bool:
    return bool(_SAFE_LOG_NAME_RE.match(name))


def is_valid_version(version: str) -> bool:
    return bool(_SAFE_VERSION_RE.match(version.strip()))


def _cstr(buf: bytes) -> str:
    return buf.split(b"\x00", 1)[0].decode("utf-8", errors="replace").strip()


def parse_esp_app_desc(data: bytes, expected_project: str = "brvd") -> FirmwareMeta:
    """Validate an ESP32-P4 ESP-IDF firmware binary and extract `esp_app_desc_t` metadata."""
    size = len(data)
    if size < ESP_APP_DESC_OFFSET + ESP_APP_DESC_SIZE:
        raise ValueError("File quá nhỏ, không phải firmware ESP-IDF hợp lệ.")
    if size > MAX_OTA_SLOT_BYTES:
        raise ValueError(f"Kích thước {size / (1024 * 1024):.2f} MB vượt quá giới hạn slot OTA 3.00 MB.")
    if data[0] != ESP_IMAGE_MAGIC:
        raise ValueError(f"Magic byte không hợp lệ (0x{data[0]:02x}, kỳ vọng 0xE9).")

    desc = data[ESP_APP_DESC_OFFSET : ESP_APP_DESC_OFFSET + ESP_APP_DESC_SIZE]
    magic_word = struct.unpack_from("<I", desc, 0)[0]
    if magic_word != ESP_APP_DESC_MAGIC:
        raise ValueError(f"Thiếu esp_app_desc_t magic (0x{magic_word:08x}, kỳ vọng 0xABCD5432).")

    version = _cstr(desc[16:48])
    project_name = _cstr(desc[48:80])
    build_time = _cstr(desc[80:96])
    build_date = _cstr(desc[96:112])
    idf_ver = _cstr(desc[112:144])

    if expected_project and project_name.lower() != expected_project.lower():
        raise ValueError(f"Project name '{project_name}' không khớp '{expected_project}'.")
    if not version:
        raise ValueError("Firmware không có chuỗi version trong esp_app_desc_t.")

    sha256 = hashlib.sha256(data).hexdigest()
    return FirmwareMeta(
        version=version,
        project_name=project_name,
        idf_ver=idf_ver,
        build_date=build_date,
        build_time=build_time,
        size_bytes=size,
        sha256=sha256,
    )
