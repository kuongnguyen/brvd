#include "runtime.hpp"
#include "view.hpp"
#include "playback.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <thread>
#include <vector>
using brvd::desktop::Host;
using brvd::desktop::Playback;
namespace {
double us(){return std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now().time_since_epoch()).count();}
void metadata(const std::string& prefix,const Playback& p,std::size_t index){
    const auto& f=p.frames.values[index];const auto& s=f.snapshot;const auto model=brvd::ui::present(s);
    std::ofstream out(prefix+".json");out<<std::setprecision(17)<<"{\"scenario\":\""<<brvd::kScenarioIds[p.scenario]<<"\",\"step\":"<<index<<",\"fake_ms\":"<<s.timestamp<<",\"event\":\""<<f.event.data()<<"\",\"source\":\"SIMULATED\",\"ble\":\"OFF\",\"connection\":\""<<(model.connected?"MOCK CONNECTED":"MOCK DISCONNECTED")<<"\",\"signals\":[";
    for(std::size_t i=0;i<5;++i){const auto& v=s.signals[i];if(i)out<<',';out<<"{\"value\":"<<v.value<<",\"timestamp\":"<<v.timestamp<<",\"history\":"<<(v.has_history?"true":"false")<<",\"validity\":\""<<brvd::name(v.validity)<<"\",\"status\":"<<static_cast<int>(v.status)<<",\"unsupported\":"<<(v.unsupported?"true":"false")<<",\"display\":\""<<model.readings[i].text.data()<<"\",\"state\":\""<<model.readings[i].state<<"\"}";}
    out<<"]}\n";if(!out.good())throw std::runtime_error("Metadata write failed");
}
void save(Host& host,brvd::ui::View& view,const Playback& p,std::size_t index,const std::string& prefix){
    view.update(p.frames.values[index].snapshot);host.render();
    if(!view.bounds_ok() || !host.capture(prefix))throw std::runtime_error("Pipeline capture/bounds failed");metadata(prefix,p,index);
}
double percentile(std::vector<double> v,double fraction){if(v.empty())return 0;std::sort(v.begin(),v.end());return v[static_cast<std::size_t>(std::ceil(v.size()*fraction))-1];}
}
int main(int argc,char** argv){try{
    std::string prefix="build-desktop-p17/dashboard",directory,required_driver,metrics="build-desktop-p17/benchmark.json";
    unsigned duration=0,benchmark_seconds=0,smoke_seconds=0;std::size_t selected=0,initial_step=0;
    for(int i=1;i<argc;++i){std::string arg=argv[i];auto value=[&](){if(i+1>=argc)throw std::runtime_error("Argument value required");return std::string(argv[++i]);};
        if(arg=="--capture")prefix=value();else if(arg=="--captures")directory=value();else if(arg=="--step")initial_step=std::stoul(value());else if(arg=="--auto-exit-ms")duration=std::stoul(value());else if(arg=="--benchmark-seconds")benchmark_seconds=std::stoul(value());else if(arg=="--smoke-seconds")smoke_seconds=std::stoul(value());else if(arg=="--metrics")metrics=value();else if(arg=="--require-driver")required_driver=value();
        else if(arg=="--scenario"){auto id=value();bool found=false;for(std::size_t j=0;j<10;++j)if(id==brvd::kScenarioIds[j]){selected=j;found=true;}if(!found)throw std::runtime_error("Only S01-S10 allowed");}else return 2;
    }
    Host host;if(!required_driver.empty() && required_driver!=host.driver())throw std::runtime_error("Unexpected video driver");
    brvd::ui::View view(lv_screen_active());Playback p;p.select(selected,host.now());
    if(initial_step>=p.frames.count)throw std::runtime_error("Recorded step out of bounds");p.index=initial_step;
    if(!directory.empty()){
        std::filesystem::create_directories(directory);unsigned captures=0;
        for(std::size_t scenario=0;scenario<10;++scenario){p.select(scenario,host.now());for(std::size_t j=0;j<p.frames.count;++j){
            char name[64];std::snprintf(name,sizeof(name),"%s_%02u_%s",brvd::kScenarioIds[scenario].data(),static_cast<unsigned>(j),p.frames.values[j].event.data());
            save(host,view,p,j,(std::filesystem::path(directory)/name).string());++captures;
        }std::cout<<brvd::kScenarioIds[scenario]<<" signature="<<p.result.signature<<" checks="<<p.result.checks<<" frames="<<p.frames.count<<" PASS\n";}
        std::cout<<"PIPELINE_CAPTURE_PASS count="<<captures<<" 800x480 RGB565\n";return 0;
    }
    auto render=[&](){view.update(p.current().snapshot);host.render();if(!host.valid || !view.bounds_ok())throw std::runtime_error("View/capture validation failed");host.title(std::string("BRVD ")+std::string(brvd::kScenarioIds[p.scenario])+" step "+std::to_string(p.index)+(p.playing?" PLAY":" PAUSE")+" / SIMULATED / 1-0 Space R N C Esc");};
    render();if(!host.capture(prefix))throw std::runtime_error("Initial capture failed");metadata(prefix,p,p.index);
    host.key=[&](int key){if(key=='c' || key=='C'){save(host,view,p,p.index,prefix);std::cout<<"KEY CAPTURE\n";}else if(p.control(key,host.now())){render();std::cout<<"KEY "<<key<<" scenario="<<brvd::kScenarioIds[p.scenario]<<" step="<<p.index<<" fake_ms="<<p.current().snapshot.timestamp<<" playing="<<p.playing<<std::endl;}};
    std::cout<<"DESKTOP_READY driver="<<host.driver()<<" canvas=800x480 RGB565 stride=1600 bytes=768000 source=SIMULATED BLE=OFF\n"<<std::flush;
    const auto start=host.now();auto last_log=start;unsigned ticks=0;lv_mem_monitor_t first{},last{};lv_mem_monitor(&first);
    std::vector<double> updates,flushes,copies;updates.reserve(65536);flushes.reserve(65536);copies.reserve(65536);
    while(host.pump()){
        auto now=host.now();if((duration && now-start>=duration) || (benchmark_seconds && now-start>=benchmark_seconds*1000) || (smoke_seconds && now-start>=smoke_seconds*1000))break;
        if(benchmark_seconds){auto begin=us();p.advance(true);view.update(p.current().snapshot);lv_obj_invalidate(lv_screen_active());host.render();if(!host.valid || !view.bounds_ok())throw std::runtime_error("Benchmark bounds/format");updates.push_back(us()-begin);flushes.push_back(host.flush_us);copies.push_back(host.capture_us);++ticks;if(updates.size()>=200000)throw std::runtime_error("Benchmark sample bound exceeded");}
        else {if(p.tick(now,smoke_seconds!=0)){render();++ticks;}std::this_thread::sleep_for(std::chrono::milliseconds(5));}
        if(now-last_log>=30000){lv_mem_monitor(&last);std::cout<<"RUNTIME elapsed_ms="<<now-start<<" scenario="<<brvd::kScenarioIds[p.scenario]<<" step="<<p.index<<" free_heap="<<last.free_size<<" objects="<<view.object_count()<<std::endl;last_log=now;}
    }
    const auto elapsed=host.now()-start;lv_mem_monitor(&last);
    if(benchmark_seconds){const double fps=ticks*1000.0/elapsed;std::ofstream out(metrics);out<<"{\"backend\":\""<<host.driver()<<"\",\"width\":800,\"height\":480,\"format\":\"RGB565\",\"capture_enabled\":true,\"full_redraw\":true,\"elapsed_ms\":"<<elapsed<<",\"samples\":"<<updates.size()<<",\"fps\":"<<fps<<",\"update_render_flush_median_us\":"<<percentile(updates,.5)<<",\"update_render_flush_p95_us\":"<<percentile(updates,.95)<<",\"flush_present_median_us\":"<<percentile(flushes,.5)<<",\"flush_present_p95_us\":"<<percentile(flushes,.95)<<",\"capture_copy_median_us\":"<<percentile(copies,.5)<<",\"capture_copy_p95_us\":"<<percentile(copies,.95)<<"}\n";if(!out.good() || fps<20 || elapsed<benchmark_seconds*1000)throw std::runtime_error("Benchmark target/duration failed");std::cout<<"BENCHMARK_PASS samples="<<ticks<<" fps="<<fps<<std::endl;}
    if(smoke_seconds && (elapsed<smoke_seconds*1000 || !host.valid || view.object_count()!=46 || lv_mem_test()!=LV_RESULT_OK))throw std::runtime_error("Continuous runtime check failed");
    std::cout<<"RUNTIME_COMPLETE elapsed_ms="<<elapsed<<" ticks="<<ticks<<" frames="<<host.frames<<" heap_initial="<<first.free_size<<" heap_final="<<last.free_size<<" objects="<<view.object_count()<<"\nORDERLY_SHUTDOWN_PASS\n";return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}}
