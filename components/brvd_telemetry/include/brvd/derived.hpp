#pragma once
// Derived, ESTIMATED trip values (UX5). Pure functions of telemetry snapshots; no I/O.
// Fuel is estimated from MAF and lambda assuming gasoline; it is not a measured quantity.
#include "brvd/telemetry.hpp"
#include <optional>
namespace brvd {
struct FuelConfig {
    double stoich_afr{14.7};        // gasoline stoichiometric air/fuel ratio
    double density_g_per_l{745.0};  // gasoline density
    double correction{1.0};         // owner calibration factor k (default: none)
};
// L/h = MAF * 3600 / (AFR * lambda * density) * k. Empty for invalid inputs.
std::optional<double> fuel_rate_lph(double maf_g_per_s, double lambda, const FuelConfig& config = {}) noexcept;

struct TripSummary {
    double elapsed_s{0};            // monotonic time since reset (sum of capped intervals)
    double engine_s{0};             // RPM valid and >= kEngineRunningRpm
    double moving_s{0};             // speed valid and >= kMovingKmh
    double distance_km{0};          // integral of speed
    double fuel_l{0};               // integral of estimated rate (covered intervals only)
    double fuel_distance_km{0};     // distance travelled while a fuel estimate was available
    bool fuel_available{false};     // at least one covered interval
    bool reduced_accuracy{false};   // lambda missing in a covered interval (lambda=1 assumed)
    bool inst_valid{false};         // instantaneous L/100 km usable now
    double inst_l100{0};            // ~30 s smoothed
    bool avg_valid{false};          // fuel_distance_km >= kMinAvgDistanceKm
    double avg_l100{0};
    std::optional<double> rate_lph; // current estimated fuel rate (empty when not computable)
    double max_speed_kmh{0};        // peak of valid speed samples
    double max_rpm{0};              // peak of valid RPM samples
    double peak_coolant_c{0};       // peak of valid coolant samples (meaningful only when has_coolant)
    bool has_coolant{false};
};
constexpr double kEngineRunningRpm = 400.0;
constexpr double kMovingKmh = 1.0;
constexpr double kInstMinSpeedKmh = 5.0;
constexpr double kMinAvgDistanceKm = 0.1;
constexpr Millis kMaxIntervalMs = 2000;
constexpr double kInstTauMs = 30000.0;

class TripAccumulator {
public:
    explicit TripAccumulator(FuelConfig config = {}) noexcept : config_(config) {}
    void reset() noexcept { summary_ = TripSummary{}; have_last_ = false; inst_seeded_ = false; }
    // Feed every UI/poll cycle with a snapshot; time comes from snapshot.timestamp (monotonic).
    void update(const Snapshot& snapshot) noexcept;
    const TripSummary& summary() const noexcept { return summary_; }
private:
    FuelConfig config_;
    TripSummary summary_{};
    Millis last_{0};
    bool have_last_{false};
    bool inst_seeded_{false};
};
}
