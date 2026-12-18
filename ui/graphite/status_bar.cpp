#include "status_bar.hpp"
#include <cstdio>
#include <cstring>

LV_FONT_DECLARE(brvd_bold_14)
LV_FONT_DECLARE(brvd_bold_16)
LV_IMAGE_DECLARE(brvd_icon_ble);
LV_IMAGE_DECLARE(brvd_icon_ble_off);
LV_IMAGE_DECLARE(brvd_icon_wifi);
LV_IMAGE_DECLARE(brvd_icon_wifi_off);
LV_IMAGE_DECLARE(brvd_icon_clock);

namespace brvd::gfx {
namespace {
constexpr int kIconSize = 18;
constexpr int kIconY = 15;
constexpr int kIconTextGap = 6;
constexpr int kGroupGap = 16;
constexpr int kRightMargin = 784;

lv_color_t hex(unsigned value) { return lv_color_hex(value); }

void set_caption(lv_obj_t* label, const char* value) {
    if (std::strcmp(lv_label_get_text(label), value) != 0) {
        lv_label_set_text(label, value);
    }
}

bool valid_digits_hm(const char* s) noexcept {
    if (!s) return false;
    if (s[0] < '0' || s[0] > '2' || s[1] < '0' || s[1] > '9') return false;
    if (s[2] != ':') return false;
    if (s[3] < '0' || s[3] > '5' || s[4] < '0' || s[4] > '9') return false;
    const int hh = (s[0] - '0') * 10 + (s[1] - '0');
    return hh <= 23;
}

lv_obj_t* make_label(lv_obj_t* parent, const char* initial, const lv_font_t* font, int x, int y, int w, int h) {
    auto* label = lv_label_create(parent);
    lv_label_set_text(label, initial);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, w, h);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
    return label;
}

lv_obj_t* make_icon(lv_obj_t* parent, const lv_image_dsc_t* src) {
    auto* img = lv_image_create(parent);
    lv_image_set_src(img, src);
    lv_obj_set_size(img, kIconSize, kIconSize);
    lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
    lv_obj_remove_flag(img, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(img, LV_OBJ_FLAG_SCROLLABLE);
    return img;
}
} // namespace

bool extract_hm(const char* time_text, std::array<char, 8>& out_hm) noexcept {
    out_hm = {{0}};
    if (!time_text) return false;
    const std::size_t len = std::strlen(time_text);
    const char* hm = nullptr;
    if (len >= 16 && time_text[4] == '-' && time_text[7] == '-' && time_text[10] == ' ' && valid_digits_hm(time_text + 11)) {
        hm = time_text + 11;
    } else if (len == 5 && valid_digits_hm(time_text)) {
        hm = time_text;
    }
    if (!hm) return false;
    std::memcpy(out_hm.data(), hm, 5);
    out_hm[5] = '\0';
    return true;
}

void StatusBar::build(lv_obj_t* parent, Theme theme) {
    theme_ = theme;

    line_ = lv_obj_create(parent);
    lv_obj_remove_style_all(line_);
    lv_obj_set_pos(line_, 0, 47);
    lv_obj_set_size(line_, 800, 1);
    lv_obj_set_style_bg_opa(line_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(line_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(line_, LV_OBJ_FLAG_SCROLLABLE);

    brand_label_ = make_label(parent, "BRVD", &brvd_bold_16, 16, 14, 50, 20);

    dot_ = lv_obj_create(parent);
    lv_obj_remove_style_all(dot_);
    lv_obj_set_pos(dot_, 68, 20);
    lv_obj_set_size(dot_, 8, 8);
    lv_obj_set_style_bg_opa(dot_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(dot_, LV_RADIUS_CIRCLE, 0);
    lv_obj_remove_flag(dot_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(dot_, LV_OBJ_FLAG_SCROLLABLE);

    model_label_ = make_label(parent, "HONDA BR-V", &brvd_bold_14, 86, 16, 108, 18);
    source_label_ = make_label(parent, "SIMULATED", &brvd_bold_14, 202, 16, 98, 18);

    ble_icon_ = make_icon(parent, &brvd_icon_ble_off);
    ble_label_ = make_label(parent, "Unavailable", &brvd_bold_14, 0, 16, 92, 18);

    wifi_icon_ = make_icon(parent, &brvd_icon_wifi_off);
    wifi_label_ = make_label(parent, "Unavailable", &brvd_bold_14, 0, 16, 92, 18);

    time_icon_ = make_icon(parent, &brvd_icon_clock);
    time_label_ = make_label(parent, "Unavailable", &brvd_bold_14, 0, 16, 92, 18);

    refresh();
}

void StatusBar::set_theme(Theme theme) {
    theme_ = theme;
    if (line_) refresh();
}

void StatusBar::update(const HeaderStatus& status) {
    status_ = status;
    if (line_) refresh();
}

void StatusBar::refresh() {
    const auto& c = palette(theme_);
    lv_obj_set_style_bg_color(line_, hex(c.line), 0);
    lv_obj_set_style_text_color(brand_label_, hex(c.text), 0);
    lv_obj_set_style_bg_color(dot_, hex(c.accent), 0);
    lv_obj_set_style_text_color(model_label_, hex(c.muted), 0);

    const char* src = (status_.source && status_.source[0]) ? status_.source : "SIMULATED";
    set_caption(source_label_, src);
    const unsigned src_col = status_.source_tone == Tone::Warn ? c.warn
                           : status_.source_tone == Tone::Muted ? c.muted
                           : status_.source_tone == Tone::Danger ? c.danger
                           : c.accent;
    lv_obj_set_style_text_color(source_label_, hex(src_col), 0);

    box_count_ = 0;
    auto record_label = [&](lv_obj_t* lbl, int x, int y, int h, const char* tag) {
        const char* val = lv_label_get_text(lbl);
        if (!val || !*val) return;
        lv_point_t sz{};
        lv_text_get_size(&sz, val, lv_obj_get_style_text_font(lbl, LV_PART_MAIN), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (box_count_ < boxes_.size()) {
            boxes_[box_count_++] = {x, y, static_cast<int>(sz.x), static_cast<int>(sz.y <= h ? sz.y : sz.y), tag};
        }
    };
    record_label(brand_label_, 16, 14, 20, "BRVD");
    record_label(model_label_, 86, 16, 18, "HONDA BR-V");
    record_label(source_label_, 202, 16, 18, src);

    int cursor = kRightMargin;
    auto place_item = [&](lv_obj_t* icon, const lv_image_dsc_t* dsc, unsigned icon_col,
                          lv_obj_t* label, const char* caption, const lv_font_t* font,
                          int label_y, int label_h, unsigned label_col, const char* tag) {
        lv_image_set_src(icon, dsc);
        lv_obj_set_style_image_recolor(icon, hex(icon_col), 0);
        lv_obj_set_style_text_font(label, font, 0);
        set_caption(label, caption);
        if (caption && caption[0]) {
            lv_obj_remove_flag(label, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_text_color(label, hex(label_col), 0);
            lv_point_t sz{};
            lv_text_get_size(&sz, caption, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            const int tw = static_cast<int>(sz.x) + 2;
            const int lx = cursor - tw;
            lv_obj_set_pos(label, lx, label_y);
            lv_obj_set_size(label, tw, label_h);
            if (box_count_ < boxes_.size()) {
                boxes_[box_count_++] = {lx, label_y, static_cast<int>(sz.x), static_cast<int>(sz.y), caption};
            }
            cursor = lx - kIconTextGap;
        } else {
            lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_size(label, 2, label_h);
        }
        const int ix = cursor - kIconSize;
        lv_obj_set_pos(icon, ix, kIconY);
        if (box_count_ < boxes_.size()) {
            boxes_[box_count_++] = {ix, kIconY, kIconSize, kIconSize, tag};
        }
        cursor = ix - kGroupGap;
    };

    // 3. Time (Giờ) — rightmost slot.
    const bool has_time = status_.time_valid && status_.time_hm[0] != '\0';
    place_item(time_icon_, &brvd_icon_clock, has_time ? c.accent : c.muted,
               time_label_, has_time ? status_.time_hm.data() : "Unavailable",
               has_time ? &brvd_bold_16 : &brvd_bold_14,
               has_time ? 14 : 16, has_time ? 20 : 18,
               has_time ? c.text : c.muted, "time_icon");

    // 2. Wi-Fi — middle slot.
    const lv_image_dsc_t* wifi_dsc = &brvd_icon_wifi_off;
    unsigned wifi_col = c.muted;
    const char* wifi_txt = "";
    switch (status_.wifi) {
    case LinkIndicator::Connected:
        wifi_dsc = &brvd_icon_wifi;
        wifi_col = c.accent;
        wifi_txt = "";
        break;
    case LinkIndicator::Connecting:
        wifi_dsc = &brvd_icon_wifi;
        wifi_col = c.warn;
        wifi_txt = "...";
        break;
    case LinkIndicator::Off:
        wifi_dsc = &brvd_icon_wifi_off;
        wifi_col = c.muted;
        wifi_txt = "";
        break;
    case LinkIndicator::Unavailable:
    case LinkIndicator::PhoneSync:
        wifi_dsc = &brvd_icon_wifi_off;
        wifi_col = c.muted;
        wifi_txt = "Unavailable";
        break;
    }
    place_item(wifi_icon_, wifi_dsc, wifi_col,
               wifi_label_, wifi_txt, &brvd_bold_14, 16, 18, wifi_col, "wifi_icon");

    // 1. BLE — leftmost of the status cluster.
    const lv_image_dsc_t* ble_dsc = &brvd_icon_ble_off;
    unsigned ble_col = c.muted;
    const char* ble_txt = "";
    switch (status_.ble) {
    case LinkIndicator::Connected:
        ble_dsc = &brvd_icon_ble;
        ble_col = c.accent;
        ble_txt = "";
        break;
    case LinkIndicator::PhoneSync:
        ble_dsc = &brvd_icon_ble;
        ble_col = c.warn;
        ble_txt = "PHONE";
        break;
    case LinkIndicator::Connecting:
        ble_dsc = &brvd_icon_ble;
        ble_col = c.warn;
        ble_txt = "...";
        break;
    case LinkIndicator::Off:
        ble_dsc = &brvd_icon_ble_off;
        ble_col = c.muted;
        ble_txt = "";
        break;
    case LinkIndicator::Unavailable:
        ble_dsc = &brvd_icon_ble_off;
        ble_col = c.muted;
        ble_txt = "Unavailable";
        break;
    }
    place_item(ble_icon_, ble_dsc, ble_col,
               ble_label_, ble_txt, &brvd_bold_14, 16, 18, ble_col, "ble_icon");
}

bool StatusBar::bounds_ok() const {
    bool ok = true;
    for (std::size_t i = 0; i < box_count_; ++i) {
        const auto& a = boxes_[i];
        if (a.x < 0 || a.y < 0 || a.x + a.w > 800 || a.y + a.h > 47) {
            std::fprintf(stderr, "HEADER_LIMIT '%s' box=%d,%d,%d,%d\n", a.tag, a.x, a.y, a.w, a.h);
            ok = false;
        }
        for (std::size_t j = i + 1; j < box_count_; ++j) {
            const auto& b = boxes_[j];
            if (a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h) {
                std::fprintf(stderr, "HEADER_OVERLAP '%s' / '%s'\n", a.tag, b.tag);
                ok = false;
            }
        }
    }
    return ok;
}

} // namespace brvd::gfx
