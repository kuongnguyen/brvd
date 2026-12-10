#pragma once
#include "brvd/telemetry.hpp"
#include <array>
namespace brvd::ui {
struct Reading {
    std::array<char, 16> text{};
    const char* state="UNAVAILABLE";
    bool current=false;
    int sweep=0;
};
struct Model {
    std::array<Reading,5> readings{};
    bool connected=false;
};
Model present(const Snapshot& snapshot) noexcept;
}
