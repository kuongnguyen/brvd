#pragma once
#include "../ui/drive_focus/scenario_frames.hpp"
#include <array>
#include <cstdio>
#include <stdexcept>
namespace brvd::desktop {
using ui::Frame;
using ui::Frames;
using ui::signatures;
class Playback {
public:
    Frames frames;
    std::size_t scenario=0,index=0;
    bool playing=true;
    std::uint32_t last=0;
    ScenarioResult result{};
    Playback(){select(0,0);}
    void select(std::size_t selected,std::uint32_t wall){
        if(selected>=kScenarioIds.size())throw std::runtime_error("Named scenario required");
        scenario=selected;index=0;last=wall;
        if(!ui::collect_scenario(selected,frames,result))throw std::runtime_error("Actual scenario/signature failure");
    }
    const Frame& current() const {return frames.values[index];}
    void advance(bool cycle_all=false){if(index+1<frames.count)++index;else select(cycle_all?(scenario+1)%10:scenario,last);}
    bool tick(std::uint32_t wall,bool cycle_all=false){if(!playing || wall-last<500)return false;last=wall;advance(cycle_all);return true;}
    bool control(int key,std::uint32_t wall){
        if(key>='1' && key<='9'){select(static_cast<std::size_t>(key-'1'),wall);playing=true;return true;}
        if(key=='0'){select(9,wall);playing=true;return true;}
        if(key==' '){playing=!playing;last=wall;return true;}
        if(key=='r' || key=='R'){select(scenario,wall);return true;}
        if(key=='n' || key=='N'){playing=false;last=wall;advance();return true;}
        return false;
    }
};
}
