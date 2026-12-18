#include "brvd/journeys.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
namespace brvd {
namespace {
std::uint32_t to_u32(double value) noexcept {
    return value > 0.0 && std::isfinite(value) ? static_cast<std::uint32_t>(std::min(value, 4.0e9) + 0.5) : 0u;
}
}
bool TripRecord::avg_speed(double& kmh) const noexcept {
    if (moving_s < 10) return false;
    kmh = distance_km() / (moving_s / 3600.0);
    return true;
}
bool TripRecord::avg_l100(double& l100) const noexcept {
    if (!has_fuel() || fuel_distance_m < static_cast<std::uint32_t>(kMinAvgDistanceKm * 1000.0)) return false;
    l100 = 100.0 * fuel_l() / (fuel_distance_m / 1000.0);
    return true;
}
bool TripRecord::operator==(const TripRecord& o) const noexcept {
    return id == o.id && distance_m == o.distance_m && engine_s == o.engine_s && moving_s == o.moving_s &&
           fuel_ml == o.fuel_ml && fuel_distance_m == o.fuel_distance_m && max_speed_dkmh == o.max_speed_dkmh &&
           max_rpm == o.max_rpm && peak_coolant_c == o.peak_coolant_c && flags == o.flags;
}
TripRecord make_record(std::uint32_t id, const TripSummary& s) noexcept {
    TripRecord r;
    r.id = id;
    r.distance_m = to_u32(s.distance_km * 1000.0);
    r.engine_s = to_u32(s.engine_s);
    r.moving_s = to_u32(s.moving_s);
    r.fuel_ml = to_u32(s.fuel_l * 1000.0);
    r.fuel_distance_m = to_u32(s.fuel_distance_km * 1000.0);
    r.max_speed_dkmh = to_u32(s.max_speed_kmh * 10.0);
    r.max_rpm = to_u32(s.max_rpm);
    r.peak_coolant_c = s.has_coolant ? static_cast<std::int32_t>(std::lround(s.peak_coolant_c)) : 0;
    if (s.fuel_available) r.flags |= TripRecord::kFuel;
    if (s.reduced_accuracy) r.flags |= TripRecord::kReduced;
    if (s.has_coolant) r.flags |= TripRecord::kCoolant;
    return r;
}
bool record_qualifies(const TripRecord& r) noexcept { return r.distance_m >= 200 || r.engine_s >= 60; }

std::size_t format_record(const TripRecord& r, char* out, std::size_t capacity) noexcept {
    if (!out || capacity == 0) return 0;
    const int n = std::snprintf(out, capacity, "J1,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%ld,%u\n",
                                static_cast<unsigned long>(r.id), static_cast<unsigned long>(r.distance_m),
                                static_cast<unsigned long>(r.engine_s), static_cast<unsigned long>(r.moving_s),
                                static_cast<unsigned long>(r.fuel_ml), static_cast<unsigned long>(r.fuel_distance_m),
                                static_cast<unsigned long>(r.max_speed_dkmh), static_cast<unsigned long>(r.max_rpm),
                                static_cast<long>(r.peak_coolant_c), static_cast<unsigned>(r.flags));
    return n > 0 && static_cast<std::size_t>(n) < capacity ? static_cast<std::size_t>(n) : 0;
}
bool parse_record(const char* line, TripRecord& r) noexcept {
    if (!line || std::strncmp(line, "J1,", 3) != 0) return false;
    unsigned long v[8]{};
    long coolant = 0;
    unsigned flags = 0;
    int used = 0;
    const int got = std::sscanf(line, "J1,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%ld,%u%n", &v[0], &v[1], &v[2], &v[3], &v[4],
                                &v[5], &v[6], &v[7], &coolant, &flags, &used);
    if (got != 10 || v[0] == 0 || flags > 7 || coolant < -100 || coolant > 300) return false;
    for (unsigned long x : v) if (x > 4000000000ul) return false;
    for (const char* p = line + used; *p; ++p) if (*p != '\n' && *p != '\r' && *p != ' ') return false;
    r = TripRecord{};
    r.id = static_cast<std::uint32_t>(v[0]); r.distance_m = static_cast<std::uint32_t>(v[1]);
    r.engine_s = static_cast<std::uint32_t>(v[2]); r.moving_s = static_cast<std::uint32_t>(v[3]);
    r.fuel_ml = static_cast<std::uint32_t>(v[4]); r.fuel_distance_m = static_cast<std::uint32_t>(v[5]);
    r.max_speed_dkmh = static_cast<std::uint32_t>(v[6]); r.max_rpm = static_cast<std::uint32_t>(v[7]);
    r.peak_coolant_c = static_cast<std::int32_t>(coolant); r.flags = static_cast<std::uint8_t>(flags);
    return true;
}

bool JourneyHistory::upsert(const TripRecord& record) noexcept {
    if (record.id == 0) return false;
    if (count_ > 0 && trips_[count_ - 1].id == record.id) {
        trips_[count_ - 1] = record;
        return true;
    }
    if (count_ == kMaxTrips) {
        std::copy(trips_.begin() + 1, trips_.end(), trips_.begin());
        --count_;
    }
    trips_[count_++] = record;
    max_id_ = std::max(max_id_, record.id);
    return true;
}
const TripRecord* JourneyHistory::find(std::uint32_t id) const noexcept {
    for (std::size_t i = count_; i-- > 0;) if (trips_[i].id == id) return &trips_[i];
    return nullptr;
}
double JourneyHistory::total_km() const noexcept {
    double total = 0.0;
    for (std::size_t i = 0; i < count_; ++i) total += trips_[i].distance_km();
    return total;
}
}
