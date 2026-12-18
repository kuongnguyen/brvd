#include "wifi_graphite_view.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>

LV_FONT_DECLARE(brvd_bold_14)
LV_FONT_DECLARE(brvd_bold_16)
LV_FONT_DECLARE(brvd_bold_22)

namespace brvd::wifi {
namespace {

lv_color_t color(unsigned hex) { return lv_color_hex(hex); }
void caption(lv_obj_t* label, const char* value) {
    if (label && value && std::strcmp(lv_label_get_text(label), value) != 0) lv_label_set_text(label, value);
}
void enable(lv_obj_t* object, bool enabled) { if (object) lv_obj_set_state(object, LV_STATE_DISABLED, !enabled); }
void show(lv_obj_t* object, bool visible) { if (object) lv_obj_set_flag(object, LV_OBJ_FLAG_HIDDEN, !visible); }

const char* radio_text(Radio state) {
    switch (state) {
    case Radio::Starting: return "Starting Wi-Fi";
    case Radio::Unavailable: return "Wi-Fi unavailable";
    case Radio::Disabled: return "Disabled";
    case Radio::Ready: return "Ready";
    case Radio::Scanning: return "Scanning...";
    case Radio::ScanFailed: return "Scan failed - tap Scan";
    }
    return "";
}

const char* empty_text(Radio state) {
    switch (state) {
    case Radio::Starting: return "Starting Wi-Fi...";
    case Radio::Unavailable: return "Wi-Fi co-processor unavailable";
    case Radio::Disabled: return "Wi-Fi is OFF";
    case Radio::Scanning: return "Scanning for Wi-Fi networks...";
    case Radio::ScanFailed: return "Scan failed - tap SCAN to retry";
    case Radio::Ready: return "No networks found - tap SCAN";
    }
    return "";
}

const char* security_text(Security sec) {
    switch (sec) {
    case Security::Open: return "OPEN";
    case Security::Secured: return "WPA/WPA2";
    case Security::Enterprise: return "802.1X";
    }
    return "";
}

const char* link_text(Link state) {
    switch (state) {
    case Link::Disconnected: return "Disconnected";
    case Link::Connecting: return "Connecting...";
    case Link::Connected: return "Connected";
    case Link::AuthFailed: return "Wrong password / auth failed";
    case Link::NotFound: return "Network not in range";
    case Link::TimedOut: return "Connection timed out";
    case Link::Failed: return "Connection failed";
    }
    return "";
}

// 4 switchable ASCII keyboard maps (34 buttons each: 10 + 10 + 10 + 4) using only verified 0x20..0x7E glyphs.
const char* const kMapLower[] = {
    "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
    "a", "s", "d", "f", "g", "h", "j", "k", "l", "-", "\n",
    "SHIFT", "z", "x", "c", "v", "b", "n", "m", ".", "DEL", "\n",
    "123", "SPACE", "_", "@", ""
};

const char* const kMapUpper[] = {
    "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
    "A", "S", "D", "F", "G", "H", "J", "K", "L", "-", "\n",
    "CAPS", "Z", "X", "C", "V", "B", "N", "M", ".", "DEL", "\n",
    "123", "SPACE", "_", "@", ""
};

const char* const kMapDigits[] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "-", "/", ":", ";", "(", ")", "$", "&", "@", "\"", "\n",
    "SYM", ".", ",", "?", "!", "'", "+", "=", "*", "DEL", "\n",
    "ABC", "SPACE", "_", "#", ""
};

const char* const kMapSymbols[] = {
    "[", "]", "{", "}", "#", "%", "^", "*", "+", "=", "\n",
    "_", "\\", "|", "~", "<", ">", "$", "&", "@", "\"", "\n",
    "123", ".", ",", "?", "!", "'", "-", "/", ":", "DEL", "\n",
    "ABC", "SPACE", ";", "`", ""
};

} // namespace

GraphiteWifiView::~GraphiteWifiView() {
    std::memset(password_, 0, sizeof(password_));
    if (lv_is_initialized()) {
        if (screen_) lv_obj_delete(screen_);
        if (styles_ready_) {
            for (auto* style : {&st_bg_, &st_card_, &st_line_, &st_txt_, &st_muted_, &st_accent_, &st_button_,
                                &st_pressed_, &st_checked_, &st_primary_, &st_disabled_, &st_dot_})
                lv_style_reset(style);
        }
    }
}

lv_obj_t* GraphiteWifiView::box(lv_obj_t* parent, int x, int y, int w, int h, lv_style_t* style) {
    auto* object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, w, h);
    lv_obj_add_style(object, style, 0);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    return object;
}

lv_obj_t* GraphiteWifiView::text(lv_obj_t* parent, const char* value, const lv_font_t* font, lv_style_t* style,
                                 int x, int y, int w, int h, lv_text_align_t align) {
    auto* label = lv_label_create(parent);
    lv_label_set_text(label, value);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, w, h);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, align, 0);
    lv_obj_add_style(label, style, 0);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
    return label;
}

lv_obj_t* GraphiteWifiView::button(lv_obj_t* parent, int x, int y, int w, int h, const char* label_text,
                                   const lv_font_t* font, bool primary) {
    auto* object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, w, h);
    lv_obj_add_style(object, &st_button_, 0);
    if (primary) lv_obj_add_style(object, &st_primary_, 0);
    lv_obj_add_style(object, &st_pressed_, LV_STATE_PRESSED);
    lv_obj_add_style(object, &st_disabled_, LV_STATE_DISABLED);
    lv_obj_add_flag(object, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    auto* label = lv_label_create(object);
    lv_label_set_text(label, label_text);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    const int line = lv_font_get_line_height(font);
    lv_obj_set_pos(label, 0, (h - 2 - line) / 2);
    lv_obj_set_size(label, w - 2, line);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(object, clicked, LV_EVENT_CLICKED, this);
    return object;
}

void GraphiteWifiView::build_keyboard_panel() {
    keyboard_panel_ = lv_obj_create(screen_);
    lv_obj_remove_style_all(keyboard_panel_);
    lv_obj_set_pos(keyboard_panel_, 0, 48);
    lv_obj_set_size(keyboard_panel_, 800, 372);
    lv_obj_add_style(keyboard_panel_, &st_bg_, 0);
    lv_obj_remove_flag(keyboard_panel_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(keyboard_panel_, LV_OBJ_FLAG_HIDDEN);

    kb_title_ = text(keyboard_panel_, "Password", &brvd_bold_22, &st_txt_, 16, 6, 560, 26);
    show_button_ = button(keyboard_panel_, 586, 4, 94, 34, "SHOW", &brvd_bold_14);
    clear_button_ = button(keyboard_panel_, 688, 4, 96, 34, "CLEAR", &brvd_bold_14);

    box(keyboard_panel_, 16, 44, 768, 46, &st_card_);
    pass_text_ = text(keyboard_panel_, "_", &brvd_bold_16, &st_txt_, 30, 57, 588, 20);
    pass_count_ = text(keyboard_panel_, "8-63 chars", &brvd_bold_14, &st_muted_, 624, 58, 146, 18, LV_TEXT_ALIGN_RIGHT);

    keyboard_ = lv_buttonmatrix_create(keyboard_panel_);
    lv_obj_remove_style_all(keyboard_);
    lv_obj_set_pos(keyboard_, 16, 98);
    lv_obj_set_size(keyboard_, 768, 268);
    lv_obj_set_style_bg_opa(keyboard_, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_pad_all(keyboard_, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_row(keyboard_, 6, LV_PART_MAIN);
    lv_obj_set_style_pad_column(keyboard_, 6, LV_PART_MAIN);
    lv_obj_add_style(keyboard_, &st_button_, LV_PART_ITEMS);
    lv_obj_add_style(keyboard_, &st_primary_, LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_add_style(keyboard_, &st_primary_, LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_text_font(keyboard_, &brvd_bold_16, LV_PART_ITEMS);
    lv_obj_remove_flag(keyboard_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(keyboard_, key_pressed, LV_EVENT_VALUE_CHANGED, this);

    apply_keyboard_mode(KeyMode::Lower);
}

void GraphiteWifiView::apply_keyboard_mode(KeyMode mode) {
    key_mode_ = mode;
    if (!keyboard_) return;
    const char* const* map = kMapLower;
    if (mode == KeyMode::ShiftOnce || mode == KeyMode::CapsLock) map = kMapUpper;
    else if (mode == KeyMode::Digits) map = kMapDigits;
    else if (mode == KeyMode::Symbols) map = kMapSymbols;
    lv_buttonmatrix_set_map(keyboard_, map);
    lv_buttonmatrix_set_button_ctrl_all(
        keyboard_, static_cast<lv_buttonmatrix_ctrl_t>(LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT));
    lv_buttonmatrix_clear_button_ctrl(keyboard_, 29, LV_BUTTONMATRIX_CTRL_NO_REPEAT); // allow hold-repeat on DEL
    lv_buttonmatrix_set_button_width(keyboard_, 20, 2);
    lv_buttonmatrix_set_button_width(keyboard_, 29, 2);
    lv_buttonmatrix_set_button_width(keyboard_, 30, 2);
    lv_buttonmatrix_set_button_width(keyboard_, 31, 6);
    if (mode == KeyMode::CapsLock) {
        lv_buttonmatrix_set_button_ctrl(keyboard_, 20, LV_BUTTONMATRIX_CTRL_CHECKED);
    }
}

void GraphiteWifiView::mount(lv_obj_t* home) {
    home_ = home;
    for (auto* style : {&st_bg_, &st_card_, &st_line_, &st_txt_, &st_muted_, &st_accent_, &st_button_, &st_pressed_,
                        &st_checked_, &st_primary_, &st_disabled_, &st_dot_})
        lv_style_init(style);
    styles_ready_ = true;
    lv_style_set_bg_opa(&st_bg_, LV_OPA_COVER);
    lv_style_set_bg_opa(&st_card_, LV_OPA_COVER);
    lv_style_set_border_width(&st_card_, 1);
    lv_style_set_radius(&st_card_, gfx::kCardRadius);
    lv_style_set_bg_opa(&st_line_, LV_OPA_COVER);
    lv_style_set_bg_opa(&st_button_, LV_OPA_COVER);
    lv_style_set_radius(&st_button_, 8);
    lv_style_set_border_width(&st_button_, 1);
    lv_style_set_bg_opa(&st_primary_, LV_OPA_COVER);
    lv_style_set_border_width(&st_primary_, 1);
    lv_style_set_bg_opa(&st_checked_, LV_OPA_COVER);
    lv_style_set_border_width(&st_checked_, 2);
    lv_style_set_opa(&st_pressed_, LV_OPA_70);
    lv_style_set_opa(&st_disabled_, LV_OPA_40);
    lv_style_set_bg_opa(&st_dot_, LV_OPA_COVER);
    lv_style_set_radius(&st_dot_, LV_RADIUS_CIRCLE);

    screen_ = lv_obj_create(nullptr);
    lv_obj_remove_style_all(screen_);
    lv_obj_add_style(screen_, &st_bg_, 0);
    lv_obj_remove_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);

    // Header: identical 48 px layout and mandatory source badges.
    box(screen_, 0, 47, 800, 1, &st_line_);
    text(screen_, "BRVD", &brvd_bold_16, &st_txt_, 16, 14, 52, 20);
    box(screen_, 68, 20, 8, 8, &st_dot_);
    text(screen_, "HONDA BR-V", &brvd_bold_14, &st_muted_, 92, 16, 130, 18);
    source_badge_ = text(screen_, "SIMULATED", &brvd_bold_14, &st_accent_, 400, 16, 140, 18, LV_TEXT_ALIGN_RIGHT);
    ble_badge_ = text(screen_, "BLE OFF", &brvd_bold_14, &st_muted_, 552, 16, 100, 18, LV_TEXT_ALIGN_RIGHT);
    obd_badge_ = text(screen_, "OBD MOCK", &brvd_bold_14, &st_muted_, 664, 16, 120, 18, LV_TEXT_ALIGN_RIGHT);

    content_ = lv_obj_create(screen_);
    lv_obj_remove_style_all(content_);
    lv_obj_set_pos(content_, 0, 48);
    lv_obj_set_size(content_, 800, 372);
    lv_obj_remove_flag(content_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(content_, LV_OBJ_FLAG_CLICKABLE);

    text(content_, "Wi-Fi", &brvd_bold_22, &st_txt_, 16, 6, 300, 26);
    on_button_ = button(content_, 594, 4, 84, 36, "ON", &brvd_bold_14);
    off_button_ = button(content_, 686, 4, 84, 36, "OFF", &brvd_bold_14);
    lv_obj_add_style(on_button_, &st_primary_, LV_STATE_CHECKED);
    lv_obj_add_style(off_button_, &st_primary_, LV_STATE_CHECKED);

    box(content_, 16, 40, 768, 44, &st_card_);
    status_ = text(content_, "", &brvd_bold_16, &st_txt_, 30, 52, 590, 20);
    scan_button_ = button(content_, 640, 44, 132, 36, "SCAN", &brvd_bold_16);

    box(content_, 16, 92, 768, 184, &st_card_);
    empty_ = text(content_, "", &brvd_bold_16, &st_muted_, 30, 176, 740, 20, LV_TEXT_ALIGN_CENTER);
    const int name_line = lv_font_get_line_height(&brvd_bold_16);
    const int small_line = lv_font_get_line_height(&brvd_bold_14);
    for (unsigned i = 0; i < kPageSize; ++i) {
        auto& row = rows_[i];
        row.button = button(content_, 30, 100 + 44 * static_cast<int>(i), 740, 40, "", &brvd_bold_16);
        lv_obj_add_style(row.button, &st_checked_, LV_STATE_CHECKED);
        lv_obj_delete(lv_obj_get_child(row.button, 0));
        row.ssid = text(row.button, "", &brvd_bold_16, &st_txt_, 14, (38 - name_line) / 2, 376, name_line);
        row.tag = text(row.button, "", &brvd_bold_14, &st_accent_, 400, (38 - small_line) / 2, 102, small_line);
        row.security = text(row.button, "", &brvd_bold_14, &st_muted_, 510, (38 - small_line) / 2, 90, small_line);
        row.rssi = text(row.button, "", &brvd_bold_14, &st_muted_, 606, (38 - small_line) / 2, 118, small_line,
                        LV_TEXT_ALIGN_RIGHT);
    }

    previous_button_ = button(content_, 16, 284, 110, 36, "PREVIOUS", &brvd_bold_16);
    next_button_ = button(content_, 134, 284, 110, 36, "NEXT", &brvd_bold_16);
    range_ = text(content_, "", &brvd_bold_14, &st_muted_, 256, 293, 150, 18);
    saved_ = text(content_, "", &brvd_bold_14, &st_muted_, 420, 293, 364, 18, LV_TEXT_ALIGN_RIGHT);

    box(content_, 16, 326, 768, 44, &st_card_);
    link_ = text(content_, "", &brvd_bold_16, &st_txt_, 30, 330, 740, 20);
    target_ = text(content_, "", &brvd_bold_14, &st_muted_, 30, 351, 250, 16);
    detail_ = text(content_, "", &brvd_bold_14, &st_muted_, 290, 351, 480, 16, LV_TEXT_ALIGN_RIGHT);

    build_keyboard_panel();

    // Bottom bar (60 px, buttons >= 48 px).
    box(screen_, 0, 420, 800, 1, &st_line_);
    back_button_ = button(screen_, 16, 426, 140, 48, "BACK", &brvd_bold_16);
    password_button_ = button(screen_, 166, 426, 186, 48, "PASSWORD", &brvd_bold_16);
    forget_button_ = button(screen_, 362, 426, 198, 48, "FORGET SAVED", &brvd_bold_16);
    action_button_ = button(screen_, 570, 426, 214, 48, "CONNECT", &brvd_bold_16, true);
    show(password_button_, false);
    show(forget_button_, false);

    apply_palette();
}

void GraphiteWifiView::apply_palette() {
    const auto& c = gfx::palette(theme_);
    lv_style_set_bg_color(&st_bg_, color(c.bg));
    lv_style_set_bg_color(&st_card_, color(c.panel));
    lv_style_set_border_color(&st_card_, color(c.line));
    lv_style_set_bg_color(&st_line_, color(c.line));
    lv_style_set_text_color(&st_txt_, color(c.text));
    lv_style_set_text_color(&st_muted_, color(c.muted));
    lv_style_set_text_color(&st_accent_, color(c.accent));
    lv_style_set_bg_color(&st_button_, color(c.panel));
    lv_style_set_border_color(&st_button_, color(c.line));
    lv_style_set_text_color(&st_button_, color(c.accent));
    lv_style_set_bg_color(&st_primary_, color(c.accent));
    lv_style_set_border_color(&st_primary_, color(c.accent));
    lv_style_set_text_color(&st_primary_, color(c.bg));
    lv_style_set_bg_color(&st_checked_, color(c.panel));
    lv_style_set_border_color(&st_checked_, color(c.accent));
    lv_style_set_bg_color(&st_dot_, color(c.accent));
    if (keyboard_) {
        lv_obj_set_style_text_color(keyboard_, color(c.text), LV_PART_ITEMS);
        lv_obj_set_style_text_color(keyboard_, color(c.bg), LV_PART_ITEMS | LV_STATE_PRESSED);
        lv_obj_set_style_text_color(keyboard_, color(c.bg), LV_PART_ITEMS | LV_STATE_CHECKED);
    }
    for (auto* style : {&st_bg_, &st_card_, &st_line_, &st_txt_, &st_muted_, &st_accent_, &st_button_, &st_pressed_,
                        &st_checked_, &st_primary_, &st_disabled_, &st_dot_})
        lv_obj_report_style_change(style);
}

void GraphiteWifiView::set_theme(gfx::Theme theme) {
    theme_ = theme;
    if (styles_ready_) {
        apply_palette();
        if (screen_ && lv_screen_active() == screen_) render();
    }
}

void GraphiteWifiView::set_badges(const char* source, const char* ble, const char* obd) {
    if (!screen_) return;
    caption(source_badge_, source);
    caption(ble_badge_, ble);
    caption(obd_badge_, obd);
}

void GraphiteWifiView::open(gfx::Theme theme) {
    theme_ = theme;
    apply_palette();
    open_keyboard(false);
    manager_.tick(lv_tick_get());
    lv_screen_load(screen_);
    render();
}

void GraphiteWifiView::open_keyboard(bool show_panel) {
    keyboard_open_ = show_panel;
    show_password_ = false;
    if (show_panel) {
        if (std::strcmp(draft_ssid_, manager_.selected().ssid) != 0) {
            std::memset(password_, 0, sizeof(password_));
            password_len_ = 0;
            std::snprintf(draft_ssid_, sizeof(draft_ssid_), "%s", manager_.selected().ssid);
        }
        apply_keyboard_mode(KeyMode::Lower);
        char title[80];
        std::snprintf(title, sizeof(title), "Password: %s", manager_.selected().ssid);
        caption(kb_title_, title);
    }
    show(content_, !show_panel);
    show(keyboard_panel_, show_panel);
    refresh_password_display();
}

void GraphiteWifiView::refresh_password_display() {
    if (!keyboard_panel_) return;
    const auto& c = gfx::palette(theme_);
    caption(lv_obj_get_child(show_button_, 0), show_password_ ? "HIDE" : "SHOW");
    enable(clear_button_, password_len_ > 0);

    char shown[kMaxPassLen + 2]{};
    if (show_password_) {
        std::memcpy(shown, password_, password_len_);
    } else {
        std::memset(shown, '*', password_len_);
    }
    shown[password_len_] = '_';
    shown[password_len_ + 1] = '\0';
    caption(pass_text_, shown);

    char count_buf[24]{};
    const bool ok = valid_password(Security::Secured, password_);
    if (password_len_ < 8) {
        std::snprintf(count_buf, sizeof(count_buf), "%zu/8 min", password_len_);
    } else {
        std::snprintf(count_buf, sizeof(count_buf), "%zu / %zu", password_len_, kMaxPassLen);
    }
    caption(pass_count_, count_buf);
    lv_obj_set_style_text_color(pass_count_, color(ok ? c.accent : c.muted), 0);
}

void GraphiteWifiView::type_char(char ch) {
    const unsigned char u = static_cast<unsigned char>(ch);
    if (u < 0x20u || u > 0x7Eu || password_len_ >= kMaxPassLen) return;
    password_[password_len_++] = ch;
    password_[password_len_] = '\0';
    if (key_mode_ == KeyMode::ShiftOnce) apply_keyboard_mode(KeyMode::Lower);
    refresh_password_display();
    if (keyboard_open_) render();
}

void GraphiteWifiView::backspace() {
    if (password_len_ > 0) {
        password_[--password_len_] = '\0';
        refresh_password_display();
        if (keyboard_open_) render();
    }
}

void GraphiteWifiView::clear_password() {
    std::memset(password_, 0, sizeof(password_));
    std::memset(draft_ssid_, 0, sizeof(draft_ssid_));
    password_len_ = 0;
    refresh_password_display();
    if (keyboard_open_) render();
}

void GraphiteWifiView::clicked(lv_event_t* event) {
    auto* view = static_cast<GraphiteWifiView*>(lv_event_get_user_data(event));
    view->handle(static_cast<lv_obj_t*>(lv_event_get_current_target(event)));
}

void GraphiteWifiView::key_pressed(lv_event_t* event) {
    auto* view = static_cast<GraphiteWifiView*>(lv_event_get_user_data(event));
    auto* matrix = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    const uint32_t id = lv_buttonmatrix_get_selected_button(matrix);
    if (id == LV_BUTTONMATRIX_BUTTON_NONE) return;
    const char* key = lv_buttonmatrix_get_button_text(matrix, id);
    if (key) view->handle_key(key);
}

void GraphiteWifiView::handle_key(const char* key) {
    if (std::strcmp(key, "DEL") == 0) { backspace(); return; }
    if (std::strcmp(key, "SPACE") == 0) { type_char(' '); return; }
    if (std::strcmp(key, "SHIFT") == 0) { apply_keyboard_mode(KeyMode::ShiftOnce); return; }
    if (std::strcmp(key, "CAPS") == 0) {
        apply_keyboard_mode(key_mode_ == KeyMode::ShiftOnce ? KeyMode::CapsLock : KeyMode::Lower);
        return;
    }
    if (std::strcmp(key, "123") == 0) { apply_keyboard_mode(KeyMode::Digits); return; }
    if (std::strcmp(key, "SYM") == 0) { apply_keyboard_mode(KeyMode::Symbols); return; }
    if (std::strcmp(key, "ABC") == 0) { apply_keyboard_mode(KeyMode::Lower); return; }
    if (key[0] != '\0' && key[1] == '\0') {
        type_char(key[0]);
    }
}

void GraphiteWifiView::handle(lv_obj_t* target) {
    const auto now = lv_tick_get();
    manager_.tick(now);

    if (keyboard_open_) {
        if (target == back_button_) {
            open_keyboard(false);
        } else if (target == show_button_) {
            show_password_ = !show_password_;
            refresh_password_display();
        } else if (target == clear_button_) {
            clear_password();
        } else if (target == action_button_) {
            if (valid_password(Security::Secured, password_)) {
                char copy[kMaxPassLen + 1]{};
                std::memcpy(copy, password_, password_len_ + 1);
                open_keyboard(false);
                (void)manager_.connect_with_password(copy, now);
                std::memset(copy, 0, sizeof(copy));
            }
        }
        render();
        return;
    }

    if (target == back_button_) {
        clear_password();
        lv_screen_load(home_);
        return;
    }
    if (target == on_button_) {
        manager_.set_enabled(true, now);
        first_ = 0;
    } else if (target == off_button_) {
        manager_.set_enabled(false, now);
        first_ = 0;
    } else if (target == scan_button_) {
        manager_.scan(now);
        first_ = 0;
    } else if (target == previous_button_ && first_ >= kPageSize) {
        first_ -= kPageSize;
    } else if (target == next_button_ && first_ + kPageSize < shown_.count) {
        first_ += kPageSize;
    } else if (target == forget_button_) {
        clear_password();
        manager_.forget_saved();
    } else if (target == password_button_) {
        if (manager_.selected().ssid[0] && manager_.selected().security == Security::Secured && !manager_.busy()) {
            open_keyboard(true);
        }
    } else if (target == action_button_) {
        if (manager_.busy()) {
            manager_.disconnect();
        } else if (manager_.selected().security == Security::Open || manager_.selected_is_saved()) {
            (void)manager_.connect_saved(now);
        } else if (manager_.selected().security == Security::Secured) {
            open_keyboard(true);
        }
    } else {
        for (unsigned i = 0; i < kPageSize; ++i) {
            if (target == rows_[i].button && shown_.rows[i].ssid[0]) {
                manager_.select(shown_.rows[i]);
            }
        }
    }
    render();
}

void GraphiteWifiView::update(std::uint32_t now) {
    if (now - last_ < 100) return;
    last_ = now;
    manager_.tick(now);
    if (manager_.state() == Link::Connected && password_len_ > 0) {
        clear_password();
    }
    if (screen_ && lv_screen_active() == screen_) render();
}

void GraphiteWifiView::render() {
    const auto& c = gfx::palette(theme_);
    shown_ = manager_.page(first_);
    if (first_ && first_ >= shown_.count) {
        first_ = 0;
        shown_ = manager_.page(0);
    }

    if (keyboard_open_) {
        caption(lv_obj_get_child(back_button_, 0), "CANCEL");
        show(password_button_, false);
        show(forget_button_, false);
        caption(lv_obj_get_child(action_button_, 0), "JOIN");
        enable(action_button_, shown_.radio == Radio::Ready && valid_password(Security::Secured, password_));
        return;
    }

    caption(lv_obj_get_child(back_button_, 0), "BACK");

    char line[224];
    if (manager_.enabled()) {
        std::snprintf(line, sizeof(line), "Wi-Fi STA (ESP32-C6)  |  %s  |  %u networks",
                      radio_text(shown_.radio), shown_.count);
    } else {
        std::snprintf(line, sizeof(line), "Wi-Fi STA (ESP32-C6)  |  Disabled");
    }
    caption(status_, line);

    const bool en = manager_.enabled();
    lv_obj_set_state(on_button_, LV_STATE_CHECKED, en);
    lv_obj_set_state(off_button_, LV_STATE_CHECKED, !en);
    lv_obj_set_style_text_color(lv_obj_get_child(on_button_, 0), color(en ? c.bg : c.muted), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(off_button_, 0), color(!en ? c.bg : c.muted), 0);
    enable(scan_button_, en && !manager_.busy() && (shown_.radio == Radio::Ready || shown_.radio == Radio::ScanFailed));

    const auto& status = manager_.status();
    const auto state = manager_.state();

    for (unsigned i = 0; i < kPageSize; ++i) {
        const auto& row = shown_.rows[i];
        auto& widget = rows_[i];
        show(widget.button, row.ssid[0] != '\0');
        if (!row.ssid[0]) continue;
        const bool is_selected = std::strcmp(row.ssid, manager_.selected().ssid) == 0;
        const bool is_active = state == Link::Connected && std::strcmp(row.ssid, status.ssid) == 0;
        const bool is_saved = manager_.has_saved() && std::strcmp(row.ssid, manager_.saved().ssid) == 0;
        lv_obj_set_state(widget.button, LV_STATE_CHECKED, is_selected);
        caption(widget.ssid, row.ssid);
        lv_obj_set_style_text_color(widget.ssid, color(is_selected ? c.accent : c.text), 0);
        caption(widget.tag, is_active ? "CONNECTED" : (is_saved ? "SAVED" : ""));
        lv_obj_set_style_text_color(widget.tag, color(is_active ? c.accent : c.muted), 0);
        caption(widget.security, security_text(row.security));
        std::snprintf(line, sizeof(line), "%d dBm", row.rssi);
        caption(widget.rssi, line);
        enable(widget.button, en && !manager_.busy() && shown_.radio == Radio::Ready);
    }

    show(empty_, shown_.count == 0);
    caption(empty_, empty_text(shown_.radio));

    enable(previous_button_, first_ > 0);
    enable(next_button_, first_ + kPageSize < shown_.count);
    if (shown_.count) {
        std::snprintf(line, sizeof(line), "%u-%u of %u",
                      first_ + 1, std::min(first_ + kPageSize, shown_.count), shown_.count);
    } else {
        line[0] = '\0';
    }
    caption(range_, line);

    const bool has_saved = manager_.has_saved();
    show(saved_, has_saved);
    show(forget_button_, has_saved);
    if (has_saved) {
        std::snprintf(line, sizeof(line), "Saved: %s", manager_.saved().ssid);
        caption(saved_, line);
    }

    const bool can_edit_pass = en && !manager_.busy() && shown_.radio == Radio::Ready &&
                               manager_.selected().ssid[0] != '\0' &&
                               manager_.selected().security == Security::Secured;
    show(password_button_, can_edit_pass && manager_.selected_is_saved());

    if (!en) {
        caption(link_, "Wi-Fi STA: OFF");
        lv_obj_set_style_text_color(link_, color(c.muted), 0);
        caption(target_, "Turn ON to scan or reconnect");
        caption(detail_, status.time_synced ? status.time_text : "");
        lv_obj_set_style_text_color(detail_, color(c.muted), 0);
    } else {
        if (state == Link::Connected && status.ip[0]) {
            std::snprintf(line, sizeof(line), "Wi-Fi STA: Connected  |  IP %s", status.ip);
        } else {
            std::snprintf(line, sizeof(line), "Wi-Fi STA: %s", link_text(state));
        }
        caption(link_, line);
        unsigned link_color = c.text;
        if (state == Link::Connected) link_color = c.accent;
        else if (state == Link::Connecting) link_color = c.warn;
        else if (state == Link::AuthFailed || state == Link::TimedOut || state == Link::Failed) link_color = c.danger;
        lv_obj_set_style_text_color(link_, color(link_color), 0);

        const char* active_ssid = (state == Link::Connected && status.ssid[0]) ? status.ssid : manager_.selected().ssid;
        caption(target_, active_ssid[0] ? active_ssid : "Select a network");

        if (state == Link::Connected && status.time_synced && status.time_text[0]) {
            std::snprintf(line, sizeof(line), "NTP %s", status.time_text);
        } else if (manager_.selected().security == Security::Enterprise && !manager_.busy()) {
            std::snprintf(line, sizeof(line), "802.1X Enterprise is not supported");
        } else {
            std::snprintf(line, sizeof(line), "%s", status.detail);
        }
        caption(detail_, line);
        const bool err = state == Link::AuthFailed || state == Link::TimedOut || state == Link::Failed;
        lv_obj_set_style_text_color(detail_, color(err ? c.danger : c.muted), 0);
    }

    const char* command = "CONNECT";
    switch (state) {
    case Link::Connected: command = "DISCONNECT"; break;
    case Link::Connecting: command = "CANCEL"; break;
    case Link::AuthFailed:
    case Link::NotFound:
    case Link::TimedOut:
    case Link::Failed:
        command = manager_.selected_is_saved() || manager_.selected().security == Security::Open ? "RETRY" : "PASSWORD";
        break;
    default:
        break;
    }
    caption(lv_obj_get_child(action_button_, 0), command);
    const bool connectable = manager_.selected().ssid[0] != '\0' &&
                             manager_.selected().security != Security::Enterprise &&
                             shown_.radio == Radio::Ready;
    enable(action_button_, en && (manager_.busy() || connectable));
}

} // namespace brvd::wifi
