#pragma once
#include "theme.hpp"
#include <lvgl.h>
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
    void set_page(Page page);
    // Moves to the next (+1) or previous (-1) page; clamped, no wrap-around. Used by the swipe gesture.
    void step_page(int delta);
    void set_theme(Theme theme);
    void set_storage_text(const char* value);
    Page page() const noexcept { return page_; }
    Theme theme() const noexcept { return theme_; }
    // Settings -> Bluetooth manager. The host owns the device manager screen.
    void on_bluetooth(void (*callback)(void*), void* context) noexcept { bluetooth_cb_ = callback; bluetooth_ctx_ = context; }
    lv_obj_t* nav_button(Page page) const noexcept { return nav_[static_cast<std::size_t>(page)]; }
    lv_obj_t* theme_button(Theme theme) const noexcept { return theme_buttons_[static_cast<std::size_t>(theme)]; }
    lv_obj_t* bluetooth_button() const noexcept { return bluetooth_button_; }
    bool bounds_ok() const;          // visible text fits its box and does not overlap
    unsigned object_count() const;
private:
    struct Label { lv_obj_t* object; int x, y, w, h; int page; };   // absolute coordinates; page -1 = always visible
    struct Metric { lv_obj_t* value; lv_obj_t* tag; lv_obj_t* bar{nullptr}; int bar_w{0}; };
    struct NavContext { View* view; int index; };
    lv_obj_t* text(lv_obj_t* parent, int page, const char* value, const lv_font_t* font, lv_style_t* color,
                   int x, int y, int w, int h, lv_text_align_t align = LV_TEXT_ALIGN_LEFT);
    lv_obj_t* button(lv_obj_t* parent, int x, int y, int w, int h, const char* caption, const lv_font_t* font);
    lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h, lv_style_t* style);
    lv_obj_t* card(lv_obj_t* parent, int x, int y, int w, int h);
    Metric metric(lv_obj_t* parent, int page, int x, int y, int w, int h, const char* name, const char* unit,
                  bool with_bar = false);
    void build_header();
    void build_nav();
    void build_drive(lv_obj_t* page);
    void build_vehicle(lv_obj_t* page);
    void build_journeys(lv_obj_t* page);
    void build_health(lv_obj_t* page);
    void build_settings(lv_obj_t* page);
    void apply_palette();
    void apply_metric(Metric& metric, const Field& field);
    void apply_row(lv_obj_t* label, const Field& field);
    void tone(lv_obj_t* object, Tone tone, bool current);
    static void nav_event(lv_event_t* event);
    static void theme_event(lv_event_t* event);
    static void bluetooth_event(lv_event_t* event);
    static void gesture_event(lv_event_t* event);
    static void swipe_event(lv_event_t* event);

    lv_obj_t* screen_{nullptr};
    lv_obj_t* root_{nullptr};
    std::array<lv_obj_t*, static_cast<std::size_t>(Page::Count)> pages_{}, nav_{};
    std::array<lv_obj_t*, 2> theme_buttons_{};
    lv_obj_t* bluetooth_button_{nullptr};
    Page page_{Page::Drive};
    Theme theme_{Theme::Dark};
    Model model_{};
    bool have_model_{false};
    void (*bluetooth_cb_)(void*){nullptr};
    void* bluetooth_ctx_{nullptr};
    std::vector<Label> labels_;
    std::array<NavContext, static_cast<std::size_t>(Page::Count)> nav_context_{};
    std::array<NavContext, 2> theme_context_{};
    // styles
    lv_style_t st_bg_, st_card_, st_hero_card_, st_line_, st_txt_, st_muted_, st_accent_, st_warn_, st_track_, st_fill_,
               st_nav_idle_, st_nav_on_, st_backing_, st_dot_, st_button_;
    // widgets updated from the model
    lv_obj_t *source_badge_{nullptr}, *ble_badge_{nullptr}, *obd_badge_{nullptr};
    Metric coolant_{}, voltage_{}, load_{}, trip_{}, drive_time_{}, fuel_rate_{};
    lv_obj_t *speed_arc_{nullptr}, *speed_scale_{nullptr};
    lv_obj_t *speed_{nullptr}, *speed_tag_{nullptr}, *rpm_{nullptr}, *rpm_tag_{nullptr}, *rpm_fill_{nullptr};
    lv_obj_t* vin_{nullptr};
    std::array<lv_obj_t*, kVehicleRows> vehicle_values_{}, vehicle_units_{};
    Metric distance_{}, journey_time_{}, avg_speed_{};
    lv_obj_t *fuel_used_{nullptr}, *avg_consumption_{nullptr}, *moving_time_{nullptr};
    lv_obj_t *mil_{nullptr}, *dtc_{nullptr};
    lv_obj_t *warmups_{nullptr}, *dist_clear_{nullptr}, *fuel_system_{nullptr}, *stft_{nullptr}, *ltft_{nullptr};
    std::array<lv_obj_t*, kMonitorCount> ready_since_{}, ready_cycle_{};
    lv_obj_t* source_value_{nullptr};
    lv_obj_t* storage_value_{nullptr};
    lv_obj_t* backing_{nullptr};
    lv_point_t swipe_start_{};
    bool swipe_active_{false};
    bool swipe_fired_{false};
};
}
