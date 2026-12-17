#pragma once
#include "device_manager.hpp"
#include <lvgl.h>

namespace brvd::bluetooth {
class BluetoothView {
public:
    BluetoothView(Discovery discovery, ConnectionTransport& connection, PeerStore* store = nullptr)
        : manager(discovery, connection, store) {}
    BluetoothView(Discovery discovery, ConnectionTransport& live_connection,
                  ConnectionTransport& simulated_connection, PeerStore* store = nullptr)
        : manager(discovery, live_connection, simulated_connection, store) {}
    void mount(lv_obj_t* drive);
    void update(std::uint32_t now);
    bool simulated_mode() const { return manager.simulated(); }
    bool has_saved_peer() const { return manager.has_saved_peer(); }
private:
    Manager manager;
    lv_obj_t *home{}, *screen{}, *entry{}, *back{}, *source{}, *scan{}, *previous{}, *next{};
    lv_obj_t *rows[page_size]{}, *status{}, *connection{}, *action{}, *forget{}, *saved_hint{};
    Page shown{};
    unsigned first{};
    std::uint32_t last{};
    lv_obj_t* button(lv_obj_t* parent, int x, int y, int width, int height, const char* text);
    static void clicked(lv_event_t* event);
    void handle(lv_obj_t* target);
    void render();
};
}
