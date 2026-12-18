#pragma once
// Graphite Automotive Wi-Fi Station Manager & ASCII Virtual Keyboard (800x480, Dark/Light).
// Mirrors GraphiteBluetoothView: 48 px header with mandatory source badges, 372 px content area
// (network list + virtual keyboard overlay for WPA/WPA2/WPA3 password entry), 60 px bottom bar.
#include "network_manager.hpp"
#include "status_bar.hpp"
#include "theme.hpp"
#include <lvgl.h>
#include <cstddef>
#include <cstdint>

namespace brvd::wifi {

class GraphiteWifiView {
public:
    GraphiteWifiView(Discovery discovery, StationTransport& transport, CredentialStore* store = nullptr)
        : manager_(discovery, transport, store) {}
    ~GraphiteWifiView();
    GraphiteWifiView(const GraphiteWifiView&) = delete;
    GraphiteWifiView& operator=(const GraphiteWifiView&) = delete;

    void mount(lv_obj_t* home);
    void open(gfx::Theme theme);
    void set_theme(gfx::Theme theme);
    void set_header_status(const gfx::HeaderStatus& status);
    void set_badges(const char* source, const char* ble, const char* obd);
    const gfx::StatusBar& status_bar() const noexcept { return header_; }
    void update(std::uint32_t now);

    bool connected() const noexcept { return manager_.enabled() && manager_.state() == Link::Connected; }
    void settings_wifi_label(char* out, std::size_t size) const { manager_.settings_wifi_label(out, size); }
    void settings_time_label(char* out, std::size_t size) const { manager_.settings_time_label(out, size); }
    Manager& manager() noexcept { return manager_; }
    const Manager& manager() const noexcept { return manager_; }

    // Widget and keyboard helpers exposed for deterministic LVGL tests.
    lv_obj_t* screen() const noexcept { return screen_; }
    lv_obj_t* on_button() const noexcept { return on_button_; }
    lv_obj_t* off_button() const noexcept { return off_button_; }
    lv_obj_t* scan_button() const noexcept { return scan_button_; }
    lv_obj_t* row_button(unsigned index) const noexcept { return index < kPageSize ? rows_[index].button : nullptr; }
    lv_obj_t* previous_button() const noexcept { return previous_button_; }
    lv_obj_t* next_button() const noexcept { return next_button_; }
    lv_obj_t* back_button() const noexcept { return back_button_; }
    lv_obj_t* password_button() const noexcept { return password_button_; }
    lv_obj_t* forget_button() const noexcept { return forget_button_; }
    lv_obj_t* action_button() const noexcept { return action_button_; }
    lv_obj_t* show_hide_button() const noexcept { return show_button_; }
    lv_obj_t* clear_button() const noexcept { return clear_button_; }
    lv_obj_t* keyboard_matrix() const noexcept { return keyboard_; }
    bool keyboard_open() const noexcept { return keyboard_open_; }
    bool password_visible() const noexcept { return show_password_; }
    const char* password_buffer() const noexcept { return password_; }
    void type_char(char ch);
    void backspace();
    void clear_password();

private:
    enum class KeyMode : std::uint8_t { Lower, ShiftOnce, CapsLock, Digits, Symbols };
    struct Row { lv_obj_t *button, *ssid, *tag, *security, *rssi; };

    lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h, lv_style_t* style);
    lv_obj_t* text(lv_obj_t* parent, const char* value, const lv_font_t* font, lv_style_t* style,
                   int x, int y, int w, int h, lv_text_align_t align = LV_TEXT_ALIGN_LEFT);
    lv_obj_t* button(lv_obj_t* parent, int x, int y, int w, int h, const char* caption, const lv_font_t* font,
                     bool primary = false);
    void build_keyboard_panel();
    void open_keyboard(bool show_panel);
    void apply_keyboard_mode(KeyMode mode);
    void refresh_password_display();
    void apply_palette();
    static void clicked(lv_event_t* event);
    static void key_pressed(lv_event_t* event);
    void handle(lv_obj_t* target);
    void handle_key(const char* key_label);
    void render();

    Manager manager_;
    gfx::Theme theme_{gfx::Theme::Dark};
    gfx::StatusBar header_{};
    lv_obj_t *home_{}, *screen_{}, *content_{}, *keyboard_panel_{};
    lv_obj_t *on_button_{}, *off_button_{}, *scan_button_{}, *previous_button_{}, *next_button_{};
    lv_obj_t *back_button_{}, *password_button_{}, *forget_button_{}, *action_button_{};
    lv_obj_t *status_{}, *empty_{}, *range_{}, *saved_{}, *link_{}, *target_{}, *detail_{};
    lv_obj_t *kb_title_{}, *show_button_{}, *clear_button_{}, *pass_text_{}, *pass_count_{}, *keyboard_{};
    Row rows_[kPageSize]{};
    Page shown_{};
    unsigned first_{};
    std::uint32_t last_{};
    bool keyboard_open_{false};
    bool show_password_{false};
    KeyMode key_mode_{KeyMode::Lower};
    char draft_ssid_[kMaxSsidLen + 1]{};
    char password_[kMaxPassLen + 1]{};
    std::size_t password_len_{};
    lv_style_t st_bg_, st_card_, st_line_, st_txt_, st_muted_, st_accent_, st_button_, st_pressed_, st_checked_,
        st_primary_, st_disabled_, st_dot_;
    bool styles_ready_{};
};

} // namespace brvd::wifi
