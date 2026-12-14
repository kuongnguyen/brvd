#include "display_board.hpp"
#include "display_coordinates.hpp"
#include "driver/ledc.h"
#include "esp_check.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_st7701.h"
#include "esp_psram.h"
#include "lvgl.h"
#include "src/draw/sw/lv_draw_sw_utils.h"

extern "C" const st7701_lcd_init_cmd_t* brvd_panel_commands(std::size_t* count);

namespace brvd::display {
namespace {
constexpr char kTag[] = "brvd_display";
}

bool IRAM_ATTR Board::frame_complete(esp_lcd_panel_handle_t,
                                     esp_lcd_dpi_panel_event_data_t*, void* context) {
    auto* board = static_cast<Board*>(context);
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(board->caller_, &woken);
    return woken == pdTRUE;
}

esp_err_t Board::backlight(unsigned percent) noexcept {
    ESP_RETURN_ON_FALSE(percent <= 100, ESP_ERR_INVALID_ARG, kTag, "Backlight percent out of range");
    ESP_RETURN_ON_ERROR(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 1023U * percent / 100U),
                        kTag, "Backlight duty failed");
    return ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

esp_err_t Board::initialize() noexcept {
    ESP_RETURN_ON_FALSE(esp_psram_is_initialized(), ESP_ERR_INVALID_STATE, kTag, "PSRAM unavailable");
    caller_ = xTaskGetCurrentTaskHandle();
    // Vendor wiring: GPIO23, active-high 5 kHz/10-bit LEDC, initially dark.
    ledc_timer_config_t timer{};
    timer.speed_mode = LEDC_LOW_SPEED_MODE;
    timer.duty_resolution = LEDC_TIMER_10_BIT;
    timer.timer_num = LEDC_TIMER_1;
    timer.freq_hz = 5000;
    timer.clk_cfg = LEDC_AUTO_CLK;
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), kTag, "LEDC timer failed");
    ledc_channel_config_t channel{};
    channel.gpio_num = 23;
    channel.speed_mode = LEDC_LOW_SPEED_MODE;
    channel.channel = LEDC_CHANNEL_0;
    channel.timer_sel = LEDC_TIMER_1;
    channel.duty = 0;
    ESP_RETURN_ON_ERROR(ledc_channel_config(&channel), kTag, "LEDC channel failed");

    esp_ldo_channel_config_t power{};
    power.chan_id = 3;
    power.voltage_mv = 2500;
    ESP_RETURN_ON_ERROR(esp_ldo_acquire_channel(&power, &ldo_), kTag, "DPHY LDO failed");
    esp_lcd_dsi_bus_config_t bus{};
    bus.bus_id = 0;
    bus.num_data_lanes = 2;
    bus.lane_bit_rate_mbps = 500;
    ESP_RETURN_ON_ERROR(esp_lcd_new_dsi_bus(&bus, &dsi_), kTag, "DSI bus failed");
    esp_lcd_dbi_io_config_t dbi{};
    dbi.virtual_channel = 0;
    dbi.lcd_cmd_bits = 8;
    dbi.lcd_param_bits = 8;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_dbi(dsi_, &dbi, &panel_io_), kTag, "DBI IO failed");

    esp_lcd_dpi_panel_config_t dpi{};
    dpi.virtual_channel = 0;
    dpi.dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT;
    dpi.dpi_clock_freq_mhz = 34;
    dpi.in_color_format = LCD_COLOR_FMT_RGB565;
    dpi.out_color_format = LCD_COLOR_FMT_RGB565;
    dpi.num_fbs = 2;
    dpi.video_timing.h_size = kPanelWidth;
    dpi.video_timing.v_size = kPanelHeight;
    dpi.video_timing.hsync_back_porch = 42;
    dpi.video_timing.hsync_pulse_width = 12;
    dpi.video_timing.hsync_front_porch = 42;
    dpi.video_timing.vsync_back_porch = 8;
    dpi.video_timing.vsync_pulse_width = 2;
    dpi.video_timing.vsync_front_porch = 166;
    st7701_vendor_config_t vendor{};
    std::size_t command_count = 0;
    vendor.init_cmds = brvd_panel_commands(&command_count);
    vendor.init_cmds_size = static_cast<std::uint16_t>(command_count);
    vendor.mipi_config.dsi_bus = dsi_;
    vendor.mipi_config.dpi_config = &dpi;
    vendor.flags.use_mipi_interface = 1;
    esp_lcd_panel_dev_config_t device{};
    device.reset_gpio_num = GPIO_NUM_5;
    device.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
    device.bits_per_pixel = 16;
    device.vendor_config = &vendor;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7701(panel_io_, &device, &panel_), kTag, "ST7701 create failed");
    esp_lcd_dpi_panel_event_callbacks_t callbacks{};
    callbacks.on_frame_buf_complete = frame_complete;
    ESP_RETURN_ON_ERROR(esp_lcd_dpi_panel_register_event_callbacks(panel_, &callbacks, this),
                        kTag, "Framebuffer callback failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel_), kTag, "Panel reset failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel_), kTag, "Panel init failed");
    ESP_RETURN_ON_ERROR(esp_lcd_dpi_panel_get_frame_buffer(panel_, 2, &framebuffers_[0], &framebuffers_[1]),
                        kTag, "Framebuffer query failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(panel_, true), kTag, "Display enable failed");
    ESP_LOGI(kTag, "Panel initialized: ST7701 480x800 RGB565, 2x500 Mbps, VC0, 34 MHz; 2 PSRAM framebuffers");
    return ESP_OK;
}

esp_err_t Board::present(const void* landscape_rgb565) noexcept {
    ESP_RETURN_ON_FALSE(landscape_rgb565 && panel_, ESP_ERR_INVALID_STATE, kTag, "Display unavailable");
    // LVGL's 270-degree source rotation maps (x,y) to native (479-y,x).
    lv_draw_sw_rotate(landscape_rgb565, framebuffers_[next_frame_], kWidth, kHeight,
                      kWidth * 2, kPanelWidth * 2, LV_DISPLAY_ROTATION_270, LV_COLOR_FORMAT_RGB565);
    ESP_RETURN_ON_ERROR(esp_lcd_panel_draw_bitmap(panel_, 0, 0, kPanelWidth, kPanelHeight,
                                                 framebuffers_[next_frame_]), kTag, "Frame submit failed");
    (void)ulTaskNotifyTake(pdTRUE, 0);
    // IDF writes back the driver-owned framebuffer cache before publishing it.
    // Wait two completions: the first may race publication of the new index;
    // the second guarantees the previous scanout buffer can be written again.
    for (int frame = 0; frame < 2; ++frame) {
        ESP_RETURN_ON_FALSE(ulTaskNotifyTake(pdFALSE, pdMS_TO_TICKS(1000)) != 0,
                            ESP_ERR_TIMEOUT, kTag, "Framebuffer completion timed out");
    }
    next_frame_ ^= 1U;
    ++frames_;
    return ESP_OK;
}

esp_err_t Board::read_touch(Touch& sample) noexcept {
    if (!touch_) {
        i2c_master_bus_config_t bus{};
        bus.i2c_port = I2C_NUM_1;
        bus.sda_io_num = GPIO_NUM_7;
        bus.scl_io_num = GPIO_NUM_8;
        bus.clk_source = I2C_CLK_SRC_DEFAULT;
        bus.glitch_ignore_cnt = 7;
        bus.flags.enable_internal_pullup = true;
        ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus, &i2c_), kTag, "I2C1 init failed");
        // Only the two documented GT911 addresses; reset/interrupt pins stay NC.
        esp_err_t probe = i2c_master_probe(i2c_, 0x5D, 100);
        if (probe == ESP_OK) touch_address_ = 0x5D;
        else {
            ESP_RETURN_ON_FALSE(probe == ESP_ERR_NOT_FOUND, probe, kTag, "GT911 probe failed");
            ESP_RETURN_ON_ERROR(i2c_master_probe(i2c_, 0x14, 100), kTag, "Neither GT911 address responded");
            touch_address_ = 0x14;
        }
        // Same GT911 IO settings, zero-initialized for the IDF 6/C++17 struct.
        esp_lcd_panel_io_i2c_config_t io{};
        io.dev_addr = touch_address_;
        io.scl_speed_hz = 100000;
        io.control_phase_bytes = 1;
        io.lcd_cmd_bits = 16;
        io.flags.disable_control_phase = true;
        ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(i2c_, &io, &touch_io_), kTag, "Touch IO failed");
        touch_driver_.dev_addr = touch_address_;
        esp_lcd_touch_config_t config{};
        config.x_max = kPanelWidth;
        config.y_max = kPanelHeight;
        config.rst_gpio_num = GPIO_NUM_NC;
        config.int_gpio_num = GPIO_NUM_NC;
        config.driver_data = &touch_driver_;
        ESP_RETURN_ON_ERROR(esp_lcd_touch_new_i2c_gt911(touch_io_, &config, &touch_), kTag, "GT911 init failed");
        ESP_LOGI(kTag, "GT911 address=0x%02x I2C1 SDA7 SCL8 100kHz; GPIO21/22 undriven", touch_address_);
    }
    sample = {};
    ESP_RETURN_ON_ERROR(esp_lcd_touch_read_data(touch_), kTag, "Touch read failed");
    esp_lcd_touch_point_data_t point{};
    std::uint8_t count = 0;
    ESP_RETURN_ON_ERROR(esp_lcd_touch_get_data(touch_, &point, &count, 1), kTag, "Touch coordinates failed");
    if (count) {
        sample.raw_x = point.x;
        sample.raw_y = point.y;
        ESP_RETURN_ON_FALSE(landscape_touch(point.x, point.y, sample.x, sample.y),
                            ESP_ERR_INVALID_RESPONSE, kTag, "Raw touch outside 480x800: %u,%u", point.x, point.y);
        sample.pressed = true;
    }
    return ESP_OK;
}
}
