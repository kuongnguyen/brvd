#pragma once
// Graphite Automotive UX5 presentation model: pure formatting, no LVGL, no allocation.
// Every value is derived from a telemetry Snapshot + TripSummary; non-Valid data is `--`.
#include "brvd/derived.hpp"
#include "brvd/journeys.hpp"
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
    TripRecord live_trip{};                            // this-boot trip so far (id 0); shown only when live_trip_ok
    bool live_trip_ok{false};
    const char* live_trip_state{"UNAVAILABLE"};        // why live_trip is not shown (state tag)
    // Health
    Field mil, dtc, warmups, dist_since_clear, fuel_system, stft, ltft, dist_mil;
    Field dtc_state, ready_summary;                    // list status ("NO STORED CODES", "2 STORED", "NOT READ", ...), "7/9 DONE"
    const char* dtc_reason{""};                       // one-line explanation when the list is not shown
    std::array<std::array<char, 6>, kMaxDtc> dtc_codes{};
    std::uint8_t dtc_listed{0}, dtc_reported{0};
    bool dtc_list_ok{false};                           // fresh, valid Mode 03 read on a live link
    std::array<Field, kMonitorCount> ready_since_clear{}, ready_this_cycle{};
};
extern const char* const kVehicleRowNames[kVehicleRows];
extern const char* const kVehicleRowUnits[kVehicleRows];

Model present(const Snapshot& snapshot, const TripSummary& trip) noexcept;

// Journeys page: 7 chart slots (oldest left, newest right, right aligned), KPIs and 5 detail rows for the selected
// trip. `selected_id` 0 = the live trip; an unknown id falls back to live. `offset` = pages of older trips and is
// clamped in place. History holds saved trips only; the live trip is always the last slot.
constexpr std::size_t kJourneySlots = 7, kJourneyRows = 5;
struct JourneyBar {
    bool present{false}, live{false}, selected{false};
    std::uint32_t id{0};
    std::array<char, 8> label{}, value{};              // "#22" / "LIVE"; km
    int ratio{0};                                      // 0..10000 of the visible maximum
};
struct Journeys {
    std::array<JourneyBar, kJourneySlots> bars{};
    Field distance, drive_time, avg_fuel;              // KPI cards
    std::array<Field, kJourneyRows> rows{};            // avg/max speed, moving/idle, fuel, avg fuel, max rpm/coolant
    std::array<char, 40> title{}, status{}, summary{}, range{};
    Tone status_tone{Tone::Muted};
    bool can_older{false}, can_newer{false}, live_selected{true}, history_empty{true};
};
extern const char* const kJourneyRowNames[kJourneyRows];
extern const char* const kJourneyRowUnits[kJourneyRows];
Journeys present_journeys(const JourneyHistory* history, const Model& live, std::uint32_t selected_id, int& offset) noexcept;
// Exposed for tests.
void format_duration(double seconds, std::array<char, 24>& out) noexcept;
// Manual Health snapshot log (CSV line for /logs/health.csv; VIN is never included). Returns length written or 0.
constexpr std::size_t kHealthLogLineMax = 256;
extern const char kHealthLogHeader[];
std::size_t format_health_log(const Model& model, std::uint32_t uptime_s, char* out, std::size_t capacity) noexcept;
}
