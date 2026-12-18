#pragma once
// Graphite Automotive skin of the Bluetooth Device Manager (docs/contracts/GRAPHITE_AUTOMOTIVE_UX5_CONTRACT.md).
// Same Manager, discovery/GATT/simulator transports and saved-peer behaviour as BluetoothView; only the
// presentation differs: Graphite tokens (Dark/Light), Montserrat Bold, 48 px header with the mandatory source
// badges, content area, 60 px bottom bar (Back / Forget saved / primary action), card radius 12.
// Only compiled in the BRVD_GRAPHITE_FIRMWARE profile (needs the Graphite fonts and theme).
#include "device_manager.hpp"
#include "status_bar.hpp"
#include "theme.hpp"
#include <lvgl.h>

namespace brvd::bluetooth {
class GraphiteBluetoothView {
public:
    GraphiteBluetoothView(Discovery discovery, ConnectionTransport& live_connection,
                          ConnectionTransport& simulated_connection, PeerStore* store = nullptr,
                          PhoneTimeControl phone_time = {})
        : manager(discovery, live_connection, simulated_connection, store), phone_time_(phone_time) {}
    GraphiteBluetoothView(const GraphiteBluetoothView&) = delete;
    GraphiteBluetoothView& operator=(const GraphiteBluetoothView&) = delete;

    // Builds the manager screen; `home` is the screen the Back button returns to.
    void mount(lv_obj_t* home);
    void open(gfx::Theme theme);
    void set_theme(gfx::Theme theme);
    void set_header_status(const gfx::HeaderStatus& status);
    void set_badges(const char* source, const char* ble, const char* obd);
    const gfx::StatusBar& status_bar() const noexcept { return header_; }
    void update(std::uint32_t now);
    bool simulated_mode() const { return manager.simulated(); }
    bool has_saved_peer() const { return manager.has_saved_peer(); }
    lv_obj_t* screen() const noexcept { return screen_; }
    lv_obj_t* back_button() const noexcept { return back_button_; }
    lv_obj_t* phone_button() const noexcept { return phone_button_; }
    lv_obj_t* forget_phone_button() const noexcept { return forget_phone_button_; }
    const Manager& device_manager() const noexcept { return manager; }

private:
    struct Row { lv_obj_t *button, *name, *address, *type, *rssi; };

    lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h, lv_style_t* style);
    lv_obj_t* text(lv_obj_t* parent, const char* value, const lv_font_t* font, lv_style_t* style,
                   int x, int y, int w, int h, lv_text_align_t align = LV_TEXT_ALIGN_LEFT);
    lv_obj_t* button(lv_obj_t* parent, int x, int y, int w, int h, const char* caption, const lv_font_t* font,
                     bool primary = false);
    PhoneTimeStatus read_phone_time() const;
    void sync_phone_handoff(std::uint32_t now);
    void apply_palette();
    static void clicked(lv_event_t* event);
    void handle(lv_obj_t* target);
    void render();

    Manager manager;
    PhoneTimeControl phone_time_{};
    bool phone_was_active_{};
    bool resume_vgate_after_phone_{};
    gfx::Theme theme_{gfx::Theme::Dark};
    gfx::StatusBar header_{};
    lv_obj_t *home_{}, *screen_{}, *content_{};
    lv_obj_t *live_button_{}, *sim_button_{}, *scan_button_{}, *previous_button_{}, *next_button_{};
    lv_obj_t *back_button_{}, *phone_button_{}, *forget_phone_button_{}, *forget_button_{}, *action_button_{};
    lv_obj_t *phone_status_{}, *status_{}, *empty_{}, *range_{}, *saved_{}, *link_{}, *peer_{}, *detail_{};
    Row rows_[page_size]{};
    Page shown_{};
    unsigned first_{};
    std::uint32_t last_{};
    // styles shared by every widget so a theme change only has to update the style values
    lv_style_t st_bg_, st_card_, st_line_, st_txt_, st_muted_, st_accent_, st_button_, st_pressed_, st_checked_,
        st_primary_, st_disabled_, st_dot_;
    bool styles_ready_{};
};
}
