#include "presenter.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
namespace brvd::ui {
Model present(const Snapshot& snapshot) noexcept {
    Model model;
    model.connected=snapshot.connection==Connection::Connected;
    model.live=snapshot.source==Source::Live;
    for(std::size_t i=0;i<5;++i){
        const auto& signal=snapshot.signals[i];
        auto& reading=model.readings[i];
        reading.current=model.connected && signal.has_history && signal.validity==Validity::Valid && std::isfinite(signal.value);
        reading.state=!model.connected?"DISCONNECTED":signal.unsupported?"UNSUPPORTED":
            signal.validity==Validity::Invalid || !std::isfinite(signal.value)?"INVALID":
            signal.validity==Validity::Stale?"STALE":!reading.current?"UNAVAILABLE":
            signal.status==Status::Timeout?"TIMEOUT":"VALID";
        if(!reading.current){std::snprintf(reading.text.data(),reading.text.size(),"--");continue;}
        if(i==4){
            const auto tenth=std::llround(signal.value*10.0);
            std::snprintf(reading.text.data(),reading.text.size(),"%lld.%lld",tenth/10,std::llabs(tenth%10));
        }else std::snprintf(reading.text.data(),reading.text.size(),"%lld",std::llround(signal.value));
        double ratio=i==1?signal.value/8000.0:i==2?(signal.value-40.0)/100.0:i==3?signal.value/100.0:0;
        reading.sweep=static_cast<int>(std::lround(std::clamp(ratio,0.0,1.0)*10000.0));
    }
    return model;
}
}
