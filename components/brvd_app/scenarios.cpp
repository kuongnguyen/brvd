#include "brvd/scenarios.hpp"
#include "brvd/application.hpp"
#include "brvd/simulator.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>
namespace brvd {
namespace {
struct Run {
    FakeClock clock;
    SimulatedObdTransport transport{clock};
    Application app{clock, transport};
    ScenarioResult result{true, 0, 14695981039346656037ULL};
    std::string_view id;
    ILogger* logger;
    IScenarioObserver* observer;
    Run(std::string_view scenario, ILogger* trace, IScenarioObserver* output) noexcept : id(scenario), logger(trace), observer(output) {
        check(app.initialize() == Status::Ok); check(app.start() == Status::Ok);
        observe("initial");
    }
    ~Run() { app.shutdown(); }
    void check(bool condition) noexcept { ++result.checks; result.passed = result.passed && condition; }
    void observe(std::string_view event) noexcept { if(observer) observer->on_snapshot(app.snapshot(), event); }
    void hash(std::uint64_t value) noexcept {
        for (unsigned i = 0; i < 8; ++i) { result.signature ^= (value >> (8 * i)) & 255; result.signature *= 1099511628211ULL; }
    }
    Signal signal(SignalId signal_id) const noexcept { return app.snapshot().signals[static_cast<std::size_t>(signal_id)]; }
    void measurement(SignalId signal_id, double expected) noexcept {
        const auto value = signal(signal_id);
        check(value.validity == Validity::Valid && value.has_history && std::abs(value.value - expected) < 1e-9);
    }
    void record(std::string_view request, Status status) noexcept {
        observe(request);
        const auto snapshot = app.snapshot();
        hash(clock.now()); hash(static_cast<std::uint64_t>(status)); hash(static_cast<std::uint64_t>(snapshot.connection));
        hash(snapshot.supported_pids); hash(static_cast<std::uint64_t>(snapshot.supported_validity));
        for (const auto& value : snapshot.signals) {
            std::uint64_t bits = 0; static_assert(sizeof(bits) == sizeof(value.value));
            std::memcpy(&bits, &value.value, sizeof(bits)); hash(bits); hash(value.timestamp);
            hash(static_cast<std::uint64_t>(value.validity)); hash(static_cast<std::uint64_t>(value.status));
        }
        if (!logger) return;
        char line[192];
        std::snprintf(line, sizeof(line), "%.*s t=%llu source=SIMULATED request=%.*s result=%u connection=%s",
            static_cast<int>(id.size()), id.data(), static_cast<unsigned long long>(clock.now()),
            static_cast<int>(request.size()), request.data(), static_cast<unsigned>(status),
            snapshot.connection == Connection::Connected ? "Connected" : "Disconnected");
        logger->log(line);
        constexpr std::array<const char*, 5> labels{"speed_kmh", "rpm", "coolant_C", "throttle_pct", "module_V"};
        for (std::size_t i = 0; i < snapshot.signals.size(); ++i) {
            const auto& value = snapshot.signals[i];
            if (value.validity == Validity::Valid)
                std::snprintf(line, sizeof(line), "%s=%.9f validity=%s updated_ms=%llu", labels[i], value.value,
                    name(value.validity), static_cast<unsigned long long>(value.timestamp));
            else std::snprintf(line, sizeof(line), "%s=-- validity=%s history=%s", labels[i], name(value.validity), value.has_history ? "retained" : "none");
            logger->log(line);
        }
    }
    void transact(std::string_view request, Status expected = Status::Ok) noexcept {
        check(app.request(request) == Status::Ok);
        for (unsigned step = 0; app.pending() && step < 520; ++step) {
            app.tick();
            if (app.pending()) check(clock.advance(1));
        }
        check(!app.pending()); check(app.last_result() == expected);
        record(request, app.last_result());
    }
    void all() noexcept {
        constexpr std::array<std::uint8_t, 6> kBaselinePids{0x00, 0x05, 0x0c, 0x0d, 0x11, 0x42};
        for (auto pid : kBaselinePids) transact(request_text(Request{pid}));
    }
    void disconnect() noexcept {
        transport.disconnect(); check(app.tick() == Status::Disconnected);
        check(app.snapshot().connection == Connection::Disconnected);
        for (const auto& value : app.snapshot().signals) check(value.validity == Validity::Unavailable);
        record("disconnect", Status::Disconnected);
    }
};
}
static ScenarioResult run_scenario_impl(std::string_view id, ILogger* trace, IScenarioObserver* observer) noexcept {
    bool known = false;
    for (auto allowed : kScenarioIds) known = known || id == allowed;
    if (!known) return {};
    Run run(id, trace, observer);
    SyntheticValues values;
    if (id == "S01") {
        constexpr std::array<std::uint8_t, 3> speeds{20, 35, 10}, throttles{20, 80, 10};
        constexpr std::array<std::uint16_t, 3> rpms{8000, 10000, 6000};
        constexpr std::array<double, 3> expected_rpms{2000, 2500, 1500};
        for (std::size_t i = 0; i < speeds.size(); ++i) {
            values.speed = speeds[i]; values.rpm_raw = rpms[i]; values.throttle = throttles[i];
            run.check(run.transport.set_values(values) == Status::Ok);
            run.transact("010D"); run.transact("010C"); run.transact("0111");
            run.measurement(SignalId::Speed, speeds[i]); run.measurement(SignalId::Rpm, expected_rpms[i]);
            run.check(run.signal(SignalId::Throttle).validity == Validity::Valid);
            run.check(run.clock.advance(100));
        }
    } else if (id == "S02") {
        run.all(); run.measurement(SignalId::Speed, 0); run.measurement(SignalId::Rpm, 800);
    } else if (id == "S03") {
        values.speed = 100; values.rpm_raw = 10000; values.throttle = 128;
        run.check(run.transport.set_values(values) == Status::Ok);
        for (unsigned i = 0; i < 3; ++i) {
            run.all(); run.measurement(SignalId::Speed, 100); run.measurement(SignalId::Rpm, 2500);
            run.measurement(SignalId::Throttle, 50.19607843137255); run.check(run.clock.advance(300));
        }
    } else if (id == "S04") {
        for (const auto& value : run.app.snapshot().signals) run.check(value.validity == Validity::Unavailable && !value.has_history);
        values.rpm_raw = 0; values.voltage_raw = 0; values.coolant = 40;
        run.check(run.transport.set_values(values) == Status::Ok); run.all();
        for (std::size_t i = 0; i < 5; ++i) run.measurement(static_cast<SignalId>(i), 0);
    } else if (id == "S05") {
        run.all(); run.check(run.clock.advance(1000)); run.transact("010C");
        ResponsePlan plan; plan.drop = true;
        run.check(run.transport.set_plan(plan) == Status::Ok); run.transact("010D", Status::Timeout);
        run.check(run.clock.now() == 1500); run.check(run.clock.advance(499));
        run.check(run.signal(SignalId::Speed).validity == Validity::Valid);
        run.observe("freshness_1999");
        run.check(run.clock.advance(1));
        run.check(run.signal(SignalId::Speed).validity == Validity::Stale);
        run.check(run.signal(SignalId::Rpm).validity == Validity::Valid);
        run.record("freshness_2000", Status::Timeout);
    } else if (id == "S06" || id == "S07") {
        run.all(); run.disconnect();
        if (id == "S07") {
            run.check(run.app.recover() == Status::Ok && run.app.start() == Status::Ok);
            for (const auto& value : run.app.snapshot().signals) run.check(value.validity == Validity::Unavailable);
            run.observe("reconnect");
            run.transact("010D"); run.measurement(SignalId::Speed, 0);
            run.check(run.signal(SignalId::Rpm).validity == Validity::Unavailable);
            run.transact("010C"); run.measurement(SignalId::Rpm, 800);
            run.check(run.signal(SignalId::Coolant).validity == Validity::Unavailable);
        }
    } else if (id == "S08") {
        values.speed = 42; run.check(run.transport.set_values(values) == Status::Ok); run.transact("010D");
        for (auto invalid : {std::string_view("41 0D GG\r>"), std::string_view("41 05 7D\r>"), std::string_view("41 0D\r>")}) {
            ResponsePlan plan; plan.override_response = true; plan.response = invalid;
            run.check(run.transport.set_plan(plan) == Status::Ok); run.transact("010D", Status::InvalidResponse);
            run.check(run.signal(SignalId::Speed).value == 42 && run.signal(SignalId::Speed).validity == Validity::Invalid);
        }
        std::array<char, kResponseLimit + 1> overflow{}; overflow.fill(' '); overflow.back() = '>';
        ResponsePlan plan; plan.override_response = true; plan.response = {overflow.data(), overflow.size()};
        run.check(run.transport.set_plan(plan) == Status::Ok); run.transact("010D", Status::Overflow);
        run.check(run.signal(SignalId::Speed).value == 42);
        plan.response = "41 0D 2A\r";
        run.check(run.transport.set_plan(plan) == Status::Ok); run.transact("010D", Status::Timeout);
        run.check(run.transport.set_plan({}) == Status::Ok);
        values.speed = 43; run.check(run.transport.set_values(values) == Status::Ok); run.transact("010D"); run.measurement(SignalId::Speed, 43);
    } else if (id == "S09") {
        for (auto rejected : {"04", "0902", "0120", "0140", "ATZ", "0101", "010D;04", "0 10D", "010D010C"}) {
            std::uint64_t transaction = 0;
            run.check(run.app.request(rejected) == Status::InvalidRequest);
            run.check(run.transport.submit(rejected, transaction) == Status::InvalidRequest && transaction == 0);
        }
        for (auto rejected : {"7E8 03 41 0D 01\r>", "41 0D 01\r41 0D 02\r>", "410D01410D02>"}) {
            ResponsePlan plan; plan.override_response = true; plan.response = rejected;
            run.check(run.transport.set_plan(plan) == Status::Ok); run.transact("010D", Status::InvalidResponse);
        }
        ResponsePlan plan; plan.override_response = true; plan.response = "10 06 41 0D 01\r>";
        run.check(run.transport.set_plan(plan) == Status::Ok); run.transact("010D", Status::Unsupported);
        run.check(run.transport.set_plan({}) == Status::Ok); run.all(); run.measurement(SignalId::Speed, 0);
    } else if (id == "S10") {
        values = {}; values.coolant = 0; values.rpm_raw = 0; values.voltage_raw = 0; values.bitmap = 0;
        run.check(run.transport.set_values(values) == Status::Ok); run.all();
        run.measurement(SignalId::Speed, 0); run.measurement(SignalId::Rpm, 0);
        run.measurement(SignalId::Coolant, -40); run.measurement(SignalId::Throttle, 0); run.measurement(SignalId::ModuleVoltage, 0);
        run.check(run.app.snapshot().supported_pids == 0 && run.app.snapshot().supported_validity == Validity::Valid);
        values.speed = values.coolant = values.throttle = 255; values.rpm_raw = values.voltage_raw = 65535; values.bitmap = 0xffffffff;
        run.check(run.transport.set_values(values) == Status::Ok); run.all();
        run.measurement(SignalId::Speed, 255); run.measurement(SignalId::Rpm, 16383.75);
        run.measurement(SignalId::Coolant, 215); run.measurement(SignalId::Throttle, 100); run.measurement(SignalId::ModuleVoltage, 65.535);
        run.check(run.app.snapshot().supported_pids == 0xffffffff);
    }
    return run.result;
}
ScenarioResult run_scenario(std::string_view id, ILogger* trace) noexcept {
    return run_scenario_impl(id, trace, nullptr);
}
ScenarioResult run_scenario_observed(std::string_view id, IScenarioObserver& observer, ILogger* trace) noexcept {
    return run_scenario_impl(id, trace, &observer);
}
}
