#pragma once
// Shared 48 px top status bar for every Graphite Automotive UX5 screen (Main 5 pages, Bluetooth, Wi-Fi).
// Shows BRVD vehicle identity, data-source marker, and icon-first status for BLE, Wi-Fi, and Time (ICT HH:MM),
// displaying "Unavailable" whenever an item has not yet reported valid state.
#include "model.hpp"
#include "theme.hpp"
#include <lvgl.h>
#include <array>
#include <cstdint>

namespace brvd::gfx {

enum class LinkIndicator : std::uint8_t {
    Unavailable,   // Not initialized / no live status yet -> slashed muted icon + "Unavailable"
    Off,           // Radio ready, disconnected or disabled -> slashed muted icon only
    Connecting,    // Associating / scanning / GATT connecting -> amber icon + "..."
    PhoneSync,     // BLE reading iPhone CTS (0x1805) -> amber BLE icon + "PHONE"
    Connected      // Active link -> accent icon only
};

struct HeaderStatus {
    const char* source{"SIMULATED"};
    Tone source_tone{Tone::Accent};
    LinkIndicator ble{LinkIndicator::Unavailable};
    LinkIndicator wifi{LinkIndicator::Unavailable};
    bool time_valid{false};
    std::array<char, 8> time_hm{{0}}; // "HH:MM" when time_valid == true
};

// Extracts "HH:MM" from either "YYYY-MM-DD HH:MM" or "HH:MM"; returns false if not a valid HH:MM string.
bool extract_hm(const char* time_text, std::array<char, 8>& out_hm) noexcept;

class StatusBar {
public:
    void build(lv_obj_t* parent, Theme theme = Theme::Dark);
    void set_theme(Theme theme);
    void update(const HeaderStatus& status);
    const HeaderStatus& status() const noexcept { return status_; }

    lv_obj_t* source_label() const noexcept { return source_label_; }
    lv_obj_t* ble_icon() const noexcept { return ble_icon_; }
    lv_obj_t* ble_label() const noexcept { return ble_label_; }
    lv_obj_t* wifi_icon() const noexcept { return wifi_icon_; }
    lv_obj_t* wifi_label() const noexcept { return wifi_label_; }
    lv_obj_t* time_icon() const noexcept { return time_icon_; }
    lv_obj_t* time_label() const noexcept { return time_label_; }

    // Verifies every visible text and 18x18 icon box fits 800x48 with zero overlap.
    bool bounds_ok() const;

private:
    struct Rect { int x, y, w, h; const char* tag; };
    void refresh();

    Theme theme_{Theme::Dark};
    HeaderStatus status_{};
    lv_obj_t* line_{nullptr};
    lv_obj_t* brand_label_{nullptr};
    lv_obj_t* dot_{nullptr};
    lv_obj_t* model_label_{nullptr};
    lv_obj_t* source_label_{nullptr};
    lv_obj_t* ble_icon_{nullptr};
    lv_obj_t* ble_label_{nullptr};
    lv_obj_t* wifi_icon_{nullptr};
    lv_obj_t* wifi_label_{nullptr};
    lv_obj_t* time_icon_{nullptr};
    lv_obj_t* time_label_{nullptr};
    std::array<Rect, 9> boxes_{};
    std::size_t box_count_{0};
};

} // namespace brvd::gfx
