#pragma once
// LAN-first Wi-Fi sync client + Dual-Bank OTA updater for the BRVD Web Console (mayhome: 192.168.1.11:2205).
// Fallback: https://brvd.cuong.win (Cloudflare Tunnel) using ESP-IDF certificate bundle.
// Safety: never flashes or reboots while moving (speed > 0.5 km/h) or when USB3 MSC is mounted by a PC.
#include <cstdint>

namespace brvd::sync {

enum class State : std::uint8_t {
    Idle,
    NoToken,
    Syncing,
    Synced,
    OtaAvailable,
    OtaDownloading,
    OtaVerifying,
    OtaFailed,
    Error
};

struct VehicleSnapshot {
    float coolant_c{};
    float voltage_v{};
    float load_pct{};
    float iat_c{};
    float map_kpa{};
    float baro_kpa{};
    float throttle_pct{};
    std::uint8_t valid_mask{}; // bit 0..6 matching fields above
};

struct WebTripName {
    std::uint32_t id{0};
    char name[49]{};
};

struct WebConfig {
    bool valid{false};
    std::uint32_t base_odo_km{0};
    std::uint32_t total_odo_km{0};
    float fuel_factor_k{1.0f};
    std::uint32_t fuel_price_vnd{0};
    bool has_inspection_due{false};
    char inspection_due[12]{};
    std::int16_t inspection_days{0};
    bool has_insurance_due{false};
    char insurance_due[12]{};
    std::int16_t insurance_days{0};
    bool has_maint{false};
    std::int32_t oil_rem_km{0};
    std::uint8_t oil_pct{0};
    std::int32_t tire_rem_km{0};
    std::uint8_t tire_pct{0};
    std::uint8_t trip_name_count{0};
    WebTripName trip_names[8]{};
};

struct Status {
    State state{State::Idle};
    bool ota_available{false};
    bool ota_auto_push{false};
    bool using_lan{false};
    std::uint8_t ota_progress_pct{0};
    std::uint32_t last_synced_trip_id{0};
    char ota_version[32]{};
    char slot[16]{};
    char label[28]{};   // Short status text for Settings row
};

// Marks the currently booted OTA partition valid (cancels bootloader auto-rollback).
// Call once after the Graphite UI renders its first healthy frame.
void confirm_boot_valid();

// Starts the background sync/OTA worker task (safe to call once after Wi-Fi manager starts).
bool start();

// Periodic non-blocking state update from the main loop (supplies live Wi-Fi & vehicle-parked interlock).
void tick(std::uint32_t now_ms, bool wifi_connected, bool parked, bool usb_busy);

// Requests an immediate incremental sync (e.g., right after a trip finishes and H1 snapshot is appended).
void notify_data_ready();

// User-initiated OTA trigger from Settings (used when server ota_mode == "confirm").
void trigger_ota();

// Updates the cached last-valid My Vehicle ECU snapshot included in the next /api/v1/ingest payload (no VIN).
void set_vehicle_snapshot(const VehicleSnapshot& snapshot);

// Current thread-safe snapshot for Settings UI.
Status status();

// Cached Web Console summary (persisted in NVS for offline use on the road).
WebConfig web_config();

} // namespace brvd::sync
