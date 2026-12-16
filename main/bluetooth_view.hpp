#pragma once
#include "device_manager.hpp"
#include <lvgl.h>

namespace brvd::bluetooth {
class BluetoothView {
public:
    BluetoothView(Discovery discovery, ConnectionTransport& connection)
        : manager(discovery, connection) {}
    BluetoothView(Discovery discovery, ConnectionTransport& live_connection, ConnectionTransport& simulated_connection)
        : manager(discovery, live_connection, simulated_connection) {}
    void mount(lv_obj_t* drive);
    void update(std::uint32_t now);
    bool simulated_mode() const { return manager.simulated(); }
private:
    Manager manager;
    lv_obj_t *home{}, *screen{}, *entry{}, *back{}, *source{}, *scan{}, *previous{}, *next{};
    lv_obj_t *rows[page_size]{}, *status{}, *connection{}, *action{};
    Page shown{};
    unsigned first{};
    std::uint32_t last{};
    lv_obj_t* button(lv_obj_t* parent, int x, int y, int width, int height, const char* text);
    static void clicked(lv_event_t* event);
    void handle(lv_obj_t* target);
    void render();
};
}
