#include "brvd/application.hpp"
#include "brvd/board.hpp"
#include "brvd/esp_clock.hpp"
#include "brvd/simulator.hpp"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
namespace brvd {
namespace {
class EspLogger final : public ILogger {
    void log(std::string_view message) noexcept override {
        ESP_LOGI("BRVD", "%.*s", static_cast<int>(message.size()), message.data());
    }
};
}
void run_firmware() noexcept {
    EspClock clock;
    SimulatedObdTransport transport(clock);
    EspLogger logger;
    Application application(clock, transport, &logger);
    ESP_LOGI("BRVD", "%.*s; %.*s; hardware NOT VERIFIED", static_cast<int>(version().size()),
             version().data(), static_cast<int>(board().processor.size()), board().processor.data());
    if (application.initialize() != Status::Ok || application.start() != Status::Ok) {
        application.shutdown();
        return;
    }
    while (application.state() == LifecycleState::Running) {
        if (application.tick() != Status::Ok) break;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    application.shutdown();
}
}
