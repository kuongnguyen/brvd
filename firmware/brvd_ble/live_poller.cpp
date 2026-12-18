#include "live_poller.hpp"
#include "brvd/catalog.hpp"

namespace brvd::bluetooth {
namespace {
constexpr brvd::Millis kLiveRequestTimeoutMs = 1000;
constexpr brvd::Millis kInterFrameGapMs = 20;
constexpr brvd::Millis kErrorRetryGapMs = 50;
constexpr brvd::Millis kEcuOfflineBackoffMs = 2000;
constexpr std::uint32_t kPid05SupportMask = 0x08000000u; // Bit 5 of PID 0100 bitmap (MSB=PID 01).
constexpr std::uint32_t kNextRangeMask = 0x00000001u;    // Bit 0 of a support bitmap: next range exists.
} // namespace

LivePoller::LivePoller(const brvd::IClock& clock, brvd::IObdTransport& transport) noexcept
    : clock_(clock), transport_(transport), app_(clock, transport) {
    app_.configure(brvd::Source::Live, brvd::HeaderMode::CanHeaders, 0, kLiveRequestTimeoutMs);
}

std::uint8_t LivePoller::choose_coolant_pid(bool ecu_online, std::uint32_t pids00) noexcept {
    if (ecu_online && (pids00 & kPid05SupportMask) != 0) {
        return 0x05;
    }
    return 0x67;
}

void LivePoller::begin_discovery(std::uint32_t bitmap00) noexcept {
    support_ = {};
    support_[0] = bitmap00;
    discovery_failures_ = 0;
    discovery_next_ = (bitmap00 & kNextRangeMask) != 0 ? 1 : 5;
    fast_count_ = slow_count_ = fast_index_ = slow_index_ = 0;
    extended_off_.reset();
    if (discovery_next_ >= 5) build_extended();
}

// Extended = supported catalog PIDs whose channels are not Core tier (core PIDs are always polled).
void LivePoller::build_extended() noexcept {
    fast_count_ = slow_count_ = fast_index_ = slow_index_ = 0;
    for (std::size_t i = 0; i < brvd::catalog_pid_count(); ++i) {
        const std::uint8_t pid = brvd::catalog_pid_at(i).pid;
        if (brvd::is_discovery_pid(pid) || !brvd::bitmap_supports(support_, pid)) continue;
        std::size_t first = 0, count = 0;
        brvd::channel_range(pid, first, count);
        if (count == 0) continue;
        const auto tier = brvd::channel_info(static_cast<brvd::Ch>(first)).tier;
        if (tier == brvd::Tier::Core) continue;
        if (tier == brvd::Tier::Fast && fast_count_ < kMaxExtended) fast_[fast_count_++] = pid;
        else if (tier == brvd::Tier::Slow && slow_count_ < kMaxExtended) slow_[slow_count_++] = pid;
    }
}

// Priority: discovery ranges, then the VIN, then due stored DTCs, then alternating Fast / Slow extended PIDs.
bool LivePoller::dtc_due() const noexcept {
    if (!dtc_requested_) return true;
    const brvd::Millis since = clock_.now() - dtc_last_;
    if (since >= kDtcPeriodMs) return true;
    if (since < kDtcRecheckMs) return false;
    const auto snap = app_.snapshot();
    const auto& count = snap.channels[static_cast<std::size_t>(brvd::Ch::DtcCount)];
    return snap.dtc.validity == brvd::Validity::Valid && count.validity == brvd::Validity::Valid &&
           count.value != static_cast<double>(snap.dtc.report.reported);
}
bool LivePoller::pick_extra(brvd::Request& request) noexcept {
    if (discovery_next_ < 5) {
        request = brvd::Request{static_cast<std::uint8_t>(0x20 * discovery_next_)};
        return true;
    }
    if (!vin_done_) {
        request = brvd::Request{0x02, 0x09};
        return true;
    }
    if (dtc_due()) {
        request = brvd::Request{0x00, 0x03};
        return true;
    }
    for (int attempt = 0; attempt < 2; ++attempt, fast_turn_ = !fast_turn_) {
        auto& list = fast_turn_ ? fast_ : slow_;
        const std::size_t count = fast_turn_ ? fast_count_ : slow_count_;
        auto& index = fast_turn_ ? fast_index_ : slow_index_;
        for (std::size_t n = 0; n < count; ++n) {
            const std::uint8_t pid = list[index];
            index = (index + 1) % count;
            if (extended_off_.test(pid)) continue;
            request = brvd::Request{pid};
            fast_turn_ = !fast_turn_;
            return true;
        }
    }
    return false;
}

void LivePoller::extra_result(brvd::Status result) noexcept {
    const bool ok = result == brvd::Status::Ok;
    ok ? ++extra_polls_ : ++extra_errors_;
    if (last_mode_ == 0x03) {
        dtc_requested_ = true;       // success or not, the next read waits for the period
        dtc_last_ = clock_.now();
        return;
    }
    if (last_mode_ == 0x09) {
        if (ok || ++vin_attempts_ >= kVinAttempts) vin_done_ = true;
        return;
    }
    if (brvd::is_discovery_pid(last_pid_)) {
        const std::size_t index = brvd::discovery_index(last_pid_);
        if (ok && index < 5) {
            support_[index] = app_.snapshot().support[index];
            discovery_next_ = (support_[index] & kNextRangeMask) != 0 && index < 4 ? static_cast<unsigned>(index) + 1 : 5;
        } else if (++discovery_failures_ >= 2) {
            discovery_next_ = 5;   // give up; use the ranges learned so far
        }
        if (discovery_next_ >= 5) build_extended();
        return;
    }
    if (result == brvd::Status::NoData || result == brvd::Status::Unsupported) extended_off_.set(last_pid_);
}

bool LivePoller::step(bool link_ready, const ElmInitInfo& info) noexcept {
    const brvd::Millis now = clock_.now();
    bool updated = false;

    if (!link_ready) {
        if (active_) {
            active_ = false;
            ecu_online_ = false;
            app_.shutdown();
            updated = true;
        }
        return updated;
    }

    if (!active_) {
        active_ = true;
        ecu_online_ = info.ecu_online;
        coolant_pid_ = choose_coolant_pid(info.ecu_online, info.supported_pids);
        slot_ = 0;
        phase_ = Phase::Core;
        extra_in_cycle_ = skipped_cycles_ = 0;
        vin_done_ = false;
        vin_attempts_ = 0;
        dtc_requested_ = false;
        tx_estimate_ = 250;
        begin_discovery(info.ecu_online ? info.supported_pids : 0);
        consecutive_errors_ = 0;
        app_.configure(brvd::Source::Live, brvd::HeaderMode::CanHeaders,
                       info.ecu_header, kLiveRequestTimeoutMs);
        app_.reset();
        if (app_.initialize() == brvd::Status::Ok && app_.start() == brvd::Status::Ok) {
            next_poll_at_ = ecu_online_ ? now : (now + kEcuOfflineBackoffMs);
        } else {
            active_ = false;
        }
        return true;
    }

    const bool was_pending = app_.pending();
    const auto tick_status = app_.tick();
    if (tick_status == brvd::Status::Disconnected) {
        active_ = false;
        ecu_online_ = false;
        return true;
    }

    if (was_pending && !app_.pending()) {
        updated = true;
        const auto result = app_.last_result();
        const brvd::Millis took = now >= tx_started_ ? now - tx_started_ : 0;
        if (result == brvd::Status::Ok) {
            tx_estimate_ = took >= tx_estimate_ ? took : tx_estimate_ - (tx_estimate_ - took) / 8;
            if (tx_estimate_ < 20) tx_estimate_ = 20;
        }
        if (last_kind_ == Kind::Extra) {
            // Discovery, VIN and extended PIDs never change the ECU online state.
            extra_result(result);
            next_poll_at_ = now + (result == brvd::Status::Ok ? kInterFrameGapMs : kErrorRetryGapMs);
        } else if (result == brvd::Status::Ok) {
            ++completed_polls_;
            consecutive_errors_ = 0;
            if (last_pid_ == 0x00) {
                ecu_online_ = true;
                const auto snap = app_.snapshot();
                coolant_pid_ = choose_coolant_pid(true, snap.supported_pids);
                slot_ = 0;
                phase_ = Phase::Core;
                begin_discovery(snap.supported_pids);
            }
            next_poll_at_ = now + kInterFrameGapMs;
        } else if (result == brvd::Status::UnableToConnect ||
                   result == brvd::Status::NoData ||
                   result == brvd::Status::Stopped) {
            ++error_polls_;
            ++consecutive_errors_;
            if (last_pid_ == 0x00 || consecutive_errors_ >= 3) {
                ecu_online_ = false;
                next_poll_at_ = now + kEcuOfflineBackoffMs;
            } else {
                next_poll_at_ = now + kErrorRetryGapMs;
            }
        } else {
            ++error_polls_;
            ++consecutive_errors_;
            if (consecutive_errors_ >= 5) {
                ecu_online_ = false;
                next_poll_at_ = now + kEcuOfflineBackoffMs;
            } else {
                next_poll_at_ = now + kErrorRetryGapMs;
            }
        }
    }

    if (!app_.pending() && now >= next_poll_at_) {
        brvd::Request request{0x00};
        Kind kind = Kind::Probe;
        if (ecu_online_) {
            bool extra = false;
            if (phase_ == Phase::Extra) {
                const bool in_budget = (now - core_start_) + tx_estimate_ <= kCorePeriodMs;
                const bool forced = extra_in_cycle_ == 0 && skipped_cycles_ >= kForceExtraAfterCycles;
                if ((in_budget || forced) && pick_extra(request)) {
                    extra = true;
                    ++extra_in_cycle_;
                } else {
                    phase_ = Phase::Core;
                    if (extra_in_cycle_ == 0) { if (skipped_cycles_ < 1000) ++skipped_cycles_; }
                    else skipped_cycles_ = 0;
                }
            }
            if (extra) {
                kind = Kind::Extra;
            } else {
                const std::uint8_t schedule[5] = {0x0d, 0x0c, 0x11, coolant_pid_, 0x42};
                if (slot_ == 0) core_start_ = now;
                request = brvd::Request{schedule[slot_]};
                slot_ = (slot_ + 1) % 5;
                if (slot_ == 0) { phase_ = Phase::Extra; extra_in_cycle_ = 0; }
                kind = Kind::Core;
            }
        }
        const auto text = brvd::request_text(request);
        if (!text.empty() && app_.request(text) == brvd::Status::Ok) {
            last_pid_ = request.pid;
            last_mode_ = request.mode;
            last_kind_ = kind;
            tx_started_ = now;
        } else {
            next_poll_at_ = now + kErrorRetryGapMs;
        }
    }

    return updated;
}

} // namespace brvd::bluetooth
