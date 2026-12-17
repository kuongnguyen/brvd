#include "view.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
LV_FONT_DECLARE(brvd_bold_14)
LV_FONT_DECLARE(brvd_bold_16)
LV_FONT_DECLARE(brvd_bold_22)
LV_FONT_DECLARE(brvd_bold_28)
LV_FONT_DECLARE(brvd_bold_88)
LV_IMAGE_DECLARE(brvd_car_photo);
namespace brvd::gfx {
namespace {
constexpr const char* kPageNames[] = {"Drive", "My Vehicle", "Journeys", "Health", "Settings"};
lv_color_t color(unsigned hex) { return lv_color_hex(hex); }
bool abnormal(const Field& field) {
    return !field.current && (std::strcmp(field.state, "STALE") == 0 || std::strcmp(field.state, "INVALID") == 0 ||
                              std::strcmp(field.state, "TIMEOUT") == 0 || std::strcmp(field.state, "UNSUPPORTED") == 0);
}
void set_text(lv_obj_t* object, const char* value) {
    if (std::strcmp(lv_label_get_text(object), value) != 0) lv_label_set_text(object, value);
}
}

lv_obj_t* View::text(lv_obj_t* parent, int page, const char* value, const lv_font_t* font, lv_style_t* style,
                     int x, int y, int w, int h, lv_text_align_t align) {
    auto* label = lv_label_create(parent);
    lv_label_set_text(label, value);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    lv_obj_set_pos(label, x, y); lv_obj_set_size(label, w, h);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, align, 0);
    lv_obj_add_style(label, style, 0);
    labels_.push_back({label, x, y + (page >= 0 ? kHeader : 0), w, h, page});
    return label;
}
lv_obj_t* View::box(lv_obj_t* parent, int x, int y, int w, int h, lv_style_t* style) {
    auto* object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_pos(object, x, y); lv_obj_set_size(object, w, h);
    lv_obj_add_style(object, style, 0);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    return object;
}
lv_obj_t* View::card(lv_obj_t* parent, int x, int y, int w, int h) { return box(parent, x, y, w, h, &st_card_); }
View::Metric View::metric(lv_obj_t* parent, int page, int x, int y, int w, int h, const char* name, const char* unit) {
    card(parent, x, y, w, h);
    text(parent, page, name, &brvd_bold_14, &st_muted_, x + 12, y + 8, w - 24 - 48, 16);
    if (unit && *unit) text(parent, page, unit, &brvd_bold_14, &st_muted_, x + w - 12 - 44, y + 8, 44, 16, LV_TEXT_ALIGN_RIGHT);
    Metric m;
    m.value = text(parent, page, "--", &brvd_bold_28, &st_txt_, x + 12, y + 26, w - 24, 34);
    m.tag = text(parent, page, "", &brvd_bold_14, &st_warn_, x + w - 12 - 126, y + 36, 126, 16, LV_TEXT_ALIGN_RIGHT);
    return m;
}

View::View(lv_obj_t* screen) : screen_(screen) {
    labels_.reserve(160);
    for (auto* style : {&st_bg_, &st_card_, &st_line_, &st_txt_, &st_muted_, &st_accent_, &st_warn_, &st_track_, &st_fill_,
                        &st_nav_idle_, &st_nav_on_, &st_backing_, &st_dot_, &st_button_}) lv_style_init(style);
    lv_style_set_bg_opa(&st_bg_, LV_OPA_COVER);
    lv_style_set_bg_opa(&st_card_, LV_OPA_COVER); lv_style_set_border_width(&st_card_, 1); lv_style_set_radius(&st_card_, kCardRadius);
    lv_style_set_bg_opa(&st_line_, LV_OPA_COVER);
    lv_style_set_bg_opa(&st_track_, LV_OPA_COVER); lv_style_set_radius(&st_track_, 4);
    lv_style_set_bg_opa(&st_fill_, LV_OPA_COVER); lv_style_set_radius(&st_fill_, 4);
    lv_style_set_bg_opa(&st_nav_idle_, LV_OPA_TRANSP); lv_style_set_radius(&st_nav_idle_, 8);
    lv_style_set_bg_opa(&st_nav_on_, LV_OPA_COVER);
    lv_style_set_bg_opa(&st_backing_, LV_OPA_COVER); lv_style_set_radius(&st_backing_, 10);
    lv_style_set_bg_opa(&st_dot_, LV_OPA_COVER); lv_style_set_radius(&st_dot_, LV_RADIUS_CIRCLE);
    lv_style_set_bg_opa(&st_button_, LV_OPA_COVER); lv_style_set_radius(&st_button_, 8); lv_style_set_border_width(&st_button_, 1);

    root_ = lv_obj_create(screen_);
    lv_obj_remove_style_all(root_);
    lv_obj_set_pos(root_, 0, 0); lv_obj_set_size(root_, 800, 480);
    lv_obj_add_style(root_, &st_bg_, 0);
    lv_obj_remove_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    build_header();
    for (std::size_t i = 0; i < pages_.size(); ++i) {
        pages_[i] = lv_obj_create(root_);
        lv_obj_remove_style_all(pages_[i]);
        lv_obj_set_pos(pages_[i], 0, kHeader); lv_obj_set_size(pages_[i], 800, kContent);
        lv_obj_remove_flag(pages_[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(pages_[i], LV_OBJ_FLAG_CLICKABLE);
    }
    build_drive(pages_[0]); build_vehicle(pages_[1]); build_journeys(pages_[2]);
    build_health(pages_[3]); build_settings(pages_[4]);
    build_nav();
    apply_palette();
    set_page(Page::Drive);
    update(Model{});
}
View::~View() {
    if (root_) lv_obj_delete(root_);
    for (auto* style : {&st_bg_, &st_card_, &st_line_, &st_txt_, &st_muted_, &st_accent_, &st_warn_, &st_track_, &st_fill_,
                        &st_nav_idle_, &st_nav_on_, &st_backing_, &st_dot_, &st_button_}) lv_style_reset(style);
}

void View::build_header() {
    box(root_, 0, 47, 800, 1, &st_line_);
    text(root_, -1, "BRVD", &brvd_bold_16, &st_txt_, 16, 14, 52, 20);
    box(root_, 68, 20, 8, 8, &st_dot_);
    text(root_, -1, "HONDA BR-V", &brvd_bold_14, &st_muted_, 92, 16, 130, 18);
    source_badge_ = text(root_, -1, "SIMULATED", &brvd_bold_14, &st_accent_, 400, 16, 140, 18, LV_TEXT_ALIGN_RIGHT);
    ble_badge_ = text(root_, -1, "BLE OFF", &brvd_bold_14, &st_muted_, 552, 16, 100, 18, LV_TEXT_ALIGN_RIGHT);
    obd_badge_ = text(root_, -1, "OBD MOCK", &brvd_bold_14, &st_muted_, 664, 16, 120, 18, LV_TEXT_ALIGN_RIGHT);
}
void View::build_nav() {
    box(root_, 0, kHeader + kContent, 800, 1, &st_line_);
    for (std::size_t i = 0; i < nav_.size(); ++i) {
        const int x = 16 + static_cast<int>(i) * 155, y = kHeader + kContent + 6;
        auto* button = lv_obj_create(root_);
        lv_obj_remove_style_all(button);
        lv_obj_set_pos(button, x, y); lv_obj_set_size(button, 147, 48);
        lv_obj_add_style(button, &st_nav_idle_, 0);
        lv_obj_add_style(button, &st_nav_on_, LV_STATE_CHECKED);
        lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(button, LV_OBJ_FLAG_SCROLLABLE);
        nav_context_[i] = {this, static_cast<int>(i)};
        lv_obj_add_event_cb(button, nav_event, LV_EVENT_CLICKED, &nav_context_[i]);
        nav_[i] = button;
        // Label is a child so it inherits the button's state colour; absolute box is recorded for bounds.
        auto* label = lv_label_create(button);
        lv_label_set_text(label, kPageNames[i]);
        lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
        lv_obj_set_pos(label, 0, 14); lv_obj_set_size(label, 147, 20);
        lv_obj_set_style_text_font(label, &brvd_bold_16, 0);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        labels_.push_back({label, x, y + 14, 147, 20, -1});
    }
}

void View::build_drive(lv_obj_t* p) {
    constexpr int pg = 0;
    const int left = 16, mid = 208, right = 604, top = 12;
    coolant_ = metric(p, pg, left, top, 180, 70, "COOLANT", "\xC2\xB0" "C");
    voltage_ = metric(p, pg, left, top + 80, 180, 70, "ECU VOLTAGE", "V");
    load_ = metric(p, pg, left, top + 160, 180, 70, "ENGINE LOAD", "%");
    trip_ = metric(p, pg, right, top, 180, 70, "TRIP", "km");
    drive_time_ = metric(p, pg, right, top + 80, 180, 70, "DRIVE TIME", "");
    fuel_rate_ = metric(p, pg, right, top + 160, 180, 70, "FUEL (EST.)", "L/h");
    card(p, mid, top, 384, 230);
    text(p, pg, "VEHICLE SPEED", &brvd_bold_14, &st_muted_, mid + 14, top + 10, 200, 16);
    speed_tag_ = text(p, pg, "", &brvd_bold_14, &st_warn_, mid + 384 - 14 - 130, top + 10, 130, 16, LV_TEXT_ALIGN_RIGHT);
    speed_ = text(p, pg, "--", &brvd_bold_88, &st_txt_, mid + 12, top + 36, 360, 68, LV_TEXT_ALIGN_CENTER);
    text(p, pg, "km/h", &brvd_bold_16, &st_muted_, mid + 12, top + 110, 360, 20, LV_TEXT_ALIGN_CENTER);
    box(p, mid + 24, top + 150, 336, 8, &st_track_);
    rpm_fill_ = box(p, mid + 24, top + 150, 0, 8, &st_fill_);
    rpm_ = text(p, pg, "--", &brvd_bold_22, &st_accent_, mid + 24, top + 172, 170, 26, LV_TEXT_ALIGN_RIGHT);
    text(p, pg, "RPM", &brvd_bold_16, &st_muted_, mid + 202, top + 176, 60, 20);
    rpm_tag_ = text(p, pg, "", &brvd_bold_14, &st_warn_, mid + 12, top + 206, 360, 16, LV_TEXT_ALIGN_CENTER);
    const int row_y = 254;
    const char* names[] = {"CONNECTION", "ENGINE", "DATA"};
    lv_obj_t** targets[] = {&connection_, &engine_, &data_};
    for (int i = 0; i < 3; ++i) {
        const int x = 16 + i * 260;
        card(p, x, row_y, 248, 96);
        text(p, pg, names[i], &brvd_bold_14, &st_muted_, x + 14, row_y + 14, 220, 16);
        *targets[i] = text(p, pg, "--", &brvd_bold_22, &st_txt_, x + 14, row_y + 44, 220, 28);
    }
}

void View::build_vehicle(lv_obj_t* p) {
    constexpr int pg = 1;
    text(p, pg, "My Vehicle", &brvd_bold_22, &st_txt_, 16, 6, 300, 26);
    card(p, 16, 40, 384, 320);
    text(p, pg, "VEHICLE PROFILE", &brvd_bold_14, &st_muted_, 30, 50, 200, 16);
    text(p, pg, "Honda BR-V", &brvd_bold_22, &st_txt_, 30, 68, 340, 26);
    backing_ = box(p, 28, 102, 360, 183, &st_backing_);
    auto* image = lv_image_create(p);
    lv_image_set_src(image, &brvd_car_photo);
    lv_obj_set_pos(image, 38, 108);
    lv_obj_remove_flag(image, LV_OBJ_FLAG_CLICKABLE);
    text(p, pg, "VIN", &brvd_bold_14, &st_muted_, 30, 296, 40, 18);
    vin_ = text(p, pg, "--", &brvd_bold_16, &st_txt_, 72, 294, 316, 20);
    text(p, pg, "PROFILE: OWNER-CONFIGURED", &brvd_bold_14, &st_muted_, 30, 328, 340, 16);
    card(p, 412, 40, 372, 320);
    for (std::size_t i = 0; i < kVehicleRows; ++i) {
        const int y = 52 + static_cast<int>(i) * 37;
        if (i > 0) box(p, 426, y - 3, 344, 1, &st_line_);
        text(p, pg, kVehicleRowNames[i], &brvd_bold_16, &st_txt_, 426, y + 6, 160, 20);
        vehicle_values_[i] = text(p, pg, "--", &brvd_bold_16, &st_txt_, 570, y + 6, 150, 20, LV_TEXT_ALIGN_RIGHT);
        vehicle_units_[i] = text(p, pg, kVehicleRowUnits[i], &brvd_bold_14, &st_muted_, 724, y + 8, 44, 18);
    }
}

void View::build_journeys(lv_obj_t* p) {
    constexpr int pg = 2;
    text(p, pg, "Journeys", &brvd_bold_22, &st_txt_, 16, 6, 300, 26);
    distance_ = metric(p, pg, 16, 40, 248, 84, "DISTANCE", "km");
    journey_time_ = metric(p, pg, 276, 40, 248, 84, "DRIVE TIME", "");
    avg_speed_ = metric(p, pg, 536, 40, 248, 84, "AVG SPEED", "km/h");
    card(p, 16, 136, 372, 224);
    text(p, pg, "LAST 7 DAYS", &brvd_bold_14, &st_muted_, 30, 148, 200, 16);
    for (int i = 0; i < 7; ++i) box(p, 36 + i * 48, 240, 32, 4, &st_track_);
    text(p, pg, "NO HISTORY", &brvd_bold_16, &st_warn_, 30, 262, 344, 20, LV_TEXT_ALIGN_CENTER);
    text(p, pg, "Storage not connected, time unverified", &brvd_bold_14, &st_muted_, 30, 288, 344, 16, LV_TEXT_ALIGN_CENTER);
    card(p, 400, 136, 384, 224);
    text(p, pg, "THIS TRIP (SINCE POWER-ON)", &brvd_bold_14, &st_muted_, 414, 148, 340, 16);
    const char* names[] = {"Fuel used (EST.)", "Avg consumption (EST.)", "Moving time"};
    const char* units[] = {"L", "L/100km", ""};
    lv_obj_t** targets[] = {&fuel_used_, &avg_consumption_, &moving_time_};
    for (int i = 0; i < 3; ++i) {
        const int y = 176 + i * 56;
        if (i > 0) box(p, 414, y - 4, 356, 1, &st_line_);
        text(p, pg, names[i], &brvd_bold_16, &st_txt_, 414, y + 12, 204, 20);
        *targets[i] = text(p, pg, "--", &brvd_bold_22, &st_txt_, 620, y + 8, 84, 28, LV_TEXT_ALIGN_RIGHT);
        text(p, pg, units[i], &brvd_bold_14, &st_muted_, 708, y + 14, 68, 18);
    }
}

void View::build_health(lv_obj_t* p) {
    constexpr int pg = 3;
    text(p, pg, "Vehicle Health", &brvd_bold_22, &st_txt_, 16, 6, 300, 26);
    card(p, 16, 40, 250, 96);
    text(p, pg, "MIL / DTC (READ ONLY)", &brvd_bold_14, &st_muted_, 30, 48, 220, 16);
    mil_ = text(p, pg, "--", &brvd_bold_28, &st_txt_, 30, 66, 110, 34);
    dtc_ = text(p, pg, "--", &brvd_bold_22, &st_txt_, 140, 70, 50, 28, LV_TEXT_ALIGN_RIGHT);
    text(p, pg, "DTC", &brvd_bold_14, &st_muted_, 196, 76, 50, 16);
    text(p, pg, "CODE LIST NOT IMPLEMENTED", &brvd_bold_14, &st_muted_, 30, 110, 226, 16);
    card(p, 16, 146, 250, 214);
    const char* names[] = {"Warm-ups since clear", "Distance since clear", "Fuel system", "Short-term trim B1", "Long-term trim B1"};
    lv_obj_t** targets[] = {&warmups_, &dist_clear_, &fuel_system_, &stft_, &ltft_};
    for (int i = 0; i < 5; ++i) {
        const int y = 154 + i * 41;
        text(p, pg, names[i], &brvd_bold_14, &st_muted_, 30, y, 224, 16);
        *targets[i] = text(p, pg, "--", &brvd_bold_16, &st_txt_, 30, y + 17, 224, 20);
    }
    card(p, 278, 40, 506, 320);
    text(p, pg, "READINESS (MODE 01, READ ONLY)", &brvd_bold_14, &st_muted_, 292, 50, 290, 16);
    text(p, pg, "SINCE CLEAR", &brvd_bold_14, &st_muted_, 586, 50, 96, 16);
    text(p, pg, "THIS CYCLE", &brvd_bold_14, &st_muted_, 690, 50, 88, 16);
    for (std::size_t i = 0; i < kMonitorCount; ++i) {
        const int y = 76 + static_cast<int>(i) * 25;
        box(p, 292, y - 3, 478, 1, &st_line_);
        text(p, pg, monitor_name(static_cast<Monitor>(i)), &brvd_bold_14, &st_txt_, 292, y + 2, 280, 18);
        ready_since_[i] = text(p, pg, "--", &brvd_bold_14, &st_muted_, 586, y + 2, 96, 18);
        ready_cycle_[i] = text(p, pg, "--", &brvd_bold_14, &st_muted_, 690, y + 2, 88, 18);
    }
}

void View::build_settings(lv_obj_t* p) {
    constexpr int pg = 4;
    text(p, pg, "Settings", &brvd_bold_22, &st_txt_, 16, 6, 300, 26);
    card(p, 16, 40, 372, 320);
    text(p, pg, "CONNECTIVITY", &brvd_bold_14, &st_muted_, 30, 50, 200, 16);
    const char* names[] = {"Adapter", "Bluetooth manager", "Wi-Fi", "Data source"};
    for (int i = 0; i < 4; ++i) {
        const int y = 76 + i * 56;
        if (i > 0) box(p, 30, y - 6, 344, 1, &st_line_);
        text(p, pg, names[i], &brvd_bold_16, &st_txt_, 30, y + 12, 170, 20);
    }
    text(p, pg, "Vgate iCar Pro BLE", &brvd_bold_14, &st_muted_, 204, 76 + 14, 170, 18, LV_TEXT_ALIGN_RIGHT);
    bluetooth_button_ = button(p, 274, 76 + 56 + 4, 100, 36, "OPEN", &brvd_bold_16);
    lv_obj_add_event_cb(bluetooth_button_, bluetooth_event, LV_EVENT_CLICKED, this);
    text(p, pg, "NOT IMPLEMENTED", &brvd_bold_14, &st_muted_, 204, 76 + 112 + 14, 170, 18, LV_TEXT_ALIGN_RIGHT);
    source_value_ = text(p, pg, "--", &brvd_bold_14, &st_txt_, 204, 76 + 168 + 14, 170, 18, LV_TEXT_ALIGN_RIGHT);
    card(p, 400, 40, 384, 320);
    text(p, pg, "DISPLAY AND SYSTEM", &brvd_bold_14, &st_muted_, 414, 50, 240, 16);
    const char* right_names[] = {"Theme", "Resolution", "Storage", "Time", "Build"};
    const char* right_values[] = {"", "800 x 480", "Not connected", "Unverified", "UX5 prototype"};
    for (int i = 0; i < 5; ++i) {
        const int y = 76 + i * 56;
        if (i > 0) box(p, 414, y - 6, 356, 1, &st_line_);
        text(p, pg, right_names[i], &brvd_bold_16, &st_txt_, 414, y + 12, 150, 20);
        if (i > 0) text(p, pg, right_values[i], &brvd_bold_16, &st_txt_, 570, y + 12, 200, 20, LV_TEXT_ALIGN_RIGHT);
    }
    for (int i = 0; i < 2; ++i) {
        theme_buttons_[i] = button(p, 594 + i * 92, 76 + 4, 84, 36, i == 0 ? "DARK" : "LIGHT", &brvd_bold_14);
        theme_context_[i] = {this, i};
        lv_obj_add_style(theme_buttons_[i], &st_fill_, LV_STATE_CHECKED);
        lv_obj_add_event_cb(theme_buttons_[i], theme_event, LV_EVENT_CLICKED, &theme_context_[i]);
    }
}

lv_obj_t* View::button(lv_obj_t* parent, int x, int y, int w, int h, const char* caption, const lv_font_t* font) {
    auto* object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_pos(object, x, y); lv_obj_set_size(object, w, h);
    lv_obj_add_style(object, &st_button_, 0);
    lv_obj_add_flag(object, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    auto* label = lv_label_create(object);
    lv_label_set_text(label, caption);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    const int lh = lv_font_get_line_height(font);
    lv_obj_set_pos(label, 0, (h - 2 - lh) / 2); lv_obj_set_size(label, w - 2, lh);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    labels_.push_back({label, x + 1, y + kHeader + 1 + (h - 2 - lh) / 2, w - 2, lh, 4});
    return object;
}

void View::apply_palette() {
    const auto& c = palette(theme_);
    lv_style_set_bg_color(&st_bg_, color(c.bg));
    lv_style_set_bg_color(&st_card_, color(c.panel)); lv_style_set_border_color(&st_card_, color(c.line));
    lv_style_set_bg_color(&st_line_, color(c.line));
    lv_style_set_text_color(&st_txt_, color(c.text));
    lv_style_set_text_color(&st_muted_, color(c.muted));
    lv_style_set_text_color(&st_accent_, color(c.accent));
    lv_style_set_text_color(&st_warn_, color(c.warn));
    lv_style_set_bg_color(&st_track_, color(c.line));
    lv_style_set_bg_color(&st_fill_, color(c.accent));
    lv_style_set_text_color(&st_nav_idle_, color(c.muted));
    lv_style_set_bg_color(&st_nav_on_, color(c.panel)); lv_style_set_text_color(&st_nav_on_, color(c.accent));
    lv_style_set_bg_color(&st_backing_, color(c.photo_back));
    lv_style_set_bg_color(&st_dot_, color(c.accent));
    lv_style_set_bg_color(&st_button_, color(c.panel)); lv_style_set_border_color(&st_button_, color(c.line));
    for (auto* style : {&st_bg_, &st_card_, &st_line_, &st_txt_, &st_muted_, &st_accent_, &st_warn_, &st_track_, &st_fill_,
                        &st_nav_idle_, &st_nav_on_, &st_backing_, &st_dot_, &st_button_})
        lv_obj_report_style_change(style);
    // Segmented buttons: checked uses accent fill, so their captions switch to the background colour.
    for (int i = 0; i < 2; ++i) {
        const bool on = static_cast<int>(theme_) == i;
        if (theme_buttons_[i]) {
            if (on) lv_obj_add_state(theme_buttons_[i], LV_STATE_CHECKED); else lv_obj_remove_state(theme_buttons_[i], LV_STATE_CHECKED);
            lv_obj_set_style_text_color(lv_obj_get_child(theme_buttons_[i], 0), color(on ? c.bg : c.muted), 0);
        }
    }
    if (bluetooth_button_) lv_obj_set_style_text_color(lv_obj_get_child(bluetooth_button_, 0), color(c.accent), 0);
}

void View::tone(lv_obj_t* object, Tone t, bool current) {
    const auto& c = palette(theme_);
    unsigned value = c.text;
    if (!current) value = c.muted;
    else if (t == Tone::Accent) value = c.accent;
    else if (t == Tone::Warn) value = c.warn;
    else if (t == Tone::Danger) value = c.danger;
    else if (t == Tone::Muted) value = c.muted;
    lv_obj_set_style_text_color(object, color(value), 0);
}
void View::apply_metric(Metric& m, const Field& field) {
    set_text(m.value, field.text.data());
    tone(m.value, field.tone, field.current);
    set_text(m.tag, state_tag(field));
    tone(m.tag, abnormal(field) ? Tone::Warn : Tone::Muted, true);
}
void View::apply_row(lv_obj_t* label, const Field& field) {
    const bool has_text = std::strcmp(field.text.data(), "--") != 0;
    const char* shown = field.current || has_text ? field.text.data() :
                        abnormal(field) ? state_tag(field) : "--";
    set_text(label, shown);
    tone(label, abnormal(field) ? Tone::Warn : field.tone, field.current);
}

void View::set_page(Page page) {
    page_ = page;
    for (std::size_t i = 0; i < pages_.size(); ++i) {
        if (i == static_cast<std::size_t>(page)) lv_obj_remove_flag(pages_[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(pages_[i], LV_OBJ_FLAG_HIDDEN);
        if (i == static_cast<std::size_t>(page)) lv_obj_add_state(nav_[i], LV_STATE_CHECKED);
        else lv_obj_remove_state(nav_[i], LV_STATE_CHECKED);
    }
}
void View::set_theme(Theme theme) {
    theme_ = theme;
    apply_palette();
    if (have_model_) update(model_);
}

void View::update(const Model& m) {
    model_ = m; have_model_ = true;
    set_text(source_badge_, m.source_badge); set_text(ble_badge_, m.ble_badge); set_text(obd_badge_, m.obd_badge);
    apply_metric(coolant_, m.coolant); apply_metric(voltage_, m.voltage); apply_metric(load_, m.load);
    apply_metric(trip_, m.trip_km); apply_metric(drive_time_, m.drive_time); apply_metric(fuel_rate_, m.fuel_rate);
    set_text(speed_, m.speed.text.data()); tone(speed_, m.speed.tone, m.speed.current);
    set_text(speed_tag_, state_tag(m.speed)); tone(speed_tag_, abnormal(m.speed) ? Tone::Warn : Tone::Muted, true);
    set_text(rpm_, m.rpm.text.data()); tone(rpm_, Tone::Accent, m.rpm.current);
    set_text(rpm_tag_, state_tag(m.rpm)); tone(rpm_tag_, abnormal(m.rpm) ? Tone::Warn : Tone::Muted, true);
    lv_obj_set_width(rpm_fill_, 336 * m.rpm.ratio / 10000);
    set_text(connection_, m.connection_text.data()); set_text(engine_, m.engine_text.data()); set_text(data_, m.data_text.data());
    tone(connection_, Tone::Normal, m.connected); tone(engine_, Tone::Normal, m.rpm.current); tone(data_, Tone::Normal, m.connected);

    apply_row(vin_, m.vin);
    for (std::size_t i = 0; i < kVehicleRows; ++i) apply_row(vehicle_values_[i], m.vehicle_rows[i]);

    apply_metric(distance_, m.distance); apply_metric(journey_time_, m.journey_time); apply_metric(avg_speed_, m.avg_speed);
    apply_row(fuel_used_, m.fuel_used); apply_row(avg_consumption_, m.avg_consumption); apply_row(moving_time_, m.moving_time);

    apply_row(mil_, m.mil); apply_row(dtc_, m.dtc);
    apply_row(warmups_, m.warmups); apply_row(dist_clear_, m.dist_since_clear); apply_row(fuel_system_, m.fuel_system);
    apply_row(stft_, m.stft); apply_row(ltft_, m.ltft);
    for (std::size_t i = 0; i < kMonitorCount; ++i) {
        apply_row(ready_since_[i], m.ready_since_clear[i]); apply_row(ready_cycle_[i], m.ready_this_cycle[i]);
    }
    set_text(source_value_, m.source_badge);
}

void View::nav_event(lv_event_t* event) {
    auto* context = static_cast<NavContext*>(lv_event_get_user_data(event));
    context->view->set_page(static_cast<Page>(context->index));
}
void View::theme_event(lv_event_t* event) {
    auto* context = static_cast<NavContext*>(lv_event_get_user_data(event));
    context->view->set_theme(context->index == 0 ? Theme::Dark : Theme::Light);
}
void View::bluetooth_event(lv_event_t* event) {
    auto* view = static_cast<View*>(lv_event_get_user_data(event));
    if (view->bluetooth_cb_) view->bluetooth_cb_(view->bluetooth_ctx_);
}

bool View::bounds_ok() const {
    struct Box { int x, y, w, h; const char* text; };
    std::vector<Box> boxes;
    boxes.reserve(labels_.size());
    bool ok = true;
    for (const auto& label : labels_) {
        if (label.page >= 0 && label.page != static_cast<int>(page_)) continue;
        const char* value = lv_label_get_text(label.object);
        lv_point_t size{};
        lv_text_get_size(&size, value, lv_obj_get_style_text_font(label.object, LV_PART_MAIN), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (size.x > label.w || size.y > label.h || label.x < 0 || label.y < 0 || label.x + label.w > 800 || label.y + label.h > 480) {
            std::fprintf(stderr, "TEXT_LIMIT '%s' actual=%dx%d box=%d,%d,%d,%d\n", value, static_cast<int>(size.x), static_cast<int>(size.y), label.x, label.y, label.w, label.h);
            ok = false;
        }
        if (!*value) continue;
        const auto align = lv_obj_get_style_text_align(label.object, LV_PART_MAIN);
        const int dx = align == LV_TEXT_ALIGN_CENTER ? (label.w - size.x) / 2 : align == LV_TEXT_ALIGN_RIGHT ? label.w - size.x : 0;
        boxes.push_back({label.x + dx, label.y, size.x, size.y, value});
    }
    for (std::size_t i = 0; i < boxes.size(); ++i)
        for (std::size_t j = i + 1; j < boxes.size(); ++j) {
            const auto a = boxes[i], b = boxes[j];
            if (a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h) {
                std::fprintf(stderr, "TEXT_OVERLAP '%s' / '%s'\n", a.text, b.text);
                ok = false;
            }
        }
    return ok;
}
static unsigned count_tree(lv_obj_t* object) {
    unsigned total = 1;
    for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i) total += count_tree(lv_obj_get_child(object, i));
    return total;
}
unsigned View::object_count() const { return count_tree(root_); }
}
