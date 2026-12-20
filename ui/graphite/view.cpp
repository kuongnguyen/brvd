#include "view.hpp"
#include "assets/brvd_icons.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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
constexpr int kAlertPage = static_cast<int>(Page::Count);          // pseudo page id for the Alerts panel labels
constexpr int kTrackX = 216, kTrackY = 304, kTrackW = 368;         // RPM track on the Drive page (mid + 28, top + 292)
Tone level_tone(Level level, Tone base) noexcept { return level == Level::Alarm ? Tone::Danger : level == Level::Caution ? Tone::Warn : base; }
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
    labels_.push_back({label, x, y + (page >= 0 ? kHeader : 0), w, h, page, build_group_});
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
lv_obj_t* View::icon(lv_obj_t* parent, const lv_image_dsc_t* src, int x, int y, lv_style_t* style) {
    auto* img = lv_image_create(parent);
    lv_image_set_src(img, src);
    lv_obj_set_pos(img, x, y);
    lv_obj_add_style(img, style, 0);
    lv_obj_remove_flag(img, LV_OBJ_FLAG_CLICKABLE);
    return img;
}
lv_obj_t* View::card(lv_obj_t* parent, int x, int y, int w, int h) { return box(parent, x, y, w, h, &st_card_); }
View::Metric View::metric(lv_obj_t* parent, int page, int x, int y, int w, int h, const char* name, const char* unit,
                          bool with_bar, const lv_image_dsc_t* ic) {
    card(parent, x, y, w, h);
    const bool tall = h >= 100;
    const int pad = w <= 170 ? 8 : 12;
    const int ulen = unit ? static_cast<int>(std::strlen(unit)) : 0;
    const int unit_w = ulen == 0 ? 0 :
                       w <= 170 ? (ulen <= 1 ? 16 : ulen <= 2 ? 26 : 28) :
                                  (ulen <= 1 ? 20 : ulen <= 2 ? 28 : ulen <= 5 ? 44 : 70);
    int tx = x + pad;
    int tw = w - 2 * pad - unit_w;
    if (ic) {
        icon(parent, ic, x + pad, y + 8, &st_icon_muted_);
        const int shift = w <= 170 ? 18 : 20;
        tx += shift;
        tw -= shift;
    }
    text(parent, page, name, &brvd_bold_14, &st_muted_, tx, y + 8, tw, 18);
    if (unit && *unit) text(parent, page, unit, &brvd_bold_14, &st_muted_, x + w - pad - unit_w, y + 8, unit_w, 18, LV_TEXT_ALIGN_RIGHT);
    Metric m;
    m.value = text(parent, page, "--", &brvd_bold_28, &st_txt_, x + pad, y + (tall ? 30 : 26), w - 2 * pad, 34);
    if (tall) {
        m.tag = text(parent, page, "", &brvd_bold_14, &st_warn_, x + pad, y + 68, w - 2 * pad, 18, LV_TEXT_ALIGN_LEFT);
    } else {
        m.tag = text(parent, page, "", &brvd_bold_14, &st_warn_, x + w - 12 - 126, y + 36, 126, 16, LV_TEXT_ALIGN_RIGHT);
    }
    if (with_bar) {
        m.bar_w = w - 2 * pad;
        box(parent, x + pad, y + h - 16, m.bar_w, 6, &st_track_);
        m.bar = box(parent, x + pad, y + h - 16, 0, 6, &st_fill_);
    }
    return m;
}

View::View(lv_obj_t* screen) : screen_(screen) {
    labels_.reserve(160);
    for (auto* style : {&st_bg_, &st_card_, &st_hero_card_, &st_line_, &st_txt_, &st_muted_, &st_accent_, &st_warn_,
                        &st_track_, &st_fill_, &st_nav_idle_, &st_nav_on_, &st_backing_, &st_dot_, &st_button_,
                        &st_icon_muted_, &st_icon_accent_})
        lv_style_init(style);
    lv_style_set_image_recolor_opa(&st_icon_muted_, LV_OPA_COVER);
    lv_style_set_image_recolor_opa(&st_icon_accent_, LV_OPA_COVER);
    lv_style_set_bg_opa(&st_bg_, LV_OPA_COVER);
    lv_style_set_bg_opa(&st_card_, LV_OPA_COVER); lv_style_set_border_width(&st_card_, 1); lv_style_set_radius(&st_card_, kCardRadius);
    lv_style_set_bg_opa(&st_hero_card_, LV_OPA_COVER); lv_style_set_border_width(&st_hero_card_, 1); lv_style_set_radius(&st_hero_card_, kCardRadius);
    lv_style_set_bg_opa(&st_line_, LV_OPA_COVER);
    lv_style_set_bg_opa(&st_track_, LV_OPA_COVER); lv_style_set_radius(&st_track_, 4);
    lv_style_set_bg_opa(&st_fill_, LV_OPA_COVER); lv_style_set_radius(&st_fill_, 4);
    lv_style_set_bg_opa(&st_nav_idle_, LV_OPA_TRANSP); lv_style_set_radius(&st_nav_idle_, 8);
    lv_style_set_bg_opa(&st_nav_on_, LV_OPA_COVER);
    lv_style_set_bg_opa(&st_backing_, LV_OPA_COVER); lv_style_set_radius(&st_backing_, 10);
    lv_style_set_bg_opa(&st_dot_, LV_OPA_COVER); lv_style_set_radius(&st_dot_, LV_RADIUS_CIRCLE);
    lv_style_set_bg_opa(&st_button_, LV_OPA_COVER); lv_style_set_radius(&st_button_, 8); lv_style_set_border_width(&st_button_, 1);

    lv_obj_add_style(screen_, &st_bg_, 0);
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
    // Stop gesture bubbling at root_ so LV_EVENT_GESTURE lands here instead of escaping to screen_/NULL.
    // Also track press/drag displacement directly so GT911 duplicate polls never reset mid-swipe.
    lv_obj_remove_flag(root_, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(root_, gesture_event, LV_EVENT_GESTURE, this);
    lv_obj_add_event_cb(root_, swipe_event, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(root_, swipe_event, LV_EVENT_PRESSING, this);
    lv_obj_add_event_cb(root_, swipe_event, LV_EVENT_RELEASED, this);
    apply_palette();
    set_page(Page::Drive);
    set_health_tab(HealthTab::Codes);
    update(Model{});
}
View::~View() {
    if (root_) lv_obj_delete(root_);
    for (auto* style : {&st_bg_, &st_card_, &st_hero_card_, &st_line_, &st_txt_, &st_muted_, &st_accent_, &st_warn_,
                        &st_track_, &st_fill_, &st_nav_idle_, &st_nav_on_, &st_backing_, &st_dot_, &st_button_,
                        &st_icon_muted_, &st_icon_accent_})
        lv_style_reset(style);
}

void View::build_header() {
    header_.build(root_, theme_);
}
void View::build_nav() {
    static const lv_image_dsc_t* const kNavIcons[] = {
        &brvd_nav_drive, &brvd_nav_vehicle, &brvd_nav_journeys, &brvd_nav_health, &brvd_nav_settings};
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
        nav_icons_[i] = icon(button, kNavIcons[i], (147 - 20) / 2, 4, &st_icon_muted_);
        // Label is a child so it inherits the button's state colour; absolute box is recorded for bounds.
        auto* label = lv_label_create(button);
        lv_label_set_text(label, kPageNames[i]);
        lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
        lv_obj_set_pos(label, 0, 27); lv_obj_set_size(label, 147, 18);
        lv_obj_set_style_text_font(label, &brvd_bold_14, 0);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        labels_.push_back({label, x, y + 27, 147, 18, -1});
    }
}

void View::build_drive(lv_obj_t* p) {
    constexpr int pg = 0;
    const int left = 16, mid = 188, right = 624, top = 12, side_w = 160, side_h = 109, hero_w = 424, hero_h = 347;
    coolant_ = metric(p, pg, left, top, side_w, side_h, "COOLANT", "\xC2\xB0" "C", true, &brvd_ic_coolant);
    voltage_ = metric(p, pg, left, top + 119, side_w, side_h, "ECU VOLTAGE", "V", true, &brvd_ic_voltage);
    load_ = metric(p, pg, left, top + 238, side_w, side_h, "ENGINE LOAD", "%", true, &brvd_ic_speed);
    trip_ = metric(p, pg, right, top, side_w, side_h, "TRIP", "km", false, &brvd_ic_route);
    drive_time_ = metric(p, pg, right, top + 119, side_w, side_h, "DRIVE TIME", "", false, &brvd_ic_clock);
    fuel_rate_ = metric(p, pg, right, top + 238, side_w, side_h, "FUEL (EST.)", "L/h", false, &brvd_ic_fuel);

    // Hero speedometer card: 270 degree dial (135..405 deg, 0..200 km/h) + RPM bar below.
    box(p, mid, top, hero_w, hero_h, &st_hero_card_);
    icon(p, &brvd_ic_speed, mid + 14, top + 10, &st_icon_muted_);
    text(p, pg, "VEHICLE SPEED", &brvd_bold_14, &st_muted_, mid + 34, top + 10, 130, 18);
    speed_tag_ = text(p, pg, "", &brvd_bold_14, &st_warn_, mid + hero_w - 14 - 130, top + 10, 130, 18, LV_TEXT_ALIGN_RIGHT);

    const int cx = mid + hero_w / 2, cy = top + 152;
    speed_arc_ = lv_arc_create(p);
    lv_obj_set_pos(speed_arc_, cx - 132, cy - 132);
    lv_obj_set_size(speed_arc_, 264, 264);
    lv_arc_set_rotation(speed_arc_, 135);
    lv_arc_set_bg_angles(speed_arc_, 0, 270);
    lv_arc_set_range(speed_arc_, 0, 10000);
    lv_arc_set_value(speed_arc_, 0);
    lv_obj_remove_style(speed_arc_, nullptr, LV_PART_KNOB);
    lv_obj_remove_flag(speed_arc_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(speed_arc_, 12, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(speed_arc_, true, LV_PART_MAIN);
    lv_obj_set_style_arc_width(speed_arc_, 12, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(speed_arc_, true, LV_PART_INDICATOR);

    speed_scale_ = lv_scale_create(p);
    lv_obj_set_pos(speed_scale_, cx - 116, cy - 116);
    lv_obj_set_size(speed_scale_, 232, 232);
    lv_scale_set_mode(speed_scale_, LV_SCALE_MODE_ROUND_INNER);
    lv_scale_set_rotation(speed_scale_, 135);
    lv_scale_set_angle_range(speed_scale_, 270);
    lv_scale_set_range(speed_scale_, 0, 200);
    lv_scale_set_total_tick_count(speed_scale_, 11);
    lv_scale_set_major_tick_every(speed_scale_, 2);
    lv_scale_set_label_show(speed_scale_, true);
    lv_obj_remove_flag(speed_scale_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_opa(speed_scale_, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_length(speed_scale_, 6, LV_PART_ITEMS);
    lv_obj_set_style_line_width(speed_scale_, 1, LV_PART_ITEMS);
    lv_obj_set_style_length(speed_scale_, 10, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(speed_scale_, 2, LV_PART_INDICATOR);
    lv_obj_set_style_text_font(speed_scale_, &brvd_bold_14, LV_PART_INDICATOR);
    lv_obj_set_style_pad_radial(speed_scale_, 4, LV_PART_INDICATOR);

    speed_ = text(p, pg, "--", &brvd_bold_88, &st_txt_, cx - 90, cy - 40, 180, 72, LV_TEXT_ALIGN_CENTER);
    text(p, pg, "km/h", &brvd_bold_16, &st_muted_, cx - 60, cy + 38, 120, 22, LV_TEXT_ALIGN_CENTER);
    rpm_tag_ = text(p, pg, "", &brvd_bold_14, &st_warn_, cx - 80, top + 266, 160, 18, LV_TEXT_ALIGN_CENTER);

    const int bar_x = mid + 28, bar_y = top + 292, bar_w = hero_w - 56;
    box(p, bar_x, bar_y, bar_w, 8, &st_track_);
    rpm_fill_ = box(p, bar_x, bar_y, 0, 8, &st_fill_);
    zone_caution_ = box(p, bar_x, bar_y + 11, 0, 4, &st_line_);     // threshold zones under the bar (positions set in update)
    zone_alarm_ = box(p, bar_x, bar_y + 11, 0, 4, &st_line_);
    limit_ = text(p, pg, "LIMIT 80", &brvd_bold_14, &st_muted_, mid + 14, top + 30, 110, 16);
    text(p, pg, "0", &brvd_bold_14, &st_muted_, bar_x, bar_y + 16, 32, 18);
    text(p, pg, "8K", &brvd_bold_14, &st_muted_, bar_x + bar_w - 32, bar_y + 16, 32, 18, LV_TEXT_ALIGN_RIGHT);
    rpm_ = text(p, pg, "--", &brvd_bold_22, &st_accent_, cx - 120, bar_y + 14, 120, 26, LV_TEXT_ALIGN_RIGHT);
    text(p, pg, "RPM", &brvd_bold_16, &st_muted_, cx + 8, bar_y + 18, 52, 20);
}

void View::build_vehicle(lv_obj_t* p) {
    constexpr int pg = 1;
    icon(p, &brvd_ic_car, 16, 10, &st_icon_accent_);
    text(p, pg, "My Vehicle", &brvd_bold_22, &st_txt_, 38, 6, 200, 26);
    vehicle_docs_badge_ = text(p, pg, "", &brvd_bold_14, &st_warn_, 256, 10, 144, 24, LV_TEXT_ALIGN_RIGHT);
    lv_obj_set_style_pad_top(vehicle_docs_badge_, 4, 0);
    card(p, 16, 40, 384, 320);
    icon(p, &brvd_ic_car, 30, 50, &st_icon_muted_);
    text(p, pg, "VEHICLE PROFILE", &brvd_bold_14, &st_muted_, 50, 50, 200, 16);
    text(p, pg, "Honda BR-V", &brvd_bold_22, &st_txt_, 30, 68, 340, 26);
    backing_ = box(p, 28, 102, 360, 183, &st_backing_);
    auto* image = lv_image_create(p);
    lv_image_set_src(image, &brvd_car_photo);
    lv_obj_set_pos(image, 38, 108);
    lv_obj_remove_flag(image, LV_OBJ_FLAG_CLICKABLE);
    text(p, pg, "VIN", &brvd_bold_14, &st_muted_, 30, 296, 40, 18);
    vin_ = text(p, pg, "--", &brvd_bold_16, &st_txt_, 72, 294, 316, 20);
    vehicle_console_line_ = text(p, pg, "PROFILE: OWNER-CONFIGURED", &brvd_bold_14, &st_muted_, 30, 322, 356, 24);
    lv_obj_set_style_pad_top(vehicle_console_line_, 4, 0);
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
    icon(p, &brvd_ic_route, 16, 10, &st_icon_accent_);
    text(p, pg, "Journeys", &brvd_bold_22, &st_txt_, 38, 6, 280, 26);
    journey_summary_ = text(p, pg, "NO SAVED TRIPS", &brvd_bold_14, &st_muted_, 440, 12, 344, 18, LV_TEXT_ALIGN_RIGHT);
    distance_ = metric(p, pg, 16, 40, 248, 84, "DISTANCE", "km", false, &brvd_ic_route);
    journey_time_ = metric(p, pg, 276, 40, 248, 84, "DRIVE TIME", "", false, &brvd_ic_clock);
    avg_fuel_ = metric(p, pg, 536, 40, 248, 84, "AVG FUEL (EST.)", "L/100km", false, &brvd_ic_fuel);

    // Left card: 7-slot bar chart (tap a bar to inspect that trip) + pager. Slots are 48 px wide touch targets.
    card(p, 16, 136, 372, 224);
    icon(p, &brvd_ic_route, 30, 146, &st_icon_muted_);
    text(p, pg, "RECENT TRIPS - KM", &brvd_bold_14, &st_muted_, 50, 146, 220, 16);
    journey_empty_ = text(p, pg, "", &brvd_bold_16, &st_warn_, 30, 196, 280, 20);
    journey_hint_ = text(p, pg, "", &brvd_bold_14, &st_muted_, 30, 220, 280, 16);
    for (std::size_t i = 0; i < kJourneySlots; ++i) {
        const int x = 22 + static_cast<int>(i) * 50;
        auto* slot = lv_obj_create(p);
        lv_obj_remove_style_all(slot);
        lv_obj_set_pos(slot, x, 172); lv_obj_set_size(slot, 48, 122);
        lv_obj_add_flag(slot, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(slot, LV_OBJ_FLAG_SCROLLABLE);
        journey_context_[i] = {this, static_cast<int>(i)};
        lv_obj_add_event_cb(slot, journey_event, LV_EVENT_CLICKED, &journey_context_[i]);
        journey_buttons_[i] = slot;
        journey_bar_[i] = box(p, x + 12, 253, 24, 3, &st_fill_);
        journey_value_[i] = text(p, pg, "", &brvd_bold_14, &st_txt_, x, 258, 48, 16, LV_TEXT_ALIGN_CENTER);
        journey_label_[i] = text(p, pg, "", &brvd_bold_14, &st_muted_, x, 276, 48, 16, LV_TEXT_ALIGN_CENTER);
    }
    box(p, 22, 256, 350, 1, &st_line_);
    journey_buttons_[kJourneyOlder] = button(p, 28, 298, 56, 48, "<", &brvd_bold_22, pg);
    journey_range_ = text(p, pg, "", &brvd_bold_14, &st_muted_, 86, 314, 132, 16, LV_TEXT_ALIGN_CENTER);
    journey_buttons_[kJourneyNewer] = button(p, 220, 298, 56, 48, ">", &brvd_bold_22, pg);
    journey_buttons_[kJourneyLive] = button(p, 294, 298, 82, 48, "LIVE", &brvd_bold_16, pg);
    for (int a = kJourneyOlder; a <= kJourneyLive; ++a) {
        journey_context_[static_cast<std::size_t>(a)] = {this, a};
        lv_obj_add_event_cb(journey_buttons_[static_cast<std::size_t>(a)], journey_event, LV_EVENT_CLICKED,
                            &journey_context_[static_cast<std::size_t>(a)]);
    }

    // Right card: details of the selected trip (live by default).
    card(p, 400, 136, 384, 224);
    journey_title_ = text(p, pg, "", &brvd_bold_14, &st_muted_, 414, 142, 228, 24);
    lv_obj_set_style_pad_top(journey_title_, 4, 0);
    journey_status_ = text(p, pg, "", &brvd_bold_14, &st_accent_, 644, 142, 126, 24, LV_TEXT_ALIGN_RIGHT);
    lv_obj_set_style_pad_top(journey_status_, 4, 0);
    for (std::size_t i = 0; i < kJourneyRows; ++i) {
        const int y = 172 + static_cast<int>(i) * 36;
        if (i > 0) box(p, 414, y - 3, 356, 1, &st_line_);
        text(p, pg, kJourneyRowNames[i], &brvd_bold_14, &st_txt_, 414, y + 8, 138, 18);
        journey_rows_[i] = text(p, pg, "--", &brvd_bold_16, &st_txt_, 554, y + 7, 152, 20, LV_TEXT_ALIGN_RIGHT);
        text(p, pg, kJourneyRowUnits[i], &brvd_bold_14, &st_muted_, 710, y + 9, 70, 18);
    }
}

void View::set_history(const JourneyHistory* history) {
    history_ = history;
    refresh_journeys();
}
void View::refresh_journeys() {
    if (!have_model_) return;
    journeys_ = present_journeys(history_, model_, journey_sel_, journey_off_);
    if (journeys_.live_selected) journey_sel_ = 0;
    const auto& j = journeys_;
    const auto& c = palette(theme_);
    apply_metric(distance_, j.distance); apply_metric(journey_time_, j.drive_time); apply_metric(avg_fuel_, j.avg_fuel);
    set_text(journey_summary_, j.summary.data());
    if (web_cfg_.valid && !j.live_selected) {
        const char* web_name = web_cfg_.find_trip_name(journey_sel_);
        if (web_name) {
            char tbuf[64]{};
            std::snprintf(tbuf, sizeof tbuf, "#%lu %s", static_cast<unsigned long>(journey_sel_), web_name);
            set_text(journey_title_, tbuf);
        } else {
            set_text(journey_title_, j.title.data());
        }
    } else {
        set_text(journey_title_, j.title.data());
    }
    set_text(journey_status_, j.status.data());
    tone(journey_status_, j.status_tone, true);
    set_text(journey_range_, j.range.data());
    for (std::size_t i = 0; i < kJourneyRows; ++i) apply_row(journey_rows_[i], j.rows[i]);
    if (web_cfg_.valid && web_cfg_.fuel_factor_k > 0.2f && std::fabs(web_cfg_.fuel_factor_k - 1.0f) > 0.005f) {
        const double kf = static_cast<double>(web_cfg_.fuel_factor_k);
        if (j.rows[2].current) {
            const double raw_l = std::strtod(j.rows[2].text.data(), nullptr);
            if (raw_l > 0.0) {
                const double cal_l = raw_l * kf;
                char buf[24]{};
                std::snprintf(buf, sizeof buf, "%.2f", cal_l);
                set_text(journey_rows_[2], buf);
                if (web_cfg_.fuel_price_vnd > 0) {
                    const unsigned long cost = static_cast<unsigned long>(cal_l * web_cfg_.fuel_price_vnd + 0.5);
                    std::snprintf(buf, sizeof buf, "~%lu đ", cost);
                    set_text(journey_status_, buf);
                    tone(journey_status_, Tone::Accent, true);
                }
            }
        }
        if (j.rows[3].current) {
            const double raw_l100 = std::strtod(j.rows[3].text.data(), nullptr);
            if (raw_l100 > 0.0) {
                char buf[24]{};
                std::snprintf(buf, sizeof buf, "%.1f", raw_l100 * kf);
                set_text(journey_rows_[3], buf);
                set_text(avg_fuel_.value, buf);
                tone(avg_fuel_.value, Tone::Accent, true);
                std::snprintf(buf, sizeof buf, "k=%.2f", kf);
                set_text(avg_fuel_.tag, buf);
                tone(avg_fuel_.tag, Tone::Accent, true);
            }
        }
    }
    set_text(journey_empty_, j.history_empty ? "NO SAVED TRIPS YET" : "");
    set_text(journey_hint_, j.history_empty ? "Saved after a 0.2 km LIVE drive" : "");
    for (std::size_t i = 0; i < kJourneySlots; ++i) {
        const auto& bar = j.bars[i];
        auto* slot = journey_buttons_[i];
        if (bar.present) { lv_obj_remove_flag(slot, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(journey_bar_[i], LV_OBJ_FLAG_HIDDEN); }
        else { lv_obj_add_flag(slot, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(journey_bar_[i], LV_OBJ_FLAG_HIDDEN); }
        const int height = bar.present ? std::max(3, bar.ratio * 76 / 10000) : 3;
        lv_obj_set_pos(journey_bar_[i], 22 + static_cast<int>(i) * 50 + 12, 256 - height);
        lv_obj_set_height(journey_bar_[i], height);
        lv_obj_set_style_bg_color(journey_bar_[i], color(bar.selected ? c.accent : c.muted), 0);
        set_text(journey_value_[i], bar.present ? bar.value.data() : "");
        set_text(journey_label_[i], bar.present ? bar.label.data() : "");
        tone(journey_value_[i], bar.selected ? Tone::Accent : Tone::Normal, true);
        tone(journey_label_[i], bar.selected ? Tone::Accent : Tone::Muted, true);
    }
    const bool states[] = {j.can_older, j.can_newer, !j.live_selected || journey_off_ > 0};
    for (int k = 0; k < 3; ++k) {
        auto* button = journey_buttons_[static_cast<std::size_t>(kJourneyOlder + k)];
        if (states[k]) lv_obj_remove_state(button, LV_STATE_DISABLED); else lv_obj_add_state(button, LV_STATE_DISABLED);
        lv_obj_set_style_text_color(lv_obj_get_child(button, 0), color(states[k] ? c.accent : c.muted), 0);
    }
}
void View::journey_action(int action) {
    if (action >= 0 && action < static_cast<int>(kJourneySlots)) {
        const auto& bar = journeys_.bars[static_cast<std::size_t>(action)];
        if (!bar.present) return;
        journey_sel_ = bar.id;
    } else if (action == kJourneyOlder) ++journey_off_;
    else if (action == kJourneyNewer) --journey_off_;
    else if (action == kJourneyLive) { journey_sel_ = 0; journey_off_ = 0; }
    else return;
    refresh_journeys();
}
void View::journey_event(lv_event_t* event) {
    auto* context = static_cast<NavContext*>(lv_event_get_user_data(event));
    context->view->journey_action(context->index);
}

void View::build_health(lv_obj_t* p) {
    constexpr int pg = 3;
    build_group_ = -1;
    icon(p, &brvd_ic_heart, 16, 14, &st_icon_accent_);
    text(p, pg, "Vehicle Health", &brvd_bold_22, &st_txt_, 38, 10, 174, 26);
    health_docs_badge_ = text(p, pg, "", &brvd_bold_14, &st_warn_, 218, 12, 114, 24);
    lv_obj_set_style_pad_top(health_docs_badge_, 4, 0);
    // Unified SAVE LOG now lives in Settings (saves J1 + H1 + Vgate logs together).
    static const char* const kTabs[] = {"CODES", "READY", "ENGINE", "DOCS"};
    for (std::size_t i = 0; i < 4; ++i) {
        health_buttons_[i] = button(p, 336 + static_cast<int>(i) * 112, 0, 104, 48, kTabs[i], &brvd_bold_16, pg);
        lv_obj_add_style(health_buttons_[i], &st_fill_, LV_STATE_CHECKED);
        health_context_[i] = {this, static_cast<int>(i)};
        lv_obj_add_event_cb(health_buttons_[i], health_event, LV_EVENT_CLICKED, &health_context_[i]);
    }
    for (std::size_t g = 0; g < health_group_.size(); ++g) {
        auto* group = lv_obj_create(p);
        lv_obj_remove_style_all(group);
        lv_obj_set_pos(group, 0, 0); lv_obj_set_size(group, 800, kContent);
        lv_obj_remove_flag(group, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(group, LV_OBJ_FLAG_SCROLLABLE);
        health_group_[g] = group;
        build_group_ = static_cast<int>(g);
        if (g == 0) build_health_codes(group);
        else if (g == 1) build_health_ready(group);
        else if (g == 2) build_health_engine(group);
        else build_health_docs(group);
    }
    build_group_ = -1;
}

void View::build_health_codes(lv_obj_t* g) {
    constexpr int pg = 3;
    card(g, 16, 56, 768, 304);
    icon(g, &brvd_ic_heart, 30, 66, &st_icon_muted_);
    text(g, pg, "MIL / CODES (READ ONLY)", &brvd_bold_14, &st_muted_, 50, 66, 220, 16);
    icon(g, &brvd_ic_alert, 294, 66, &st_icon_muted_);
    text(g, pg, "STORED TROUBLE CODES (MODE 03)", &brvd_bold_14, &st_muted_, 314, 66, 340, 16);
    text(g, pg, "MIL", &brvd_bold_14, &st_muted_, 30, 96, 60, 16);
    mil_ = text(g, pg, "--", &brvd_bold_28, &st_txt_, 30, 114, 110, 34);
    text(g, pg, "CODES", &brvd_bold_14, &st_muted_, 150, 96, 80, 16);
    dtc_ = text(g, pg, "--", &brvd_bold_28, &st_txt_, 150, 114, 100, 34);
    dtc_status_ = text(g, pg, "", &brvd_bold_16, &st_txt_, 30, 164, 240, 20);
    text(g, pg, "READ ONLY, NEVER CLEARED", &brvd_bold_14, &st_muted_, 30, 322, 240, 16);
    box(g, 278, 70, 1, 280, &st_line_);
    for (std::size_t i = 0; i < kDtcPerPage; ++i) {
        const int col = static_cast<int>(i % 2), row = static_cast<int>(i / 2);
        const int x = 294 + col * 242, y = 92 + row * 56;
        if (col == 0 && row > 0) dtc_dividers_[static_cast<std::size_t>(row - 1)] = box(g, 294, y - 4, 474, 1, &st_line_);
        dtc_code_[i] = text(g, pg, "", &brvd_bold_22, &st_txt_, x, y + 10, 104, 28);
        dtc_category_[i] = text(g, pg, "", &brvd_bold_14, &st_muted_, x + 108, y + 16, 124, 18);
    }
    dtc_message_ = text(g, pg, "", &brvd_bold_22, &st_txt_, 294, 148, 474, 28, LV_TEXT_ALIGN_CENTER);
    dtc_reason_ = text(g, pg, "", &brvd_bold_14, &st_muted_, 294, 184, 474, 16, LV_TEXT_ALIGN_CENTER);
    health_buttons_[4] = button(g, 294, 298, 56, 48, "<", &brvd_bold_22, pg);
    dtc_range_ = text(g, pg, "", &brvd_bold_14, &st_muted_, 358, 314, 150, 16, LV_TEXT_ALIGN_CENTER);
    health_buttons_[5] = button(g, 516, 298, 56, 48, ">", &brvd_bold_22, pg);
    for (int a = 4; a <= 5; ++a) {
        health_context_[static_cast<std::size_t>(a)] = {this, a};
        lv_obj_add_event_cb(health_buttons_[static_cast<std::size_t>(a)], health_event, LV_EVENT_CLICKED,
                            &health_context_[static_cast<std::size_t>(a)]);
    }
}

void View::build_health_ready(lv_obj_t* g) {
    constexpr int pg = 3;
    card(g, 16, 56, 768, 304);
    icon(g, &brvd_ic_heart, 30, 66, &st_icon_muted_);
    text(g, pg, "READINESS (MODE 01, READ ONLY)", &brvd_bold_14, &st_muted_, 50, 66, 260, 16);
    ready_summary_ = text(g, pg, "--", &brvd_bold_14, &st_accent_, 318, 66, 160, 16);
    text(g, pg, "SINCE CLEAR", &brvd_bold_14, &st_muted_, 500, 66, 120, 16, LV_TEXT_ALIGN_RIGHT);
    text(g, pg, "THIS CYCLE", &brvd_bold_14, &st_muted_, 640, 66, 130, 16, LV_TEXT_ALIGN_RIGHT);
    for (std::size_t i = 0; i < kMonitorCount; ++i) {
        const int y = 90 + static_cast<int>(i) * 24;
        box(g, 30, y - 3, 740, 1, &st_line_);
        text(g, pg, monitor_name(static_cast<Monitor>(i)), &brvd_bold_14, &st_txt_, 30, y + 2, 440, 18);
        ready_since_[i] = text(g, pg, "--", &brvd_bold_14, &st_muted_, 500, y + 2, 120, 18, LV_TEXT_ALIGN_RIGHT);
        ready_cycle_[i] = text(g, pg, "--", &brvd_bold_14, &st_muted_, 640, y + 2, 130, 18, LV_TEXT_ALIGN_RIGHT);
    }
}

void View::build_health_engine(lv_obj_t* g) {
    constexpr int pg = 3;
    warmups_ = metric(g, pg, 16, 56, 248, 144, "WARM-UPS SINCE CLR", "", false, &brvd_ic_coolant);
    dist_clear_ = metric(g, pg, 276, 56, 248, 144, "DISTANCE SINCE CLR", "km", false, &brvd_ic_route);
    dist_mil_ = metric(g, pg, 536, 56, 248, 144, "DISTANCE, MIL ON", "km", false, &brvd_ic_alert);
    fuel_system_ = metric(g, pg, 16, 212, 248, 144, "FUEL SYSTEM B1", "", false, &brvd_ic_fuel);
    stft_ = metric(g, pg, 276, 212, 248, 144, "SHORT-TERM TRIM B1", "%", false, &brvd_ic_speed);
    ltft_ = metric(g, pg, 536, 212, 248, 144, "LONG-TERM TRIM B1", "%", false, &brvd_ic_speed);
}

void View::build_health_docs(lv_obj_t* g) {
    constexpr int pg = 3;
    auto pad_vi = [](lv_obj_t* lbl) { lv_obj_set_style_pad_top(lbl, 5, 0); return lbl; };
    // Left card: Registration & Insurance expiry
    card(g, 16, 56, 372, 304);
    icon(g, &brvd_ic_alert, 30, 66, &st_icon_muted_);
    pad_vi(text(g, pg, "GIẤY TỜ (TỪ WEB)", &brvd_bold_14, &st_muted_, 50, 61, 280, 26));

    pad_vi(text(g, pg, "ĐĂNG KIỂM + PHÍ ĐB", &brvd_bold_16, &st_txt_, 30, 94, 280, 28));
    docs_insp_date_ = pad_vi(text(g, pg, "--", &brvd_bold_22, &st_txt_, 30, 124, 186, 36));
    docs_insp_days_ = pad_vi(text(g, pg, "--", &brvd_bold_14, &st_muted_, 216, 130, 158, 28, LV_TEXT_ALIGN_RIGHT));
    box(g, 30, 174, 344, 1, &st_line_);

    pad_vi(text(g, pg, "HỢP ĐỒNG BẢO HIỂM", &brvd_bold_16, &st_txt_, 30, 186, 280, 28));
    docs_ins_date_ = pad_vi(text(g, pg, "--", &brvd_bold_22, &st_txt_, 30, 216, 186, 36));
    docs_ins_days_ = pad_vi(text(g, pg, "--", &brvd_bold_14, &st_muted_, 216, 222, 158, 28, LV_TEXT_ALIGN_RIGHT));
    box(g, 30, 268, 344, 1, &st_line_);

    docs_odo_line_ = pad_vi(text(g, pg, "ODO đồng bộ: --", &brvd_bold_14, &st_muted_, 30, 280, 344, 26));
    pad_vi(text(g, pg, "Lưu cache NVS · dùng offline (không VIN)", &brvd_bold_14, &st_muted_, 30, 314, 344, 26));

    // Right card: Maintenance countdowns & calibrated fuel
    card(g, 400, 56, 384, 304);
    icon(g, &brvd_ic_route, 414, 66, &st_icon_muted_);
    pad_vi(text(g, pg, "BẢO DƯỠNG (TỪ WEB)", &brvd_bold_14, &st_muted_, 434, 61, 290, 26));

    pad_vi(text(g, pg, "Thay dầu 5,000 km", &brvd_bold_16, &st_txt_, 414, 94, 200, 28));
    docs_oil_rem_ = pad_vi(text(g, pg, "--", &brvd_bold_16, &st_muted_, 614, 94, 156, 28, LV_TEXT_ALIGN_RIGHT));
    box(g, 414, 134, 356, 10, &st_track_);
    docs_oil_bar_ = box(g, 414, 134, 0, 10, &st_fill_);

    box(g, 414, 174, 356, 1, &st_line_);
    pad_vi(text(g, pg, "Đảo lốp / phanh 10k", &brvd_bold_16, &st_txt_, 414, 186, 210, 28));
    docs_tire_rem_ = pad_vi(text(g, pg, "--", &brvd_bold_16, &st_muted_, 624, 186, 146, 28, LV_TEXT_ALIGN_RIGHT));
    box(g, 414, 226, 356, 10, &st_track_);
    docs_tire_bar_ = box(g, 414, 226, 0, 10, &st_fill_);

    box(g, 414, 268, 356, 1, &st_line_);
    docs_fuel_line_ = pad_vi(text(g, pg, "Hiệu chỉnh xăng: --", &brvd_bold_14, &st_muted_, 414, 280, 356, 26));
    pad_vi(text(g, pg, "Cập nhật trong Cost Management trên Web", &brvd_bold_14, &st_muted_, 414, 314, 356, 26));
}

void View::set_health_tab(HealthTab tab) {
    health_tab_ = tab;
    for (std::size_t i = 0; i < health_group_.size(); ++i) {
        if (i == static_cast<std::size_t>(tab)) lv_obj_remove_flag(health_group_[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(health_group_[i], LV_OBJ_FLAG_HIDDEN);
    }
    refresh_health();
}
void View::refresh_health() {
    const auto& c = palette(theme_);
    for (std::size_t i = 0; i < 4; ++i) segment(health_buttons_[i], i == static_cast<std::size_t>(health_tab_));
    refresh_web_overlays();
    if (!have_model_) return;
    const auto& m = model_;
    const int listed = m.dtc_list_ok ? m.dtc_listed : 0;
    const int per = static_cast<int>(kDtcPerPage);
    const int pages = std::max(1, (listed + per - 1) / per);
    dtc_page_ = std::clamp(dtc_page_, 0, pages - 1);
    static const char* const kCategory[] = {"Powertrain", "Chassis", "Body", "Network"};
    for (int i = 0; i < per; ++i) {
        const int index = dtc_page_ * per + i;
        const auto cell = static_cast<std::size_t>(i);
        if (index < listed) {
            const auto& code = m.dtc_codes[static_cast<std::size_t>(index)];
            const char* kind = code[0] == 'P' ? kCategory[0] : code[0] == 'C' ? kCategory[1] : code[0] == 'B' ? kCategory[2] : kCategory[3];
            set_text(dtc_code_[cell], code.data());
            set_text(dtc_category_[cell], kind);
            tone(dtc_code_[cell], Tone::Warn, true);
        } else { set_text(dtc_code_[cell], ""); set_text(dtc_category_[cell], ""); }
    }
    for (auto* div : dtc_dividers_) {
        if (!div) continue;
        if (listed > 0) lv_obj_remove_flag(div, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(div, LV_OBJ_FLAG_HIDDEN);
    }
    set_text(dtc_status_, m.dtc_state.text.data());
    tone(dtc_status_, m.dtc_state.tone, m.dtc_state.current);
    if (!m.dtc_list_ok) {
        set_text(dtc_message_, "CODE LIST UNAVAILABLE"); tone(dtc_message_, Tone::Warn, true);
        set_text(dtc_reason_, m.dtc_reason);
    } else if (listed == 0) {
        set_text(dtc_message_, "NO STORED CODES"); tone(dtc_message_, Tone::Accent, true);
        set_text(dtc_reason_, "The ECU reported no stored trouble codes (Mode 03)");
    } else { set_text(dtc_message_, ""); set_text(dtc_reason_, ""); }
    char range[40];
    if (listed > 0) std::snprintf(range, sizeof range, "%d-%d OF %d", dtc_page_ * per + 1, std::min(listed, (dtc_page_ + 1) * per), listed);
    else range[0] = '\0';
    set_text(dtc_range_, range);
    const bool states[] = {dtc_page_ > 0, dtc_page_ + 1 < pages};
    for (int k = 0; k < 2; ++k) {
        auto* button = health_buttons_[static_cast<std::size_t>(4 + k)];
        if (states[k]) lv_obj_remove_state(button, LV_STATE_DISABLED); else lv_obj_add_state(button, LV_STATE_DISABLED);
        lv_obj_set_style_text_color(lv_obj_get_child(button, 0), color(states[k] ? c.accent : c.muted), 0);
    }
    set_text(ready_summary_, m.ready_summary.text.data());
    tone(ready_summary_, m.ready_summary.tone, m.ready_summary.current);
}
void View::health_action(int action) {
    if (action >= 0 && action < 4) { set_health_tab(static_cast<HealthTab>(action)); return; }
    if (action == 4) --dtc_page_; else if (action == 5) ++dtc_page_; else return;
    refresh_health();
}
void View::health_event(lv_event_t* event) {
    auto* context = static_cast<NavContext*>(lv_event_get_user_data(event));
    context->view->health_action(context->index);
}

void View::build_settings(lv_obj_t* p) {
    constexpr int pg = 4;
    icon(p, &brvd_ic_sliders, 16, 10, &st_icon_accent_);
    text(p, pg, "Settings", &brvd_bold_22, &st_txt_, 38, 6, 180, 26);
    settings_web_value_ = text(p, pg, "", &brvd_bold_14, &st_muted_, 240, 8, 544, 24, LV_TEXT_ALIGN_RIGHT);
    lv_obj_set_style_pad_top(settings_web_value_, 4, 0);
    card(p, 16, 40, 372, 320);
    icon(p, &brvd_ic_ble, 30, 50, &st_icon_muted_);
    text(p, pg, "CONNECTIVITY", &brvd_bold_14, &st_muted_, 50, 50, 200, 16);
    const char* names[] = {"Adapter", "Bluetooth manager", "Wi-Fi", "Data source", "Speed/RPM alerts"};
    for (int i = 0; i < 5; ++i) {
        const int y = 76 + i * 56;
        if (i > 0) box(p, 30, y - 6, 344, 1, &st_line_);
        text(p, pg, names[i], &brvd_bold_16, &st_txt_, 30, y + 12, i == 2 ? 64 : 170, 20);
    }
    text(p, pg, "Vgate iCar Pro BLE", &brvd_bold_14, &st_muted_, 204, 76 + 14, 170, 18, LV_TEXT_ALIGN_RIGHT);
    bluetooth_button_ = button(p, 274, 76 + 56 + 4, 100, 36, "OPEN", &brvd_bold_16);
    lv_obj_add_event_cb(bluetooth_button_, bluetooth_event, LV_EVENT_CLICKED, this);
    wifi_value_ = text(p, pg, "Disconnected", &brvd_bold_14, &st_muted_, 98, 76 + 112 + 14, 168, 18, LV_TEXT_ALIGN_RIGHT);
    wifi_button_ = button(p, 274, 76 + 112 + 4, 100, 36, "OPEN", &brvd_bold_16);
    lv_obj_add_event_cb(wifi_button_, wifi_event, LV_EVENT_CLICKED, this);
    source_value_ = text(p, pg, "--", &brvd_bold_14, &st_txt_, 204, 76 + 168 + 14, 170, 18, LV_TEXT_ALIGN_RIGHT);
    alert_buttons_[static_cast<std::size_t>(AlertAction::Open)] = button(p, 274, 76 + 224 + 4, 100, 36, "OPEN", &brvd_bold_16);
    card(p, 400, 40, 384, 320);
    icon(p, &brvd_ic_sliders, 414, 50, &st_icon_muted_);
    text(p, pg, "DISPLAY AND SYSTEM", &brvd_bold_14, &st_muted_, 434, 50, 240, 16);
    const char* right_names[] = {"Theme", "Brightness", "Screen sleep", "Storage", "Time", "Build"};
    const char* right_values[] = {"", "", "", "Not connected", "Unverified", "UX5 prototype"};
    for (int i = 0; i < 6; ++i) {
        const int y = 72 + i * 46;
        if (i > 0) box(p, 414, y - 2, 356, 1, &st_line_);
        text(p, pg, right_names[i], &brvd_bold_16, &st_txt_, 414, y + 10, i == 3 ? 84 : 150, 20);
        if (i == 3) {
            storage_value_ = text(p, pg, right_values[i], &brvd_bold_14, &st_txt_, 502, y + 12, 166, 18, LV_TEXT_ALIGN_RIGHT);
            storage_save_button_ = button(p, 676, y + 4, 94, 34, "SAVE LOG", &brvd_bold_14);
            lv_obj_add_event_cb(storage_save_button_, storage_save_event, LV_EVENT_CLICKED, this);
        } else if (i == 5) {
            ota_value_ = text(p, pg, right_values[i], &brvd_bold_14, &st_muted_, 502, y + 12, 166, 18, LV_TEXT_ALIGN_RIGHT);
            ota_button_ = button(p, 676, y + 4, 94, 34, "UPDATE", &brvd_bold_14);
            lv_obj_add_flag(ota_button_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_event_cb(ota_button_, ota_event, LV_EVENT_CLICKED, this);
        } else if (i == 4) {
            time_value_ = text(p, pg, right_values[i], &brvd_bold_16, &st_txt_, 570, y + 10, 200, 20, LV_TEXT_ALIGN_RIGHT);
        }
    }
    for (int i = 0; i < 2; ++i) {
        theme_buttons_[i] = button(p, 594 + i * 92, 76, 84, 34, i == 0 ? "DARK" : "LIGHT", &brvd_bold_14);
        theme_context_[i] = {this, i};
        lv_obj_add_style(theme_buttons_[i], &st_fill_, LV_STATE_CHECKED);
        lv_obj_add_event_cb(theme_buttons_[i], theme_event, LV_EVENT_CLICKED, &theme_context_[i]);
    }
    brightness_buttons_[0] = button(p, 594, 122, 48, 34, "-", &brvd_bold_16);
    brightness_value_ = text(p, pg, "50%", &brvd_bold_16, &st_txt_, 646, 129, 72, 20, LV_TEXT_ALIGN_CENTER);
    brightness_buttons_[1] = button(p, 722, 122, 48, 34, "+", &brvd_bold_16);
    for (int i = 0; i < 2; ++i) {
        brightness_context_[i] = {this, i == 0 ? -static_cast<int>(kBrightnessStep) : static_cast<int>(kBrightnessStep)};
        lv_obj_add_event_cb(brightness_buttons_[i], brightness_event, LV_EVENT_CLICKED, &brightness_context_[i]);
    }
    sleep_buttons_[0] = button(p, 594, 168, 48, 34, "-", &brvd_bold_16);
    sleep_value_ = text(p, pg, "3m", &brvd_bold_16, &st_txt_, 646, 175, 72, 20, LV_TEXT_ALIGN_CENTER);
    sleep_buttons_[1] = button(p, 722, 168, 48, 34, "+", &brvd_bold_16);
    for (int i = 0; i < 2; ++i) {
        sleep_context_[i] = {this, i == 0 ? -1 : +1};
        lv_obj_add_event_cb(sleep_buttons_[i], sleep_event, LV_EVENT_CLICKED, &sleep_context_[i]);
    }
    {
        const auto index = static_cast<std::size_t>(AlertAction::Open);
        alert_context_[index] = {this, static_cast<int>(index)};
        lv_obj_add_event_cb(alert_buttons_[index], alert_event, LV_EVENT_CLICKED, &alert_context_[index]);
    }
    build_alerts(p);   // last (panel stacks above every other Settings control)
}

void View::build_alerts(lv_obj_t* settings_page) {
    constexpr int pg = kAlertPage;
    alerts_panel_ = lv_obj_create(settings_page);
    lv_obj_remove_style_all(alerts_panel_);
    lv_obj_set_pos(alerts_panel_, 0, 0); lv_obj_set_size(alerts_panel_, 800, kContent);
    lv_obj_add_style(alerts_panel_, &st_bg_, 0);
    lv_obj_remove_flag(alerts_panel_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(alerts_panel_, LV_OBJ_FLAG_HIDDEN);
    auto* p = alerts_panel_;
    text(p, pg, "Alerts", &brvd_bold_22, &st_txt_, 16, 6, 200, 26);
    auto make = [&](AlertAction action, int x, int y, int w, int h, const char* caption) {
        auto* b = button(p, x, y, w, h, caption, &brvd_bold_16, pg);
        lv_obj_add_style(b, &st_fill_, LV_STATE_CHECKED);
        const auto index = static_cast<std::size_t>(action);
        alert_context_[index] = {this, static_cast<int>(index)};
        lv_obj_add_event_cb(b, alert_event, LV_EVENT_CLICKED, &alert_context_[index]);
        alert_buttons_[index] = b;
    };
    make(AlertAction::Back, 684, 2, 100, 34, "BACK");
    const int rows[] = {44, 100, 156, 212, 268};
    const char* names[] = {"Alerts", "Speed limit", "RPM amber", "RPM red", "Cold engine"};
    for (int i = 0; i < 5; ++i) {
        if (i > 0) box(p, 16, rows[i] - 4, 768, 1, &st_line_);
        text(p, pg, names[i], &brvd_bold_16, &st_txt_, 16, rows[i] + 14, 180, 20);
    }
    make(AlertAction::Enable, 540, rows[0] + 4, 84, 40, "ON");
    make(AlertAction::Cold, 540, rows[4] + 4, 84, 40, "ON");
    text(p, pg, "Below 60 C: amber 2500, red 3500", &brvd_bold_14, &st_muted_, 200, rows[4] + 16, 330, 18);
    for (int i = 0; i < 5; ++i) {
        char caption[8]; std::snprintf(caption, sizeof caption, "%d", kSpeedPresets[i]);
        make(static_cast<AlertAction>(static_cast<int>(AlertAction::Preset0) + i), 200 + i * 64, rows[1] + 4, 60, 40, caption);
    }
    const AlertAction minus[] = {AlertAction::SpeedMinus, AlertAction::CautionMinus, AlertAction::AlarmMinus};
    const AlertAction plus[] = {AlertAction::SpeedPlus, AlertAction::CautionPlus, AlertAction::AlarmPlus};
    lv_obj_t** values[] = {&alert_speed_value_, &alert_caution_value_, &alert_alarm_value_};
    const char* units[] = {"km/h", "RPM", "RPM"};
    for (int i = 0; i < 3; ++i) {
        const int y = rows[i + 1];
        make(minus[i], 540, y + 4, 48, 40, "-");
        *values[i] = text(p, pg, "--", &brvd_bold_22, &st_txt_, 592, y + 10, 80, 28, LV_TEXT_ALIGN_CENTER);
        make(plus[i], 676, y + 4, 48, 40, "+");
        text(p, pg, units[i], &brvd_bold_14, &st_muted_, 730, y + 16, 50, 18);
    }
    text(p, pg, "ADVISORY ONLY. THE ORIGINAL INSTRUMENT CLUSTER IS AUTHORITATIVE.", &brvd_bold_14, &st_muted_, 16, 336, 768, 16, LV_TEXT_ALIGN_CENTER);
}
void View::segment(lv_obj_t* object, bool on) {
    if (!object) return;
    if (on) lv_obj_add_state(object, LV_STATE_CHECKED); else lv_obj_remove_state(object, LV_STATE_CHECKED);
    const auto& c = palette(theme_);
    lv_obj_set_style_text_color(lv_obj_get_child(object, 0), color(on ? c.bg : c.muted), 0);
}
void View::refresh_alerts() {
    const auto& c = palette(theme_);
    const auto at = [&](AlertAction a) { return alert_buttons_[static_cast<std::size_t>(a)]; };
    for (auto a : {AlertAction::Open, AlertAction::Back, AlertAction::SpeedMinus, AlertAction::SpeedPlus, AlertAction::CautionMinus,
                   AlertAction::CautionPlus, AlertAction::AlarmMinus, AlertAction::AlarmPlus})
        if (at(a)) lv_obj_set_style_text_color(lv_obj_get_child(at(a), 0), color(c.accent), 0);
    if (!alerts_panel_) return;
    segment(at(AlertAction::Enable), alerts_.enabled);
    set_text(lv_obj_get_child(at(AlertAction::Enable), 0), alerts_.enabled ? "ON" : "OFF");
    segment(at(AlertAction::Cold), alerts_.cold_rule);
    set_text(lv_obj_get_child(at(AlertAction::Cold), 0), alerts_.cold_rule ? "ON" : "OFF");
    for (int i = 0; i < 5; ++i)
        segment(at(static_cast<AlertAction>(static_cast<int>(AlertAction::Preset0) + i)), alerts_.speed_limit_kmh == kSpeedPresets[i]);
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%u", static_cast<unsigned>(alerts_.speed_limit_kmh)); set_text(alert_speed_value_, buffer);
    std::snprintf(buffer, sizeof buffer, "%u", static_cast<unsigned>(alerts_.rpm_caution)); set_text(alert_caution_value_, buffer);
    std::snprintf(buffer, sizeof buffer, "%u", static_cast<unsigned>(alerts_.rpm_alarm)); set_text(alert_alarm_value_, buffer);
}
void View::open_alerts(bool open) {
    alerts_open_ = open;
    if (open) lv_obj_remove_flag(alerts_panel_, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(alerts_panel_, LV_OBJ_FLAG_HIDDEN);
}
void View::set_alerts(const AlertConfig& config) {
    alerts_ = sanitize(config);
    refresh_alerts();
    if (have_model_) update(model_);
}
void View::alert_action(AlertAction action) {
    auto next = alerts_;
    const int index = static_cast<int>(action);
    switch (action) {
    case AlertAction::Open: open_alerts(true); return;
    case AlertAction::Back: open_alerts(false); return;
    case AlertAction::Enable: next.enabled = !next.enabled; break;
    case AlertAction::Cold: next.cold_rule = !next.cold_rule; break;
    case AlertAction::SpeedMinus: if (next.speed_limit_kmh - kSpeedLimitStep >= kSpeedLimitMin) next.speed_limit_kmh -= kSpeedLimitStep; break;
    case AlertAction::SpeedPlus: if (next.speed_limit_kmh + kSpeedLimitStep <= kSpeedLimitMax) next.speed_limit_kmh += kSpeedLimitStep; break;
    case AlertAction::CautionMinus: if (next.rpm_caution - kRpmStep >= kRpmMin) next.rpm_caution -= kRpmStep; break;
    case AlertAction::CautionPlus: if (next.rpm_caution + kRpmStep <= next.rpm_alarm - kRpmStep) next.rpm_caution += kRpmStep; break;
    case AlertAction::AlarmMinus: if (next.rpm_alarm - kRpmStep >= next.rpm_caution + kRpmStep) next.rpm_alarm -= kRpmStep; break;
    case AlertAction::AlarmPlus: if (next.rpm_alarm + kRpmStep <= kRpmScale) next.rpm_alarm += kRpmStep; break;
    default:
        if (index >= static_cast<int>(AlertAction::Preset0) && index <= static_cast<int>(AlertAction::Preset4))
            next.speed_limit_kmh = static_cast<std::uint16_t>(kSpeedPresets[index - static_cast<int>(AlertAction::Preset0)]);
        break;
    }
    if (next == alerts_) return;
    set_alerts(next);
    if (alerts_cb_) alerts_cb_(alerts_ctx_, alerts_);
}
void View::alert_event(lv_event_t* event) {
    auto* context = static_cast<NavContext*>(lv_event_get_user_data(event));
    context->view->alert_action(static_cast<AlertAction>(context->index));
}
void View::brightness_event(lv_event_t* event) {
    auto* context = static_cast<NavContext*>(lv_event_get_user_data(event));
    const int next = std::clamp<int>(static_cast<int>(context->view->brightness_) + context->index,
                                     kMinBrightness, kMaxBrightness);
    if (next == static_cast<int>(context->view->brightness_)) return;
    context->view->set_brightness(static_cast<std::uint8_t>(next));
    if (context->view->brightness_cb_) context->view->brightness_cb_(context->view->brightness_ctx_, context->view->brightness_);
}
void View::sleep_event(lv_event_t* event) {
    auto* context = static_cast<NavContext*>(lv_event_get_user_data(event));
    int pos = 0;
    for (std::size_t i = 0; i < kSleepPresets.size(); ++i)
        if (kSleepPresets[i] == context->view->sleep_minutes_) { pos = static_cast<int>(i); break; }
    const int next = std::clamp<int>(pos + context->index, 0, static_cast<int>(kSleepPresets.size()) - 1);
    if (next == pos) return;
    context->view->set_sleep_minutes(kSleepPresets[static_cast<std::size_t>(next)]);
    if (context->view->sleep_cb_) context->view->sleep_cb_(context->view->sleep_ctx_, context->view->sleep_minutes_);
}

lv_obj_t* View::button(lv_obj_t* parent, int x, int y, int w, int h, const char* caption, const lv_font_t* font, int page) {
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
    labels_.push_back({label, x + 1, y + kHeader + 1 + (h - 2 - lh) / 2, w - 2, lh, page, build_group_});
    return object;
}

void View::apply_palette() {
    const auto& c = palette(theme_);
    lv_style_set_bg_color(&st_bg_, color(c.bg));
    lv_style_set_bg_color(&st_card_, color(c.panel)); lv_style_set_border_color(&st_card_, color(c.line));
    lv_style_set_bg_color(&st_hero_card_, color(c.panel)); lv_style_set_border_color(&st_hero_card_, color(c.accent));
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
    lv_style_set_image_recolor(&st_icon_muted_, color(c.muted));
    lv_style_set_image_recolor(&st_icon_accent_, color(c.accent));
    for (auto* style : {&st_bg_, &st_card_, &st_hero_card_, &st_line_, &st_txt_, &st_muted_, &st_accent_, &st_warn_,
                        &st_track_, &st_fill_, &st_nav_idle_, &st_nav_on_, &st_backing_, &st_dot_, &st_button_,
                        &st_icon_muted_, &st_icon_accent_})
        lv_obj_report_style_change(style);
    for (std::size_t i = 0; i < nav_icons_.size(); ++i)
        if (nav_icons_[i]) lv_obj_set_style_image_recolor(nav_icons_[i], color(i == static_cast<std::size_t>(page_) ? c.accent : c.muted), 0);
    if (speed_arc_) {
        lv_obj_set_style_arc_color(speed_arc_, color(c.line), LV_PART_MAIN);
        lv_obj_set_style_arc_color(speed_arc_, color(c.accent), LV_PART_INDICATOR);
    }
    if (speed_scale_) {
        lv_obj_set_style_line_color(speed_scale_, color(c.muted), LV_PART_ITEMS);
        lv_obj_set_style_line_color(speed_scale_, color(c.muted), LV_PART_INDICATOR);
        lv_obj_set_style_text_color(speed_scale_, color(c.muted), LV_PART_INDICATOR);
    }
    // Segmented buttons: checked uses accent fill, so their captions switch to the background colour.
    for (int i = 0; i < 2; ++i) {
        const bool on = static_cast<int>(theme_) == i;
        if (theme_buttons_[i]) {
            if (on) lv_obj_add_state(theme_buttons_[i], LV_STATE_CHECKED); else lv_obj_remove_state(theme_buttons_[i], LV_STATE_CHECKED);
            lv_obj_set_style_text_color(lv_obj_get_child(theme_buttons_[i], 0), color(on ? c.bg : c.muted), 0);
        }
    }
    if (bluetooth_button_) lv_obj_set_style_text_color(lv_obj_get_child(bluetooth_button_, 0), color(c.accent), 0);
    if (wifi_button_) lv_obj_set_style_text_color(lv_obj_get_child(wifi_button_, 0), color(c.accent), 0);
    if (wifi_value_) lv_obj_set_style_text_color(wifi_value_, color(wifi_connected_ ? c.accent : c.muted), 0);
    if (storage_save_button_) lv_obj_set_style_text_color(lv_obj_get_child(storage_save_button_, 0), color(c.accent), 0);
    if (storage_value_) tone(storage_value_, storage_tone_, true);
    if (ota_button_) lv_obj_set_style_text_color(lv_obj_get_child(ota_button_, 0), color(c.accent), 0);
    if (ota_value_) tone(ota_value_, ota_tone_, true);
    for (auto* b : brightness_buttons_)
        if (b) lv_obj_set_style_text_color(lv_obj_get_child(b, 0), color(c.accent), 0);
    for (auto* b : sleep_buttons_)
        if (b) lv_obj_set_style_text_color(lv_obj_get_child(b, 0), color(c.accent), 0);
    header_.set_theme(theme_);
    refresh_alerts();
    refresh_web_overlays();
}

unsigned View::tone_color(Tone t, bool current) const {
    const auto& c = palette(theme_);
    if (!current) return c.muted;
    return t == Tone::Accent ? c.accent : t == Tone::Warn ? c.warn : t == Tone::Danger ? c.danger : t == Tone::Muted ? c.muted : c.text;
}
void View::tone(lv_obj_t* object, Tone t, bool current) { lv_obj_set_style_text_color(object, color(tone_color(t, current)), 0); }
void View::apply_metric(Metric& m, const Field& field) {
    set_text(m.value, field.text.data());
    tone(m.value, field.tone, field.current);
    set_text(m.tag, state_tag(field));
    tone(m.tag, abnormal(field) ? Tone::Warn : Tone::Muted, true);
    if (m.bar) lv_obj_set_width(m.bar, field.current ? (m.bar_w * field.ratio / 10000) : 0);
}
void View::apply_row(lv_obj_t* label, const Field& field) {
    const bool has_text = std::strcmp(field.text.data(), "--") != 0;
    const char* shown = field.current || has_text ? field.text.data() :
                        abnormal(field) ? state_tag(field) : "--";
    set_text(label, shown);
    tone(label, abnormal(field) ? Tone::Warn : field.tone, field.current);
}

void View::set_header_status(const HeaderStatus& status) {
    external_header_status_ = true;
    header_status_ = status;
    header_.update(header_status_);
}

void View::set_page(Page page) {
    page_ = page;
    if (alerts_open_ && page != Page::Settings) open_alerts(false);
    const auto& c = palette(theme_);
    for (std::size_t i = 0; i < pages_.size(); ++i) {
        const bool active = i == static_cast<std::size_t>(page);
        if (active) lv_obj_remove_flag(pages_[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(pages_[i], LV_OBJ_FLAG_HIDDEN);
        if (active) lv_obj_add_state(nav_[i], LV_STATE_CHECKED);
        else lv_obj_remove_state(nav_[i], LV_STATE_CHECKED);
        if (nav_icons_[i]) lv_obj_set_style_image_recolor(nav_icons_[i], color(active ? c.accent : c.muted), 0);
    }
}
void View::step_page(int delta) {
    const int last = static_cast<int>(Page::Count) - 1;
    const int next = std::clamp(static_cast<int>(page_) + delta, 0, last);
    if (next != static_cast<int>(page_)) set_page(static_cast<Page>(next));
}
void View::set_theme(Theme theme) {
    theme_ = theme;
    apply_palette();
    if (have_model_) update(model_);
}
void View::set_storage_text(const char* value, Tone t) {
    storage_tone_ = t;
    if (storage_value_ && value) {
        set_text(storage_value_, value);
        tone(storage_value_, storage_tone_, true);
    }
}
void View::set_ota_status(const char* value, Tone t, bool show_update_button) {
    ota_tone_ = t;
    if (ota_value_ && value) {
        set_text(ota_value_, value);
        tone(ota_value_, ota_tone_, true);
    }
    if (ota_button_) {
        if (show_update_button) lv_obj_remove_flag(ota_button_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(ota_button_, LV_OBJ_FLAG_HIDDEN);
    }
}
void View::set_web_config(const WebConfig& config) {
    web_cfg_ = config;
    refresh_web_overlays();
    if (have_model_) {
        refresh_journeys();
        if (web_cfg_.valid && web_cfg_.total_odo_km > 0 && !model_.vehicle_rows[0].current && vehicle_values_[0]) {
            char buf[24]{};
            std::snprintf(buf, sizeof buf, "%lu", static_cast<unsigned long>(web_cfg_.total_odo_km));
            set_text(vehicle_values_[0], buf);
            tone(vehicle_values_[0], Tone::Accent, true);
        }
    }
}

void View::refresh_web_overlays() {
    const auto days_tone = [](bool has, int16_t d) {
        if (!has) return Tone::Muted;
        if (d <= 0) return Tone::Danger;
        if (d <= 30) return Tone::Warn;
        return Tone::Accent;
    };
    const auto fmt_days = [](bool has, int16_t d, char* out, std::size_t cap) {
        if (!has) { std::snprintf(out, cap, "--"); return; }
        if (d < 0) std::snprintf(out, cap, "Quá hạn %d ngày", -static_cast<int>(d));
        else if (d == 0) std::snprintf(out, cap, "Hết hạn hôm nay");
        else std::snprintf(out, cap, "Còn %d ngày", static_cast<int>(d));
    };

    const bool overdue = web_cfg_.docs_overdue();
    const bool soon = web_cfg_.docs_soon();
    const char* badge = overdue ? "! GIẤY TỜ" : soon ? "SẮP HẠN" : "";
    const Tone badge_tone = overdue ? Tone::Danger : Tone::Warn;
    if (vehicle_docs_badge_) { set_text(vehicle_docs_badge_, badge); tone(vehicle_docs_badge_, badge_tone, overdue || soon); }
    if (health_docs_badge_) { set_text(health_docs_badge_, badge); tone(health_docs_badge_, badge_tone, overdue || soon); }

    if (vehicle_console_line_) {
        if (web_cfg_.valid && (web_cfg_.has_inspection_due || web_cfg_.has_insurance_due || web_cfg_.has_maint)) {
            char dk[24]{}, bh[24]{}, oil[28]{}, line[96]{};
            if (web_cfg_.has_inspection_due) std::snprintf(dk, sizeof dk, "ĐK %dd", static_cast<int>(web_cfg_.inspection_days));
            else std::snprintf(dk, sizeof dk, "ĐK --");
            if (web_cfg_.has_insurance_due) std::snprintf(bh, sizeof bh, "BH %dd", static_cast<int>(web_cfg_.insurance_days));
            else std::snprintf(bh, sizeof bh, "BH --");
            if (web_cfg_.has_maint) std::snprintf(oil, sizeof oil, "Dầu %ldkm", static_cast<long>(web_cfg_.oil_rem_km));
            else std::snprintf(oil, sizeof oil, "Dầu --");
            std::snprintf(line, sizeof line, "%s  |  %s  |  %s", dk, bh, oil);
            set_text(vehicle_console_line_, line);
            tone(vehicle_console_line_, overdue ? Tone::Danger : soon ? Tone::Warn : Tone::Accent, true);
        } else {
            set_text(vehicle_console_line_, "PROFILE: OWNER-CONFIGURED");
            tone(vehicle_console_line_, Tone::Muted, false);
        }
    }

    if (docs_insp_date_ && docs_insp_days_) {
        char buf[32]{};
        set_text(docs_insp_date_, web_cfg_.has_inspection_due ? web_cfg_.inspection_due : "--");
        fmt_days(web_cfg_.has_inspection_due, web_cfg_.inspection_days, buf, sizeof buf);
        set_text(docs_insp_days_, buf);
        tone(docs_insp_days_, days_tone(web_cfg_.has_inspection_due, web_cfg_.inspection_days), web_cfg_.has_inspection_due);
    }
    if (docs_ins_date_ && docs_ins_days_) {
        char buf[32]{};
        set_text(docs_ins_date_, web_cfg_.has_insurance_due ? web_cfg_.insurance_due : "--");
        fmt_days(web_cfg_.has_insurance_due, web_cfg_.insurance_days, buf, sizeof buf);
        set_text(docs_ins_days_, buf);
        tone(docs_ins_days_, days_tone(web_cfg_.has_insurance_due, web_cfg_.insurance_days), web_cfg_.has_insurance_due);
    }
    if (docs_odo_line_) {
        char buf[48]{};
        if (web_cfg_.valid && web_cfg_.total_odo_km > 0)
            std::snprintf(buf, sizeof buf, "ODO đồng bộ: %lu km", static_cast<unsigned long>(web_cfg_.total_odo_km));
        else
            std::snprintf(buf, sizeof buf, "ODO đồng bộ: --");
        set_text(docs_odo_line_, buf);
    }
    if (docs_oil_rem_ && docs_oil_bar_) {
        char buf[32]{};
        if (web_cfg_.has_maint) {
            std::snprintf(buf, sizeof buf, "Còn %ld km", static_cast<long>(web_cfg_.oil_rem_km));
            set_text(docs_oil_rem_, buf);
            const Tone ot = web_cfg_.oil_rem_km <= 0 ? Tone::Danger : web_cfg_.oil_rem_km <= 500 ? Tone::Warn : Tone::Accent;
            tone(docs_oil_rem_, ot, true);
            lv_obj_set_width(docs_oil_bar_, 356 * web_cfg_.oil_pct / 100);
            lv_obj_set_style_bg_color(docs_oil_bar_, color(tone_color(ot, true)), 0);
        } else {
            set_text(docs_oil_rem_, "--");
            tone(docs_oil_rem_, Tone::Muted, false);
            lv_obj_set_width(docs_oil_bar_, 0);
        }
    }
    if (docs_tire_rem_ && docs_tire_bar_) {
        char buf[32]{};
        if (web_cfg_.has_maint) {
            std::snprintf(buf, sizeof buf, "Còn %ld km", static_cast<long>(web_cfg_.tire_rem_km));
            set_text(docs_tire_rem_, buf);
            const Tone tt = web_cfg_.tire_rem_km <= 0 ? Tone::Danger : web_cfg_.tire_rem_km <= 500 ? Tone::Warn : Tone::Accent;
            tone(docs_tire_rem_, tt, true);
            lv_obj_set_width(docs_tire_bar_, 356 * web_cfg_.tire_pct / 100);
            lv_obj_set_style_bg_color(docs_tire_bar_, color(tone_color(tt, true)), 0);
        } else {
            set_text(docs_tire_rem_, "--");
            tone(docs_tire_rem_, Tone::Muted, false);
            lv_obj_set_width(docs_tire_bar_, 0);
        }
    }
    if (docs_fuel_line_) {
        char buf[64]{};
        if (web_cfg_.valid) {
            std::snprintf(buf, sizeof buf, "Xăng: k=%.2f  |  %lu đ/L",
                          static_cast<double>(web_cfg_.fuel_factor_k),
                          static_cast<unsigned long>(web_cfg_.fuel_price_vnd));
        } else {
            std::snprintf(buf, sizeof buf, "Hiệu chỉnh xăng: chờ đồng bộ");
        }
        set_text(docs_fuel_line_, buf);
    }
    if (settings_web_value_) {
        char buf[80]{};
        if (web_cfg_.valid) {
            std::snprintf(buf, sizeof buf, "WEB  k=%.2f  |  %lu đ/L  |  ODO %lu km",
                          static_cast<double>(web_cfg_.fuel_factor_k),
                          static_cast<unsigned long>(web_cfg_.fuel_price_vnd),
                          static_cast<unsigned long>(web_cfg_.total_odo_km));
            set_text(settings_web_value_, buf);
            tone(settings_web_value_, Tone::Accent, true);
        } else {
            set_text(settings_web_value_, "");
        }
    }
}

void View::ota_event(lv_event_t* event) {
    auto* view = static_cast<View*>(lv_event_get_user_data(event));
    if (view && view->ota_cb_) view->ota_cb_(view->ota_ctx_);
}
void View::set_time_text(const char* value) {
    if (!time_value_ || !value) return;
    if (!external_header_status_) {
        header_status_.time_valid = extract_hm(value, header_status_.time_hm);
        header_.update(header_status_);
    }
    char buf[32]{};
    std::snprintf(buf, sizeof buf, "%s", value);
    const auto* font = lv_obj_get_style_text_font(time_value_, LV_PART_MAIN);
    lv_point_t size{};
    lv_text_get_size(&size, buf, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    std::size_t len = std::strlen(buf);
    while (size.x > 196 && len > 3) {
        --len;
        buf[len - 2] = '.';
        buf[len - 1] = '.';
        buf[len] = '\0';
        lv_text_get_size(&size, buf, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    }
    set_text(time_value_, buf);
}
void View::set_wifi_status(const char* value, bool connected) {
    if (!wifi_value_ || !value) return;
    wifi_connected_ = connected;
    if (!external_header_status_) {
        if (connected) {
            header_status_.wifi = LinkIndicator::Connected;
        } else if (std::strcmp(value, "Unavailable") == 0 || std::strcmp(value, "Starting...") == 0) {
            header_status_.wifi = LinkIndicator::Unavailable;
        } else if (std::strcmp(value, "Connecting...") == 0 || std::strcmp(value, "Scanning...") == 0) {
            header_status_.wifi = LinkIndicator::Connecting;
        } else {
            header_status_.wifi = LinkIndicator::Off;
        }
        header_.update(header_status_);
    }
    char buf[40]{};
    std::snprintf(buf, sizeof buf, "%s", value);
    const auto* font = lv_obj_get_style_text_font(wifi_value_, LV_PART_MAIN);
    lv_point_t size{};
    lv_text_get_size(&size, buf, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    std::size_t len = std::strlen(buf);
    while (size.x > 164 && len > 3) {
        --len;
        buf[len - 2] = '.';
        buf[len - 1] = '.';
        buf[len] = '\0';
        lv_text_get_size(&size, buf, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    }
    set_text(wifi_value_, buf);
    const auto& c = palette(theme_);
    lv_obj_set_style_text_color(wifi_value_, color(connected ? c.accent : c.muted), 0);
}
void View::set_brightness(std::uint8_t percent) {
    const int clamped = std::clamp<int>(percent, kMinBrightness, kMaxBrightness);
    brightness_ = static_cast<std::uint8_t>((clamped / kBrightnessStep) * kBrightnessStep);
    if (brightness_ < kMinBrightness) brightness_ = kMinBrightness;
    if (brightness_value_) {
        char buf[8];
        std::snprintf(buf, sizeof buf, "%u%%", static_cast<unsigned>(brightness_));
        set_text(brightness_value_, buf);
    }
}
std::uint8_t View::sanitize_sleep_minutes(std::uint8_t minutes) noexcept {
    for (auto preset : kSleepPresets)
        if (preset == minutes) return preset;
    return kDefaultSleepMinutes;
}
void View::set_sleep_minutes(std::uint8_t minutes) {
    sleep_minutes_ = sanitize_sleep_minutes(minutes);
    if (sleep_value_) {
        char buf[8];
        if (sleep_minutes_ == 0) std::snprintf(buf, sizeof buf, "OFF");
        else std::snprintf(buf, sizeof buf, "%um", static_cast<unsigned>(sleep_minutes_));
        set_text(sleep_value_, buf);
    }
}

void View::update(const Model& m) {
    model_ = m; have_model_ = true;
    header_status_.source = m.source_badge;
    header_status_.source_tone = m.live ? (m.connected ? Tone::Accent : Tone::Muted) : Tone::Accent;
    if (!external_header_status_) {
        header_status_.ble = m.live ? (m.connected ? LinkIndicator::Connected : LinkIndicator::Off)
                                    : LinkIndicator::Unavailable;
    }
    header_.update(header_status_);
    apply_metric(coolant_, m.coolant); apply_metric(voltage_, m.voltage); apply_metric(load_, m.load);
    apply_metric(trip_, m.trip_km); apply_metric(drive_time_, m.drive_time); apply_metric(fuel_rate_, m.fuel_rate);
    if (web_cfg_.valid && m.fuel_rate.current && web_cfg_.fuel_factor_k > 0.2f &&
        std::fabs(web_cfg_.fuel_factor_k - 1.0f) > 0.005f) {
        const double raw_lh = std::strtod(m.fuel_rate.text.data(), nullptr);
        if (raw_lh > 0.0) {
            char buf[24]{};
            std::snprintf(buf, sizeof buf, "%.1f", raw_lh * static_cast<double>(web_cfg_.fuel_factor_k));
            set_text(fuel_rate_.value, buf);
            std::snprintf(buf, sizeof buf, "k=%.2f", static_cast<double>(web_cfg_.fuel_factor_k));
            set_text(fuel_rate_.tag, buf);
            tone(fuel_rate_.tag, Tone::Accent, true);
        }
    }
    // Alerts: only current data can raise a level; stale/unknown values stay grey and never look "normal".
    const auto speed_t = speed_thresholds(alerts_);
    const auto rpm_t = rpm_thresholds(alerts_, m.coolant.current, m.coolant_c);
    speed_level_ = alerts_.enabled && m.speed.current ? classify(speed_level_, m.speed_kmh, speed_t, kSpeedHysteresis) : Level::Normal;
    rpm_level_ = alerts_.enabled && m.rpm.current ? classify(rpm_level_, m.rpm_value, rpm_t, kRpmHysteresis) : Level::Normal;
    set_text(speed_, m.speed.text.data()); tone(speed_, level_tone(speed_level_, m.speed.tone), m.speed.current);
    set_text(speed_tag_, speed_level_ == Level::Alarm ? "! OVER LIMIT" : state_tag(m.speed));
    tone(speed_tag_, speed_level_ == Level::Alarm ? Tone::Danger : abnormal(m.speed) ? Tone::Warn : Tone::Muted, true);
    if (speed_arc_) lv_arc_set_value(speed_arc_, m.speed.current ? m.speed.ratio : 0);
    set_text(rpm_, m.rpm.text.data()); tone(rpm_, level_tone(rpm_level_, Tone::Accent), m.rpm.current);
    set_text(rpm_tag_, rpm_level_ == Level::Alarm ? "! HIGH RPM" : state_tag(m.rpm));
    tone(rpm_tag_, rpm_level_ == Level::Alarm ? Tone::Danger : abnormal(m.rpm) ? Tone::Warn : Tone::Muted, true);
    lv_obj_set_width(rpm_fill_, kTrackW * m.rpm.ratio / 10000);
    lv_obj_set_style_bg_color(rpm_fill_, color(tone_color(level_tone(rpm_level_, Tone::Accent), m.rpm.current)), 0);
    {
        char limit[24];
        if (alerts_.enabled) std::snprintf(limit, sizeof limit, "LIMIT %u", static_cast<unsigned>(alerts_.speed_limit_kmh));
        else std::snprintf(limit, sizeof limit, "ALERTS OFF");
        set_text(limit_, limit);
        tone(limit_, level_tone(speed_level_, Tone::Muted), true);
        const int a = static_cast<int>(kTrackW * std::clamp(rpm_t.caution / kRpmScale, 0.0, 1.0));
        const int b = static_cast<int>(kTrackW * std::clamp(rpm_t.alarm / kRpmScale, 0.0, 1.0));
        lv_obj_set_pos(zone_caution_, kTrackX + a, kTrackY + 11); lv_obj_set_width(zone_caution_, b - a);
        lv_obj_set_pos(zone_alarm_, kTrackX + b, kTrackY + 11); lv_obj_set_width(zone_alarm_, kTrackW - b);
        lv_obj_set_style_bg_color(zone_caution_, color(palette(theme_).warn), 0);
        lv_obj_set_style_bg_color(zone_alarm_, color(palette(theme_).danger), 0);
        for (auto* zone : {zone_caution_, zone_alarm_}) {
            if (alerts_.enabled) lv_obj_remove_flag(zone, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(zone, LV_OBJ_FLAG_HIDDEN);
        }
    }

    apply_row(vin_, m.vin);
    for (std::size_t i = 0; i < kVehicleRows; ++i) apply_row(vehicle_values_[i], m.vehicle_rows[i]);
    if (!m.vehicle_rows[0].current && web_cfg_.valid && web_cfg_.total_odo_km > 0 && vehicle_values_[0]) {
        char buf[24]{};
        std::snprintf(buf, sizeof buf, "%lu", static_cast<unsigned long>(web_cfg_.total_odo_km));
        set_text(vehicle_values_[0], buf);
        tone(vehicle_values_[0], Tone::Accent, true);
    }
    refresh_web_overlays();

    refresh_journeys();

    apply_row(mil_, m.mil); apply_row(dtc_, m.dtc);
    apply_metric(warmups_, m.warmups); apply_metric(dist_clear_, m.dist_since_clear); apply_metric(fuel_system_, m.fuel_system);
    apply_metric(stft_, m.stft); apply_metric(ltft_, m.ltft); apply_metric(dist_mil_, m.dist_mil);
    for (std::size_t i = 0; i < kMonitorCount; ++i) {
        apply_row(ready_since_[i], m.ready_since_clear[i]); apply_row(ready_cycle_[i], m.ready_this_cycle[i]);
    }
    set_text(source_value_, m.source_badge);
    refresh_health();
}

void View::nav_event(lv_event_t* event) {
    auto* context = static_cast<NavContext*>(lv_event_get_user_data(event));
    context->view->set_page(static_cast<Page>(context->index));
}
void View::theme_event(lv_event_t* event) {
    auto* context = static_cast<NavContext*>(lv_event_get_user_data(event));
    context->view->set_theme(context->index == 0 ? Theme::Dark : Theme::Light);
}
void View::gesture_event(lv_event_t* event) {
    auto* view = static_cast<View*>(lv_event_get_user_data(event));
    if (view->swipe_fired_) return;
    const auto direction = lv_indev_get_gesture_dir(lv_event_get_indev(event));
    // Swipe left reveals the next page, swipe right the previous one.
    if (direction == LV_DIR_LEFT) { view->swipe_fired_ = true; view->step_page(+1); }
    else if (direction == LV_DIR_RIGHT) { view->swipe_fired_ = true; view->step_page(-1); }
}
void View::swipe_event(lv_event_t* event) {
    auto* view = static_cast<View*>(lv_event_get_user_data(event));
    auto* indev = lv_indev_active();
    if (!indev) return;
    lv_point_t pt{};
    lv_indev_get_point(indev, &pt);
    const auto code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESSED) {
        view->swipe_start_ = pt;
        view->swipe_active_ = true;
        view->swipe_fired_ = false;
        return;
    }
    if (view->swipe_active_ && !view->swipe_fired_) {
        const int dx = static_cast<int>(pt.x - view->swipe_start_.x);
        const int dy = static_cast<int>(pt.y - view->swipe_start_.y);
        const int adx = dx < 0 ? -dx : dx;
        const int ady = dy < 0 ? -dy : dy;
        if (adx >= 40 && adx * 2 > ady * 3) {
            view->swipe_fired_ = true;
            view->step_page(dx < 0 ? +1 : -1);
        }
    }
    if (code == LV_EVENT_RELEASED) {
        view->swipe_active_ = false;
        view->swipe_fired_ = false;
    }
}
void View::bluetooth_event(lv_event_t* event) {
    auto* view = static_cast<View*>(lv_event_get_user_data(event));
    if (view->bluetooth_cb_) view->bluetooth_cb_(view->bluetooth_ctx_);
}
void View::wifi_event(lv_event_t* event) {
    auto* view = static_cast<View*>(lv_event_get_user_data(event));
    if (view->wifi_cb_) view->wifi_cb_(view->wifi_ctx_);
}
void View::storage_save_event(lv_event_t* event) {
    auto* view = static_cast<View*>(lv_event_get_user_data(event));
    if (view->storage_save_cb_) view->storage_save_cb_(view->storage_save_ctx_);
}

bool View::bounds_ok() const {
    struct Box { int x, y, w, h; const char* text; };
    std::vector<Box> boxes;
    boxes.reserve(labels_.size());
    bool ok = header_.bounds_ok();
    for (const auto& label : labels_) {
        if (label.page == kAlertPage) { if (!(alerts_open_ && page_ == Page::Settings)) continue; }
        else if (label.page >= 0 && (label.page != static_cast<int>(page_) || (label.page == static_cast<int>(Page::Settings) && alerts_open_))) continue;
        const char* value = lv_label_get_text(label.object);
        if (label.group >= 0 && label.page == static_cast<int>(Page::Health) && label.group != static_cast<int>(health_tab_)) continue;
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
