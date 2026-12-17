// UX5 presentation-model host tests (no LVGL). Fixtures are synthetic; the VIN is a SAMPLE.
#include "graphite_scene.hpp"
#include "alert.hpp"
#include <algorithm>
#include <cstring>
#include <iostream>
#include <string>

#define CHECK(expression) do { if (!(expression)) { std::cerr << __LINE__ << ": " #expression " FAIL\n"; return 1; } } while (false)
using namespace brvd;
using brvd::desktop::SceneKind;
namespace {
std::string text(const gfx::Field& field) { return field.text.data(); }
bool is(const gfx::Field& field, const char* state) { return std::strcmp(field.state, state) == 0; }
gfx::Model model(SceneKind kind, bool live = false) {
    const auto scene = desktop::make_scene(kind, live);
    return gfx::present(scene.snapshot, scene.trip);
}
}
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string_view test = argv[1];
    if (test == "formatting") {
        const auto m = model(SceneKind::Normal);
        CHECK(text(m.speed) == "64" && text(m.rpm) == "1,850" && text(m.coolant) == "86");
        CHECK(text(m.voltage) == "14.2" && text(m.load) == "24");
        CHECK(m.rpm.ratio > 2200 && m.rpm.ratio < 2400);                 // 1850 / 8000
        CHECK(m.speed_kmh == 64 && m.rpm_value == 1850 && m.coolant_c == 86);
        CHECK(text(m.drive_time) == "23:04" && text(m.moving_time) == "23:04");
        CHECK(text(m.trip_km) == "24.6" && text(m.avg_speed) == "64.0");
        CHECK(text(m.fuel_rate) == "1.3");
        CHECK(text(m.fuel_system) == "CLOSED LOOP" && text(m.stft) == "-1.6" && text(m.ltft) == "3.1");
        CHECK(text(m.warmups) == "102" && text(m.dist_since_clear) == "591");
        CHECK(text(m.mil) == "OFF" && text(m.dtc) == "0");
        std::array<char, 24> out{};
        gfx::format_duration(-5, out); CHECK(std::string(out.data()) == "00:00");
        gfx::format_duration(3725, out); CHECK(std::string(out.data()) == "1:02:05");
        CHECK(std::string(gfx::state_tag(m.speed)).empty());
    } else if (test == "readiness") {
        const auto m = model(SceneKind::Normal);
        const auto idx = [](Monitor monitor) { return static_cast<std::size_t>(monitor); };
        CHECK(text(m.ready_since_clear[idx(Monitor::Misfire)]) == "DONE");
        CHECK(text(m.ready_since_clear[idx(Monitor::Catalyst)]) == "PENDING");
        CHECK(m.ready_since_clear[idx(Monitor::Catalyst)].tone == gfx::Tone::Warn);
        CHECK(text(m.ready_since_clear[idx(Monitor::HeatedCatalyst)]) == "N/A");
        CHECK(text(m.ready_this_cycle[idx(Monitor::Components)]) == "DONE");
    } else if (test == "unavailable") {
        const auto d = model(SceneKind::Disconnected);
        for (const auto* f : {&d.speed, &d.rpm, &d.coolant, &d.voltage, &d.load, &d.trip_km, &d.fuel_rate,
                              &d.fuel_used, &d.mil, &d.vin, &d.vehicle_rows[1], &d.vehicle_rows[4]}) {
            CHECK(text(*f) == "--" && !f->current && is(*f, "DISCONNECTED"));
        }
        CHECK(!d.ready_since_clear[0].current && text(d.ready_since_clear[0]) == "--");
        const auto s = model(SceneKind::Stale);
        CHECK(text(s.speed) == "--" && is(s.speed, "STALE") && std::string(gfx::state_tag(s.speed)) == "STALE");
        const auto e = model(SceneKind::Empty);
        CHECK(text(e.load) == "--" && is(e.load, "UNAVAILABLE") && std::string(gfx::state_tag(e.load)) == "NO DATA");
        CHECK(text(e.vin) == "NOT READ");
        CHECK(text(e.vehicle_rows[0]) == "NOT AVAILABLE");               // odometer: no PID on this ECU
        CHECK(text(e.fuel_used) == "--");
        const auto f = model(SceneKind::Faults);
        CHECK(text(f.speed) != "64" || !f.speed.current);
        CHECK(!f.mil.current || text(f.mil) == "OFF" || text(f.mil) == "ON");
    } else if (test == "vin") {
        const auto m = model(SceneKind::Normal);
        CHECK(m.vin.current && text(m.vin) == "ZSAMPLE0000000001");
        CHECK(is(model(SceneKind::Disconnected).vin, "DISCONNECTED"));
    } else if (test == "badges") {
        const auto sim = model(SceneKind::Normal, false);
        CHECK(std::string(sim.source_badge) == "SIMULATED" && std::string(sim.ble_badge) == "BLE OFF" &&
              std::string(sim.obd_badge) == "OBD MOCK" && text({}) == "--");
        const auto live = model(SceneKind::Normal, true);
        CHECK(std::string(live.source_badge) == "LIVE OBD" && std::string(live.ble_badge) == "BLE ON" &&
              std::string(live.obd_badge) == "OBD LIVE");
        CHECK(std::string(model(SceneKind::Disconnected, true).ble_badge) == "BLE OFF");
    } else if (test == "alert_levels") {
        using gfx::Level; const gfx::AlertConfig cfg;           // defaults: limit 80, RPM 3500/5000
        const auto s = gfx::speed_thresholds(cfg);
        CHECK(s.caution == 75 && s.alarm == 80);
        CHECK(gfx::classify(Level::Normal, 74, s, 2) == Level::Normal);
        CHECK(gfx::classify(Level::Normal, 75, s, 2) == Level::Caution);
        CHECK(gfx::classify(Level::Normal, 80, s, 2) == Level::Alarm);
        const auto r = gfx::rpm_thresholds(cfg, true, 90);
        CHECK(r.caution == 3500 && r.alarm == 5000);
        CHECK(gfx::classify(Level::Normal, 3499, r, 100) == Level::Normal);
        CHECK(gfx::classify(Level::Normal, 3500, r, 100) == Level::Caution);
        CHECK(gfx::classify(Level::Normal, 4999, r, 100) == Level::Caution);
        CHECK(gfx::classify(Level::Normal, 5000, r, 100) == Level::Alarm);
        CHECK(gfx::classify(Level::Normal, 7000, r, 100) == Level::Alarm);
    } else if (test == "alert_hysteresis") {
        using gfx::Level; const gfx::Thresholds t{3500, 5000};
        CHECK(gfx::classify(Level::Alarm, 4950, t, 100) == Level::Alarm);       // inside the band: hold
        CHECK(gfx::classify(Level::Alarm, 4899, t, 100) == Level::Caution);     // below alarm - 100: drop one level
        CHECK(gfx::classify(Level::Alarm, 3450, t, 100) == Level::Caution);
        CHECK(gfx::classify(Level::Alarm, 3399, t, 100) == Level::Normal);      // large drop goes straight to Normal
        CHECK(gfx::classify(Level::Caution, 3450, t, 100) == Level::Caution);
        CHECK(gfx::classify(Level::Caution, 3399, t, 100) == Level::Normal);
        CHECK(gfx::classify(Level::Caution, 4950, t, 100) == Level::Caution);   // never raised by the hysteresis band
        const gfx::Thresholds v{75, 80};
        CHECK(gfx::classify(Level::Alarm, 79, v, 2) == Level::Alarm && gfx::classify(Level::Alarm, 77, v, 2) == Level::Caution);
        CHECK(gfx::classify(Level::Caution, 73, v, 2) == Level::Caution && gfx::classify(Level::Caution, 72, v, 2) == Level::Normal);
        Level level = Level::Normal; int changes = 0;                              // chatter around a threshold: no flicker
        for (int rpm : {4990, 5000, 4990, 5010, 4960, 5000, 4990}) { const auto next = gfx::classify(level, rpm, t, 100); changes += next != level; level = next; }
        CHECK(changes == 2 && level == Level::Alarm);                              // Normal->Caution->Alarm only
    } else if (test == "alert_cold") {
        gfx::AlertConfig cfg;
        auto t = gfx::rpm_thresholds(cfg, true, 59);
        CHECK(t.caution == 2500 && t.alarm == 3500);                              // cold: coolant < 60
        t = gfx::rpm_thresholds(cfg, true, 60);
        CHECK(t.caution == 3500 && t.alarm == 5000);
        t = gfx::rpm_thresholds(cfg, false, 20);
        CHECK(t.caution == 3500 && t.alarm == 5000);                              // unknown coolant: warm thresholds
        cfg.cold_rule = false;
        t = gfx::rpm_thresholds(cfg, true, 20);
        CHECK(t.caution == 3500 && t.alarm == 5000);
        cfg.cold_rule = true; cfg.rpm_caution = 2000; cfg.rpm_alarm = 3000;      // user thresholds already below the cold ones
        t = gfx::rpm_thresholds(cfg, true, 20);
        CHECK(t.caution == 2000 && t.alarm == 3000);
    } else if (test == "alert_config") {
        gfx::AlertConfig bad; bad.speed_limit_kmh = 500; bad.rpm_caution = 7990; bad.rpm_alarm = 100;
        const auto ok = gfx::sanitize(bad);
        CHECK(ok.speed_limit_kmh == 200 && ok.rpm_caution == 7900 && ok.rpm_alarm == 8000);
        bad = gfx::AlertConfig{}; bad.speed_limit_kmh = 3; bad.rpm_caution = 10;
        const auto low = gfx::sanitize(bad);
        CHECK(low.speed_limit_kmh == 30 && low.rpm_caution == 1000 && low.rpm_alarm == 5000);
        bad = gfx::AlertConfig{}; bad.version = 9; bad.speed_limit_kmh = 120;
        CHECK(gfx::sanitize(bad) == gfx::AlertConfig{});                           // unknown version -> defaults
        CHECK(gfx::sanitize(gfx::AlertConfig{}) == gfx::AlertConfig{});
        const gfx::AlertConfig d; CHECK(d.enabled && d.cold_rule && d.speed_limit_kmh == 80 && d.rpm_caution == 3500 && d.rpm_alarm == 5000);
    } else if (test == "trip_extremes") {
        const auto scene = desktop::make_scene(SceneKind::Normal, false);
        CHECK(scene.trip.max_speed_kmh == 64 && scene.trip.max_rpm == 1850);
        CHECK(scene.trip.has_coolant && scene.trip.peak_coolant_c == 86);
        const auto none = desktop::make_scene(SceneKind::Empty, false);
        CHECK(!none.trip.has_coolant && none.trip.max_speed_kmh == 0);
    } else if (test == "journey_record") {
        const auto scene = desktop::make_scene(SceneKind::Normal, false);
        const auto r = make_record(7, scene.trip);
        CHECK(r.id == 7 && r.distance_m > 24500 && r.distance_m < 24700 && r.engine_s == 1384 && r.moving_s == 1384);
        CHECK(r.max_speed_dkmh == 640 && r.max_rpm == 1850 && r.peak_coolant_c == 86 && r.has_coolant() && r.has_fuel());
        CHECK(record_qualifies(r));
        TripRecord small; small.id = 1; small.distance_m = 199; small.engine_s = 59;
        CHECK(!record_qualifies(small));
        small.engine_s = 60; CHECK(record_qualifies(small));
        small.engine_s = 0; small.distance_m = 200; CHECK(record_qualifies(small));
        char line[kLineMax];
        const auto n = format_record(r, line, sizeof line);
        CHECK(n > 0 && line[n - 1] == '\n' && n < kLineMax);
        TripRecord back; CHECK(parse_record(line, back) && back == r);
        TripRecord cold; cold.id = 3; cold.peak_coolant_c = -5; cold.flags = TripRecord::kCoolant;
        CHECK(format_record(cold, line, sizeof line) > 0 && parse_record(line, back) && back == cold);
        CHECK(format_record(r, line, 10) == 0);
        for (const char* bad : {"", "J2,1,2,3,4,5,6,7,8,9,0", "J1,0,1,1,1,1,1,1,1,1,0", "J1,1,2,3", "J1,1,2,3,4,5,6,7,8,9,9",
                                "J1,1,2,3,4,5,6,7,8,9,1,junk", "J1,1,2,3,4,5,6,7,8,999,1", "garbage"})
            CHECK(!parse_record(bad, back));
        double v = 0;
        TripRecord t; t.distance_m = 10000; t.moving_s = 9; CHECK(!t.avg_speed(v));
        t.moving_s = 1800; CHECK(t.avg_speed(v) && v > 19.9 && v < 20.1);
        t.flags = TripRecord::kFuel; t.fuel_ml = 800; t.fuel_distance_m = 99; CHECK(!t.avg_l100(v));
        t.fuel_distance_m = 10000; CHECK(t.avg_l100(v) && v > 7.9 && v < 8.1);
    } else if (test == "journey_history") {
        JourneyHistory h;
        CHECK(h.size() == 0 && h.next_id() == 1 && !h.upsert(TripRecord{}));
        TripRecord r; r.id = 1; r.distance_m = 1000; CHECK(h.upsert(r));
        r.distance_m = 2000; CHECK(h.upsert(r) && h.size() == 1 && h.at(0).distance_m == 2000);   // checkpoint then final
        r.id = 2; CHECK(h.upsert(r) && h.size() == 2 && h.next_id() == 3 && h.find(1) && !h.find(9));
        CHECK(h.total_km() > 3.99 && h.total_km() < 4.01);
        JourneyHistory big;
        for (std::uint32_t i = 1; i <= kMaxTrips + 20; ++i) { TripRecord x; x.id = i; x.distance_m = 1000; CHECK(big.upsert(x)); }
        CHECK(big.size() == kMaxTrips && big.at(0).id == 21 && big.at(kMaxTrips - 1).id == kMaxTrips + 20);
        CHECK(big.next_id() == kMaxTrips + 21 && !big.find(20));
        big.clear(); CHECK(big.size() == 0 && big.next_id() == 1);
    } else if (test == "journey_model") {
        auto live = model(SceneKind::Normal, true);
        JourneyHistory h; int off = 0;
        auto j = gfx::present_journeys(&h, live, 0, off);
        CHECK(j.history_empty && text(j.rows[0]) == "64 / 64" && std::string(j.summary.data()) == "NO SAVED TRIPS");
        CHECK(j.live_selected && j.bars[6].present && j.bars[6].live && j.bars[6].selected && !j.bars[5].present);
        CHECK(std::string(j.bars[6].label.data()) == "LIVE" && std::string(j.range.data()) == "LIVE");
        CHECK(std::string(j.status.data()) == "RECORDING" && !j.can_older && !j.can_newer);
        { int o = 0; const auto n = gfx::present_journeys(nullptr, live, 7, o); CHECK(n.history_empty && n.live_selected && n.bars[6].live); }
        CHECK(text(j.distance) == "24.6" && text(j.drive_time) == "23:04" && text(j.rows[1]) == "23m / 0m");
        CHECK(text(j.rows[4]) == "1850 / 86" && text(j.rows[2]) != "--" && text(j.avg_fuel) != "--");
        for (std::uint32_t i = 1; i <= 10; ++i) {
            TripRecord r; r.id = i; r.distance_m = i * 2000; r.engine_s = 600 * i; r.moving_s = 300 * i;
            r.max_speed_dkmh = 800; r.max_rpm = 3000; r.peak_coolant_c = 90; r.flags = TripRecord::kCoolant; h.upsert(r);
        }
        j = gfx::present_journeys(&h, live, 0, off);
        CHECK(!j.history_empty && j.can_older && !j.can_newer && std::string(j.range.data()) == "#5 - LIVE");
        CHECK(std::string(j.summary.data()) == "10 trips, 110 km");
        CHECK(std::string(j.bars[0].label.data()) == "#5" && std::string(j.bars[5].label.data()) == "#10" && j.bars[5].ratio > 8100 && j.bars[5].ratio < 8160);
        j = gfx::present_journeys(&h, live, 4, off);                       // select a saved trip
        CHECK(!j.live_selected && j.bars[0].id == 5 && !j.bars[0].selected);
        CHECK(std::string(j.title.data()) == "TRIP #4" && std::string(j.status.data()) == "SAVED");
        CHECK(text(j.distance) == "8.0" && text(j.rows[0]) == "24 / 80");
        CHECK(text(j.rows[1]) == "20m / 20m" && text(j.rows[2]) == "--" && text(j.rows[3]) == "--" && text(j.rows[4]) == "3000 / 90");
        off = 1; j = gfx::present_journeys(&h, live, 0, off);
        CHECK(off == 1 && j.can_newer && j.can_older && std::string(j.range.data()) == "#4 - #10" && !j.bars[6].live);
        off = 99; j = gfx::present_journeys(&h, live, 0, off);
        CHECK(off == 4 && !j.can_older && std::string(j.range.data()) == "#1 - #7");
        off = 0; j = gfx::present_journeys(&h, live, 999, off);             // unknown id falls back to live
        CHECK(j.live_selected && std::string(j.title.data()) == "THIS TRIP");
        // Live data not usable: never show 0 or a stale number.
        for (auto kind : {SceneKind::Disconnected, SceneKind::Stale}) {
            const auto bad = model(kind, true);
            j = gfx::present_journeys(&h, bad, 0, off);
            CHECK(text(j.distance) == "--" && !j.distance.current && text(j.rows[0]) == "--" && std::string(j.bars[6].value.data()) == "--");
            CHECK(std::string(j.status.data()) != "RECORDING" && j.bars[6].ratio == 0);
        }
        j = gfx::present_journeys(&h, model(SceneKind::Disconnected, true), 0, off);
        CHECK(std::string(j.status.data()) == "DISCONNECTED");
    } else if (test == "health") {
        const auto n = model(SceneKind::Normal);
        CHECK(n.dtc_list_ok && n.dtc_listed == 0 && text(n.dtc_state) == "NO STORED CODES" && n.dtc_state.tone == gfx::Tone::Accent);
        CHECK(text(n.mil) == "OFF" && text(n.dtc) == "0" && text(n.ready_summary).find("DONE") != std::string::npos);
        const auto c = model(SceneKind::Codes, true);
        CHECK(c.dtc_list_ok && c.dtc_listed == 8 && c.dtc_reported == 8 && text(c.dtc_state) == "8 STORED" && c.dtc_state.tone == gfx::Tone::Warn);
        CHECK(std::string(c.dtc_codes[0].data()) == "P0133" && std::string(c.dtc_codes[3].data()) == "U0100" &&
              std::string(c.dtc_codes[4].data()) == "B3234" && std::string(c.dtc_codes[7].data()) == "P0300");
        CHECK(text(c.mil) == "ON" && c.mil.tone == gfx::Tone::Danger && text(c.dtc) == "8");
        auto scene = desktop::make_scene(SceneKind::Codes, true);                 // ECU count disagrees with the list
        scene.snapshot.channels[static_cast<std::size_t>(Ch::DtcCount)].value = 3;
        CHECK(text(gfx::present(scene.snapshot, scene.trip).dtc_state) == "8 LISTED, COUNT 3");
        const auto d = model(SceneKind::Disconnected, true);
        CHECK(!d.dtc_list_ok && d.dtc_listed == 0 && is(d.dtc_state, "DISCONNECTED") && std::string(d.dtc_reason) == "No vehicle link");
        const auto f = model(SceneKind::Faults, true);
        CHECK(!f.dtc_list_ok && text(f.dtc_state) == "NO DATA" && std::string(f.dtc_reason) == "ECU did not answer Mode 03");
        const auto e = model(SceneKind::Empty, true);
        CHECK(!e.dtc_list_ok && text(e.dtc_state) == "NOT READ");                // connected, never read
        auto old = desktop::make_scene(SceneKind::Codes, true);                  // older than kDtcStaleMs: not shown as a list
        old.snapshot.dtc.validity = Validity::Stale;
        const auto s = gfx::present(old.snapshot, old.trip);
        CHECK(!s.dtc_list_ok && text(s.dtc_state) == "STALE" && s.dtc_listed == 0);
        // Manual Health log CSV formatting: fixed 14 columns, never includes VIN, handles codes & disconnected.
        char line[gfx::kHealthLogLineMax];
        const auto n1 = gfx::format_health_log(c, 420, line, sizeof line);
        CHECK(n1 > 0 && line[n1 - 1] == '\n');
        const std::string csv1(line, n1);
        CHECK(csv1.rfind("H1,420,LIVE OBD,ON,8,8 STORED,P0133 ", 0) == 0);
        CHECK(csv1.find("ZSAMPLE") == std::string::npos);                        // VIN never written
        CHECK(std::count(csv1.begin(), csv1.end(), ',') == 13);                  // 14 CSV columns
        const auto n2 = gfx::format_health_log(n, 10, line, sizeof line);
        CHECK(n2 > 0 && std::string(line, n2).find(",NO STORED CODES,NONE,") != std::string::npos);
        const auto n3 = gfx::format_health_log(d, 0, line, sizeof line);
        CHECK(n3 > 0 && std::string(line, n3).find(",--,--,--,--,") != std::string::npos);
        CHECK(gfx::format_health_log(c, 1, line, 10) == 0);                      // too small buffer rejected
    } else return 2;
    return 0;
}
