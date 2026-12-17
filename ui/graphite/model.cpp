#include "model.hpp"
#include "alert.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
namespace brvd::gfx {
namespace {
void put(Field& field, const char* text) noexcept { std::snprintf(field.text.data(), field.text.size(), "%s", text); }
void absent(Field& field, const char* state, const char* text = "--") noexcept {
    field = Field{}; field.state = state; put(field, text);
}
const char* state_of(const Signal& signal, bool connected, bool current) noexcept {
    return !connected ? "DISCONNECTED" : signal.unsupported ? "UNSUPPORTED" :
           signal.validity == Validity::Invalid || !std::isfinite(signal.value) ? "INVALID" :
           signal.validity == Validity::Stale ? "STALE" : !current ? "UNAVAILABLE" :
           signal.status == Status::Timeout ? "TIMEOUT" : "VALID";
}
bool is_current(const Signal& signal, bool connected) noexcept {
    return connected && signal.has_history && signal.validity == Validity::Valid && std::isfinite(signal.value);
}
void number(Field& field, double value, int decimals, bool thousands = false) noexcept {
    const double scale = decimals == 1 ? 10.0 : decimals == 2 ? 100.0 : 1.0;
    double rounded = std::round(value * scale) / scale;
    if (rounded == 0.0) rounded = 0.0;                      // no "-0.0"
    if (thousands && std::fabs(rounded) >= 1000.0) {
        const long long whole = std::llround(rounded);
        std::snprintf(field.text.data(), field.text.size(), "%lld,%03lld", whole / 1000, std::llabs(whole % 1000));
    } else {
        std::snprintf(field.text.data(), field.text.size(), "%.*f", decimals, rounded);
    }
}
void from_signal(Field& field, const Signal& signal, bool connected, int decimals, bool thousands = false) noexcept {
    field = Field{};
    field.current = is_current(signal, connected);
    field.state = state_of(signal, connected, field.current);
    if (field.current) { field.state = "VALID"; number(field, signal.value, decimals, thousands); }
}
const Signal& ch(const Snapshot& s, Ch c) noexcept { return s.channels[static_cast<std::size_t>(c)]; }
void fuel_system_text(Field& field, double code) noexcept {
    switch (static_cast<int>(code)) {
    case 1: put(field, "OPEN LOOP"); break;
    case 2: put(field, "CLOSED LOOP"); break;
    case 4: put(field, "OPEN (LOAD)"); break;
    case 8: put(field, "OPEN (FAULT)"); break;
    case 16: put(field, "CLSD (FAULT)"); break;
    default: std::snprintf(field.text.data(), field.text.size(), "CODE %d", static_cast<int>(code)); break;
    }
}
void readiness(std::array<Field, kMonitorCount>& out, const ReadinessRaw& raw, bool connected) noexcept {
    Readiness decoded;
    const bool current = connected && raw.validity == Validity::Valid;
    if (current) decoded = decode_readiness(raw.raw);
    for (std::size_t i = 0; i < kMonitorCount; ++i) {
        auto& field = out[i];
        field = Field{};
        if (!current || !decoded.valid) {
            field.state = !connected ? "DISCONNECTED" : raw.validity == Validity::Stale ? "STALE" :
                          raw.validity == Validity::Invalid ? "INVALID" : "UNAVAILABLE";
            continue;
        }
        const auto& monitor = decoded.monitors[i];
        field.current = true; field.state = "VALID";
        if (!monitor.available) { put(field, "N/A"); field.tone = Tone::Muted; }
        else if (monitor.complete) { put(field, "DONE"); field.tone = Tone::Accent; }
        else { put(field, "PENDING"); field.tone = Tone::Warn; }
    }
}
}
const char* const kVehicleRowNames[kVehicleRows] = {"Odometer", "Coolant", "ECU voltage", "Engine load",
                                                    "Intake air", "Intake pressure", "Barometric", "Throttle"};
const char* const kVehicleRowUnits[kVehicleRows] = {"", "\xC2\xB0" "C", "V", "%", "\xC2\xB0" "C", "kPa", "kPa", "%"};

const char* state_tag(const Field& field) noexcept {
    if (std::strcmp(field.state, "VALID") == 0) return "";
    return std::strcmp(field.state, "UNAVAILABLE") == 0 ? "NO DATA" : field.state;
}
void format_duration(double seconds, std::array<char, 24>& out) noexcept {
    const long long total = static_cast<long long>(std::max(0.0, seconds));
    if (total >= 3600) std::snprintf(out.data(), out.size(), "%lld:%02lld:%02lld", total / 3600, total / 60 % 60, total % 60);
    else std::snprintf(out.data(), out.size(), "%02lld:%02lld", total / 60, total % 60);
}

Model present(const Snapshot& snapshot, const TripSummary& trip) noexcept {
    Model m;
    m.connected = snapshot.connection == Connection::Connected;
    m.live = snapshot.source == Source::Live;
    m.source_badge = m.live ? "LIVE OBD" : "SIMULATED";
    m.ble_badge = (m.live && m.connected) ? "BLE ON" : "BLE OFF";
    m.obd_badge = m.live ? "OBD LIVE" : "OBD MOCK";
    const bool c = m.connected;
    const auto& speed = snapshot.signals[static_cast<std::size_t>(SignalId::Speed)];
    const auto& rpm = snapshot.signals[static_cast<std::size_t>(SignalId::Rpm)];
    const auto& coolant = snapshot.signals[static_cast<std::size_t>(SignalId::Coolant)];
    const auto& throttle = snapshot.signals[static_cast<std::size_t>(SignalId::Throttle)];
    const auto& voltage = snapshot.signals[static_cast<std::size_t>(SignalId::ModuleVoltage)];

    from_signal(m.speed, speed, c, 0);
    if (m.speed.current) m.speed.ratio = static_cast<int>(std::lround(std::clamp(speed.value / 200.0, 0.0, 1.0) * 10000.0));
    from_signal(m.rpm, rpm, c, 0, true);
    if (m.rpm.current) m.rpm.ratio = static_cast<int>(std::lround(std::clamp(rpm.value / static_cast<double>(kRpmScale), 0.0, 1.0) * 10000.0));
    from_signal(m.coolant, coolant, c, 0);
    if (m.coolant.current) m.coolant.ratio = static_cast<int>(std::lround(std::clamp((coolant.value - 40.0) / 100.0, 0.0, 1.0) * 10000.0));
    m.speed_kmh = speed.value; m.rpm_value = rpm.value; m.coolant_c = coolant.value;
    from_signal(m.voltage, voltage, c, 1);
    if (m.voltage.current) m.voltage.ratio = static_cast<int>(std::lround(std::clamp((voltage.value - 10.0) / 6.0, 0.0, 1.0) * 10000.0));
    from_signal(m.load, ch(snapshot, Ch::EngineLoad), c, 0);
    if (m.load.current) m.load.ratio = static_cast<int>(std::lround(std::clamp(ch(snapshot, Ch::EngineLoad).value / 100.0, 0.0, 1.0) * 10000.0));

    // Derived (ESTIMATED / integrated) values.
    const bool have_speed = c && speed.has_history;
    if (have_speed) {
        m.trip_km = Field{}; m.trip_km.current = true; m.trip_km.state = "VALID"; number(m.trip_km, trip.distance_km, 1);
    } else absent(m.trip_km, c ? "UNAVAILABLE" : "DISCONNECTED");
    if (c && rpm.has_history) {
        m.drive_time = Field{}; m.drive_time.current = true; m.drive_time.state = "VALID"; format_duration(trip.engine_s, m.drive_time.text);
    } else absent(m.drive_time, c ? "UNAVAILABLE" : "DISCONNECTED");
    if (c && trip.rate_lph) {
        m.fuel_rate = Field{}; m.fuel_rate.current = true; m.fuel_rate.state = "VALID"; number(m.fuel_rate, *trip.rate_lph, 1);
    } else absent(m.fuel_rate, c ? "UNAVAILABLE" : "DISCONNECTED");

    std::snprintf(m.connection_text.data(), m.connection_text.size(), "%s",
                  m.live ? (c ? "BLE LIVE" : "BLE OFF") : (c ? "MOCK LINK" : "MOCK OFF"));
    std::snprintf(m.engine_text.data(), m.engine_text.size(), "%s",
                  !m.rpm.current ? "--" : rpm.value >= kEngineRunningRpm ? "RUN" : "OFF");
    const bool any = m.speed.current || m.rpm.current || m.coolant.current || m.voltage.current;
    std::snprintf(m.data_text.data(), m.data_text.size(), "%s", !m.live ? "SIMULATED" : any ? "LIVE" : "NO DATA");

    // My Vehicle
    if (snapshot.vin.validity == Validity::Valid && c) {
        m.vin = Field{}; m.vin.current = true; m.vin.state = "VALID"; put(m.vin, snapshot.vin.text.data());
    } else if (!c) absent(m.vin, "DISCONNECTED");
    else if (snapshot.vin.status == Status::NoData || snapshot.vin.status == Status::Unsupported) absent(m.vin, "UNSUPPORTED", "NOT AVAILABLE");
    else absent(m.vin, "UNAVAILABLE", "NOT READ");
    absent(m.vehicle_rows[0], "UNSUPPORTED", "NOT AVAILABLE");   // no odometer PID on this ECU (scan evidence)
    from_signal(m.vehicle_rows[1], coolant, c, 0);
    from_signal(m.vehicle_rows[2], voltage, c, 1);
    from_signal(m.vehicle_rows[3], ch(snapshot, Ch::EngineLoad), c, 0);
    from_signal(m.vehicle_rows[4], ch(snapshot, Ch::Iat1), c, 0);
    from_signal(m.vehicle_rows[5], ch(snapshot, Ch::Map), c, 0);
    from_signal(m.vehicle_rows[6], ch(snapshot, Ch::Baro), c, 0);
    from_signal(m.vehicle_rows[7], throttle, c, 0);

    // Journeys (this boot only; no storage, time unverified)
    m.live_trip = make_record(0, trip);
    m.live_trip_ok = c && m.speed.current;
    m.live_trip_state = !c ? "DISCONNECTED" : state_of(speed, c, is_current(speed, c));
    m.distance = m.trip_km; m.journey_time = m.drive_time;
    if (c && trip.moving_s >= 10.0) {
        m.avg_speed = Field{}; m.avg_speed.current = true; m.avg_speed.state = "VALID";
        number(m.avg_speed, trip.distance_km / (trip.moving_s / 3600.0), 1);
    } else absent(m.avg_speed, c ? "UNAVAILABLE" : "DISCONNECTED");
    if (c && trip.fuel_available) {
        m.fuel_used = Field{}; m.fuel_used.current = true; m.fuel_used.state = "VALID"; number(m.fuel_used, trip.fuel_l, 2);
    } else absent(m.fuel_used, c ? "UNAVAILABLE" : "DISCONNECTED");
    if (c && trip.avg_valid) {
        m.avg_consumption = Field{}; m.avg_consumption.current = true; m.avg_consumption.state = "VALID"; number(m.avg_consumption, trip.avg_l100, 1);
    } else absent(m.avg_consumption, c ? "UNAVAILABLE" : "DISCONNECTED");
    if (c && speed.has_history) {
        m.moving_time = Field{}; m.moving_time.current = true; m.moving_time.state = "VALID"; format_duration(trip.moving_s, m.moving_time.text);
    } else absent(m.moving_time, c ? "UNAVAILABLE" : "DISCONNECTED");

    // Health (read only)
    from_signal(m.mil, ch(snapshot, Ch::Mil), c, 0);
    if (m.mil.current) { const bool on = ch(snapshot, Ch::Mil).value >= 0.5; put(m.mil, on ? "ON" : "OFF"); m.mil.tone = on ? Tone::Danger : Tone::Accent; }
    from_signal(m.dtc, ch(snapshot, Ch::DtcCount), c, 0);
    from_signal(m.warmups, ch(snapshot, Ch::WarmUps), c, 0);
    from_signal(m.dist_since_clear, ch(snapshot, Ch::DistanceSinceClear), c, 0, true);
    from_signal(m.fuel_system, ch(snapshot, Ch::FuelSystem1), c, 0);
    if (m.fuel_system.current) fuel_system_text(m.fuel_system, ch(snapshot, Ch::FuelSystem1).value);
    from_signal(m.stft, ch(snapshot, Ch::StftB1), c, 1);
    from_signal(m.ltft, ch(snapshot, Ch::LtftB1), c, 1);
    from_signal(m.dist_mil, ch(snapshot, Ch::DistanceMilOn), c, 0, true);
    readiness(m.ready_since_clear, snapshot.readiness_since_clear, c);
    readiness(m.ready_this_cycle, snapshot.readiness_this_cycle, c);

    // Stored DTC list (Mode 03). Only a fresh Valid read on a connected link is shown as a list.
    {
        const auto& d = snapshot.dtc;
        m.dtc_list_ok = c && d.validity == Validity::Valid;
        if (m.dtc_list_ok) {
            m.dtc_listed = d.report.count; m.dtc_reported = d.report.reported; m.dtc_codes = d.report.codes;
            char buf[48];
            const Field& count = m.dtc;
            const bool mismatch = d.report.count != d.report.reported ||
                                  (count.current && static_cast<unsigned>(std::lround(ch(snapshot, Ch::DtcCount).value)) != d.report.reported);
            if (d.report.count == 0 && !mismatch) std::snprintf(buf, sizeof buf, "NO STORED CODES");
            else if (!mismatch) std::snprintf(buf, sizeof buf, "%u STORED", static_cast<unsigned>(d.report.count));
            else std::snprintf(buf, sizeof buf, "%u LISTED, COUNT %u", static_cast<unsigned>(d.report.count),
                               static_cast<unsigned>(count.current ? std::lround(ch(snapshot, Ch::DtcCount).value) : d.report.reported));
            m.dtc_state = Field{}; m.dtc_state.current = true; m.dtc_state.state = "VALID"; put(m.dtc_state, buf);
            m.dtc_state.tone = d.report.count == 0 && !mismatch ? Tone::Accent : Tone::Warn;
        } else if (!c) { absent(m.dtc_state, "DISCONNECTED"); m.dtc_reason = "No vehicle link"; }
        else if (d.validity == Validity::Stale) { absent(m.dtc_state, "STALE", "STALE"); m.dtc_reason = "Last read is older than 2 min"; }
        else if (d.validity == Validity::Invalid) { absent(m.dtc_state, "INVALID", "INVALID"); m.dtc_reason = "ECU reply was not valid"; }
        else if (d.status == Status::NoData || d.status == Status::Unsupported) {
            absent(m.dtc_state, "UNSUPPORTED", "NO DATA"); m.dtc_reason = "ECU did not answer Mode 03";
        } else { absent(m.dtc_state, "UNAVAILABLE", "NOT READ"); m.dtc_reason = "Waiting for the first read"; }
    }
    {
        const Readiness decoded = m.ready_since_clear[0].current ? decode_readiness(snapshot.readiness_since_clear.raw) : Readiness{};
        if (decoded.valid) {
            unsigned available = 0, complete = 0;
            for (const auto& monitor : decoded.monitors) { available += monitor.available; complete += monitor.available && monitor.complete; }
            char buf[24]; std::snprintf(buf, sizeof buf, "%u/%u DONE", complete, available);
            m.ready_summary = Field{}; m.ready_summary.current = true; m.ready_summary.state = "VALID"; put(m.ready_summary, buf);
            m.ready_summary.tone = complete == available ? Tone::Accent : Tone::Warn;
        } else absent(m.ready_summary, c ? "UNAVAILABLE" : "DISCONNECTED");
    }
    return m;
}

const char* const kJourneyRowNames[kJourneyRows] = {"Avg / max speed", "Moving / idle", "Fuel used (EST.)",
                                                    "Avg fuel (EST.)", "Peak RPM / temp"};
const char* const kJourneyRowUnits[kJourneyRows] = {"km/h", "", "L", "L/100km", "rpm/\xC2\xB0" "C"};

namespace {
void fill(Field& field, const char* value) noexcept {
    field = Field{}; field.current = true; field.state = "VALID"; put(field, value);
}
void short_duration(unsigned seconds, char* out, std::size_t size) noexcept {
    if (seconds >= 3600) std::snprintf(out, size, "%uh%02um", seconds / 3600, seconds / 60 % 60);
    else std::snprintf(out, size, "%um", seconds / 60);
}
struct Entry { bool live; std::uint32_t id; const TripRecord* record; };
}

Journeys present_journeys(const JourneyHistory* history, const Model& live, std::uint32_t selected_id, int& offset) noexcept {
    Journeys j;
    const std::size_t saved = history ? history->size() : 0;
    auto find = [&](std::uint32_t id) -> const TripRecord* { return history ? history->find(id) : nullptr; };
    const bool live_ok = live.live_trip_ok;
    const char* absent_state = std::strcmp(live.live_trip_state, "UNAVAILABLE") == 0 ? "UNAVAILABLE" : live.live_trip_state;
    j.history_empty = saved == 0;
    if (selected_id != 0 && !find(selected_id)) selected_id = 0;
    j.live_selected = selected_id == 0;

    const std::size_t total = saved + 1;                    // saved trips + the live slot (last)
    const int max_offset = static_cast<int>(total > kJourneySlots ? total - kJourneySlots : 0);
    offset = std::clamp(offset, 0, max_offset);
    const std::size_t end = total - static_cast<std::size_t>(offset);
    const std::size_t start = end > kJourneySlots ? end - kJourneySlots : 0;
    j.can_older = start > 0;
    j.can_newer = offset > 0;

    auto entry_at = [&](std::size_t index) {
        return index < saved ? Entry{false, history->at(index).id, &history->at(index)} : Entry{true, 0, &live.live_trip};
    };
    double peak_km = 1.0;
    for (std::size_t i = start; i < end; ++i) {
        const auto e = entry_at(i);
        if (!e.live || live_ok) peak_km = std::max(peak_km, e.record->distance_km());
    }
    const std::size_t shown = end - start;
    for (std::size_t i = 0; i < shown; ++i) {
        const auto e = entry_at(start + i);
        auto& bar = j.bars[kJourneySlots - shown + i];               // newest on the right edge
        bar.present = true; bar.live = e.live; bar.id = e.id; bar.selected = e.id == selected_id;
        if (e.live) std::snprintf(bar.label.data(), bar.label.size(), "LIVE");
        else std::snprintf(bar.label.data(), bar.label.size(), "#%lu", static_cast<unsigned long>(e.id));
        if (!e.live || live_ok) {
            std::snprintf(bar.value.data(), bar.value.size(), "%.1f", e.record->distance_km());
            bar.ratio = static_cast<int>(std::lround(e.record->distance_km() / peak_km * 10000.0));
        } else {
            std::snprintf(bar.value.data(), bar.value.size(), "--");
        }
    }
    {
        const auto first = entry_at(start), last = entry_at(end - 1);
        char a[12], b[12];
        if (first.live) std::snprintf(a, sizeof a, "LIVE"); else std::snprintf(a, sizeof a, "#%lu", static_cast<unsigned long>(first.id));
        if (last.live) std::snprintf(b, sizeof b, "LIVE"); else std::snprintf(b, sizeof b, "#%lu", static_cast<unsigned long>(last.id));
        if (start + 1 == end) std::snprintf(j.range.data(), j.range.size(), "%s", b);
        else std::snprintf(j.range.data(), j.range.size(), "%s - %s", a, b);
    }
    if (j.history_empty) std::snprintf(j.summary.data(), j.summary.size(), "NO SAVED TRIPS");
    else std::snprintf(j.summary.data(), j.summary.size(), "%u trips, %.0f km",
                       static_cast<unsigned>(saved), history->total_km());

    const bool live_sel = j.live_selected;
    const TripRecord* record = live_sel ? &live.live_trip : find(selected_id);
    const bool have = !live_sel || live_ok;
    if (live_sel) std::snprintf(j.title.data(), j.title.size(), "THIS TRIP");
    else std::snprintf(j.title.data(), j.title.size(), "TRIP #%lu", static_cast<unsigned long>(selected_id));
    std::snprintf(j.status.data(), j.status.size(), "%s", !live_sel ? "SAVED" : live_ok ? "RECORDING" :
                  std::strcmp(absent_state, "UNAVAILABLE") == 0 ? "NO DATA" : absent_state);
    j.status_tone = !live_sel ? Tone::Muted : live_ok ? Tone::Accent : Tone::Warn;

    if (!have) {
        for (auto* f : {&j.distance, &j.drive_time, &j.avg_fuel}) absent(*f, absent_state);
        for (auto& f : j.rows) absent(f, absent_state);
        return j;
    }
    char buf[48], a[12], b[12];
    std::snprintf(buf, sizeof buf, "%.1f", record->distance_km()); fill(j.distance, buf);
    format_duration(record->engine_s, j.drive_time.text); j.drive_time.current = true; j.drive_time.state = "VALID";
    double value = 0;
    if (record->avg_l100(value)) { std::snprintf(buf, sizeof buf, "%.1f", value); fill(j.avg_fuel, buf); }
    else absent(j.avg_fuel, "UNAVAILABLE");

    const long max_speed = std::lround(record->max_speed_kmh());
    if (record->avg_speed(value)) std::snprintf(buf, sizeof buf, "%ld / %ld", std::lround(value), max_speed);
    else std::snprintf(buf, sizeof buf, "-- / %ld", max_speed);
    fill(j.rows[0], buf);
    short_duration(record->moving_s, a, sizeof a); short_duration(record->idle_s(), b, sizeof b);
    std::snprintf(buf, sizeof buf, "%s / %s", a, b); fill(j.rows[1], buf);
    if (record->has_fuel()) { std::snprintf(buf, sizeof buf, "%.2f", record->fuel_l()); fill(j.rows[2], buf); }
    else absent(j.rows[2], "UNAVAILABLE");
    if (record->avg_l100(value)) { std::snprintf(buf, sizeof buf, "%.1f", value); fill(j.rows[3], buf); }
    else absent(j.rows[3], "UNAVAILABLE");
    if (record->has_coolant()) std::snprintf(buf, sizeof buf, "%lu / %ld", static_cast<unsigned long>(record->max_rpm), static_cast<long>(record->peak_coolant_c));
    else std::snprintf(buf, sizeof buf, "%lu / --", static_cast<unsigned long>(record->max_rpm));
    fill(j.rows[4], buf);
    return j;
}

const char kHealthLogHeader[] =
    "ver,uptime_s,source,mil,dtc_count,dtc_status,dtc_codes,readiness,warmups,dist_clear_km,dist_mil_km,fuel_system,stft_pct,ltft_pct\n";

std::size_t format_health_log(const Model& m, std::uint32_t uptime_s, char* out, std::size_t capacity) noexcept {
    if (!out || capacity == 0) return 0;
    char codes[112]{};
    if (m.dtc_list_ok && m.dtc_listed > 0) {
        std::size_t pos = 0;
        for (std::uint8_t i = 0; i < m.dtc_listed && i < kMaxDtc; ++i) {
            const int w = std::snprintf(codes + pos, sizeof codes - pos, "%s%s", i ? " " : "", m.dtc_codes[i].data());
            if (w <= 0 || pos + static_cast<std::size_t>(w) >= sizeof codes) break;
            pos += static_cast<std::size_t>(w);
        }
    } else {
        std::snprintf(codes, sizeof codes, "%s", m.dtc_list_ok ? "NONE" : "--");
    }
    // Strip commas from any formatted numbers/status strings so the CSV column count stays fixed.
    auto clean = [](const char* src, char* dst, std::size_t cap) {
        std::size_t o = 0;
        for (std::size_t i = 0; src && src[i] && o + 1 < cap; ++i)
            if (src[i] != ',' && src[i] != '\r' && src[i] != '\n') dst[o++] = src[i];
        dst[o] = '\0';
    };
    char dtc_st[32], dist_clr[24], dist_mil[24];
    clean(m.dtc_state.text.data(), dtc_st, sizeof dtc_st);
    clean(m.dist_since_clear.text.data(), dist_clr, sizeof dist_clr);
    clean(m.dist_mil.text.data(), dist_mil, sizeof dist_mil);
    const int n = std::snprintf(
        out, capacity, "H1,%lu,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s\n",
        static_cast<unsigned long>(uptime_s), m.source_badge ? m.source_badge : "--",
        m.mil.text.data(), m.dtc.text.data(), dtc_st, codes, m.ready_summary.text.data(),
        m.warmups.text.data(), dist_clr, dist_mil, m.fuel_system.text.data(),
        m.stft.text.data(), m.ltft.text.data());
    return n > 0 && static_cast<std::size_t>(n) < capacity ? static_cast<std::size_t>(n) : 0;
}
}
