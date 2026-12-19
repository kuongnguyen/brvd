"""Unit tests for BRVD Web Console parsers, database idempotency, and health advisor."""
from __future__ import annotations

import struct
import tempfile
import unittest
from pathlib import Path

from server.cost_helpers import (
    MAX_ATTACHMENT_BYTES,
    build_toll_template_csv,
    parse_toll_file,
    validate_attachment,
)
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

    def test_cost_management_expenses(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            db = Database(Path(tmp) / "brvd.db")
            eid = db.add_expense("inspection", "2026-12-19", "Đăng kiểm + Phí ĐB 12 tháng", 1900000, 24650, "2027-12-19", "Trung tâm ĐK")
            db.add_expense("toll", "2026-12-18", "Nạp ETC VETC", 500000)
            all_rows = db.list_expenses()
            self.assertEqual(len(all_rows), 2)
            insp = db.list_expenses(category="inspection")
            self.assertEqual(len(insp), 1)
            self.assertEqual(insp[0]["next_due_date"], "2027-12-19")
            deleted, atts = db.delete_expense(eid)
            self.assertTrue(deleted)
            self.assertEqual(atts, [])
            self.assertEqual(len(db.list_expenses()), 1)

    def test_attachments_and_toll_import(self) -> None:
        name, ext, mime = validate_attachment("hoa_don.pdf", b"%PDF-1.7 test")
        self.assertEqual((ext, mime), (".pdf", "application/pdf"))
        self.assertTrue(name.endswith(".pdf"))

        _, ext_jpg, mime_jpg = validate_attachment("photo.jpeg", b"\xff\xd8\xff\xe0abc")
        self.assertEqual((ext_jpg, mime_jpg), (".jpg", "image/jpeg"))

        _, ext_png, mime_png = validate_attachment("shot.png", b"\x89PNG\r\n\x1a\nabc")
        self.assertEqual((ext_png, mime_png), (".png", "image/png"))

        with self.assertRaises(ValueError):
            validate_attachment("fake.pdf", b"not a pdf")
        with self.assertRaises(ValueError):
            validate_attachment("script.exe", b"MZ123")
        with self.assertRaises(ValueError):
            validate_attachment("huge.pdf", b"%PDF-" + b"0" * MAX_ATTACHMENT_BYTES)

        tpl = build_toll_template_csv()
        rows = parse_toll_file("mau.csv", tpl)
        self.assertEqual(len(rows), 2)
        self.assertEqual(rows[0]["amount_vnd"], 35000)
        self.assertEqual(rows[0]["date"], "2026-12-19")
        self.assertEqual(rows[0]["status"], "new")

        # Semicolon-delimited Vietnamese CSV with dotted VND amount
        vn_csv = "Ngày giờ;Trạm thu phí;Số tiền;Ghi chú\n19/12/2026 09:30;Cao toc HN-HP;105.000;VETC\n".encode("utf-8")
        vn_rows = parse_toll_file("vetc.csv", vn_csv)
        self.assertEqual(len(vn_rows), 1)
        self.assertEqual(vn_rows[0]["date"], "2026-12-19")
        self.assertEqual(vn_rows[0]["amount_vnd"], 105000)

        with tempfile.TemporaryDirectory() as tmp:
            db = Database(Path(tmp) / "brvd.db")
            eid = db.add_expense(
                "insurance", "2026-12-19", "BH than vo", 8500000, 24650, "2027-12-19",
                attachment_name="bh.pdf", attachment_path="abc.pdf", attachment_mime="application/pdf", attachment_size=1234,
                dedup_key=vn_rows[0]["dedup_key"],
            )
            self.assertTrue(db.expense_dedup_exists(vn_rows[0]["dedup_key"]))
            deleted, atts = db.delete_expense(eid)
            self.assertTrue(deleted)
            self.assertEqual(atts, ["abc.pdf"])

    def test_multi_attachments_and_legacy_migration(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            db_path = Path(tmp) / "brvd.db"
            db = Database(db_path)
            eid = db.add_expense(
                "maintenance", "2026-12-19", "Bảo dưỡng 25,000 km", 2400000, 25000, "",
                "Gara Honda",
                attachment_name="legacy_inv.pdf", attachment_path="legacy_1.pdf",
                attachment_mime="application/pdf", attachment_size=500,
            )
            # Re-open triggers idempotent migration from legacy columns into expense_attachments
            db2 = Database(db_path)
            self.assertEqual(db2.count_expense_attachments(eid), 1)
            # Re-opening again must not duplicate migrated row
            db3 = Database(db_path)
            self.assertEqual(db3.count_expense_attachments(eid), 1)

            ids = []
            for i in range(2, 6):
                ids.append(db3.add_expense_attachment(eid, f"doc_{i}.png", f"stored_{i}.png", "image/png", 100 * i))
            self.assertEqual(db3.count_expense_attachments(eid), 5)

            rows = db3.list_expenses(category="maintenance")
            self.assertEqual(len(rows[0]["attachments"]), 5)
            self.assertEqual(rows[0]["attachments"][0]["filename"], "legacy_inv.pdf")

            ok, sp = db3.delete_attachment(ids[0])
            self.assertTrue(ok)
            self.assertEqual(sp, "stored_2.png")
            self.assertEqual(db3.count_expense_attachments(eid), 4)

            deleted, all_paths = db3.delete_expense(eid)
            self.assertTrue(deleted)
            self.assertEqual(set(all_paths), {"legacy_1.pdf", "stored_3.png", "stored_4.png", "stored_5.png"})
            self.assertEqual(db3.count_expense_attachments(eid), 0)

    def test_quick_add_fillup_zero_optional_fields(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            db = Database(Path(tmp) / "brvd.db")
            fid = db.add_fillup("2026-12-19", 0, 0, round(700000 / 21500, 3), 0, 21500, "Petrolimex")
            self.assertGreater(fid, 0)
            rows = db.list_fillups()
            self.assertEqual(rows[0]["price_vnd"], 21500)
            self.assertEqual(rows[0]["odo_km"], 0)
            self.assertEqual(rows[0]["distance_km"], 0)
            self.assertEqual(rows[0]["maf_l"], 0)
            self.assertEqual(rows[0]["note"], "Petrolimex")

    def test_gps_points_segments_and_trip_track(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            db = Database(Path(tmp) / "brvd.db")
            t1 = parse_j1_line("J1,10,5000,600,400,400,5000,600,2500,86,5")
            assert t1 is not None
            db.upsert_trip(t1)

            # Segment 1 (3 points, 30s apart)
            self.assertTrue(db.insert_gps_point(1700000000, 10.7290, 106.7180, vel_kmh=25.0, acc_m=5.0))
            self.assertFalse(db.insert_gps_point(1700000000, 10.7290, 106.7180, vel_kmh=25.0, acc_m=5.0))  # duplicate
            self.assertTrue(db.insert_gps_point(1700000030, 10.7310, 106.7200, vel_kmh=35.0, acc_m=6.0))
            self.assertTrue(db.insert_gps_point(1700000060, 10.7335, 106.7225, vel_kmh=40.0, acc_m=4.0))

            # Gap > 5 min -> Segment 2 (2 points)
            self.assertTrue(db.insert_gps_point(1700001000, 10.7400, 106.7300, vel_kmh=20.0, acc_m=8.0))
            self.assertTrue(db.insert_gps_point(1700001060, 10.7420, 106.7320, vel_kmh=30.0, acc_m=5.0))

            status = db.get_gps_status()
            self.assertEqual(status["point_count"], 5)
            self.assertEqual(status["latest_tst"], 1700001060)

            segs = db.list_gps_segments(gap_s=300)
            self.assertEqual(len(segs), 2)
            self.assertEqual(segs[0]["point_count"], 2)  # newest first
            self.assertEqual(segs[1]["point_count"], 3)
            self.assertGreater(segs[1]["distance_km"], 0.5)

            assigned = db.assign_gps_range_to_trip(10, segs[1]["start_tst"], segs[1]["end_tst"])
            self.assertEqual(assigned["point_count"], 3)
            self.assertEqual(db.list_trip_track_counts()[10], 3)

            track = db.get_trip_track(10)
            self.assertEqual(track["point_count"], 3)
            self.assertAlmostEqual(track["points"][0]["lat"], 10.7290, places=4)

            self.assertTrue(db.delete_trip_track(10))
            self.assertEqual(db.get_trip_track(10)["point_count"], 0)


if __name__ == "__main__":
    unittest.main()
