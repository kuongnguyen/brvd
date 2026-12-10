#pragma once
#include "brvd/platform.hpp"
namespace brvd {
class EspClock final : public IClock {
public:
    Millis now() const noexcept override;
};
}
