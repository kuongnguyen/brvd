"""Unit tests for BRVD Web Console parsers, database idempotency, and health advisor."""
from __future__ import annotations

import struct
import tempfile
import unittest
from pathlib import Path

from server.db import Database
from server.health_advisor import evaluate_health
from server.parsers import (
    ESP_APP_DESC_MAGIC,
    ESP_APP_DESC_OFFSET,
    ESP_APP_DESC_SIZE,
    ESP_IMAGE_MAGIC,
    is_safe_log_filename,
    log_has_error,
    parse_esp_app_desc,
    parse_h1_line,
    parse_j1_line,
    redact_vin_text,
)


def _make_fake_bin(version: str = "0.2.0", project: str = "brvd", idf: str = "v6.1.1", size: int = 1024) -> bytes:
    buf = bytearray(max(size, ESP_APP_DESC_OFFSET + ESP_APP_DESC_SIZE))
    buf[0] = ESP_IMAGE_MAGIC
    struct.pack_into("<I", buf, ESP_APP_DESC_OFFSET, ESP_APP_DESC_MAGIC)
    v_b = version.encode("ascii")[:31]
    p_b = project.encode("ascii")[:31]
    i_b = idf.encode("ascii")[:31]
    buf[ESP_APP_DESC_OFFSET + 16 : ESP_APP_DESC_OFFSET + 16 + len(v_b)] = v_b
    buf[ESP_APP_DESC_OFFSET + 48 : ESP_APP_DESC_OFFSET + 48 + len(p_b)] = p_b
    buf[ESP_APP_DESC_OFFSET + 112 : ESP_APP_DESC_OFFSET + 112 + len(i_b)] = i_b
    return bytes(buf)


class TestParsers(unittest.TestCase):
    def test_j1_valid_and_malformed(self) -> None:
        rec = parse_j1_line("J1,48,14200,2820,1590,1290,14000,480,2380,88,5\n")
        self.assertIsNotNone(rec)
        assert rec is not None
        self.assertEqual(rec.id, 48)
        self.assertEqual(rec.distance_m, 14200)
        self.assertEqual(rec.flags, 5)
        self.assertIsNone(parse_j1_line("J1,0,100,60,30,10,100,100,1000,85,1"))
        self.assertIsNone(parse_j1_line("BAD,1,2,3"))
        self.assertIsNone(parse_j1_line("J1,1,2,3"))

    def test_h1_valid_and_dedup(self) -> None:
        h = parse_h1_line("H1,690,LIVE,OFF,0,OK,NONE,7/7,64,1240,0,CLOSED LOOP,-1.6,2.3\n")
        self.assertIsNotNone(h)
        assert h is not None
        self.assertEqual(h.uptime_s, 690)
        self.assertEqual(h.mil, "OFF")
        self.assertEqual(h.ltft_pct, "2.3")
        self.assertEqual(len(h.dedup_key()), 24)
        self.assertIsNone(parse_h1_line("H1,bad,LIVE"))

    def test_vin_redaction_and_log_safety(self) -> None:
        raw = "I (100) ok\n49 02 01 4D 48 4B 41\nVIN=MHK12345678901\nERR timeout\n"
        clean = redact_vin_text(raw)
        self.assertNotIn("49 02", clean)
        self.assertNotIn("MHK12345678901", clean)
        self.assertIn("[VIN_REDACTED]", clean)
        self.assertTrue(log_has_error(clean))
        self.assertTrue(is_safe_log_filename("vgate_016.log"))
        self.assertFalse(is_safe_log_filename("../etc/passwd"))
        self.assertFalse(is_safe_log_filename("journeys.csv"))

    def test_esp_app_desc_validation(self) -> None:
        meta = parse_esp_app_desc(_make_fake_bin("0.2.1", "brvd", "v6.1.1"))
        self.assertEqual(meta.version, "0.2.1")
        self.assertEqual(meta.project_name, "brvd")
        self.assertEqual(meta.idf_ver, "v6.1.1")
        self.assertEqual(len(meta.sha256), 64)
        with self.assertRaises(ValueError):
            parse_esp_app_desc(_make_fake_bin("0.2.1", "other_app"))
        with self.assertRaises(ValueError):
            parse_esp_app_desc(b"\x00" * 512)
        with self.assertRaises(ValueError):
            parse_esp_app_desc(_make_fake_bin("0.2.1", size=3 * 1024 * 1024 + 1))


class TestDatabaseAndAdvisor(unittest.TestCase):
    def test_trip_upsert_preserves_user_note_and_health_dedup(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            db = Database(Path(tmp) / "brvd.db")
            t1 = parse_j1_line("J1,7,5000,600,400,400,5000,600,2500,86,5")
            assert t1 is not None
            self.assertTrue(db.upsert_trip(t1))
            self.assertTrue(db.update_trip_meta(7, "Đi làm", "Thoáng"))
            t1_upd = parse_j1_line("J1,7,5500,650,430,430,5500,620,2600,87,5")
            assert t1_upd is not None
            self.assertFalse(db.upsert_trip(t1_upd))
            rows = db.list_trips()
            self.assertEqual(rows[0]["distance_m"], 5500)
            self.assertEqual(rows[0]["name"], "Đi làm")
            self.assertEqual(rows[0]["note"], "Thoáng")

            h = parse_h1_line("H1,900,LIVE,ON,1,STORED,P0171,5/7,19,412,12,CLOSED LOOP,3.2,18.2")
            assert h is not None
            self.assertTrue(db.insert_health(h))
            self.assertFalse(db.insert_health(h))  # idempotent
            verdict = evaluate_health(db.list_health()[0])
            self.assertEqual(verdict["tone"], "danger")
            self.assertIn("P0171", verdict["dtc_codes"])
            self.assertFalse(verdict["readiness_ok"])

    def test_ota_release_lifecycle(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            db = Database(Path(tmp) / "brvd.db")
            m1 = parse_esp_app_desc(_make_fake_bin("0.2.0"))
            m2 = parse_esp_app_desc(_make_fake_bin("0.2.1"))
            db.upsert_ota_release(m1, "brvd-0.2.0.bin", "first", set_pending=True)
            db.set_ota_status("0.2.0", "running")
            db.upsert_ota_release(m2, "brvd-0.2.1.bin", "second", set_pending=True)
            self.assertEqual(db.get_pending_ota()["version"], "0.2.1")
            db.set_ota_status("0.2.1", "healthy")
            db.set_ota_status("0.2.1", "running")
            self.assertIsNone(db.get_pending_ota())
            self.assertIsNone(db.delete_ota_release("0.2.1"))  # cannot delete running
            self.assertEqual(db.delete_ota_release("0.2.0"), "brvd-0.2.0.bin")


if __name__ == "__main__":
    unittest.main()
