#include "display_board.hpp"

#include <algorithm>
#include <cinttypes>
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lvgl.h"
#include "sdkconfig.h"

static_assert(__cplusplus == 201703L, "P2.3 requires C++17");
static_assert(LVGL_VERSION_MAJOR == 9 && LVGL_VERSION_MINOR == 4 && LVGL_VERSION_PATCH == 0,
              "P2.3 requires the accepted LVGL 9.4.0");
static_assert(CONFIG_ESP_REV_MIN_FULL == 301 && CONFIG_ESP_REV_MAX_FULL == 399,
              "Preserve accepted silicon revision limits");

namespace brvd::display {
namespace {
constexpr char kTag[] = "brvd_p23";
constexpr const char* kTargetNames[] = {"TL", "TR", "BL", "BR", "CENTER"};
constexpr int kTargetCenters[5][2] = {{60, 70}, {740, 70}, {60, 410}, {740, 410}, {400, 240}};

struct Diagnostic {
    Board board;
    lv_obj_t* coordinates{};
    lv_obj_t* statistics{};
    lv_obj_t* counter_label{};
    Touch last_touch{};
    std::uint32_t presses{}, releases{}, clicks{}, target_mask{};
    std::uint32_t last_touch_log_ms{};
};

std::uint32_t ticks() { return static_cast<std::uint32_t>(esp_timer_get_time() / 1000); }

lv_obj_t* label(lv_obj_t* parent, const char* text, int x, int y) {
    auto* result = lv_label_create(parent);
    ESP_ERROR_CHECK(result ? ESP_OK : ESP_ERR_NO_MEM);
    lv_label_set_text(result, text);
    lv_obj_set_pos(result, x, y);
    return result;
}

void flush(lv_display_t* display, const lv_area_t*, std::uint8_t* pixels) {
    auto* state = static_cast<Diagnostic*>(lv_display_get_user_data(display));
    ESP_ERROR_CHECK(state->board.present(pixels));
    lv_display_flush_ready(display);
}

void read_input(lv_indev_t* input, lv_indev_data_t* data) {
    auto* state = static_cast<Diagnostic*>(lv_indev_get_user_data(input));
    Touch sample;
    ESP_ERROR_CHECK(state->board.read_touch(sample));
    data->state = sample.pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    if (sample.pressed) {
        data->point.x = sample.x;
        data->point.y = sample.y;
    } else {
        data->point.x = state->last_touch.x;
        data->point.y = state->last_touch.y;
        sample.x = state->last_touch.x;
        sample.y = state->last_touch.y;
    }
    const bool changed = sample.pressed != state->last_touch.pressed;
    if (changed) {
        if (sample.pressed) ++state->presses;
        else ++state->releases;
    }
    const std::uint32_t now = ticks();
    if (changed || (sample.pressed && now - state->last_touch_log_ms >= 100)) {
        ESP_LOGI(kTag, "Touch %s raw=%u,%u logical=%u,%u presses=%" PRIu32 " releases=%" PRIu32,
                 sample.pressed ? "PRESS" : "RELEASE", sample.raw_x, sample.raw_y, sample.x, sample.y,
                 state->presses, state->releases);
        lv_label_set_text_fmt(state->coordinates, "%s raw %u,%u -> %u,%u",
                              sample.pressed ? "PRESS" : "RELEASE", sample.raw_x, sample.raw_y, sample.x, sample.y);
        state->last_touch_log_ms = now;
    }
    state->last_touch = sample;
}

void target_clicked(lv_event_t* event) {
    auto* state = static_cast<Diagnostic*>(lv_event_get_user_data(event));
    auto* button = lv_event_get_target_obj(event);
    const auto index = static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(lv_obj_get_user_data(button)));
    state->target_mask |= 1U << index;
    lv_obj_set_style_bg_color(button, lv_color_hex(0x208040), LV_PART_MAIN);
    auto* text = lv_obj_get_child(button, 0);
    lv_label_set_text_fmt(text, "%s OK", kTargetNames[index]);
    lv_obj_center(text);
    ESP_LOGI(kTag, "Target %s acknowledged on click/release; mask=0x%02" PRIx32,
             kTargetNames[index], state->target_mask);
}

void counter_clicked(lv_event_t* event) {
    auto* state = static_cast<Diagnostic*>(lv_event_get_user_data(event));
    lv_label_set_text_fmt(state->counter_label, "Counter: %" PRIu32, ++state->clicks);
    lv_obj_center(state->counter_label);
    ESP_LOGI(kTag, "LVGL counter=%" PRIu32, state->clicks);
}

void update_statistics(lv_timer_t* timer) {
    auto* state = static_cast<Diagnostic*>(lv_timer_get_user_data(timer));
    const std::size_t internal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    const std::size_t external = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    lv_label_set_text_fmt(state->statistics,
                          "Up %" PRIu32 "s | heap I %zu / E %zu\nTargets %02" PRIx32
                          " | press %" PRIu32 " release %" PRIu32,
                          ticks() / 1000, internal, external, state->target_mask, state->presses, state->releases);
    ESP_LOGI(kTag, "Heartbeat uptime=%" PRIu32 "s frames=%" PRIu32
             " heap_internal=%zu heap_external=%zu target_mask=0x%02" PRIx32
             " presses=%" PRIu32 " releases=%" PRIu32 " counter=%" PRIu32,
             ticks() / 1000, state->board.frames(), internal, external,
             state->target_mask, state->presses, state->releases, state->clicks);
}

void build_screen(Diagnostic& state) {
    auto* screen = lv_screen_active();
    lv_obj_remove_style_all(screen);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x101010), 0);
    lv_obj_set_style_text_color(screen, lv_color_white(), 0);
    lv_obj_set_style_border_width(screen, 1, 0);
    lv_obj_set_style_border_color(screen, lv_color_white(), 0);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    label(screen, "BRVD P2.3 RC1 | 0.1.0 | LVGL 9.4.0", 200, 15);
    label(screen, "800 x 480 RGB565 | TOP", 270, 40);
    label(screen, "Tap TL / TR / BL / BR / CENTER, then counter", 190, 110);
    state.coordinates = label(screen, "Touch: RELEASE", 210, 140);
    for (unsigned i = 0; i < 5; ++i) {
        auto* button = lv_button_create(screen);
        ESP_ERROR_CHECK(button ? ESP_OK : ESP_ERR_NO_MEM);
        lv_obj_set_size(button, 100, 64);
        lv_obj_set_pos(button, kTargetCenters[i][0] - 50, kTargetCenters[i][1] - 32);
        lv_obj_set_style_radius(button, 0, 0);
        lv_obj_set_style_shadow_width(button, 0, 0);
        lv_obj_set_style_anim_duration(button, 0, 0);
        lv_obj_set_style_bg_color(button, lv_color_hex(0x304060), 0);
        lv_obj_set_user_data(button, reinterpret_cast<void*>(static_cast<std::uintptr_t>(i)));
        lv_obj_add_event_cb(button, target_clicked, LV_EVENT_CLICKED, &state);
        auto* text = label(button, kTargetNames[i], 0, 0);
        lv_obj_center(text);
    }
    auto* counter = lv_button_create(screen);
    ESP_ERROR_CHECK(counter ? ESP_OK : ESP_ERR_NO_MEM);
    lv_obj_set_size(counter, 180, 50);
    lv_obj_set_pos(counter, 310, 330);
    lv_obj_set_style_radius(counter, 0, 0);
    lv_obj_set_style_shadow_width(counter, 0, 0);
    lv_obj_set_style_anim_duration(counter, 0, 0);
    lv_obj_add_event_cb(counter, counter_clicked, LV_EVENT_CLICKED, &state);
    state.counter_label = label(counter, "Counter: 0", 0, 0);
    lv_obj_center(state.counter_label);
    state.statistics = label(screen, "Starting runtime statistics", 190, 425);
    ESP_ERROR_CHECK(lv_timer_create(update_statistics, 1000, &state) ? ESP_OK : ESP_ERR_NO_MEM);
}
}

void run_diagnostic() {
    ESP_LOGI(kTag, "BRVD P2.3 RC1 DISPLAY_TOUCH_DIAGNOSTIC firmware=%s IDF=%s",
             esp_app_get_description()->version, esp_app_get_description()->idf_ver);
    ESP_LOGI(kTag, "LCD/touch only; C6/BLE/WiFi/OBD OFF; physical acceptance pending");
    Diagnostic state;
    ESP_ERROR_CHECK(state.board.initialize());
    auto* pixels = static_cast<std::uint16_t*>(heap_caps_aligned_alloc(64, kFrameBytes,
                                                                      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    ESP_ERROR_CHECK(pixels ? ESP_OK : ESP_ERR_NO_MEM);
    constexpr std::uint16_t colors[] = {0x0000, 0xFFFF, 0xF800, 0x07E0, 0x001F};
    constexpr const char* names[] = {"BLACK", "WHITE", "RED", "GREEN", "BLUE"};
    for (unsigned i = 0; i < 5; ++i) {
        std::fill_n(pixels, kWidth * kHeight, colors[i]);
        ESP_ERROR_CHECK(state.board.present(pixels));
        if (i == 0) {
            ESP_ERROR_CHECK(state.board.backlight(50));
            ESP_LOGI(kTag, "Backlight GPIO23 enabled at 50%% after panel/framebuffer ready");
        }
        ESP_LOGI(kTag, "LCD pattern %s (3 seconds)", names[i]);
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
    Touch initial;
    ESP_ERROR_CHECK(state.board.read_touch(initial));
    lv_init();
    lv_tick_set_cb(ticks);
    auto* display = lv_display_create(kWidth, kHeight);
    ESP_ERROR_CHECK(display ? ESP_OK : ESP_ERR_NO_MEM);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, pixels, nullptr, kFrameBytes, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_user_data(display, &state);
    lv_display_set_flush_cb(display, flush);
    build_screen(state);
    auto* input = lv_indev_create();
    ESP_ERROR_CHECK(input ? ESP_OK : ESP_ERR_NO_MEM);
    lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(input, display);
    lv_indev_set_user_data(input, &state);
    lv_indev_set_read_cb(input, read_input);
    ESP_LOGI(kTag, "LVGL 9.4.0 ready: logical 800x480; software rotation; GT911=0x%02x",
             state.board.touch_address());
    for (;;) {
        const std::uint32_t delay = std::clamp<std::uint32_t>(lv_timer_handler(), 5, 20);
        vTaskDelay(pdMS_TO_TICKS(delay));
    }
}
}
