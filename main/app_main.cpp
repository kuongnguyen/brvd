#include "esp_app_desc.h"
#include "esp_log.h"

extern "C" void app_main() {
    ESP_LOGI("BRVD", "BRVD %s: offline SIMULATED foundation; hardware unverified",
             esp_app_get_description()->version);
}
