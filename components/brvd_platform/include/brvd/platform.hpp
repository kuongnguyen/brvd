#pragma once
#include "brvd/core.hpp"
#include <limits>
namespace brvd {
class IClock {
public:
    virtual ~IClock() = default;
    virtual Millis now() const noexcept = 0;
};
class FakeClock final : public IClock {
public:
    Millis now() const noexcept override { return now_; }
    bool advance(Millis delta) noexcept {
        if (delta > std::numeric_limits<Millis>::max() - now_) return false;
        now_ += delta;
        return true;
    }
private:
    Millis now_{0};
};
class ILogger {
public:
    virtual ~ILogger() = default;
    virtual void log(std::string_view message) noexcept = 0;
};
}
