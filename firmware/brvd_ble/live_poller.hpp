#pragma once

#include "elm_init.hpp"
#include "brvd/application.hpp"
#include <array>
#include <bitset>
#include <cstdint>

namespace brvd::bluetooth {

// Sequential read-only live OBD poller driving brvd::Application over BleObdTransport.
// Uses HeaderMode::CanHeaders (ATH1), selects 0105 vs 0167 from the 0100 capability
// bitmap and polls the 5 core signals every cycle (2000 ms freshness window).
//
// UX5 extension (all requests stay inside the read-only catalog allowlist):
//  * after the first core cycle it walks the support bitmaps 0120/0140/0160/0180 (only while
//    bit 0 of the previous bitmap advertises the next range),
//  * reads the VIN once (Mode 09 PID 02, at most 3 attempts, RAM only),
//  * then interleaves the supported Fast/Slow catalog PIDs between core cycles within a
//    time budget (kCorePeriodMs) derived from the measured transaction time, so the core
//    cycle is not starved. Errors on these extra requests never mark the ECU offline.
// Backs off to 2000 ms 0100 probes when ignition is off or the ECU stops answering core PIDs.
// Timing budgets are provisional: they have NOT been measured on a vehicle.
class LivePoller {
public:
    LivePoller(const brvd::IClock& clock, brvd::IObdTransport& transport) noexcept;

    // Synchronize with current BLE GATT link readiness and step one tick.
    // Returns true if a new OBD transaction completed or connection state changed.
    bool step(bool link_ready, const ElmInitInfo& info) noexcept;

    bool active() const noexcept { return active_; }
    bool ecu_online() const noexcept { return ecu_online_; }
    std::uint8_t coolant_pid() const noexcept { return coolant_pid_; }
    std::uint32_t completed_polls() const noexcept { return completed_polls_; }
    std::uint32_t error_polls() const noexcept { return error_polls_; }
    std::uint32_t extra_polls() const noexcept { return extra_polls_; }
    std::uint32_t extra_errors() const noexcept { return extra_errors_; }
    bool discovery_done() const noexcept { return discovery_next_ >= 5; }
    std::size_t extended_pid_count() const noexcept { return fast_count_ + slow_count_; }
    std::uint32_t support_bitmap(std::size_t index) const noexcept { return index < 5 ? support_[index] : 0; }
    brvd::Snapshot snapshot() const noexcept { return app_.snapshot(); }

    static constexpr brvd::Millis kCorePeriodMs = 1000;   // target core cycle length incl. extra slots
    static constexpr unsigned kForceExtraAfterCycles = 3; // starvation guard when transactions are slow
    static constexpr unsigned kVinAttempts = 3;
    // Stored DTCs (Mode 03, read only): once after the VIN, then every minute, or after 15 s when the Mode 01
    // DTC count differs from the last list. One short request; never Mode 04.
    static constexpr brvd::Millis kDtcPeriodMs = 60000, kDtcRecheckMs = 15000;

private:
    enum class Kind : std::uint8_t { Probe, Core, Extra };
    enum class Phase : std::uint8_t { Core, Extra };
    static constexpr std::size_t kMaxExtended = 48;

    static std::uint8_t choose_coolant_pid(bool ecu_online, std::uint32_t pids00) noexcept;
    void begin_discovery(std::uint32_t bitmap00) noexcept;
    void build_extended() noexcept;
    bool pick_extra(brvd::Request& request) noexcept;
    void extra_result(brvd::Status result) noexcept;
    bool dtc_due() const noexcept;

    const brvd::IClock& clock_;
    brvd::IObdTransport& transport_;
    brvd::Application app_;
    bool active_{false};
    bool ecu_online_{false};
    std::uint8_t coolant_pid_{0x67};
    std::uint8_t last_pid_{0x00};
    std::uint8_t last_mode_{0x01};
    Kind last_kind_{Kind::Probe};
    unsigned slot_{0};
    unsigned consecutive_errors_{0};
    brvd::Millis next_poll_at_{0};
    brvd::Millis tx_started_{0};
    brvd::Millis tx_estimate_{250};       // decaying maximum of observed transaction time
    brvd::Millis core_start_{0};
    Phase phase_{Phase::Core};
    unsigned extra_in_cycle_{0};
    unsigned skipped_cycles_{0};
    std::array<std::uint32_t, 5> support_{};
    unsigned discovery_next_{5};          // 1..4 = next discovery range to read, 5 = done
    unsigned discovery_failures_{0};
    bool vin_done_{false};
    unsigned vin_attempts_{0};
    bool dtc_requested_{false};
    brvd::Millis dtc_last_{0};
    std::array<std::uint8_t, kMaxExtended> fast_{}, slow_{};
    std::size_t fast_count_{0}, slow_count_{0}, fast_index_{0}, slow_index_{0};
    bool fast_turn_{true};
    std::bitset<256> extended_off_{};     // PIDs the ECU answered NO DATA / unsupported
    std::uint32_t completed_polls_{0};
    std::uint32_t error_polls_{0};
    std::uint32_t extra_polls_{0};
    std::uint32_t extra_errors_{0};
};

} // namespace brvd::bluetooth
