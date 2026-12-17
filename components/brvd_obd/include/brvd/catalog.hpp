#pragma once
// Read-only PID catalog (UX5 data layer). Single source of truth for the live
// request allowlist, payload lengths and presentation channels. See
// docs/ux5/GRAPHITE_AUTOMOTIVE_DESIGN_CONTRACT.md.
#include "brvd/core.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
namespace brvd {
enum class Unit : std::uint8_t { None, Percent, Celsius, Rpm, Kmh, KiloPascal, GramsPerSecond,
                                 Volt, Degrees, Seconds, Kilometers, Ratio };
const char* unit_text(Unit unit) noexcept;
// Core: polled every cycle (2000 ms freshness). Fast: 8000 ms (tuned from Honda BR-V live drive logs where
// 30 extended PIDs refresh Fast channels every ~5-5.5 s). Slow: 30000 ms.
enum class Tier : std::uint8_t { Core, Fast, Slow };
constexpr Millis stale_after(Tier tier) noexcept {
    return tier == Tier::Core ? 2000 : tier == Tier::Fast ? 8000 : 30000;
}
// Order is the table order in catalog.cpp; the table is static_assert-checked.
enum class Ch : std::uint8_t {
    Speed, Rpm, Coolant05, Throttle, ModuleVoltage,                       // core (0D 0C 05 11 42)
    Coolant1, Coolant2,                                                    // 67
    EngineLoad, MafA, MafB, LambdaCommanded,                               // 04 66 44 (fast)
    Mil, DtcCount, FuelSystem1, FuelSystem2,                               // 01 03
    StftB1, LtftB1, Map, TimingAdvance,                                    // 06 07 0B 0E
    O2B1S2Voltage, O2B1S2Trim, ObdStandard, RunTime, DistanceMilOn,        // 15 1C 1F 21
    LambdaMeasured, O2WideVoltage, EgrCommanded, EgrError, EvapPurge,      // 24 2C 2D 2E
    WarmUps, DistanceSinceClear, Baro, AbsoluteLoad,                       // 30 31 33 43
    ThrottleB, PedalD, PedalE, FuelType,                                   // 47 49 4A 51
    StftSecB1, StftSecB3, LtftSecB1, LtftSecB3,                            // 55 56
    Iat1, Iat2, ThrottleCommanded, ThrottleRelative, FuelSystemUse,        // 68 6C 9F
    Count
};
constexpr std::size_t kChannelCount = static_cast<std::size_t>(Ch::Count);
struct ChannelInfo { const char* name; Unit unit; std::uint8_t pid; Tier tier; };
struct PidInfo { std::uint8_t pid, min_payload, max_payload; const char* request; };
extern const std::array<ChannelInfo, kChannelCount> kChannels;
const ChannelInfo& channel_info(Ch channel) noexcept;
// First channel and count belonging to a Mode 01 PID; count is 0 for discovery/unknown PIDs.
void channel_range(std::uint8_t pid, std::size_t& first, std::size_t& count) noexcept;
const PidInfo* find_pid(std::uint8_t pid) noexcept;               // Mode 01 live allowlist
bool is_discovery_pid(std::uint8_t pid) noexcept;                 // 00 20 40 60 80
std::size_t discovery_index(std::uint8_t pid) noexcept;           // 0..4, 5 if not discovery
std::size_t catalog_pid_count() noexcept;                         // all Mode 01 entries
const PidInfo& catalog_pid_at(std::size_t index) noexcept;
// Payload length bounds for a response, 0/0 when the (mode, pid) pair is unknown.
void payload_range(std::uint8_t mode, std::uint8_t pid, std::size_t& low, std::size_t& high) noexcept;
// True if the support bitmaps (00,20,40,60,80 order) advertise a Mode 01 PID.
bool bitmap_supports(const std::array<std::uint32_t, 5>& bitmaps, std::uint8_t pid) noexcept;

// SAE J1979 readiness monitors (spark ignition mapping). Raw layout A..D.
enum class Monitor : std::uint8_t { Misfire, FuelSystem, Components, Catalyst, HeatedCatalyst,
                                    Evaporative, SecondaryAir, AcRefrigerant, Oxygen,
                                    OxygenHeater, Egr, Count };
struct MonitorState { bool available{false}, complete{false}; };
struct Readiness {
    bool valid{false};            // false for compression-ignition mapping (not decoded)
    bool mil{false};
    std::uint8_t dtc_count{0};
    std::array<MonitorState, static_cast<std::size_t>(Monitor::Count)> monitors{};
};
Readiness decode_readiness(std::uint32_t raw) noexcept;
const char* monitor_name(Monitor monitor) noexcept;

// Mode 09 PID 02 VIN: exactly 17 characters from [A-HJ-NPR-Z0-9].
bool valid_vin(std::string_view text) noexcept;
// ELM327 `ATRV` reply such as "13.3V" (tolerates CR, spaces and a trailing prompt).
std::optional<double> parse_adapter_voltage(std::string_view text) noexcept;
}
