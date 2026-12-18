#pragma once
// Journeys (UX5 Journeys): compact per-trip records, a bounded history and a one-line text format.
// Pure data + formatting, no I/O: the firmware decides where the lines are stored (/logs/journeys.csv).
// Values come from TripAccumulator (ESTIMATED fuel, integrated distance). Time is unverified, so trips are
// identified by a monotonic number only.
#include "brvd/derived.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
namespace brvd {
struct TripRecord {
    std::uint32_t id{0};                // 0 = not a saved trip (live slot)
    std::uint32_t distance_m{0};
    std::uint32_t engine_s{0};          // drive time: engine running
    std::uint32_t moving_s{0};          // subset of engine_s with speed >= kMovingKmh
    std::uint32_t fuel_ml{0};           // ESTIMATED
    std::uint32_t fuel_distance_m{0};   // distance covered by a fuel estimate
    std::uint32_t max_speed_dkmh{0};    // km/h x 10
    std::uint32_t max_rpm{0};
    std::int32_t peak_coolant_c{0};
    std::uint8_t flags{0};              // kFuel | kReduced | kCoolant
    static constexpr std::uint8_t kFuel = 1, kReduced = 2, kCoolant = 4;

    double distance_km() const noexcept { return distance_m / 1000.0; }
    double fuel_l() const noexcept { return fuel_ml / 1000.0; }
    double max_speed_kmh() const noexcept { return max_speed_dkmh / 10.0; }
    std::uint32_t idle_s() const noexcept { return engine_s > moving_s ? engine_s - moving_s : 0; }
    bool has_fuel() const noexcept { return (flags & kFuel) != 0; }
    bool has_coolant() const noexcept { return (flags & kCoolant) != 0; }
    // Average moving speed; needs >= 10 s of movement. Average consumption needs >= kMinAvgDistanceKm with fuel.
    bool avg_speed(double& kmh) const noexcept;
    bool avg_l100(double& l100) const noexcept;
    bool operator==(const TripRecord& o) const noexcept;
};

TripRecord make_record(std::uint32_t id, const TripSummary& summary) noexcept;
// Only meaningful trips are saved: >= 0.2 km or >= 60 s with the engine running.
bool record_qualifies(const TripRecord& record) noexcept;

// One text line (no trailing newline needed by the caller; the formatter appends '\n'). Returns the length written
// (0 when the buffer is too small). kLineMax is always sufficient.
constexpr std::size_t kLineMax = 128;
std::size_t format_record(const TripRecord& record, char* out, std::size_t capacity) noexcept;
bool parse_record(const char* line, TripRecord& record) noexcept;   // false for anything malformed

constexpr std::size_t kMaxTrips = 500;
class JourneyHistory {
public:
    // Append, or replace the newest entry when it has the same id (checkpoint lines followed by the final line).
    // The oldest entry is dropped at capacity. id 0 is rejected.
    bool upsert(const TripRecord& record) noexcept;
    void clear() noexcept { count_ = 0; max_id_ = 0; }
    std::size_t size() const noexcept { return count_; }
    const TripRecord& at(std::size_t oldest_first) const noexcept { return trips_[oldest_first]; }
    const TripRecord* find(std::uint32_t id) const noexcept;
    std::uint32_t next_id() const noexcept { return max_id_ + 1; }
    double total_km() const noexcept;
private:
    std::array<TripRecord, kMaxTrips> trips_{};
    std::size_t count_{0};
    std::uint32_t max_id_{0};
};
}
