#pragma once
// Offline UI fixtures for the Graphite Automotive view. Synthetic values only (VIN is a SAMPLE).
#include "model.hpp"
#include "brvd/application.hpp"
#include <string_view>
namespace brvd::desktop {
struct Scene { Snapshot snapshot; TripSummary trip; };
inline Decoded decoded(std::uint8_t pid, double a, double b = 0, std::uint8_t mask = 1) {
    Decoded d; d.pid = pid; d.value = a; d.values = {a, b}; d.value_mask = mask; return d;
}
enum class SceneKind { Normal, Disconnected, Stale, Faults, Empty };
inline Scene make_scene(SceneKind kind, bool live) {
    Telemetry telemetry(2000, live ? Source::Live : Source::Simulated);
    TripAccumulator trip;
    if (kind == SceneKind::Disconnected) return {telemetry.snapshot(0), trip.summary()};
    telemetry.connection(Connection::Connected, 0);
    Millis now = 0;
    auto feed_core = [&](double speed) {
        telemetry.apply(decoded(0x0d, speed), now); telemetry.apply(decoded(0x0c, speed > 0 ? 1850 : 780), now);
        telemetry.apply(decoded(0x67, 86, 84, 3), now); telemetry.apply(decoded(0x11, 18.4), now);
        telemetry.apply(decoded(0x42, 14.2), now);
    };
    auto feed_ext = [&]() {
        telemetry.apply(decoded(0x04, 24.3), now); telemetry.apply(decoded(0x66, 4.1, 0, 1), now);
        telemetry.apply(decoded(0x44, 1.0), now); telemetry.apply(decoded(0x51, 1), now);
    };
    if (kind == SceneKind::Empty) { feed_core(0); return {telemetry.snapshot(now), trip.summary()}; }
    const int seconds = kind == SceneKind::Normal ? 1384 : 120;
    for (int i = 0; i <= seconds; ++i) {
        now = static_cast<Millis>(i) * 1000;
        feed_core(64); feed_ext();
        if (i < seconds) trip.update(telemetry.snapshot(now));
    }
    telemetry.apply(decoded(0x68, 31, 33, 3), now);
    telemetry.apply(decoded(0x0b, 38), now); telemetry.apply(decoded(0x33, 100), now);
    telemetry.apply(decoded(0x03, 2, 0, 3), now);
    telemetry.apply(decoded(0x06, -1.6), now); telemetry.apply(decoded(0x07, 3.1), now);
    telemetry.apply(decoded(0x30, 102), now); telemetry.apply(decoded(0x31, 591), now);
    Decoded status; status.pid = 0x01; status.bitmap = 0x0007E181u; status.values = {0, 0}; status.value_mask = 3;
    telemetry.apply(status, now);
    status.pid = 0x41; status.bitmap = 0x00040000u; status.value_mask = 0; telemetry.apply(status, now);
    Elm327Parser parser;       // synthetic SAMPLE VIN through the real ISO-TP path
    if (parser.begin(Request{0x02, 0x09}, 1, HeaderMode::CanHeaders) == Status::Ok &&
        parser.feed(1, "18DAF11010144902015A5341\r18DAF110214D504C45303030\r18DAF1102230303030303031\r>") == Status::Ok)
        telemetry.apply_vin(parser.frame(), now);
    trip.update(telemetry.snapshot(now));
    if (kind == SceneKind::Stale) return {telemetry.snapshot(now + 6000), trip.summary()};
    if (kind == SceneKind::Faults) {
        telemetry.note(0x0d, Status::NoData); telemetry.note(0x0c, Status::Timeout);
        telemetry.note(0x04, Status::Unsupported); telemetry.note(0x68, Status::NoData);
        telemetry.note(0x02, Status::NoData, 0x09);
    }
    return {telemetry.snapshot(now), trip.summary()};
}
}
