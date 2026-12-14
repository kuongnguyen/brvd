#pragma once

#include <cstddef>
#include <cstdint>
#include "driver/i2c_master.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_touch_gt911.h"
#include "esp_ldo_regulator.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace brvd::display {
constexpr int kWidth = 800;
constexpr int kHeight = 480;
constexpr int kPanelWidth = 480;
constexpr int kPanelHeight = 800;
constexpr std::size_t kFrameBytes = kWidth * kHeight * sizeof(std::uint16_t);

struct Touch {
    bool pressed{};
    std::uint16_t raw_x{}, raw_y{}, x{}, y{};
};

// One board instance, used by the diagnostic/LVGL caller task only.
class Board {
public:
    esp_err_t initialize() noexcept;
    esp_err_t present(const void* landscape_rgb565) noexcept;
    esp_err_t read_touch(Touch& touch) noexcept;
    esp_err_t backlight(unsigned percent) noexcept;
    std::uint8_t touch_address() const noexcept { return touch_address_; }
    std::uint32_t frames() const noexcept { return frames_; }

private:
    static bool frame_complete(esp_lcd_panel_handle_t, esp_lcd_dpi_panel_event_data_t*, void*);
    TaskHandle_t caller_{};
    esp_ldo_channel_handle_t ldo_{};
    esp_lcd_dsi_bus_handle_t dsi_{};
    esp_lcd_panel_io_handle_t panel_io_{};
    esp_lcd_panel_handle_t panel_{};
    i2c_master_bus_handle_t i2c_{};
    esp_lcd_panel_io_handle_t touch_io_{};
    esp_lcd_touch_handle_t touch_{};
    esp_lcd_touch_io_gt911_config_t touch_driver_{};
    void* framebuffers_[2]{};
    unsigned next_frame_{1};
    std::uint8_t touch_address_{};
    std::uint32_t frames_{};
};

void run_diagnostic();
}
