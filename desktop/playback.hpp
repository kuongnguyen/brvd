#pragma once
#include "brvd/scenarios.hpp"
#include <array>
#include <cstdio>
#include <stdexcept>
namespace brvd::desktop {
struct Frame { Snapshot snapshot; std::array<char,32> event{}; };
struct Frames final:IScenarioObserver {
    std::array<Frame,64> values{};
    std::size_t count=0;
    bool overflow=false;
    void on_snapshot(const Snapshot& snapshot,std::string_view event) noexcept override {
        if(count==values.size()){overflow=true;return;}
        auto& frame=values[count++];frame.snapshot=snapshot;
        std::snprintf(frame.event.data(),frame.event.size(),"%.*s",static_cast<int>(event.size()),event.data());
    }
};
inline constexpr std::array<std::uint64_t,10> signatures{
    17344600963470586716ULL,14097564768369074817ULL,1257865556311635594ULL,10144411106487428688ULL,
    10258362682708122073ULL,16937088383538151745ULL,3053586687712342466ULL,6805524987781063921ULL,
    1016782294871450702ULL,919073128169202170ULL};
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
        frames.count=0;frames.overflow=false;scenario=selected;index=0;last=wall;
        result=run_scenario_observed(kScenarioIds[selected],frames);
        if(!result.passed || result.signature!=signatures[selected] || frames.overflow || frames.count==0)throw std::runtime_error("Actual scenario/signature failure");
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
