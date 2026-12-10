#include "brvd/application.hpp"
#include "brvd/board.hpp"
#include "brvd/simulator.hpp"
#include <iostream>
#include <limits>

#define CHECK(expression) do { if (!(expression)) { std::cerr << __LINE__ << ": " #expression " FAIL\n"; return 1; } } while (false)
class RejectingTransport final : public brvd::IObdTransport {
public:
    brvd::Status connect() noexcept override { return brvd::Status::Disconnected; }
    void disconnect() noexcept override {}
    bool connected() const noexcept override { return false; }
    brvd::Status submit(std::string_view, std::uint64_t&) noexcept override { return brvd::Status::Disconnected; }
    brvd::Status receive(brvd::ResponseChunk&) noexcept override { return brvd::Status::Disconnected; }
    void cancel() noexcept override {}
};
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string_view test = argv[1];
    using namespace brvd;
    if (test == "version_board") {
        CHECK(!version().empty());
        CHECK(board().processor == "ESP32-P4");
        CHECK(!board().physically_verified && board().target_width == 800);
    } else if (test == "clock") {
        FakeClock clock;
        CHECK(clock.now() == 0 && clock.advance(1999) && clock.now() == 1999);
        CHECK(clock.advance(1) && clock.now() == 2000);
        CHECK(!clock.advance(std::numeric_limits<Millis>::max()) && clock.now() == 2000);
    } else if (test == "lifecycle") {
        FakeClock clock;
        SimulatedObdTransport transport(clock);
        Application app(clock, transport);
        CHECK(app.start() == Status::WrongState && app.tick() == Status::WrongState);
        CHECK(app.initialize() == Status::Ok && app.state() == LifecycleState::Ready);
        CHECK(app.initialize() == Status::WrongState);
        CHECK(app.start() == Status::Ok && app.tick() == Status::Ok);
        transport.disconnect();
        CHECK(app.tick() == Status::Disconnected && app.state() == LifecycleState::Degraded);
        CHECK(app.snapshot().connection == Connection::Disconnected);
        CHECK(app.recover() == Status::Ok && app.start() == Status::Ok);
        app.shutdown(); app.shutdown();
        CHECK(app.state() == LifecycleState::Stopped && !transport.connected());
        CHECK(app.initialize() == Status::WrongState);
        Lifecycle lifecycle;
        CHECK(!lifecycle.transition(LifecycleState::Running));
        CHECK(lifecycle.transition(LifecycleState::Initializing));
        CHECK(lifecycle.transition(LifecycleState::Failed));
        CHECK(!lifecycle.transition(LifecycleState::Ready));
        CHECK(lifecycle.transition(LifecycleState::Stopped));
        RejectingTransport failing_transport;
        Application failing_app(clock, failing_transport);
        CHECK(failing_app.initialize() == Status::Disconnected);
        CHECK(failing_app.state() == LifecycleState::Failed && failing_app.start() == Status::WrongState);
        failing_app.shutdown();
        CHECK(failing_app.state() == LifecycleState::Stopped);
    } else if (test == "transport") {
        FakeClock clock;
        SimulatedObdTransport transport(clock);
        std::uint64_t id = 0;
        CHECK(transport.submit("010D", id) == Status::Disconnected);
        CHECK(transport.connect() == Status::Ok);
        CHECK(transport.submit("04", id) == Status::InvalidRequest);
        CHECK(transport.submit("010D", id) == Status::Ok && id == 1);
        CHECK(transport.submit("0105", id) == Status::Busy);
        ResponseChunk response;
        CHECK(transport.receive(response) == Status::Ok);
        CHECK(response.transaction == 1 && std::string_view(response.bytes.data(), response.size) == "41 0D 00\r>");
        CHECK(transport.receive(response) == Status::NoResponse);
        transport.disconnect();
        CHECK(transport.receive(response) == Status::Disconnected);
    } else return 2;
    std::cout << test << " PASS; source=SIMULATED\n";
    return 0;
}
