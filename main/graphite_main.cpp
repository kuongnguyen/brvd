// UX5.6 firmware entry: Graphite Automotive UI on the accepted P4 display/touch, BLE and LivePoller stack.
// Hardware profile: BRVD_GRAPHITE_FIRMWARE (Drive Focus firmware stays available as its own profile).
#include "ble_manager.hpp"
#include "bluetooth_graphite_view.hpp"
#include "brvd/esp_clock.hpp"
#include "display_board.hpp"
#include "live_poller.hpp"
#include "sync_client.hpp"
#include "vgate_logger.hpp"
#include "wifi_graphite_view.hpp"
#include "wifi_manager.hpp"
#include "../ui/drive_focus/scenario_frames.hpp"   // simulator scenario recorder (header only)
#include "../desktop/graphite_scene.hpp"          // synthetic fixtures (SAMPLE VIN) for SIMULATED mode only
#include "view.hpp"

#include <algorithm>
#include <array>
#include <cinttypes>
#include <cmath>
#include <cstring>
#include <new>
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "sdkconfig.h"

static_assert(__cplusplus == 201703L, "Graphite firmware requires C++17");
static_assert(LVGL_VERSION_MAJOR == 9 && LVGL_VERSION_MINOR == 4 && LVGL_VERSION_PATCH == 0,
              "Preserve accepted LVGL 9.4.0");
static_assert(CONFIG_ESP_REV_MIN_FULL == 301 && CONFIG_ESP_REV_MAX_FULL == 399,
              "Preserve accepted P4 revision range");

namespace {
constexpr char kTag[] = "brvd_ux5";
constexpr std::uint32_t kInternal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
constexpr std::uint32_t kExternal = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;

struct Firmware {
    explicit Firmware(brvd::display::Board& b) : board(b) {}
    brvd::display::Board& board;               // must live in internal RAM (CONFIG_LCD_DSI_ISR_CACHE_SAFE)
    brvd::EspClock clock;
    brvd::bluetooth::SimulatedTransport simulated_link;
    brvd::bluetooth::GraphiteBluetoothView bluetooth{
        brvd_ble_discovery(), brvd_ble_gatt_transport(), simulated_link,
        &brvd_ble_peer_store(), brvd_ble_phone_time_control()};
    brvd::wifi::GraphiteWifiView wifi{
        brvd_wifi_discovery(), brvd_wifi_station_transport(), &brvd_wifi_credential_store()};
    brvd::bluetooth::LivePoller poller{clock, brvd_ble_obd_transport()};
    brvd::TripAccumulator trip;
    brvd::gfx::Model model;
    brvd::ui::Frames* frames{};                // 115.7 KB simulated frames placed in PSRAM to preserve internal DMA SRAM
    brvd::ScenarioResult result;
    brvd::Snapshot* demo{};                    // 1.8 KB synthetic fixture placed in PSRAM (SIMULATED mode only)
    brvd::gfx::View* view{};
    lv_obj_t* main_screen{};
    lv_display_t* display{};
    void* pixels{};
    std::size_t scenario{}, index{};
    std::uint32_t boot_ms{}, last_step{}, last_live_render{}, last_live_log{}, last_heartbeat{}, last_wifi_sync{};
    std::uint32_t updates{}, unchanged{}, presses{}, releases{};
    brvd::display::Touch last_touch{};
    std::int64_t pending_update{}, present_us{}, max_present_us{}, data_to_present_us{}, max_latency_us{};
    std::int64_t update_us{}, refresh_us{};
    std::uint32_t dirty_pixels{};
    bool backlight_ready{};
    bool boot_valid_confirmed{};
    bool live_mode{};
    bool wifi_started{};
    bool alerts_dirty{};                       // alert settings changed; flushed to NVS after a quiet period
    std::uint32_t alerts_changed_at{};
    std::uint8_t brightness{brvd::gfx::View::kDefaultBrightness};
    bool brightness_dirty{};
    std::uint32_t brightness_changed_at{};
    std::uint8_t sleep_minutes{brvd::gfx::View::kDefaultSleepMinutes};
    bool sleep_dirty{};
    std::uint32_t sleep_changed_at{};
    std::uint32_t last_activity_ms{};
    bool screen_sleeping{};
    bool swallow_touch_until_release{};
    // Journeys (UX5.13): saved-trip history in PSRAM, persisted to /logs/journeys.csv.
    brvd::JourneyHistory* history{};
    bool journeys_ready{};                     // history loaded (or storage unavailable at boot is retried)
    std::uint32_t last_journey_try{}, last_pending_try{}, last_checkpoint{}, trip_id{}, offline_since{};
    bool offline_timing{};
    std::array<brvd::TripRecord, 8> pending{};  // records the storage refused (USB PC mode); retried every 5 s
    std::size_t pending_count{};
    // Storage log status auto-clear timer + cached last valid H1 health snapshot.
    bool storage_status_shown{};
    std::uint32_t storage_status_at{};
    char last_h1_line[brvd::gfx::kHealthLogLineMax]{};
    std::size_t last_h1_len{};
    bool has_last_h1{};
    std::uint32_t last_h1_saved_trip_id{};
    brvd::sync::VehicleSnapshot last_vehicle{};
    bool phone_sync_was_active{};
};

std::uint32_t ticks() { return static_cast<std::uint32_t>(esp_timer_get_time() / 1000); }

// Speed/RPM alert settings (contract section 10). One small blob; anything unreadable falls back to the defaults.
constexpr char kAlertNamespace[] = "brvd_ux5";
constexpr char kAlertKey[] = "alerts";
constexpr char kBrightnessKey[] = "bright";
constexpr char kSleepKey[] = "sleep";
constexpr std::uint32_t kAlertFlushMs = 2000;           // debounce stepper taps so flash is written once per edit session

std::uint8_t load_sleep_minutes() {
    std::uint8_t value = brvd::gfx::View::kDefaultSleepMinutes;
    nvs_handle_t handle{};
    if (nvs_open(kAlertNamespace, NVS_READONLY, &handle) != ESP_OK) return value;
    std::uint8_t stored{};
    if (nvs_get_u8(handle, kSleepKey, &stored) == ESP_OK) value = brvd::gfx::View::sanitize_sleep_minutes(stored);
    nvs_close(handle);
    return value;
}
void save_sleep_minutes(std::uint8_t minutes) {
    nvs_handle_t handle{};
    esp_err_t err = nvs_open(kAlertNamespace, NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        err = nvs_set_u8(handle, kSleepKey, minutes);
        if (err == ESP_OK) err = nvs_commit(handle);
        nvs_close(handle);
    }
    if (err == ESP_OK) ESP_LOGI(kTag, "Screen sleep saved minutes=%u", static_cast<unsigned>(minutes));
    else ESP_LOGW(kTag, "Screen sleep save failed err=0x%x", static_cast<unsigned>(err));
}

void wake_screen(Firmware& state, std::uint32_t now, const char* reason) {
    state.last_activity_ms = now;
    if (!state.screen_sleeping) return;
    state.screen_sleeping = false;
    lv_refr_now(state.display);
    (void)state.board.backlight(state.brightness);
    ESP_LOGI(kTag, "Screen wake (%s) -> backlight=%u%%", reason, static_cast<unsigned>(state.brightness));
}

std::uint8_t load_brightness() {
    std::uint8_t value = brvd::gfx::View::kDefaultBrightness;
    nvs_handle_t handle{};
    if (nvs_open(kAlertNamespace, NVS_READONLY, &handle) != ESP_OK) return value;
    std::uint8_t stored{};
    if (nvs_get_u8(handle, kBrightnessKey, &stored) == ESP_OK) {
        const int clamped = std::clamp<int>(stored, brvd::gfx::View::kMinBrightness, brvd::gfx::View::kMaxBrightness);
        value = static_cast<std::uint8_t>((clamped / brvd::gfx::View::kBrightnessStep) * brvd::gfx::View::kBrightnessStep);
        if (value < brvd::gfx::View::kMinBrightness) value = brvd::gfx::View::kMinBrightness;
    }
    nvs_close(handle);
    return value;
}
void save_brightness(std::uint8_t percent) {
    nvs_handle_t handle{};
    esp_err_t err = nvs_open(kAlertNamespace, NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        err = nvs_set_u8(handle, kBrightnessKey, percent);
        if (err == ESP_OK) err = nvs_commit(handle);
        nvs_close(handle);
    }
    if (err == ESP_OK) ESP_LOGI(kTag, "Brightness saved percent=%u", static_cast<unsigned>(percent));
    else ESP_LOGW(kTag, "Brightness save failed err=0x%x", static_cast<unsigned>(err));
}

brvd::gfx::AlertConfig load_alerts() {
    brvd::gfx::AlertConfig config;
    nvs_handle_t handle{};
    if (nvs_open(kAlertNamespace, NVS_READONLY, &handle) != ESP_OK) return config;
    std::size_t size = sizeof config;
    brvd::gfx::AlertConfig stored;
    if (nvs_get_blob(handle, kAlertKey, &stored, &size) == ESP_OK && size == sizeof stored) config = brvd::gfx::sanitize(stored);
    nvs_close(handle);
    return config;
}
void save_alerts(const brvd::gfx::AlertConfig& config) {
    nvs_handle_t handle{};
    esp_err_t err = nvs_open(kAlertNamespace, NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        err = nvs_set_blob(handle, kAlertKey, &config, sizeof config);
        if (err == ESP_OK) err = nvs_commit(handle);
        nvs_close(handle);
    }
    if (err == ESP_OK) ESP_LOGI(kTag, "Alert settings saved enabled=%d limit=%u amber=%u red=%u cold=%d", config.enabled,
                                static_cast<unsigned>(config.speed_limit_kmh), static_cast<unsigned>(config.rpm_caution),
                                static_cast<unsigned>(config.rpm_alarm), config.cold_rule);
    else ESP_LOGW(kTag, "Alert settings save failed err=0x%x", static_cast<unsigned>(err));
}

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
            ESP_ERROR_CHECK(state->board.backlight(state->brightness));
            state->backlight_ready = true;
            ESP_LOGI(kTag, "Backlight ready (%u%%) after first Graphite frame",
                     static_cast<unsigned>(state->brightness));
            if (!state->boot_valid_confirmed) {
                state->boot_valid_confirmed = true;
                brvd::sync::confirm_boot_valid();
            }
        }
    }
    lv_display_flush_ready(display);
}

void read_touch(lv_indev_t* input, lv_indev_data_t* data) {
    auto* state = static_cast<Firmware*>(lv_indev_get_user_data(input));
    brvd::display::Touch sample;
    ESP_ERROR_CHECK(state->board.read_touch(sample));
    if (sample.pressed) {
        const auto now = ticks();
        if (state->screen_sleeping) {
            // Wake on touch and swallow this tap until release so no underlying button is triggered blindly.
            state->swallow_touch_until_release = true;
            wake_screen(*state, now, "touch");
        } else {
            state->last_activity_ms = now;
        }
    }
    if (state->swallow_touch_until_release) {
        data->state = LV_INDEV_STATE_RELEASED;
        data->point.x = state->last_touch.x;
        data->point.y = state->last_touch.y;
        if (!sample.pressed) state->swallow_touch_until_release = false;
        state->last_touch.pressed = false;
        return;
    }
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
    ESP_ERROR_CHECK(brvd::ui::collect_scenario(selected, *state.frames, state.result) ? ESP_OK : ESP_ERR_INVALID_STATE);
    state.scenario = selected;
    state.index = 0;
    state.trip.reset();                       // simulated clock restarts with each scenario
    ESP_LOGI(kTag, "Scenario %.*s verified signature=%" PRIu64 " frames=%zu checks=%u source=SIMULATED",
             static_cast<int>(brvd::kScenarioIds[selected].size()), brvd::kScenarioIds[selected].data(),
             state.result.signature, state.frames->count, state.result.checks);
}

void sync_header_status(Firmware& state) {
    brvd::gfx::HeaderStatus hs{};
    hs.source = state.model.source_badge;
    hs.source_tone = state.model.live
        ? (state.model.connected ? brvd::gfx::Tone::Accent : brvd::gfx::Tone::Muted)
        : brvd::gfx::Tone::Accent;

    const auto phone_ts = brvd_ble_phone_time_status();
    if (state.bluetooth.simulated_mode()) {
        hs.ble = brvd::gfx::LinkIndicator::Unavailable;
    } else if (phone_ts.active) {
        hs.ble = brvd::gfx::LinkIndicator::PhoneSync;
    } else {
        const auto ble_radio = brvd_ble_discovery().read(0).radio;
        const auto ble_link = state.bluetooth.device_manager().state();
        if (ble_radio == brvd::bluetooth::Radio::Starting || ble_radio == brvd::bluetooth::Radio::Unavailable) {
            hs.ble = brvd::gfx::LinkIndicator::Unavailable;
        } else if (ble_link == brvd::bluetooth::Link::Connected || brvd_ble_obd_transport().connected()) {
            hs.ble = brvd::gfx::LinkIndicator::Connected;
        } else if (ble_link == brvd::bluetooth::Link::Connecting || ble_link == brvd::bluetooth::Link::Pairing) {
            hs.ble = brvd::gfx::LinkIndicator::Connecting;
        } else {
            hs.ble = brvd::gfx::LinkIndicator::Off;
        }
    }

    if (!state.wifi_started) {
        hs.wifi = brvd::gfx::LinkIndicator::Unavailable;
    } else {
        const auto wifi_radio = state.wifi.manager().page(0).radio;
        const auto wifi_link = state.wifi.manager().state();
        if (wifi_radio == brvd::wifi::Radio::Starting || wifi_radio == brvd::wifi::Radio::Unavailable) {
            hs.wifi = brvd::gfx::LinkIndicator::Unavailable;
        } else if (!state.wifi.manager().enabled()) {
            hs.wifi = brvd::gfx::LinkIndicator::Off;
        } else if (wifi_link == brvd::wifi::Link::Connected) {
            hs.wifi = brvd::gfx::LinkIndicator::Connected;
        } else if (wifi_link == brvd::wifi::Link::Connecting || wifi_radio == brvd::wifi::Radio::Scanning) {
            hs.wifi = brvd::gfx::LinkIndicator::Connecting;
        } else {
            hs.wifi = brvd::gfx::LinkIndicator::Off;
        }
    }

    char wifi_time[32]{};
    state.wifi.settings_time_label(wifi_time, sizeof(wifi_time));
    if (phone_ts.time_synced && brvd::gfx::extract_hm(phone_ts.time_text, hs.time_hm)) {
        hs.time_valid = true;
    } else if (brvd::gfx::extract_hm(wifi_time, hs.time_hm)) {
        hs.time_valid = true;
    }

    state.view->set_header_status(hs);
    state.bluetooth.set_header_status(hs);
    state.wifi.set_header_status(hs);
}

void sync_wifi_settings(Firmware& state) {
    char wifi_label[32]{};
    char time_label[32]{};
    state.wifi.settings_wifi_label(wifi_label, sizeof(wifi_label));
    state.wifi.settings_time_label(time_label, sizeof(time_label));
    const auto phone_ts = brvd_ble_phone_time_status();
    if (phone_ts.time_synced && phone_ts.time_text[0]) {
        std::snprintf(time_label, sizeof(time_label), "%s", phone_ts.time_text);
    } else if (phone_ts.active) {
        std::snprintf(time_label, sizeof(time_label), "%s",
                      phone_ts.state == brvd::bluetooth::PhoneSync::Pairing ? "Pairing phone..." : "Phone sync...");
    }
    state.view->set_wifi_status(wifi_label, state.wifi.connected());
    state.view->set_time_text(time_label);
    const auto st = brvd::sync::status();
    if (st.label[0]) {
        const auto tone = (st.state == brvd::sync::State::Synced || st.state == brvd::sync::State::OtaDownloading ||
                           st.state == brvd::sync::State::OtaVerifying)
            ? brvd::gfx::Tone::Accent
            : (st.state == brvd::sync::State::OtaAvailable || st.state == brvd::sync::State::OtaFailed ||
               st.state == brvd::sync::State::Error)
                ? brvd::gfx::Tone::Warn
                : brvd::gfx::Tone::Muted;
        const bool show_update = st.ota_available && !st.ota_auto_push &&
                                 st.state == brvd::sync::State::OtaAvailable;
        state.view->set_ota_status(st.label, tone, show_update);
    }
    const auto scfg = brvd::sync::web_config();
    if (scfg.valid) {
        brvd::gfx::WebConfig gcfg{};
        gcfg.valid = scfg.valid;
        gcfg.base_odo_km = scfg.base_odo_km;
        gcfg.total_odo_km = scfg.total_odo_km;
        gcfg.fuel_factor_k = scfg.fuel_factor_k;
        gcfg.fuel_price_vnd = scfg.fuel_price_vnd;
        gcfg.has_inspection_due = scfg.has_inspection_due;
        std::memcpy(gcfg.inspection_due, scfg.inspection_due, sizeof(gcfg.inspection_due));
        gcfg.inspection_days = scfg.inspection_days;
        gcfg.has_insurance_due = scfg.has_insurance_due;
        std::memcpy(gcfg.insurance_due, scfg.insurance_due, sizeof(gcfg.insurance_due));
        gcfg.insurance_days = scfg.insurance_days;
        gcfg.has_maint = scfg.has_maint;
        gcfg.oil_rem_km = scfg.oil_rem_km;
        gcfg.oil_pct = scfg.oil_pct;
        gcfg.tire_rem_km = scfg.tire_rem_km;
        gcfg.tire_pct = scfg.tire_pct;
        gcfg.trip_name_count = scfg.trip_name_count;
        for (std::uint8_t i = 0; i < scfg.trip_name_count && i < 8; ++i) {
            gcfg.trip_names[i].id = scfg.trip_names[i].id;
            std::memcpy(gcfg.trip_names[i].name, scfg.trip_names[i].name, sizeof(gcfg.trip_names[i].name));
        }
        state.view->set_web_config(gcfg);
    }
    sync_header_status(state);
}

void render_snapshot(Firmware& state, const brvd::Snapshot& snapshot, bool force_refresh) {
    const auto previous_frames = state.board.frames();
    state.dirty_pixels = 0;
    state.pending_update = esp_timer_get_time();
    state.trip.update(snapshot);
    state.model = brvd::gfx::present(snapshot, state.trip.summary());
    state.view->update(state.model);
    sync_header_status(state);
    state.update_us = esp_timer_get_time() - state.pending_update;
    if (!state.screen_sleeping && (force_refresh || lv_screen_active() == state.main_screen)) {
        const auto refresh_start = esp_timer_get_time();
        lv_refr_now(state.display);
        state.refresh_us = esp_timer_get_time() - refresh_start;
    } else {
        state.pending_update = 0;
    }
    if (state.board.frames() == previous_frames) { ++state.unchanged; state.pending_update = 0; }
    ++state.updates;
}

// SIMULATED source only: the scenario frames carry the 5 core signals, so the remaining catalog channels, readiness
// and the synthetic SAMPLE VIN come from a fixed fixture to make every page reviewable. Never used for LIVE data.
void overlay_demo(const Firmware& state, brvd::Snapshot& snapshot) {
    for (std::size_t i = 0; i < brvd::kChannelCount; ++i)
        if (brvd::channel_info(static_cast<brvd::Ch>(i)).tier != brvd::Tier::Core)
            snapshot.channels[i] = state.demo->channels[i];
    snapshot.support = state.demo->support;
    snapshot.support_validity = state.demo->support_validity;
    snapshot.readiness_since_clear = state.demo->readiness_since_clear;
    snapshot.readiness_this_cycle = state.demo->readiness_this_cycle;
    snapshot.vin = state.demo->vin;
    snapshot.dtc = state.demo->dtc;
}

void update_view(Firmware& state) {
    const auto& frame = state.frames->values[state.index];
    auto snapshot = frame.snapshot;
    overlay_demo(state, snapshot);
    render_snapshot(state, snapshot, true);
    ESP_LOGI(kTag, "SIM %.*s step=%zu fake_ms=%" PRIu64 " event=%s speed=%s rpm=%s coolant=%s voltage=%s",
             static_cast<int>(brvd::kScenarioIds[state.scenario].size()), brvd::kScenarioIds[state.scenario].data(),
             state.index, frame.snapshot.timestamp, frame.event.data(), state.model.speed.text.data(),
             state.model.rpm.text.data(), state.model.coolant.text.data(), state.model.voltage.text.data());
}

bool has_valid_health(const brvd::gfx::Model& m) {
    return m.mil.current || m.dtc.current || m.ready_summary.current || m.ltft.current;
}

void cache_health_snapshot(Firmware& state, std::uint32_t now) {
    if (!state.live_mode || !state.poller.ecu_online() || !has_valid_health(state.model)) return;
    char buf[brvd::gfx::kHealthLogLineMax];
    const auto len = brvd::gfx::format_health_log(state.model, now / 1000, buf, sizeof buf);
    if (len > 0) {
        std::memcpy(state.last_h1_line, buf, len + 1);
        state.last_h1_len = len;
        state.has_last_h1 = true;
    }
}

bool save_health_snapshot(Firmware& state, std::uint32_t now, const char* reason) {
    cache_health_snapshot(state, now);
    const char* data = nullptr;
    std::size_t len = 0;
    char live_buf[brvd::gfx::kHealthLogLineMax];
    if (state.live_mode && state.poller.ecu_online() && has_valid_health(state.model)) {
        len = brvd::gfx::format_health_log(state.model, now / 1000, live_buf, sizeof live_buf);
        data = live_buf;
    } else if (state.has_last_h1 && state.last_h1_len > 0) {
        data = state.last_h1_line;
        len = state.last_h1_len;
    } else {
        return false;
    }
    const bool ok = len > 0 && brvd::log::health_log_append(
        brvd::gfx::kHealthLogHeader, data, static_cast<unsigned>(len));
    if (ok) {
        ESP_LOGI(kTag, "Health H1 saved (%s)", reason);
    }
    return ok;
}

void cache_vehicle_snapshot(Firmware& state, const brvd::Snapshot& s) {
    if (!state.live_mode || !state.poller.ecu_online()) return;
    auto& v = state.last_vehicle;
    auto put = [&](std::uint8_t bit, float& dst, const brvd::Signal& sig) {
        if (sig.validity == brvd::Validity::Valid && std::isfinite(sig.value)) {
            dst = static_cast<float>(sig.value);
            v.valid_mask |= bit;
        }
    };
    put(1u << 0, v.coolant_c, s.signals[static_cast<std::size_t>(brvd::SignalId::Coolant)]);
    put(1u << 1, v.voltage_v, s.signals[static_cast<std::size_t>(brvd::SignalId::ModuleVoltage)]);
    put(1u << 2, v.load_pct, s.channels[static_cast<std::size_t>(brvd::Ch::EngineLoad)]);
    put(1u << 3, v.iat_c, s.channels[static_cast<std::size_t>(brvd::Ch::Iat1)]);
    put(1u << 4, v.map_kpa, s.channels[static_cast<std::size_t>(brvd::Ch::Map)]);
    put(1u << 5, v.baro_kpa, s.channels[static_cast<std::size_t>(brvd::Ch::Baro)]);
    put(1u << 6, v.throttle_pct, s.signals[static_cast<std::size_t>(brvd::SignalId::Throttle)]);
    if (v.valid_mask != 0) brvd::sync::set_vehicle_snapshot(v);
}

void update_live_view(Firmware& state, std::uint32_t now, bool log_now) {
    const auto snapshot = state.poller.snapshot();
    render_snapshot(state, snapshot, false);
    cache_health_snapshot(state, now);
    cache_vehicle_snapshot(state, snapshot);
    if (log_now || now - state.last_live_log >= 1000) {
        state.last_live_log = now;
        const auto& m = state.model;
        // The VIN is never logged; only its read state is.
        ESP_LOGI(kTag,
                 "LIVE conn=%s ecu=%s cpid=0x%02x ok=%" PRIu32 " err=%" PRIu32 " xok=%" PRIu32 " xerr=%" PRIu32
                 " disc=%s xpids=%zu vin=%s speed=%s/%s rpm=%s/%s coolant=%s/%s load=%s/%s voltage=%s/%s",
                 snapshot.connection == brvd::Connection::Connected ? "ON" : "OFF",
                 state.poller.ecu_online() ? "ON" : "OFF",
                 static_cast<unsigned>(state.poller.coolant_pid()),
                 state.poller.completed_polls(), state.poller.error_polls(),
                 state.poller.extra_polls(), state.poller.extra_errors(),
                 state.poller.discovery_done() ? "DONE" : "RUN", state.poller.extended_pid_count(),
                 m.vin.current ? "READ" : "NOT_READ",
                 m.speed.text.data(), m.speed.state, m.rpm.text.data(), m.rpm.state,
                 m.coolant.text.data(), m.coolant.state, m.load.text.data(), m.load.state,
                 m.voltage.text.data(), m.voltage.state);
    }
}

// ---- Journeys (UX5.13) -------------------------------------------------------------------------------------------
// One trip = a LIVE session. It ends when the ECU has been offline for kTripGapMs, on the switch to SIMULATED, or
// never if the history could not be loaded yet (so nothing is saved under a wrong id). Only meaningful trips
// (>= 0.2 km or >= 60 s engine time) are kept. A checkpoint line is appended every kCheckpointMs so a power cut
// loses at most 5 minutes; the next boot replaces it by the final line of the same id.
constexpr std::uint32_t kTripGapMs = 180000, kCheckpointMs = 300000, kJourneyRetryMs = 5000;

bool journey_write(const brvd::TripRecord& record) {
    char line[brvd::kLineMax];
    const auto length = brvd::format_record(record, line, sizeof line);
    return length > 0 && brvd::log::journeys_append(line, static_cast<unsigned>(length));
}
void journey_persist(Firmware& state, const brvd::TripRecord& record) {
    if (journey_write(record)) return;
    if (state.pending_count == state.pending.size()) {
        std::copy(state.pending.begin() + 1, state.pending.end(), state.pending.begin());
        --state.pending_count;
    }
    state.pending[state.pending_count++] = record;
    ESP_LOGW(kTag, "Journey id=%" PRIu32 " queued (storage busy)", record.id);
}
bool journeys_load_all(Firmware& state) {
    struct Context { Firmware* state; unsigned parsed; } context{&state, 0};
    const int lines = brvd::log::journeys_load([](void* user, const char* line) {
        auto* ctx = static_cast<Context*>(user);
        brvd::TripRecord record;
        if (brvd::parse_record(line, record) && ctx->state->history->upsert(record)) ++ctx->parsed;
    }, &context);
    if (lines < 0) return false;
    state.journeys_ready = true;
    ESP_LOGI(kTag, "Journeys loaded trips=%zu lines=%d", state.history->size(), lines);
    if (lines > static_cast<int>(state.history->size()) * 2 + 50) {     // many checkpoint lines: compact the file
        const std::size_t count = state.history->size();
        auto* buffer = static_cast<char*>(heap_caps_malloc(count * brvd::kLineMax + 1, kExternal));
        if (buffer) {
            std::size_t used = 0;
            for (std::size_t i = 0; i < count; ++i) used += brvd::format_record(state.history->at(i), buffer + used, brvd::kLineMax);
            const bool ok = brvd::log::journeys_rewrite(buffer, static_cast<unsigned>(used));
            ESP_LOGI(kTag, "Journeys compacted trips=%zu ok=%d", count, ok ? 1 : 0);
            heap_caps_free(buffer);
        }
    }
    state.view->refresh_journeys();
    return true;
}
void journey_end_trip(Firmware& state) {
    if (state.live_mode) {
        if (!state.journeys_ready) return;                          // keep accumulating until the history is known
        const auto id = state.trip_id ? state.trip_id : state.history->next_id();
        const auto record = brvd::make_record(id, state.trip.summary());
        if (brvd::record_qualifies(record) && state.history->upsert(record)) {
            journey_persist(state, record);
            ESP_LOGI(kTag, "Journey saved id=%" PRIu32 " km=%.1f engine_s=%" PRIu32, record.id,
                     record.distance_km(), record.engine_s);
            (void)save_health_snapshot(state, ticks(), "trip_end");
            brvd::sync::notify_data_ready();
        }
    }
    state.trip_id = 0;
    state.offline_timing = false;
    state.trip.reset();
    state.view->refresh_journeys();
}
void journey_tick(Firmware& state, std::uint32_t now) {
    if (!state.journeys_ready) {
        if (now - state.last_journey_try < kJourneyRetryMs) return;
        state.last_journey_try = now;
        if (!journeys_load_all(state)) return;                      // e.g. a PC owns the USB drive: try again later
    }
    if (state.pending_count > 0 && now - state.last_pending_try >= kJourneyRetryMs) {
        state.last_pending_try = now;
        while (state.pending_count > 0 && journey_write(state.pending[0])) {
            std::copy(state.pending.begin() + 1, state.pending.begin() + state.pending_count, state.pending.begin());
            --state.pending_count;
        }
    }
    if (!state.live_mode) return;
    if (state.poller.ecu_online()) {
        state.offline_timing = false;
        if (now - state.last_checkpoint >= kCheckpointMs) {
            state.last_checkpoint = now;
            if (!state.trip_id) state.trip_id = state.history->next_id();
            const auto record = brvd::make_record(state.trip_id, state.trip.summary());
            if (brvd::record_qualifies(record)) {
                journey_persist(state, record);   // file only; history gets the final record
                if (state.last_h1_saved_trip_id != state.trip_id && save_health_snapshot(state, now, "checkpoint")) {
                    state.last_h1_saved_trip_id = state.trip_id;
                }
            }
        }
    } else if (!state.offline_timing) {
        state.offline_timing = true; state.offline_since = now;
    } else if (now - state.offline_since >= kTripGapMs) {
        journey_end_trip(state);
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
    ESP_LOGI(kTag, "BRVD UX5 GRAPHITE_AUTOMOTIVE firmware=%s IDF=%s",
             esp_app_get_description()->version, esp_app_get_description()->idf_ver);
    ESP_LOGI(kTag, "800x480 RGB565; Graphite UI + NVS saved-peer auto-reconnect + LIVE OBD extended poller");
    (void)brvd_ble_init_nvs();
    (void)brvd::log::init();
    auto* board = new (std::nothrow) brvd::display::Board;   // internal RAM for DSI ISR callback context
    ESP_ERROR_CHECK(board ? ESP_OK : ESP_ERR_NO_MEM);
    void* fw_mem = heap_caps_calloc(1, sizeof(Firmware), kExternal);
    void* frames_mem = heap_caps_calloc(1, sizeof(brvd::ui::Frames), kExternal);
    void* demo_mem = heap_caps_calloc(1, sizeof(brvd::Snapshot), kExternal);
    ESP_ERROR_CHECK((fw_mem && frames_mem && demo_mem) ? ESP_OK : ESP_ERR_NO_MEM);
    auto* state = new (fw_mem) Firmware(*board);
    state->frames = new (frames_mem) brvd::ui::Frames;
    state->demo = new (demo_mem) brvd::Snapshot;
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
    state->main_screen = lv_screen_active();
    void* view_mem = heap_caps_calloc(1, sizeof(brvd::gfx::View), kExternal);
    ESP_ERROR_CHECK(view_mem ? ESP_OK : ESP_ERR_NO_MEM);
    state->view = new (view_mem) brvd::gfx::View(state->main_screen);
    state->view->set_storage_text(brvd::log::state_label());
    {
        void* memory = heap_caps_calloc(1, sizeof(brvd::JourneyHistory), kExternal);
        ESP_ERROR_CHECK(memory ? ESP_OK : ESP_ERR_NO_MEM);
        state->history = new (memory) brvd::JourneyHistory;
        state->view->set_history(state->history);
        (void)journeys_load_all(*state);
    }
    state->view->set_alerts(load_alerts());
    state->view->on_alerts_changed([](void* context, const brvd::gfx::AlertConfig&) {
        auto* firmware = static_cast<Firmware*>(context);
        firmware->alerts_dirty = true; firmware->alerts_changed_at = ticks();
    }, state);
    state->brightness = load_brightness();
    state->view->set_brightness(state->brightness);
    state->view->on_brightness_changed([](void* context, std::uint8_t percent) {
        auto* firmware = static_cast<Firmware*>(context);
        firmware->brightness = percent;
        firmware->last_activity_ms = ticks();
        if (!firmware->screen_sleeping) (void)firmware->board.backlight(percent);
        firmware->brightness_dirty = true;
        firmware->brightness_changed_at = ticks();
    }, state);
    state->sleep_minutes = load_sleep_minutes();
    state->view->set_sleep_minutes(state->sleep_minutes);
    state->view->on_sleep_changed([](void* context, std::uint8_t minutes) {
        auto* firmware = static_cast<Firmware*>(context);
        firmware->sleep_minutes = minutes;
        firmware->last_activity_ms = ticks();
        firmware->sleep_dirty = true;
        firmware->sleep_changed_at = ticks();
    }, state);
    *state->demo = brvd::desktop::make_scene(brvd::desktop::SceneKind::Normal, false).snapshot;
    select_scenario(*state, 0);
    if (state->bluetooth.has_saved_peer()) {
        state->live_mode = true;
        render_snapshot(*state, state->poller.snapshot(), true);
        ESP_LOGI(kTag, "Saved BLE peer loaded from NVS; booting Graphite UI in LIVE standby");
    } else {
        update_view(*state);
    }
    sync_wifi_settings(*state);
    if (!state->view->bounds_ok()) {
        ESP_LOGW(kTag, "UI bounds_ok() reported text limit/overlap; continuing boot safely");
    }
    // Bluetooth and Wi-Fi managers are reached from Settings; no entry buttons on the main screen.
    state->bluetooth.mount(state->main_screen);
    state->view->on_bluetooth([](void* context) {
        auto* firmware = static_cast<Firmware*>(context);
        firmware->bluetooth.open(firmware->view->theme());
    }, state);
    state->wifi.mount(state->main_screen);
    state->view->on_wifi([](void* context) {
        auto* firmware = static_cast<Firmware*>(context);
        firmware->wifi.open(firmware->view->theme());
    }, state);
    state->view->on_ota_update([](void*) {
        brvd::sync::trigger_ota();
    }, state);
    state->view->on_storage_save([](void* context) {
        auto* firmware = static_cast<Firmware*>(context);
        const auto now = ticks();
        firmware->last_activity_ms = now;
        if (firmware->alerts_dirty) {
            firmware->alerts_dirty = false;
            save_alerts(firmware->view->alerts());
        }
        if (firmware->brightness_dirty) {
            firmware->brightness_dirty = false;
            save_brightness(firmware->brightness);
        }
        if (firmware->sleep_dirty) {
            firmware->sleep_dirty = false;
            save_sleep_minutes(firmware->sleep_minutes);
        }
        bool trip_saved = false;
        if (firmware->live_mode && firmware->journeys_ready && firmware->history) {
            if (!firmware->trip_id) firmware->trip_id = firmware->history->next_id();
            const auto record = brvd::make_record(firmware->trip_id, firmware->trip.summary());
            if (brvd::record_qualifies(record) && firmware->history->upsert(record)) {
                journey_persist(*firmware, record);
                firmware->view->refresh_journeys();
                trip_saved = true;
            }
        }
        const bool health_saved = save_health_snapshot(*firmware, now, "settings_save");
        if (health_saved && firmware->trip_id) firmware->last_h1_saved_trip_id = firmware->trip_id;
        ESP_LOGI(kTag, "Unified SAVE LOG requested (j1=%d h1=%d)", trip_saved ? 1 : 0, health_saved ? 1 : 0);
        const bool ok = brvd::log::save_now();
        if (ok) {
            firmware->view->set_storage_text("SAVED", brvd::gfx::Tone::Accent);
            brvd::sync::notify_data_ready();
        } else {
            const char* err = brvd::log::state() == brvd::log::StorageState::UsbMounted ? "USB BUSY" : "NO STORAGE";
            firmware->view->set_storage_text(err, brvd::gfx::Tone::Warn);
        }
        firmware->storage_status_shown = true;
        firmware->storage_status_at = now;
    }, state);
    sync_header_status(*state);
    auto* input = lv_indev_create();
    ESP_ERROR_CHECK(input ? ESP_OK : ESP_ERR_NO_MEM);
    lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(input, state->display);
    lv_indev_set_user_data(input, state);
    lv_indev_set_read_cb(input, read_touch);
    state->boot_ms = state->last_step = state->last_live_render = state->last_live_log =
        state->last_heartbeat = state->last_wifi_sync = state->last_activity_ms = ticks();
    ESP_LOGI(kTag, "GRAPHITE_READY LVGL=9.4.0 GT911=0x%02x; mode=%s objects=%u heap_I=%zu",
             state->board.touch_address(), state->live_mode ? "LIVE_STANDBY" : "SIMULATED",
             state->view->object_count(), heap_caps_get_free_size(kInternal));
    if (!brvd_ble_start()) {
        ESP_LOGE(kTag, "BLE task creation failed; Graphite UI remains active");
    }

    for (;;) {
        const auto now = ticks();
        brvd_ble_phone_sync_tick(now);
        const bool phone_sync_active = brvd_ble_phone_time_status().active;
        if (state->phone_sync_was_active && !phone_sync_active) {
            state->phone_sync_was_active = false;
            brvd::log::flush();
        } else if (phone_sync_active) {
            state->phone_sync_was_active = true;
        }
        if (!state->wifi_started &&
            ((!phone_sync_active && brvd_ble_discovery().read(0).radio != brvd::bluetooth::Radio::Starting) ||
             now - state->boot_ms >= 14000)) {
            state->wifi_started = true;
            if (!brvd_wifi_start()) {
                ESP_LOGE(kTag, "Wi-Fi task creation failed; Graphite UI remains active");
            } else {
                (void)brvd::sync::start();
            }
        }
        const bool wifi_handshaking = state->wifi.manager().state() == brvd::wifi::Link::Connecting;
        const bool ble_screen_open = lv_screen_active() == state->bluetooth.screen();
        if (!wifi_handshaking || brvd_ble_obd_transport().connected() || ble_screen_open || phone_sync_active) {
            state->bluetooth.update(now);
        }
        state->wifi.update(now);
        if (now - state->last_wifi_sync >= 500) {
            sync_wifi_settings(*state);
            state->last_wifi_sync = now;
        }

        const bool sim_selected = state->bluetooth.simulated_mode();
        const bool link_ready = !sim_selected && brvd_ble_obd_transport().connected();
        const auto elm_info = link_ready ? brvd_ble_elm_info() : brvd::bluetooth::ElmInitInfo{};
        const bool poll_changed = state->poller.step(link_ready, elm_info);

        if (sim_selected && state->live_mode) {
            journey_end_trip(*state);          // save the LIVE trip before leaving LIVE mode
            state->live_mode = false;
            state->trip.reset();
            update_view(*state);
            state->last_step = now;
        } else if (link_ready && !state->live_mode) {
            state->live_mode = true;
            state->trip.reset();              // new live session: trip starts from this link
            state->trip_id = 0;
            update_live_view(*state, now, true);
            state->last_live_render = now;
        }

        if (state->live_mode) {
            if (poll_changed || now - state->last_live_render >= 200) {
                update_live_view(*state, now, poll_changed && !link_ready);
                state->last_live_render = now;
            }
        } else if (now - state->last_step >= 500) {
            if (state->index + 1 < state->frames->count) ++state->index;
            else select_scenario(*state, (state->scenario + 1) % brvd::kScenarioIds.size());
            update_view(*state);
            state->last_step = now;
        }

        const bool moving = state->live_mode && state->poller.ecu_online() &&
                            state->model.speed.current && state->model.speed_kmh > 0.5;
        brvd::sync::tick(now, state->wifi.connected(), !moving,
                         brvd::log::state() == brvd::log::StorageState::UsbMounted);
        if (moving) {
            if (state->screen_sleeping) wake_screen(*state, now, "vehicle_moving");
            else state->last_activity_ms = now;
        } else if (!state->screen_sleeping && state->backlight_ready && state->sleep_minutes > 0) {
            const std::uint32_t timeout_ms = static_cast<std::uint32_t>(state->sleep_minutes) * 60000u;
            if (now - state->last_activity_ms >= timeout_ms) {
                state->screen_sleeping = true;
                (void)state->board.backlight(0);
                ESP_LOGI(kTag, "Screen sleep (idle %um)", static_cast<unsigned>(state->sleep_minutes));
            }
        }

        if (state->alerts_dirty && now - state->alerts_changed_at >= kAlertFlushMs) {
            state->alerts_dirty = false;
            save_alerts(state->view->alerts());
        }
        if (state->brightness_dirty && now - state->brightness_changed_at >= kAlertFlushMs) {
            state->brightness_dirty = false;
            save_brightness(state->brightness);
        }
        if (state->sleep_dirty && now - state->sleep_changed_at >= kAlertFlushMs) {
            state->sleep_dirty = false;
            save_sleep_minutes(state->sleep_minutes);
        }
        if (state->storage_status_shown && now - state->storage_status_at >= 3000) {
            state->storage_status_shown = false;
            state->view->set_storage_text(brvd::log::state_label());
        }
        journey_tick(*state, now);
        if (now - state->last_heartbeat >= 5000) {
            if (!state->storage_status_shown) {
                state->view->set_storage_text(brvd::log::state_label());
            }
            heartbeat(*state);
            state->last_heartbeat = now;
        }
        const auto delay = std::clamp<std::uint32_t>(lv_timer_handler(), 5, 20);
        vTaskDelay(pdMS_TO_TICKS(delay));
    }
}
