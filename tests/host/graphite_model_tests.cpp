// UX5 presentation-model host tests (no LVGL). Fixtures are synthetic; the VIN is a SAMPLE.
#include "graphite_scene.hpp"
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
        CHECK(m.rpm.ratio > 2000 && m.rpm.ratio < 2600);                 // 1850 / 8000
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
    } else return 2;
    return 0;
}
