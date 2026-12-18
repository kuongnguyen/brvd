#include "brvd/application.hpp"
namespace brvd {
void Application::configure(Source source, HeaderMode header_mode,
                            std::uint32_t preferred_ecu, Millis request_timeout_ms) noexcept {
    source_ = source;
    header_mode_ = header_mode;
    preferred_ecu_ = preferred_ecu;
    request_timeout_ms_ = request_timeout_ms > 0 ? request_timeout_ms : 500;
    telemetry_.set_source(source_);
}
void Application::reset() noexcept {
    pending_ = false;
    parser_.reset();
    transport_.cancel();
    lifecycle_ = Lifecycle{};
    telemetry_ = Telemetry(2000, source_);
    last_result_ = Status::NoResponse;
}
Status Application::initialize() noexcept {
    if (!lifecycle_.transition(LifecycleState::Initializing)) return Status::WrongState;
    if (transport_.connect() != Status::Ok) {
        lifecycle_.transition(LifecycleState::Failed);
        return Status::Disconnected;
    }
    telemetry_.set_source(source_);
    telemetry_.connection(Connection::Connected, clock_.now());
    lifecycle_.transition(LifecycleState::Ready);
    if (logger_) {
        logger_->log(source_ == Source::Live
            ? "LIVE source; OBD application ready"
            : "SIMULATED source; offline application ready");
    }
    return Status::Ok;
}
Status Application::start() noexcept {
    return lifecycle_.transition(LifecycleState::Running) ? Status::Ok : Status::WrongState;
}
Status Application::tick() noexcept {
    if (state() != LifecycleState::Running) return Status::WrongState;
    if (!transport_.connected()) {
        transport_.cancel(); parser_.reset(); pending_ = false;
        lifecycle_.transition(LifecycleState::Degraded);
        telemetry_.connection(Connection::Disconnected, clock_.now());
        return Status::Disconnected;
    }
    if (!pending_) return Status::Ok;
    const auto now = clock_.now();
    if (now < requested_at_ || now - requested_at_ >= request_timeout_ms_) {
        transport_.cancel(); parser_.reset(); pending_ = false;
        telemetry_.note(request_.pid, Status::Timeout, request_.mode);
        last_result_ = Status::Timeout;
        return Status::Timeout;
    }
    ResponseChunk chunk;
    const auto received = transport_.receive(chunk);
    if (received == Status::NoResponse) return Status::Ok;
    Status parsed = received;
    if (received == Status::Ok) {
        parsed = chunk.size > chunk.bytes.size() ? Status::Overflow :
            parser_.feed(chunk.transaction, std::string_view(chunk.bytes.data(), chunk.size));
    }
    if (parsed == Status::NoResponse) return Status::Ok;
    if (parsed == Status::WrongTransaction) return parsed;
    if (parsed == Status::Ok) {
        if (request_.mode == 0x09) {
            parsed = telemetry_.apply_vin(parser_.frame(), now);
        } else if (request_.mode == 0x03) {
            parsed = telemetry_.apply_dtcs(parser_.frame(), now);
        } else {
            const auto decoded = decode(parser_.frame());
            parsed = decoded ? telemetry_.apply(*decoded, now) : Status::InvalidResponse;
        }
    }
    if (parsed != Status::Ok) telemetry_.note(request_.pid, parsed, request_.mode);
    pending_ = false; transport_.cancel(); parser_.reset(); last_result_ = parsed;
    return parsed;
}
Status Application::request(std::string_view text) noexcept {
    if (state() != LifecycleState::Running) return Status::WrongState;
    const auto parsed = parse_request(text);
    if (!parsed) return Status::InvalidRequest;
    if (pending_) return Status::Busy;
    const auto submitted = transport_.submit(text, transaction_);
    if (submitted != Status::Ok) return submitted;
    request_ = *parsed;
    requested_at_ = clock_.now();
    pending_ = parser_.begin(request_, transaction_, header_mode_, preferred_ecu_) == Status::Ok;
    last_result_ = Status::NoResponse;
    if (!pending_) { transport_.cancel(); return Status::InvalidRequest; }
    return Status::Ok;
}
Status Application::recover() noexcept {
    if (state() != LifecycleState::Degraded) return Status::WrongState;
    if (transport_.connect() != Status::Ok) return Status::Disconnected;
    telemetry_.set_source(source_);
    telemetry_.connection(Connection::Connected, clock_.now());
    lifecycle_.transition(LifecycleState::Ready);
    return Status::Ok;
}
void Application::shutdown() noexcept {
    pending_ = false; parser_.reset();
    transport_.disconnect();
    telemetry_.connection(Connection::Disconnected, clock_.now());
    lifecycle_.transition(LifecycleState::Stopped);
}
}
