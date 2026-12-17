#pragma once
// Graphite Automotive UX5 presentation model: pure formatting, no LVGL, no allocation.
// Every value is derived from a telemetry Snapshot + TripSummary; non-Valid data is `--`.
#include "brvd/derived.hpp"
#include "brvd/telemetry.hpp"
#include <array>
namespace brvd::gfx {
enum class Page : std::uint8_t { Drive, Vehicle, Journeys, Health, Settings, Count };
enum class Theme : std::uint8_t { Dark, Light };
enum class Tone : std::uint8_t { Normal, Muted, Accent, Warn, Danger };

struct Field {
    std::array<char, 24> text{{'-', '-', 0}};
    const char* state{"UNAVAILABLE"};   // VALID / STALE / INVALID / TIMEOUT / UNSUPPORTED / DISCONNECTED / UNAVAILABLE
    bool current{false};
    int ratio{0};                       // 0..10000 for bars
    Tone tone{Tone::Normal};
};
// Short tag for the card ("" when VALID).
const char* state_tag(const Field& field) noexcept;

constexpr std::size_t kVehicleRows = 8;
constexpr std::size_t kMonitorCount = static_cast<std::size_t>(Monitor::Count);

struct Model {
    bool live{false}, connected{false};
    // Header badges (mandatory on every screen).
    const char* source_badge{"SIMULATED"};
    const char* ble_badge{"BLE OFF"};
    const char* obd_badge{"OBD MOCK"};
    // Drive
    Field speed, rpm, coolant, voltage, load, trip_km, drive_time, fuel_rate;
    double speed_kmh{0}, rpm_value{0}, coolant_c{0};   // raw values for alert evaluation; meaningful only when the Field is current
    std::array<char, 16> connection_text{}, engine_text{}, data_text{};
    // My Vehicle
    Field vin;                                         // text = 17 chars when current
    std::array<Field, kVehicleRows> vehicle_rows{};
    // Journeys
    Field distance, journey_time, avg_speed, fuel_used, avg_consumption, moving_time;
    // Health
    Field mil, dtc, warmups, dist_since_clear, fuel_system, stft, ltft;
    std::array<Field, kMonitorCount> ready_since_clear{}, ready_this_cycle{};
};
extern const char* const kVehicleRowNames[kVehicleRows];
extern const char* const kVehicleRowUnits[kVehicleRows];

Model present(const Snapshot& snapshot, const TripSummary& trip) noexcept;
// Exposed for tests.
void format_duration(double seconds, std::array<char, 24>& out) noexcept;
}
