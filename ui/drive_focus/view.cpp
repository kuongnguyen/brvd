#include "view.hpp"
#include <cstring>
#include <cstdio>
extern "C" const lv_font_t brvd_numeric_120;
namespace brvd::ui {
lv_obj_t* View::label(const char* text,int x,int y,int w,int h,const lv_font_t* font,unsigned color,bool centered){
    auto* object=lv_label_create(screen_);
    lv_label_set_text(object,text);
    lv_label_set_long_mode(object,LV_LABEL_LONG_CLIP);
    lv_obj_set_pos(object,x,y);lv_obj_set_size(object,w,h);
    lv_obj_set_style_text_font(object,font,0);
    lv_obj_set_style_text_color(object,lv_color_hex(color),0);
    lv_obj_set_style_text_align(object,centered?LV_TEXT_ALIGN_CENTER:LV_TEXT_ALIGN_LEFT,0);
    labels_.push_back({object,x,y,w,h});return object;
}
lv_obj_t* View::rectangle(int x,int y,int w,int h,unsigned color,int radius){
    auto* object=lv_obj_create(screen_);lv_obj_remove_style_all(object);
    lv_obj_set_pos(object,x,y);lv_obj_set_size(object,w,h);
    lv_obj_set_style_bg_color(object,lv_color_hex(color),0);lv_obj_set_style_bg_opa(object,LV_OPA_COVER,0);
    lv_obj_set_style_radius(object,radius,0);lv_obj_remove_flag(object,LV_OBJ_FLAG_CLICKABLE);return object;
}
View::View(lv_obj_t* screen):screen_(screen){
    labels_.reserve(40);
    lv_obj_set_style_bg_color(screen_,lv_color_hex(bg),0);lv_obj_set_style_bg_opa(screen_,LV_OPA_COVER,0);
    lv_obj_remove_flag(screen_,LV_OBJ_FLAG_SCROLLABLE);
    rectangle(0,0,800,48,panel);rectangle(0,47,800,1,edge);rectangle(0,47,292,2,cyan);
    rectangle(112,8,180,32,track,5);
    label("BRVD",16,13,80,24,&lv_font_montserrat_20,primary,false);
    source_badge_=label("SIMULATED",112,13,180,24,&lv_font_montserrat_20,cyan);
    ble_badge_=label("BLE OFF",510,14,110,22,&lv_font_montserrat_18);
    obd_badge_=label("OBD MOCK",642,14,142,22,&lv_font_montserrat_18);
    for(int i=0;i<2;++i){
        const int x=i==0?16:552;
        auto* arc=lv_arc_create(screen_);arcs_[i]=arc;
        lv_obj_set_pos(arc,x+16,84);lv_obj_set_size(arc,200,200);
        lv_arc_set_rotation(arc,135);lv_arc_set_bg_angles(arc,0,270);lv_arc_set_range(arc,0,10000);lv_arc_set_value(arc,0);
        lv_obj_remove_style(arc,nullptr,LV_PART_KNOB);lv_obj_remove_flag(arc,LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_arc_width(arc,10,LV_PART_MAIN);lv_obj_set_style_arc_color(arc,lv_color_hex(track),LV_PART_MAIN);
        lv_obj_set_style_arc_width(arc,10,LV_PART_INDICATOR);lv_obj_set_style_arc_color(arc,lv_color_hex(cyan),LV_PART_INDICATOR);
        label(i==0?"ENGINE":"COOLANT",x+16,136,200,24,&lv_font_montserrat_18);
        values_[i+1]=label("--",x+16,166,200,48,&lv_font_montserrat_40,primary);
        label(i==0?"RPM":"\xc2\xb0" "C",x+16,220,200,26,&lv_font_montserrat_22);
        label(i==0?"0":"40",x+12,276,45,22,&lv_font_montserrat_16);
        label(i==0?"8K":"140",x+175,276,45,22,&lv_font_montserrat_16);
        states_[i+1]=label("UNAVAILABLE",x+8,302,216,22,&lv_font_montserrat_16,amber);
    }
    values_[0]=label("--",248,102,304,130,&brvd_numeric_120,primary);
    label("km/h",248,240,304,30,&lv_font_montserrat_24);
    states_[0]=label("UNAVAILABLE",248,274,304,22,&lv_font_montserrat_18,amber);
    connection_=label("MOCK DISCONNECTED",248,302,304,22,&lv_font_montserrat_16);
    for(int i=0;i<3;++i){
        const int x=16+i*260;
        auto* tile=rectangle(x,340,248,100,panel,8);
        lv_obj_set_style_border_color(tile,lv_color_hex(edge),0);lv_obj_set_style_border_width(tile,1,0);
        label(i==0?"THROTTLE":i==1?"ECU VOLTAGE":"TRIP",x+14,352,220,22,&lv_font_montserrat_16,secondary,false);
        auto* value=label("--",x+14,377,156,40,&lv_font_montserrat_36,primary,false);
        label(i==0?"%":i==1?"V":"km",x+174,390,60,26,&lv_font_montserrat_20,secondary,false);
        if(i<2){values_[i+3]=value;states_[i+3]=label("UNAVAILABLE",x+14,i==0?417:419,156,i==0?17:20,&lv_font_montserrat_14,amber,false);}
        else label("NOT IMPLEMENTED",x+14,419,220,20,&lv_font_montserrat_14,secondary,false);
        if(i==0){rectangle(x+14,434,220,4,track);bar_=rectangle(x+14,434,0,4,cyan);}
    }
    rectangle(16,448,768,1,edge);
    footer_=label("OFFLINE SIMULATION / TRIP NOT IMPLEMENTED",16,456,768,22,&lv_font_montserrat_16);
}
void View::update(const Snapshot& snapshot){
    const auto next=present(snapshot);
    for(std::size_t i=0;i<5;++i){
        const auto& value=next.readings[i];const auto& old=previous_.readings[i];
        if(!initialized_ || value.text!=old.text)lv_label_set_text(values_[i],value.text.data());
        if(!initialized_ || std::strcmp(value.state,old.state)!=0){
            lv_label_set_text(states_[i],value.state);
            lv_obj_set_style_text_color(states_[i],lv_color_hex(std::strcmp(value.state,"VALID")==0?secondary:amber),0);
        }
        if(!initialized_ || value.current!=old.current)lv_obj_set_style_text_color(values_[i],lv_color_hex(value.current?primary:secondary),0);
        if(i==1 || i==2){if(!initialized_ || value.sweep!=old.sweep)lv_arc_set_value(arcs_[i-1],value.sweep);}
        if(i==3 && (!initialized_ || value.sweep!=old.sweep))lv_obj_set_width(bar_,220*value.sweep/10000);
    }
    if(!initialized_ || next.connected!=previous_.connected || next.live!=previous_.live){
        lv_label_set_text(source_badge_,next.live?"LIVE OBD":"SIMULATED");
        lv_label_set_text(ble_badge_,(next.live && next.connected)?"BLE ON":"BLE OFF");
        lv_label_set_text(obd_badge_,next.live?"OBD LIVE":"OBD MOCK");
        lv_label_set_text(connection_,next.live?(next.connected?"LIVE CONNECTED":"LIVE DISCONNECTED"):(next.connected?"MOCK CONNECTED":"MOCK DISCONNECTED"));
        lv_label_set_text(footer_,next.live?"AUXILIARY LIVE OBD / TRIP NOT IMPLEMENTED":"OFFLINE SIMULATION / TRIP NOT IMPLEMENTED");
    }
    previous_=next;initialized_=true;
}
bool View::bounds_ok() const {
    struct Box {int x,y,w,h;};std::vector<Box> boxes;boxes.reserve(labels_.size());
    for(const auto& label:labels_){
        lv_point_t size{};lv_text_get_size(&size,lv_label_get_text(label.object),lv_obj_get_style_text_font(label.object,LV_PART_MAIN),0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
        if(size.x>label.w || size.y>label.h || label.x<0 || label.y<0 || label.x+label.w>800 || label.y+label.h>480){std::fprintf(stderr,"TEXT_LIMIT '%s' actual=%dx%d box=%d,%d,%d,%d\n",lv_label_get_text(label.object),static_cast<int>(size.x),static_cast<int>(size.y),label.x,label.y,label.w,label.h);return false;}
        const bool centered=lv_obj_get_style_text_align(label.object,LV_PART_MAIN)==LV_TEXT_ALIGN_CENTER;
        boxes.push_back({label.x+(centered?(label.w-size.x)/2:0),label.y,size.x,size.y});
    }
    for(std::size_t i=0;i<boxes.size();++i)for(std::size_t j=i+1;j<boxes.size();++j){
        const auto a=boxes[i],b=boxes[j];if(a.x<b.x+b.w && b.x<a.x+a.w && a.y<b.y+b.h && b.y<a.y+a.h){std::fprintf(stderr,"TEXT_OVERLAP '%s' / '%s'\n",lv_label_get_text(labels_[i].object),lv_label_get_text(labels_[j].object));return false;}
    }
    return true;
}
unsigned View::object_count() const {return lv_obj_get_child_count(screen_)+1;}
}
