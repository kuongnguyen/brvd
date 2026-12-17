#pragma once
#include "brvd/telemetry.hpp"
#include <array>
namespace brvd::ui {
struct Reading {
    // Holds a complete signed 64-bit formatted result, including decimal/unit precision.
    std::array<char, 24> text{};
    const char* state="UNAVAILABLE";
    bool current=false;
    int sweep=0;
};
struct Model {
    std::array<Reading,5> readings{};
    bool connected=false;
    bool live=false;
};
Model present(const Snapshot& snapshot) noexcept;
}
