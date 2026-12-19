"""Helpers for Cost Management attachments (PDF/JPG/PNG magic-byte checks) and toll CSV/Excel parsing."""
from __future__ import annotations

import csv
import hashlib
import io
import re
from datetime import datetime
from typing import Any, Optional

MAX_ATTACHMENT_BYTES = 10 * 1024 * 1024  # 10 MB

# Allowed extensions -> (canonical ext, canonical mime)
ALLOWED_EXTENSIONS = {
    ".pdf": (".pdf", "application/pdf"),
    ".jpg": (".jpg", "image/jpeg"),
    ".jpeg": (".jpg", "image/jpeg"),
    ".png": (".png", "image/png"),
}

TOLL_TEMPLATE_HEADERS = ["ngay_gio", "tram_phi", "so_tien_vnd", "ghi_chu"]
TOLL_TEMPLATE_SAMPLES = [
    ["2026-12-19 08:15", "Tram Thu Phi Phap Van", "35000", "VETC cao toc"],
    ["2026-12-19 17:40", "Gui xe TTTM Vincom", "20000", "Tien mat"],
]


def validate_attachment(filename: str, data: bytes) -> tuple[str, str, str]:
    """Validate receipt/invoice/policy file (extension + size + magic bytes).

    Returns (safe_display_name, canonical_ext, mime_type). Raises ValueError on reject.
    """
    if not data:
        raise ValueError("File đính kèm rỗng.")
    if len(data) > MAX_ATTACHMENT_BYTES:
        raise ValueError(f"File vượt quá giới hạn 10 MB ({len(data) / (1024 * 1024):.1f} MB).")

    raw_name = (filename or "file").replace("\\", "/").split("/")[-1].strip()
    lower = raw_name.lower()
    matched_ext = next((ext for ext in ALLOWED_EXTENSIONS if lower.endswith(ext)), None)
    if not matched_ext:
        raise ValueError("Chỉ hỗ trợ file PDF, JPG hoặc PNG.")

    canon_ext, mime = ALLOWED_EXTENSIONS[matched_ext]
    if canon_ext == ".pdf" and not data.startswith(b"%PDF-"):
        raise ValueError("Nội dung file không đúng định dạng PDF.")
    if canon_ext == ".jpg" and not data.startswith(b"\xff\xd8\xff"):
        raise ValueError("Nội dung file không đúng định dạng JPG/JPEG.")
    if canon_ext == ".png" and not data.startswith(b"\x89PNG\r\n\x1a\n"):
        raise ValueError("Nội dung file không đúng định dạng PNG.")

    safe_display = re.sub(r"[^A-Za-z0-9._\-\s()]", "_", raw_name)[:140] or f"receipt{canon_ext}"
    return safe_display, canon_ext, mime


def _norm_header(h: Any) -> str:
    s = str(h or "").strip().lower()
    s = re.sub(r"\s+", " ", s)
    # Remove common Vietnamese accents for resilient column matching
    trans = str.maketrans(
        "àáạảãâầấậẩẫăằắặẳẵèéẹẻẽêềếệểễìíịỉĩòóọỏõôồốộổỗơờớợởỡùúụủũưừứựửữỳýỵỷỹđ",
        "aaaaaaaaaaaaaaaaaeeeeeeeeeeeiiiiiooooooooooooooooouuuuuuuuuuuyyyyyd",
    )
    return s.translate(trans).replace(" ", "_").replace("-", "_")


def _parse_amount_vnd(raw: Any) -> Optional[int]:
    if raw is None or isinstance(raw, bool):
        return None
    if isinstance(raw, (int, float)):
        val = int(round(raw))
        return val if val > 0 else None
    s = str(raw).strip()
    if not s:
        return None
    # Strip currency symbols/spaces; treat dots/commas as thousand separators in VND
    s = re.sub(r"(?i)\b(vnd|vnđ|đ|d)\b", "", s).strip()
    if re.fullmatch(r"\d{1,3}([.,]\d{3})+([.,]\d{1,2})?", s):
        s = re.split(r"[.,]\d{1,2}$", s)[0]
        s = re.sub(r"[.,]", "", s)
    else:
        s = re.sub(r"[^\d]", "", s)
    if not s:
        return None
    val = int(s)
    return val if val > 0 else None


def _parse_date_iso(raw: Any) -> tuple[str, str]:
    """Return (YYYY-MM-DD, display_datetime)."""
    if isinstance(raw, datetime):
        return raw.strftime("%Y-%m-%d"), raw.strftime("%Y-%m-%d %H:%M")
    s = str(raw or "").strip()
    if not s:
        return "", ""
    for fmt in (
        "%Y-%m-%d %H:%M:%S",
        "%Y-%m-%d %H:%M",
        "%Y-%m-%d",
        "%d/%m/%Y %H:%M:%S",
        "%d/%m/%Y %H:%M",
        "%d/%m/%Y",
        "%d-%m-%Y %H:%M",
        "%d-%m-%Y",
    ):
        try:
            dt = datetime.strptime(s, fmt)
            disp = dt.strftime("%Y-%m-%d %H:%M") if ("%" in fmt and "H" in fmt) else dt.strftime("%Y-%m-%d")
            return dt.strftime("%Y-%m-%d"), disp
        except ValueError:
            continue
    m = re.search(r"(\d{4})-(\d{2})-(\d{2})", s)
    if m:
        return m.group(0), s[:20]
    m2 = re.search(r"(\d{2})/(\d{2})/(\d{4})", s)
    if m2:
        return f"{m2.group(3)}-{m2.group(2)}-{m2.group(1)}", s[:20]
    return "", s[:20]


def make_toll_dedup_key(date_display: str, station: str, amount_vnd: int) -> str:
    payload = f"toll|{date_display.strip().lower()}|{station.strip().lower()}|{int(amount_vnd)}"
    return hashlib.sha256(payload.encode("utf-8")).hexdigest()[:32]


def _rows_to_parsed(raw_rows: list[list[Any]]) -> list[dict[str, Any]]:
    if not raw_rows:
        raise ValueError("File không có dữ liệu.")

    # Find header row within first 5 rows (supports VETC/ePass exports with title rows)
    header_idx = -1
    col_map: dict[str, int] = {}
    for idx, row in enumerate(raw_rows[:5]):
        normed = [_norm_header(c) for c in row]
        found: dict[str, int] = {}
        for ci, h in enumerate(normed):
            if not h:
                continue
            if any(k in h for k in ("ngay", "date", "thoi_gian", "time")):
                found.setdefault("date", ci)
            elif any(k in h for k in ("tram", "tuyen", "noi_dung", "station", "route", "mo_ta", "desc")):
                found.setdefault("title", ci)
            elif any(k in h for k in ("so_tien", "tien", "amount", "fee", "phi", "gia_tri")):
                found.setdefault("amount", ci)
            elif any(k in h for k in ("ghi_chu", "note", "loai_ve", "bien_so", "ma_gd")):
                found.setdefault("note", ci)
        if "date" in found and "amount" in found and "title" in found:
            header_idx = idx
            col_map = found
            break

    if header_idx < 0:
        raise ValueError(
            "Không nhận diện được cột chuẩn. Vui lòng dùng file mẫu gồm cột: ngay_gio, tram_phi, so_tien_vnd, ghi_chu."
        )

    parsed: list[dict[str, Any]] = []
    for rnum, row in enumerate(raw_rows[header_idx + 1 :], start=header_idx + 2):
        if not any(str(c or "").strip() for c in row):
            continue
        get = lambda key: row[col_map[key]] if key in col_map and col_map[key] < len(row) else ""
        date_iso, date_disp = _parse_date_iso(get("date"))
        title = str(get("title") or "").strip()[:120]
        amount = _parse_amount_vnd(get("amount"))
        note = str(get("note") or "").strip()[:200]
        if date_disp and date_disp != date_iso and date_disp not in note:
            note = f"{date_disp}" + (f" · {note}" if note else "")

        err = ""
        if not date_iso:
            err = "Ngày giờ không hợp lệ"
        elif not title:
            err = "Thiếu tên trạm / tuyến"
        elif amount is None:
            err = "Số tiền không hợp lệ"

        dedup = make_toll_dedup_key(date_disp or date_iso, title, amount or 0) if not err else ""
        parsed.append(
            {
                "row": rnum,
                "date": date_iso,
                "date_display": date_disp or date_iso,
                "title": title,
                "amount_vnd": amount or 0,
                "note": note,
                "dedup_key": dedup,
                "status": "error" if err else "new",
                "error": err,
            }
        )
        if len(parsed) >= 500:
            break
    return parsed


def parse_toll_file(filename: str, data: bytes) -> list[dict[str, Any]]:
    lower = (filename or "").lower()
    if lower.endswith(".csv"):
        text = data.decode("utf-8-sig", errors="replace")
        # Detect delimiter (comma or semicolon common in Vietnamese Excel CSV exports)
        sample = text[:2048]
        delim = ";" if sample.count(";") > sample.count(",") else ","
        reader = csv.reader(io.StringIO(text), delimiter=delim)
        return _rows_to_parsed([list(r) for r in reader])
    if lower.endswith(".xlsx"):
        try:
            import openpyxl  # type: ignore
        except ImportError as exc:
            raise ValueError("Server chưa cài openpyxl để đọc file Excel (.xlsx). Vui lòng dùng .csv hoặc cài `pip install openpyxl`.") from exc
        wb = openpyxl.load_workbook(io.BytesIO(data), read_only=True, data_only=True)
        try:
            ws = wb.active
            rows = [list(r) for r in ws.iter_rows(values_only=True)]
        finally:
            wb.close()
        return _rows_to_parsed(rows)
    raise ValueError("Chỉ hỗ trợ file .csv hoặc .xlsx.")


def build_toll_template_csv() -> bytes:
    buf = io.StringIO()
    writer = csv.writer(buf)
    writer.writerow(TOLL_TEMPLATE_HEADERS)
    for row in TOLL_TEMPLATE_SAMPLES:
        writer.writerow(row)
    return ("\ufeff" + buf.getvalue()).encode("utf-8")


def build_toll_template_xlsx() -> bytes:
    try:
        import openpyxl  # type: ignore
    except ImportError as exc:
        raise ValueError("Server chưa cài openpyxl. Hãy chạy `pip install openpyxl` hoặc tải mẫu CSV.") from exc
    wb = openpyxl.Workbook()
    ws = wb.active
    ws.title = "PhiDuongBo"
    ws.append(TOLL_TEMPLATE_HEADERS)
    for row in TOLL_TEMPLATE_SAMPLES:
        ws.append(row)
    for col, width in zip("ABCD", (20, 32, 16, 26)):
        ws.column_dimensions[col].width = width
    out = io.BytesIO()
    wb.save(out)
    return out.getvalue()
