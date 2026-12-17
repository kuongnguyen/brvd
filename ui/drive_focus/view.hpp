#pragma once
#include "presenter.hpp"
#include <lvgl.h>
#include <vector>
namespace brvd::ui {
inline constexpr unsigned bg=0x07111a,panel=0x0d1d29,cyan=0x19cbe7,primary=0xebf3f7,secondary=0x9cb3c0,amber=0xf7b954,edge=0x284151,track=0x1e3543;
class View {
public:
    explicit View(lv_obj_t* screen);
    void update(const Snapshot& snapshot);
    bool bounds_ok() const;
    unsigned object_count() const;
    const Model& model() const {return previous_;}
private:
    struct Label {lv_obj_t* object; int x,y,w,h;};
    lv_obj_t* screen_;
    std::vector<Label> labels_;
    std::array<lv_obj_t*,5> values_{},states_{};
    std::array<lv_obj_t*,2> arcs_{};
    lv_obj_t *bar_=nullptr,*connection_=nullptr;
    lv_obj_t *source_badge_=nullptr,*ble_badge_=nullptr,*obd_badge_=nullptr,*footer_=nullptr;
    Model previous_{};
    bool initialized_=false;
    lv_obj_t* label(const char*,int,int,int,int,const lv_font_t*,unsigned=secondary,bool=true);
    lv_obj_t* rectangle(int,int,int,int,unsigned,int=0);
};
}
