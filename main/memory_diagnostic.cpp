#include <cinttypes>
#include <cstddef>
#include <cstdint>

#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_clk_tree.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_psram.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static_assert(__cplusplus == 201703L, "Diagnostic requires C++17");
static_assert(CONFIG_IDF_TARGET_ESP32P4, "Diagnostic requires ESP32-P4");
static_assert(CONFIG_ESP_REV_MIN_FULL == 301 && CONFIG_ESP_REV_MAX_FULL >= 302,
              "Generated silicon limits must support v3.1 and v3.2");

namespace {
constexpr char kTag[] = "brvd_memory";
constexpr std::size_t kTestBytes = 64 * 1024;
constexpr std::uint32_t kInternalCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
constexpr std::uint32_t kExternalCaps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;

bool verify_psram() noexcept {
    auto* allocation = static_cast<std::uint32_t*>(heap_caps_malloc(kTestBytes, kExternalCaps));
    if (allocation == nullptr) {
        ESP_LOGE(kTag, "PSRAM bounded allocation FAILED: requested=%zu bytes", kTestBytes);
        return false;
    }
    // Volatile accesses ensure each pattern is written to and read from memory.
    volatile std::uint32_t* words = allocation;
    constexpr std::size_t kWords = kTestBytes / sizeof(std::uint32_t);
    for (std::uint32_t pass = 0; pass < 2; ++pass) {
        const std::uint32_t seed = pass == 0 ? 0xA5A55A5AU : 0x5A5AA5A5U;
        for (std::size_t i = 0; i < kWords; ++i) {
            words[i] = seed ^ static_cast<std::uint32_t>(i);
        }
        for (std::size_t i = 0; i < kWords; ++i) {
            const std::uint32_t expected = seed ^ static_cast<std::uint32_t>(i);
            const std::uint32_t actual = words[i];
            if (actual != expected) {
                ESP_LOGE(kTag, "PSRAM read/write FAILED: pass=%" PRIu32
                         " word=%zu expected=%08" PRIx32 " actual=%08" PRIx32,
                         pass, i, expected, actual);
                heap_caps_free(allocation);
                return false;
            }
        }
    }
    heap_caps_free(allocation);
    ESP_LOGI(kTag, "PSRAM bounded read/write OK: bytes=%zu patterns=2; not a stability test", kTestBytes);
    return true;
}

void report_heap() noexcept {
    ESP_LOGI(kTag, "Heap free: internal=%zu bytes external=%zu bytes",
             heap_caps_get_free_size(kInternalCaps), heap_caps_get_free_size(kExternalCaps));
}
}  // namespace

extern "C" void app_main() {
    const auto* app = esp_app_get_description();
    ESP_LOGI(kTag, "BRVD P2.2-B RC1 BOOT_MEMORY_DIAGNOSTIC firmware=%s IDF=%s",
             app->version, esp_get_idf_version());
    ESP_LOGI(kTag, "BLE OFF/OBD OFF; physical runtime acceptance pending owner review");

    esp_chip_info_t chip{};
    esp_chip_info(&chip);
    ESP_LOGI(kTag, "Chip model=%d (%s) revision=v%u.%u cores=%u",
             static_cast<int>(chip.model), chip.model == CHIP_ESP32P4 ? "ESP32-P4" : "UNEXPECTED",
             static_cast<unsigned>(chip.revision / 100), static_cast<unsigned>(chip.revision % 100),
             static_cast<unsigned>(chip.cores));
    bool checks_ok = chip.model == CHIP_ESP32P4 && chip.revision >= CONFIG_ESP_REV_MIN_FULL &&
                     chip.revision <= CONFIG_ESP_REV_MAX_FULL;
    if (!checks_ok) {
        ESP_LOGE(kTag, "Chip model/revision outside diagnostic target limits");
    }

    std::uint32_t cpu_hz = 0;
    const esp_err_t cpu_result = esp_clk_tree_src_get_freq_hz(
        SOC_MOD_CLK_CPU, ESP_CLK_TREE_SRC_FREQ_PRECISION_CACHED, &cpu_hz);
    if (cpu_result == ESP_OK) {
        ESP_LOGI(kTag, "CPU frequency=%" PRIu32 " Hz", cpu_hz);
        if (cpu_hz != 400000000U) {
            ESP_LOGE(kTag, "CPU frequency differs from expected 400 MHz");
            checks_ok = false;
        }
    } else {
        ESP_LOGE(kTag, "CPU frequency query FAILED: %s", esp_err_to_name(cpu_result));
        checks_ok = false;
    }

    std::uint32_t flash_bytes = 0;
    const esp_err_t flash_result = esp_flash_get_size(nullptr, &flash_bytes);
    if (flash_result == ESP_OK) {
        ESP_LOGI(kTag, "Detected flash=%" PRIu32 " bytes", flash_bytes);
        if (flash_bytes != 16U * 1024U * 1024U) {
            ESP_LOGE(kTag, "Detected flash differs from expected 16 MiB");
            checks_ok = false;
        }
    } else {
        ESP_LOGE(kTag, "Flash capacity query FAILED: %s", esp_err_to_name(flash_result));
        checks_ok = false;
    }

    const bool psram_ready = esp_psram_is_initialized();
    if (psram_ready) {
        const std::size_t psram_bytes = esp_psram_get_size();
        ESP_LOGI(kTag, "PSRAM initialized=yes detected=%zu bytes (capacity measured at runtime)", psram_bytes);
        if (psram_bytes == 0 || !verify_psram()) {
            ESP_LOGE(kTag, "PSRAM capacity/read-write check FAILED");
            checks_ok = false;
        }
    } else {
        ESP_LOGE(kTag, "PSRAM initialization FAILED; capacity unavailable; allocation test SKIPPED");
        checks_ok = false;
    }
    report_heap();

    std::uint32_t heartbeat = 0;
    for (;;) {
        ESP_LOGI(kTag, "Heartbeat=%" PRIu32 " bounded_checks=%s", ++heartbeat,
                 checks_ok ? "OK" : "FAILED");
        report_heap();
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}
