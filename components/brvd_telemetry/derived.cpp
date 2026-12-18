#include "brvd/derived.hpp"
namespace brvd {
namespace {
bool valid(const Signal& signal) noexcept { return signal.validity == Validity::Valid; }
}
std::optional<double> fuel_rate_lph(double maf, double lambda, const FuelConfig& config) noexcept {
    if (!(maf >= 0.0) || !(lambda > 0.0) || !(config.stoich_afr > 0.0) ||
        !(config.density_g_per_l > 0.0) || !(config.correction > 0.0)) return std::nullopt;
    return maf * 3600.0 / (config.stoich_afr * lambda * config.density_g_per_l) * config.correction;
}
void TripAccumulator::update(const Snapshot& snapshot) noexcept {
    const Millis now = snapshot.timestamp;
    const auto& speed = snapshot.signals[static_cast<std::size_t>(SignalId::Speed)];
    const auto& rpm = snapshot.signals[static_cast<std::size_t>(SignalId::Rpm)];
    const auto& maf = snapshot.channels[static_cast<std::size_t>(Ch::MafA)];
    const auto& lambda = snapshot.channels[static_cast<std::size_t>(Ch::LambdaCommanded)];
    const auto& fuel_type = snapshot.channels[static_cast<std::size_t>(Ch::FuelType)];

    // Current rate (gasoline only: PID 51 == 1 is required, no assumption when unknown).
    summary_.rate_lph.reset();
    bool lambda_ok = false;
    if (valid(fuel_type) && fuel_type.value == 1.0 && valid(maf)) {
        lambda_ok = valid(lambda) && lambda.value > 0.5 && lambda.value < 2.0;
        summary_.rate_lph = fuel_rate_lph(maf.value, lambda_ok ? lambda.value : 1.0, config_);
    }
    const bool speed_ok = valid(speed);
    summary_.inst_valid = false;
    const auto& coolant = snapshot.signals[static_cast<std::size_t>(SignalId::Coolant)];
    if (speed_ok && speed.value > summary_.max_speed_kmh) summary_.max_speed_kmh = speed.value;
    if (valid(rpm) && rpm.value > summary_.max_rpm) summary_.max_rpm = rpm.value;
    if (valid(coolant) && (!summary_.has_coolant || coolant.value > summary_.peak_coolant_c)) {
        summary_.peak_coolant_c = coolant.value;
        summary_.has_coolant = true;
    }

    if (have_last_ && now > last_) {
        const Millis dt_ms = now - last_ > kMaxIntervalMs ? kMaxIntervalMs : now - last_;
        const double dt = static_cast<double>(dt_ms) / 1000.0;
        summary_.elapsed_s += dt;
        if (valid(rpm) && rpm.value >= kEngineRunningRpm) summary_.engine_s += dt;
        if (speed_ok && speed.value >= kMovingKmh) summary_.moving_s += dt;
        const double km = speed_ok ? speed.value * dt / 3600.0 : 0.0;
        summary_.distance_km += km;
        if (summary_.rate_lph && speed_ok) {
            summary_.fuel_l += *summary_.rate_lph * dt / 3600.0;
            summary_.fuel_distance_km += km;
            summary_.fuel_available = true;
            if (!lambda_ok) summary_.reduced_accuracy = true;
            if (speed.value >= kInstMinSpeedKmh) {
                const double raw = 100.0 * *summary_.rate_lph / speed.value;
                const double alpha = static_cast<double>(dt_ms) / (kInstTauMs + static_cast<double>(dt_ms));
                summary_.inst_l100 = inst_seeded_ ? summary_.inst_l100 + alpha * (raw - summary_.inst_l100) : raw;
                inst_seeded_ = true;
                summary_.inst_valid = true;
            }
        }
        if (!summary_.inst_valid) inst_seeded_ = false;   // never carry a stale smoothed value
    }
    if (summary_.fuel_distance_km >= kMinAvgDistanceKm) {
        summary_.avg_valid = true;
        summary_.avg_l100 = 100.0 * summary_.fuel_l / summary_.fuel_distance_km;
    }
    last_ = now;
    have_last_ = true;
}
}
