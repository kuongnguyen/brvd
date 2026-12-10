#include "brvd/scenarios.hpp"
#include <iostream>
class ConsoleLogger final : public brvd::ILogger {
public:
    void log(std::string_view line) noexcept override { std::cout << line << '\n'; }
};
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string_view selection = argv[1];
    ConsoleLogger logger;
    unsigned executed = 0;
    bool all_passed = true;
    for (auto id : brvd::kScenarioIds) {
        if (selection != "--all" && selection != "--determinism" && selection != id) continue;
        const auto first = brvd::run_scenario(id, selection == "--determinism" ? nullptr : &logger);
        bool passed = first.passed && first.checks > 0;
        if (selection == "--determinism") {
            const auto second = brvd::run_scenario(id);
            passed = passed && second.passed && first.signature == second.signature && first.checks == second.checks;
        }
        std::cout << id << " source=SIMULATED checks=" << first.checks << " signature=" << first.signature << ' ' << (passed ? "PASS" : "FAIL") << '\n';
        ++executed; all_passed = all_passed && passed;
    }
    if (executed == 0) return 2;
    return all_passed ? 0 : 1;
}
