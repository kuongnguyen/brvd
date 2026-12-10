#include "brvd/esp_clock.hpp"
#include "esp_timer.h"
namespace brvd {
Millis EspClock::now() const noexcept { return static_cast<Millis>(esp_timer_get_time()) / 1000; }
}
