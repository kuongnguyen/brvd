#include "brvd/application.hpp"
namespace brvd {
Status Application::initialize() noexcept {
    if (!lifecycle_.transition(LifecycleState::Initializing)) return Status::WrongState;
    if (transport_.connect() != Status::Ok) {
        lifecycle_.transition(LifecycleState::Failed);
        return Status::Disconnected;
    }
    telemetry_.connection(Connection::Connected, clock_.now());
    lifecycle_.transition(LifecycleState::Ready);
    if (logger_) logger_->log("SIMULATED source; offline application ready");
    return Status::Ok;
}
Status Application::start() noexcept {
    return lifecycle_.transition(LifecycleState::Running) ? Status::Ok : Status::WrongState;
}
Status Application::tick() noexcept {
    if (state() != LifecycleState::Running) return Status::WrongState;
    if (!transport_.connected()) {
        lifecycle_.transition(LifecycleState::Degraded);
        telemetry_.connection(Connection::Disconnected, clock_.now());
        return Status::Disconnected;
    }
    return Status::Ok;
}
Status Application::recover() noexcept {
    if (state() != LifecycleState::Degraded) return Status::WrongState;
    if (transport_.connect() != Status::Ok) return Status::Disconnected;
    telemetry_.connection(Connection::Connected, clock_.now());
    lifecycle_.transition(LifecycleState::Ready);
    return Status::Ok;
}
void Application::shutdown() noexcept {
    transport_.disconnect();
    telemetry_.connection(Connection::Disconnected, clock_.now());
    lifecycle_.transition(LifecycleState::Stopped);
}
}
