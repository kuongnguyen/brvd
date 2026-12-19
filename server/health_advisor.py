"""Translates BRVD H1 health snapshots into plain-Vietnamese diagnostics for everyday drivers."""
from __future__ import annotations

import re
from typing import Any, Optional

DTC_DICTIONARY: dict[str, tuple[str, str]] = {
    "P0171": ("Hỗn hợp nhiên liệu quá nghèo (Bank 1)", "Kiểm tra rò rỉ chân không cổ hút, cảm biến MAF và áp suất bơm xăng."),
    "P0172": ("Hỗn hợp nhiên liệu quá giàu (Bank 1)", "Kiểm tra kim phun rò rỉ, cảm biến oxy O2 hoặc lọc gió bị nghẹt."),
    "P0128": ("Nhiệt độ nước mát thấp hơn ngưỡng chuẩn", "Van hằng nhiệt có thể bị kẹt mở; kiểm tra lại khi máy nguội."),
    "P0300": ("Bỏ máy ngẫu nhiên nhiều xi-lanh", "Kiểm tra bugi, mobin đánh lửa và chất lượng xăng."),
    "P0301": ("Bỏ máy xi-lanh 1", "Kiểm tra bugi / mobin số 1."),
    "P0302": ("Bỏ máy xi-lanh 2", "Kiểm tra bugi / mobin số 2."),
    "P0303": ("Bỏ máy xi-lanh 3", "Kiểm tra bugi / mobin số 3."),
    "P0304": ("Bỏ máy xi-lanh 4", "Kiểm tra bugi / mobin số 4."),
    "P0420": ("Hiệu suất bầu xúc tác khí thải thấp (Bank 1)", "Kiểm tra cảm biến O2 sau bầu xúc tác và tình trạng bầu lọc khí thải."),
    "P0562": ("Điện áp hệ thống thấp", "Kiểm tra ắc quy 12V và máy phát điện."),
    "P0563": ("Điện áp hệ thống cao", "Kiểm tra bộ tiết chế máy phát điện."),
}


def _parse_float(value: Optional[str]) -> Optional[float]:
    if not value:
        return None
    m = re.search(r"[-+]?\d+(?:\.\d+)?", value.replace(",", ""))
    if not m:
        return None
    try:
        return float(m.group(0))
    except ValueError:
        return None


def _parse_readiness(raw: str) -> tuple[Optional[int], Optional[int]]:
    m = re.search(r"(\d+)\s*/\s*(\d+)", raw or "")
    if not m:
        return None, None
    return int(m.group(1)), int(m.group(2))


def evaluate_health(latest: Optional[dict[str, Any]]) -> dict[str, Any]:
    if not latest:
        return {
            "has_data": False,
            "score": None,
            "tone": "muted",
            "badge": "Chưa có dữ liệu",
            "title": "Chưa nhận bản chụp sức khỏe H1",
            "summary": "BRVD sẽ tự chốt dòng H1 vào /logs/health.csv ở checkpoint 5 phút, khi bấm SAVE LOG ở Settings hoặc khi kết thúc chuyến đi LIVE.",
            "advice": ["Kết nối xe với Vgate iCar Pro và hoàn thành một chuyến đi >= 0.2 km hoặc >= 60 s."],
            "mil": "--",
            "dtc_codes": [],
            "dtc_details": [],
            "readiness_done": None,
            "readiness_total": None,
            "readiness_ok": False,
            "readiness_explain": "Chưa có dữ liệu Readiness từ xe.",
            "ltft_pct": None,
            "stft_pct": None,
            "dist_clear_km": "--",
            "warmups": "--",
            "fuel_system": "--",
        }

    mil_raw = (latest.get("mil") or "--").upper()
    mil_on = mil_raw == "ON"
    codes_raw = (latest.get("dtc_codes") or "").strip().upper()
    dtc_codes = [] if codes_raw in ("", "NONE", "--") else [c for c in codes_raw.split() if re.match(r"^[PCBU][0-9A-F]{4}$", c)]
    ltft = _parse_float(latest.get("ltft_pct"))
    stft = _parse_float(latest.get("stft_pct"))
    rd_done, rd_total = _parse_readiness(latest.get("readiness") or "")

    score = 100
    advice: list[str] = []
    tone = "accent"

    if mil_on or dtc_codes:
        score -= 40 if mil_on else 25
        tone = "danger"
    if ltft is not None:
        abs_ltft = abs(ltft)
        if abs_ltft >= 15:
            score -= 20
            tone = "danger"
        elif abs_ltft >= 8:
            score -= 14
            if tone == "accent":
                tone = "warn"
            advice.append(f"LTFT đang ở mức {ltft:+.1f}% (chuẩn ±5%). Nên kiểm tra lọc gió động cơ, vệ sinh cảm biến MAF và ống khí nạp.")
        elif abs_ltft > 5:
            score -= 5
    if rd_done is not None and rd_total is not None and rd_total > 0 and rd_done < rd_total:
        score -= min(12, (rd_total - rd_done) * 3)
        if tone == "accent":
            tone = "warn"

    score = max(0, min(100, score))

    dtc_details = []
    for code in dtc_codes:
        desc, hint = DTC_DICTIONARY.get(code, ("Mã lỗi OBD-II", "Đưa xe tới gara có máy chẩn đoán để kiểm tra chi tiết mã này."))
        dtc_details.append({"code": code, "description": desc, "hint": hint})
        advice.append(f"{code} ({desc}): {hint}")

    if mil_on or dtc_codes:
        label = dtc_codes[0] if dtc_codes else "MIL ON"
        badge = f"{len(dtc_codes)} Mã lỗi: {label}" if dtc_codes else "MIL đang sáng"
        title = f"Cần mang xe đi kiểm tra: {label}"
        summary = f"Đèn báo lỗi động cơ (MIL) đang {mil_raw}. Hệ thống ghi nhận {len(dtc_codes)} mã lỗi từ Mode 03."
        advice.append("Không tự ý xóa lỗi trước khi thợ kiểm tra để giữ dữ liệu chẩn đoán gốc.")
    elif tone == "warn":
        badge = "Cảnh báo sớm"
        title = "Chưa sáng đèn lỗi nhưng nên kiểm tra sớm"
        summary = "Đèn MIL tắt và chưa có mã lỗi DTC, tuy nhiên chỉ số bù xăng dài hạn hoặc Readiness cần được theo dõi."
    else:
        badge = "Không có lỗi"
        title = "Xe đang rất khỏe mạnh"
        summary = "Đèn báo lỗi động cơ (MIL) tắt, không có mã lỗi lưu trữ. Các chỉ số bù xăng và giám sát khí thải ổn định."
        if not advice:
            advice = [
                "Tiếp tục bảo dưỡng định kỳ theo lịch nhắc ODO cộng dồn.",
                "Không cần mang xe vào xưởng kiểm tra.",
            ]

    readiness_ok = (not mil_on) and (rd_done is not None and rd_total is not None and rd_done == rd_total and rd_total > 0)
    if mil_on:
        readiness_explain = "Đèn báo lỗi động cơ đang bật sáng — xe chưa đạt đăng kiểm khí thải cho đến khi sửa xong."
    elif readiness_ok:
        readiness_explain = "Toàn bộ cảm biến khí thải bắt buộc đã tự kiểm tra hoàn tất. Xe đủ điều kiện đăng kiểm."
    elif rd_done is not None and rd_total is not None:
        readiness_explain = f"Đã hoàn tất {rd_done}/{rd_total} mục giám sát khí thải. Cần thêm vài chu kỳ lái để các mục PENDING hoàn tất."
    else:
        readiness_explain = "Chưa đọc được số lượng mục Readiness từ ECU."

    return {
        "has_data": True,
        "score": score,
        "tone": tone,
        "badge": badge,
        "title": title,
        "summary": summary,
        "advice": advice,
        "mil": mil_raw,
        "dtc_codes": dtc_codes,
        "dtc_details": dtc_details,
        "readiness_done": rd_done,
        "readiness_total": rd_total,
        "readiness_ok": readiness_ok,
        "readiness_explain": readiness_explain,
        "ltft_pct": ltft,
        "stft_pct": stft,
        "dist_clear_km": latest.get("dist_clear_km") or "--",
        "warmups": latest.get("warmups") or "--",
        "fuel_system": latest.get("fuel_system") or "--",
        "recorded_at": latest.get("recorded_at"),
    }
