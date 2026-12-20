#pragma once
#include "alert.hpp"
#include "model.hpp"
#include "status_bar.hpp"
#include "theme.hpp"
#include "web_config.hpp"
#include <lvgl.h>
#include <array>
#include <cstdint>
#include <vector>
namespace brvd::gfx {
class View {
public:
    static constexpr int kHeader = 48, kNav = 60, kContent = 372;
    explicit View(lv_obj_t* screen);
    ~View();
    View(const View&) = delete;
    View& operator=(const View&) = delete;
    void update(const Model& model);
    void set_header_status(const HeaderStatus& status);
    const StatusBar& status_bar() const noexcept { return header_; }
    void set_page(Page page);
    // Moves to the next (+1) or previous (-1) page; clamped, no wrap-around. Used by the swipe gesture.
    void step_page(int delta);
    void set_theme(Theme theme);
    void set_storage_text(const char* value, Tone tone = Tone::Normal);
    lv_obj_t* storage_save_button() const noexcept { return storage_save_button_; }
    void on_storage_save(void (*callback)(void*), void* context) noexcept {
        storage_save_cb_ = callback; storage_save_ctx_ = context;
    }
    void set_ota_status(const char* text, Tone tone, bool show_update_button);
    void on_ota_update(void (*callback)(void*), void* context) noexcept {
        ota_cb_ = callback; ota_ctx_ = context;
    }
    void set_web_config(const WebConfig& config);
    const WebConfig& web_config() const noexcept { return web_cfg_; }
    void set_time_text(const char* value);
    void set_wifi_status(const char* value, bool connected = false);
    // Display backlight brightness (10..100 %, step 10 %). set_brightness() is for boot-time load and never notifies.
    static constexpr std::uint8_t kMinBrightness = 10, kMaxBrightness = 100, kBrightnessStep = 10, kDefaultBrightness = 50;
    void set_brightness(std::uint8_t percent);
    std::uint8_t brightness() const noexcept { return brightness_; }
    void on_brightness_changed(void (*callback)(void*, std::uint8_t), void* context) noexcept {
        brightness_cb_ = callback; brightness_ctx_ = context;
    }
    // Idle auto screen-off timeout in minutes (0 = OFF, 1, 3, 5, 10; default 3). set_sleep_minutes() never notifies.
    static constexpr std::array<std::uint8_t, 5> kSleepPresets{{0, 1, 3, 5, 10}};
    static constexpr std::uint8_t kDefaultSleepMinutes = 3;
    static std::uint8_t sanitize_sleep_minutes(std::uint8_t minutes) noexcept;
    void set_sleep_minutes(std::uint8_t minutes);
    std::uint8_t sleep_minutes() const noexcept { return sleep_minutes_; }
    void on_sleep_changed(void (*callback)(void*, std::uint8_t), void* context) noexcept {
        sleep_cb_ = callback; sleep_ctx_ = context;
    }
    // Speed / RPM colour alerts (contract section 10). set_alerts() is for boot-time load and never notifies.
    enum class AlertAction : std::uint8_t { Open, Back, Enable, Preset0, Preset1, Preset2, Preset3, Preset4,
                                            SpeedMinus, SpeedPlus, CautionMinus, CautionPlus, AlarmMinus, AlarmPlus, Cold, Count };
    void set_alerts(const AlertConfig& config);
    const AlertConfig& alerts() const noexcept { return alerts_; }
    void on_alerts_changed(void (*callback)(void*, const AlertConfig&), void* context) noexcept { alerts_cb_ = callback; alerts_ctx_ = context; }
    lv_obj_t* alert_button(AlertAction action) const noexcept { return alert_buttons_[static_cast<std::size_t>(action)]; }
    bool alerts_open() const noexcept { return alerts_open_; }
    Level speed_level() const noexcept { return speed_level_; }
    Level rpm_level() const noexcept { return rpm_level_; }
    lv_obj_t* speed_object() const noexcept { return speed_; }
    lv_obj_t* rpm_object() const noexcept { return rpm_; }
    Page page() const noexcept { return page_; }
    Theme theme() const noexcept { return theme_; }
    // Settings -> Bluetooth / Wi-Fi managers. The host owns the device manager screens.
    void on_bluetooth(void (*callback)(void*), void* context) noexcept { bluetooth_cb_ = callback; bluetooth_ctx_ = context; }
    void on_wifi(void (*callback)(void*), void* context) noexcept { wifi_cb_ = callback; wifi_ctx_ = context; }
    lv_obj_t* nav_button(Page page) const noexcept { return nav_[static_cast<std::size_t>(page)]; }
    lv_obj_t* theme_button(Theme theme) const noexcept { return theme_buttons_[static_cast<std::size_t>(theme)]; }
    lv_obj_t* bluetooth_button() const noexcept { return bluetooth_button_; }
    lv_obj_t* wifi_button() const noexcept { return wifi_button_; }
    bool bounds_ok() const;          // visible text fits its box and does not overlap
    unsigned object_count() const;
    // Health page: CODES (MIL + stored DTC list from Mode 03), READY (readiness table), ENGINE (since-clear values), DOCS (Web reminders).
    enum class HealthTab : std::uint8_t { Codes, Ready, Engine, Docs, Count };
    static constexpr std::size_t kDtcPerPage = 6;
    void set_health_tab(HealthTab tab);
    HealthTab health_tab() const noexcept { return health_tab_; }
    lv_obj_t* health_button(int action) const noexcept { return health_buttons_[static_cast<std::size_t>(action)]; }   // 0..3 tabs, 4 older, 5 newer
    void refresh_health();
    // Journeys page. The history is owned by the host and must outlive the view; nullptr = no saved trips.
    // Selection is by trip id (0 = live trip). Call refresh_journeys() after the host changed the history.
    static constexpr int kJourneyOlder = 7, kJourneyNewer = 8, kJourneyLive = 9;   // action indices after the 7 slots
    void set_history(const JourneyHistory* history);
    void refresh_journeys();
    const Journeys& journeys() const noexcept { return journeys_; }
    lv_obj_t* journey_button(int action) const noexcept { return journey_buttons_[static_cast<std::size_t>(action)]; }
private:
    struct Label { lv_obj_t* object; int x, y, w, h; int page; int group{-1}; };   // absolute coordinates; page -1 = always visible; group = sub-view of a page (-1 none)
    struct Metric { lv_obj_t* value; lv_obj_t* tag; lv_obj_t* bar{nullptr}; int bar_w{0}; };
    struct NavContext { View* view; int index; };
    lv_obj_t* text(lv_obj_t* parent, int page, const char* value, const lv_font_t* font, lv_style_t* color,
                   int x, int y, int w, int h, lv_text_align_t align = LV_TEXT_ALIGN_LEFT);
    lv_obj_t* button(lv_obj_t* parent, int x, int y, int w, int h, const char* caption, const lv_font_t* font, int page = 4);
    lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h, lv_style_t* style);
    lv_obj_t* icon(lv_obj_t* parent, const lv_image_dsc_t* src, int x, int y, lv_style_t* style);
    lv_obj_t* card(lv_obj_t* parent, int x, int y, int w, int h);
    Metric metric(lv_obj_t* parent, int page, int x, int y, int w, int h, const char* name, const char* unit,
                  bool with_bar = false, const lv_image_dsc_t* ic = nullptr);
    void build_header();
    void build_nav();
    void build_drive(lv_obj_t* page);
    void build_vehicle(lv_obj_t* page);
    void build_journeys(lv_obj_t* page);
    void build_health(lv_obj_t* page);
    void build_health_codes(lv_obj_t* group);
    void build_health_ready(lv_obj_t* group);
    void build_health_engine(lv_obj_t* group);
    void build_health_docs(lv_obj_t* group);
    void refresh_web_overlays();
    void build_settings(lv_obj_t* page);
    void build_alerts(lv_obj_t* settings_page);
    void refresh_alerts();
    void open_alerts(bool open);
    void alert_action(AlertAction action);
    void segment(lv_obj_t* button, bool on);
    void apply_palette();
    void apply_metric(Metric& metric, const Field& field);
    void apply_row(lv_obj_t* label, const Field& field);
    unsigned tone_color(Tone tone, bool current) const;
    void tone(lv_obj_t* object, Tone tone, bool current);
    static void nav_event(lv_event_t* event);
    static void theme_event(lv_event_t* event);
    static void bluetooth_event(lv_event_t* event);
    static void wifi_event(lv_event_t* event);
    static void gesture_event(lv_event_t* event);
    static void swipe_event(lv_event_t* event);
    static void alert_event(lv_event_t* event);
    static void brightness_event(lv_event_t* event);
    static void sleep_event(lv_event_t* event);
    static void journey_event(lv_event_t* event);
    static void health_event(lv_event_t* event);
    static void storage_save_event(lv_event_t* event);
    static void ota_event(lv_event_t* event);
    void journey_action(int action);
    void health_action(int action);

    lv_obj_t* screen_{nullptr};
    lv_obj_t* root_{nullptr};
    std::array<lv_obj_t*, static_cast<std::size_t>(Page::Count)> pages_{}, nav_{}, nav_icons_{};
    std::array<lv_obj_t*, 2> theme_buttons_{};
    std::array<lv_obj_t*, 2> brightness_buttons_{};
    std::array<NavContext, 2> brightness_context_{};
    lv_obj_t* brightness_value_{nullptr};
    std::uint8_t brightness_{kDefaultBrightness};
    void (*brightness_cb_)(void*, std::uint8_t){nullptr};
    void* brightness_ctx_{nullptr};
    std::array<lv_obj_t*, 2> sleep_buttons_{};
    std::array<NavContext, 2> sleep_context_{};
    lv_obj_t* sleep_value_{nullptr};
    std::uint8_t sleep_minutes_{kDefaultSleepMinutes};
    void (*sleep_cb_)(void*, std::uint8_t){nullptr};
    void* sleep_ctx_{nullptr};
    lv_obj_t* bluetooth_button_{nullptr};
    lv_obj_t* wifi_button_{nullptr};
    Page page_{Page::Drive};
    Theme theme_{Theme::Dark};
    Model model_{};
    bool have_model_{false};
    void (*bluetooth_cb_)(void*){nullptr};
    void* bluetooth_ctx_{nullptr};
    void (*wifi_cb_)(void*){nullptr};
    void* wifi_ctx_{nullptr};
    AlertConfig alerts_{};
    Level speed_level_{Level::Normal}, rpm_level_{Level::Normal};
    bool alerts_open_{false};
    void (*alerts_cb_)(void*, const AlertConfig&){nullptr};
    void* alerts_ctx_{nullptr};
    lv_obj_t* alerts_panel_{nullptr};
    std::array<lv_obj_t*, static_cast<std::size_t>(AlertAction::Count)> alert_buttons_{};
    std::array<NavContext, static_cast<std::size_t>(AlertAction::Count)> alert_context_{};
    lv_obj_t *alert_speed_value_{nullptr}, *alert_caution_value_{nullptr}, *alert_alarm_value_{nullptr};
    lv_obj_t *limit_{nullptr}, *zone_caution_{nullptr}, *zone_alarm_{nullptr};
    std::vector<Label> labels_;
    std::array<NavContext, static_cast<std::size_t>(Page::Count)> nav_context_{};
    std::array<NavContext, 2> theme_context_{};
    // styles
    lv_style_t st_bg_, st_card_, st_hero_card_, st_line_, st_txt_, st_muted_, st_accent_, st_warn_, st_track_, st_fill_,
               st_nav_idle_, st_nav_on_, st_backing_, st_dot_, st_button_, st_icon_muted_, st_icon_accent_;
    // widgets updated from the model
    StatusBar header_{};
    HeaderStatus header_status_{};
    bool external_header_status_{false};
    Metric coolant_{}, voltage_{}, load_{}, trip_{}, drive_time_{}, fuel_rate_{};
    lv_obj_t *speed_arc_{nullptr}, *speed_scale_{nullptr};
    lv_obj_t *speed_{nullptr}, *speed_tag_{nullptr}, *rpm_{nullptr}, *rpm_tag_{nullptr}, *rpm_fill_{nullptr};
    lv_obj_t* vin_{nullptr};
    lv_obj_t *vehicle_console_line_{nullptr}, *vehicle_docs_badge_{nullptr};
    std::array<lv_obj_t*, kVehicleRows> vehicle_values_{}, vehicle_units_{};
    Metric distance_{}, journey_time_{}, avg_fuel_{};
    std::array<lv_obj_t*, 10> journey_buttons_{};            // 7 chart slots, older, newer, LIVE
    std::array<NavContext, 10> journey_context_{};
    std::array<lv_obj_t*, kJourneySlots> journey_bar_{}, journey_value_{}, journey_label_{};
    std::array<lv_obj_t*, kJourneyRows> journey_rows_{};
    lv_obj_t *journey_title_{nullptr}, *journey_status_{nullptr}, *journey_summary_{nullptr}, *journey_range_{nullptr};
    lv_obj_t *journey_empty_{nullptr}, *journey_hint_{nullptr};
    const JourneyHistory* history_{nullptr};
    std::uint32_t journey_sel_{0};
    int journey_off_{0};
    Journeys journeys_{};
    lv_obj_t *mil_{nullptr}, *dtc_{nullptr};
    Metric warmups_{}, dist_clear_{}, fuel_system_{}, stft_{}, ltft_{}, dist_mil_{};
    std::array<lv_obj_t*, 6> health_buttons_{};              // 4 tabs, DTC older, DTC newer
    std::array<NavContext, 6> health_context_{};
    std::array<lv_obj_t*, 4> health_group_{};
    lv_obj_t *health_docs_badge_{nullptr};
    lv_obj_t *docs_insp_date_{nullptr}, *docs_insp_days_{nullptr};
    lv_obj_t *docs_ins_date_{nullptr}, *docs_ins_days_{nullptr};
    lv_obj_t *docs_odo_line_{nullptr};
    lv_obj_t *docs_oil_rem_{nullptr}, *docs_oil_bar_{nullptr};
    lv_obj_t *docs_tire_rem_{nullptr}, *docs_tire_bar_{nullptr};
    lv_obj_t *docs_fuel_line_{nullptr};
    lv_obj_t *settings_web_value_{nullptr};
    WebConfig web_cfg_{};
    std::array<lv_obj_t*, kDtcPerPage> dtc_code_{}, dtc_category_{};
    std::array<lv_obj_t*, 2> dtc_dividers_{};
    lv_obj_t *dtc_status_{nullptr}, *dtc_message_{nullptr}, *dtc_reason_{nullptr}, *dtc_range_{nullptr}, *ready_summary_{nullptr};
    HealthTab health_tab_{HealthTab::Codes};
    int dtc_page_{0};
    int build_group_{-1};
    std::array<lv_obj_t*, kMonitorCount> ready_since_{}, ready_cycle_{};
    lv_obj_t* wifi_value_{nullptr};
    bool wifi_connected_{false};
    lv_obj_t* source_value_{nullptr};
    lv_obj_t* storage_value_{nullptr};
    lv_obj_t* storage_save_button_{nullptr};
    Tone storage_tone_{Tone::Normal};
    void (*storage_save_cb_)(void*){nullptr};
    void* storage_save_ctx_{nullptr};
    lv_obj_t* time_value_{nullptr};
    lv_obj_t* ota_value_{nullptr};
    lv_obj_t* ota_button_{nullptr};
    Tone ota_tone_{Tone::Muted};
    void (*ota_cb_)(void*){nullptr};
    void* ota_ctx_{nullptr};
    lv_obj_t* backing_{nullptr};
    lv_point_t swipe_start_{};
    bool swipe_active_{false};
    bool swipe_fired_{false};
};
}
