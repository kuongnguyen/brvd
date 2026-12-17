#include "ble_manager.hpp"
#include "bluetooth_view.hpp"
#include "brvd/esp_clock.hpp"
#include "display_board.hpp"
#include "live_poller.hpp"
#include "scenario_frames.hpp"
#include "view.hpp"

#include <algorithm>
#include <cinttypes>
#include <new>
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "sdkconfig.h"

static_assert(__cplusplus == 201703L, "Drive Focus firmware requires C++17");
static_assert(LVGL_VERSION_MAJOR == 9 && LVGL_VERSION_MINOR == 4 && LVGL_VERSION_PATCH == 0,
              "Preserve accepted LVGL 9.4.0");
static_assert(CONFIG_ESP_REV_MIN_FULL == 301 && CONFIG_ESP_REV_MAX_FULL == 399,
              "Preserve accepted P4 revision range");

namespace {
constexpr char kTag[] = "brvd_p24";
constexpr std::uint32_t kInternal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
constexpr std::uint32_t kExternal = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;

struct Firmware {
    brvd::display::Board board;
    brvd::EspClock clock;
    brvd::bluetooth::SimulatedTransport simulated_link;
    brvd::bluetooth::BluetoothView bluetooth{
        brvd_ble_discovery(), brvd_ble_gatt_transport(), simulated_link, &brvd_ble_peer_store()};
    brvd::bluetooth::LivePoller poller{clock, brvd_ble_obd_transport()};
    brvd::ui::Frames frames;
    brvd::ScenarioResult result;
    brvd::ui::View* view{};
    lv_obj_t* drive_screen{};
    lv_display_t* display{};
    void* pixels{};
    std::size_t scenario{}, index{};
    std::uint32_t last_step{}, last_live_render{}, last_live_log{}, last_heartbeat{};
    std::uint32_t updates{}, unchanged{}, presses{}, releases{};
    brvd::display::Touch last_touch{};
    std::int64_t pending_update{}, present_us{}, max_present_us{}, data_to_present_us{}, max_latency_us{};
    std::int64_t update_us{}, refresh_us{};
    std::uint32_t dirty_pixels{};
    bool backlight_ready{};
    bool live_mode{};
};

std::uint32_t ticks() { return static_cast<std::uint32_t>(esp_timer_get_time() / 1000); }

void flush(lv_display_t* display, const lv_area_t* area, std::uint8_t*) {
    auto* state = static_cast<Firmware*>(lv_display_get_user_data(display));
    state->dirty_pixels += static_cast<std::uint32_t>(lv_area_get_width(area) * lv_area_get_height(area));
    if (lv_display_flush_is_last(display)) {
        const auto start = esp_timer_get_time();
        // DIRECT mode renders only invalidated regions into the retained full buffer.
        // Present the complete retained image once per batch through the accepted
        // double-framebuffer/software-rotation path; no whole-screen invalidation.
        ESP_ERROR_CHECK(state->board.present(state->pixels));
        state->present_us = esp_timer_get_time() - start;
        state->max_present_us = std::max(state->max_present_us, state->present_us);
        if (state->pending_update) {
            state->data_to_present_us = esp_timer_get_time() - state->pending_update;
            state->max_latency_us = std::max(state->max_latency_us, state->data_to_present_us);
            state->pending_update = 0;
        }
        if (!state->backlight_ready) {
            ESP_ERROR_CHECK(state->board.backlight(50));
            state->backlight_ready = true;
            ESP_LOGI(kTag, "Backlight ready after first Drive Focus frame");
        }
    }
    lv_display_flush_ready(display);
}

void read_touch(lv_indev_t* input, lv_indev_data_t* data) {
    auto* state = static_cast<Firmware*>(lv_indev_get_user_data(input));
    brvd::display::Touch sample;
    ESP_ERROR_CHECK(state->board.read_touch(sample));
    data->state = sample.pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    data->point.x = sample.pressed ? sample.x : state->last_touch.x;
    data->point.y = sample.pressed ? sample.y : state->last_touch.y;
    if (sample.pressed != state->last_touch.pressed) {
        if (sample.pressed) ++state->presses;
        else ++state->releases;
        ESP_LOGI(kTag, "Touch %s logical=%" PRId32 ",%" PRId32 "",
                 sample.pressed ? "PRESS" : "RELEASE", static_cast<std::int32_t>(data->point.x),
                 static_cast<std::int32_t>(data->point.y));
    }
    sample.x = static_cast<std::uint16_t>(data->point.x);
    sample.y = static_cast<std::uint16_t>(data->point.y);
    state->last_touch = sample;
}

void select_scenario(Firmware& state, std::size_t selected) {
    ESP_ERROR_CHECK(brvd::ui::collect_scenario(selected, state.frames, state.result) ? ESP_OK : ESP_ERR_INVALID_STATE);
    state.scenario = selected;
    state.index = 0;
    ESP_LOGI(kTag, "Scenario %.*s verified signature=%" PRIu64 " frames=%zu checks=%u source=SIMULATED",
             static_cast<int>(brvd::kScenarioIds[selected].size()), brvd::kScenarioIds[selected].data(),
             state.result.signature, state.frames.count, state.result.checks);
}

void render_snapshot(Firmware& state, const brvd::Snapshot& snapshot, bool force_refresh) {
    const auto previous_frames = state.board.frames();
    state.dirty_pixels = 0;
    state.pending_update = esp_timer_get_time();
    state.view->update(snapshot);
    state.update_us = esp_timer_get_time() - state.pending_update;
    if (force_refresh || lv_screen_active() == state.drive_screen) {
        const auto refresh_start = esp_timer_get_time();
        lv_refr_now(state.display);
        state.refresh_us = esp_timer_get_time() - refresh_start;
    } else {
        state.pending_update = 0;
    }
    if (state.board.frames() == previous_frames) { ++state.unchanged; state.pending_update = 0; }
    ++state.updates;
}

void update_view(Firmware& state) {
    const auto& frame = state.frames.values[state.index];
    render_snapshot(state, frame.snapshot, true);
    const auto& readings = state.view->model().readings;
    ESP_LOGI(kTag, "SIM %.*s step=%zu fake_ms=%" PRIu64 " event=%s speed=%s/%s rpm=%s/%s coolant=%s/%s throttle=%s/%s voltage=%s/%s",
             static_cast<int>(brvd::kScenarioIds[state.scenario].size()), brvd::kScenarioIds[state.scenario].data(),
             state.index, frame.snapshot.timestamp, frame.event.data(), readings[0].text.data(), readings[0].state,
             readings[1].text.data(), readings[1].state, readings[2].text.data(), readings[2].state,
             readings[3].text.data(), readings[3].state, readings[4].text.data(), readings[4].state);
}

void update_live_view(Firmware& state, std::uint32_t now, bool log_now) {
    const auto snapshot = state.poller.snapshot();
    render_snapshot(state, snapshot, false);
    if (log_now || now - state.last_live_log >= 1000) {
        state.last_live_log = now;
        const auto& readings = state.view->model().readings;
        ESP_LOGI(kTag,
                 "LIVE conn=%s ecu=%s cpid=0x%02x ok=%" PRIu32 " err=%" PRIu32
                 " speed=%s/%s rpm=%s/%s coolant=%s/%s throttle=%s/%s voltage=%s/%s",
                 snapshot.connection == brvd::Connection::Connected ? "ON" : "OFF",
                 state.poller.ecu_online() ? "ON" : "OFF",
                 static_cast<unsigned>(state.poller.coolant_pid()),
                 state.poller.completed_polls(),
                 state.poller.error_polls(),
                 readings[0].text.data(), readings[0].state,
                 readings[1].text.data(), readings[1].state,
                 readings[2].text.data(), readings[2].state,
                 readings[3].text.data(), readings[3].state,
                 readings[4].text.data(), readings[4].state);
    }
}

void heartbeat(Firmware& state) {
    lv_mem_monitor_t memory{};
    lv_mem_monitor(&memory);
    ESP_LOGI(kTag, "Heartbeat uptime=%" PRIu32 "s mode=%s polls=%" PRIu32 "/%" PRIu32 " frames=%" PRIu32
             " updates=%" PRIu32 " unchanged=%" PRIu32 " heap_I=%zu heap_E=%zu min_I=%zu min_E=%zu lvgl_free=%zu objects=%u",
             ticks() / 1000, state.live_mode ? "LIVE" : "SIM",
             state.poller.completed_polls(), state.poller.error_polls(),
             state.board.frames(), state.updates, state.unchanged,
             heap_caps_get_free_size(kInternal), heap_caps_get_free_size(kExternal),
             heap_caps_get_minimum_free_size(kInternal), heap_caps_get_minimum_free_size(kExternal),
             memory.free_size, state.view->object_count());
    ESP_LOGI(kTag, "Timing_us update=%" PRId64 " refresh_including_present=%" PRId64
             " present=%" PRId64 " max_present=%" PRId64 " data_to_present=%" PRId64
             " max_latency=%" PRId64 " dirty_pixels=%" PRIu32 " touches=%" PRIu32 "/%" PRIu32,
             state.update_us, state.refresh_us, state.present_us, state.max_present_us,
             state.data_to_present_us, state.max_latency_us, state.dirty_pixels, state.presses, state.releases);
}
}

extern "C" void app_main() {
    ESP_LOGI(kTag, "BRVD P2.7A DRIVE_FOCUS_AUTO_RECONNECT firmware=%s IDF=%s",
             esp_app_get_description()->version, esp_app_get_description()->idf_ver);
    ESP_LOGI(kTag, "800x480 RGB565; NVS SAVED PEER AUTO-RECONNECT + LIVE OBD PID 0167");
    (void)brvd_ble_init_nvs();
    auto* state = new (std::nothrow) Firmware;
    ESP_ERROR_CHECK(state ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(state->board.initialize());
    state->pixels = heap_caps_aligned_calloc(64, 1, brvd::display::kFrameBytes, kExternal);
    ESP_ERROR_CHECK(state->pixels ? ESP_OK : ESP_ERR_NO_MEM);
    brvd::display::Touch initial;
    ESP_ERROR_CHECK(state->board.read_touch(initial));
    lv_init();
    lv_tick_set_cb(ticks);
    state->display = lv_display_create(brvd::display::kWidth, brvd::display::kHeight);
    ESP_ERROR_CHECK(state->display ? ESP_OK : ESP_ERR_NO_MEM);
    lv_display_set_color_format(state->display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(state->display, state->pixels, nullptr, brvd::display::kFrameBytes,
                           LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_user_data(state->display, state);
    lv_display_set_flush_cb(state->display, flush);
    state->drive_screen = lv_screen_active();
    state->view = new (std::nothrow) brvd::ui::View(state->drive_screen);
    ESP_ERROR_CHECK(state->view ? ESP_OK : ESP_ERR_NO_MEM);
    select_scenario(*state, 0);
    if (state->bluetooth.has_saved_peer()) {
        state->live_mode = true;
        render_snapshot(*state, state->poller.snapshot(), true);
        ESP_LOGI(kTag, "Saved BLE peer loaded from NVS; booting Drive Focus in LIVE standby");
    } else {
        update_view(*state);
    }
    ESP_ERROR_CHECK(state->view->bounds_ok() ? ESP_OK : ESP_ERR_INVALID_SIZE);
    state->bluetooth.mount(state->drive_screen);
    auto* input = lv_indev_create();
    ESP_ERROR_CHECK(input ? ESP_OK : ESP_ERR_NO_MEM);
    lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(input, state->display);
    lv_indev_set_user_data(input, state);
    lv_indev_set_read_cb(input, read_touch);
    state->last_step = state->last_live_render = state->last_live_log = state->last_heartbeat = ticks();
    ESP_LOGI(kTag, "DRIVE_FOCUS_READY LVGL=9.4.0 GT911=0x%02x; mode=%s",
             state->board.touch_address(), state->live_mode ? "LIVE_STANDBY" : "SIMULATED");
    if (!brvd_ble_start()) {
        ESP_LOGE(kTag, "BLE task creation failed; Drive Focus remains active");
    }

    for (;;) {
        const auto now = ticks();
        state->bluetooth.update(now);

        const bool sim_selected = state->bluetooth.simulated_mode();
        const bool link_ready = !sim_selected && brvd_ble_obd_transport().connected();
        const auto elm_info = link_ready ? brvd_ble_elm_info() : brvd::bluetooth::ElmInitInfo{};
        const bool poll_changed = state->poller.step(link_ready, elm_info);

        if (sim_selected && state->live_mode) {
            state->live_mode = false;
            update_view(*state);
            state->last_step = now;
        } else if (link_ready && !state->live_mode) {
            state->live_mode = true;
            update_live_view(*state, now, true);
            state->last_live_render = now;
        }

        if (state->live_mode) {
            if (poll_changed || now - state->last_live_render >= 200) {
                update_live_view(*state, now, poll_changed && !link_ready);
                state->last_live_render = now;
            }
        } else if (now - state->last_step >= 500) {
            if (state->index + 1 < state->frames.count) ++state->index;
            else select_scenario(*state, (state->scenario + 1) % brvd::kScenarioIds.size());
            update_view(*state);
            state->last_step = now;
        }

        if (now - state->last_heartbeat >= 5000) { heartbeat(*state); state->last_heartbeat = now; }
        const auto delay = std::clamp<std::uint32_t>(lv_timer_handler(), 5, 20);
        vTaskDelay(pdMS_TO_TICKS(delay));
    }
}
