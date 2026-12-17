#pragma once
#include "brvd/obd.hpp"
#include "brvd/platform.hpp"
#include "brvd/telemetry.hpp"
namespace brvd {
class Application {
public:
    Application(const IClock& clock, IObdTransport& transport, ILogger* logger = nullptr) noexcept
        : clock_(clock), transport_(transport), logger_(logger) {}
    void configure(Source source, HeaderMode header_mode,
                   std::uint32_t preferred_ecu = 0, Millis request_timeout_ms = 500) noexcept;
    void reset() noexcept;
    Status initialize() noexcept;
    Status start() noexcept;
    Status tick() noexcept;
    Status request(std::string_view text) noexcept;
    bool pending() const noexcept { return pending_; }
    Status last_result() const noexcept { return last_result_; }
    Status recover() noexcept;
    void shutdown() noexcept;
    LifecycleState state() const noexcept { return lifecycle_.state(); }
    Snapshot snapshot() const noexcept { return telemetry_.snapshot(clock_.now()); }
private:
    const IClock& clock_;
    IObdTransport& transport_;
    ILogger* logger_;
    Lifecycle lifecycle_{};
    Telemetry telemetry_{};
    Elm327Parser parser_{};
    Source source_{Source::Simulated};
    HeaderMode header_mode_{HeaderMode::Headerless};
    std::uint32_t preferred_ecu_{0};
    Millis request_timeout_ms_{500};
    bool pending_{false};
    Request request_{0};
    std::uint64_t transaction_{0};
    Millis requested_at_{0};
    Status last_result_{Status::NoResponse};
};
void run_firmware() noexcept;
}
