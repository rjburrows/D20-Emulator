#include "reverb_bridge.h"
#include <iostream>
#include <stdexcept>
#include <vector>
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(){try{
    std::array<d20::Byte,0x4000> ram{};ram[0x995]=0x83;ram[0x996]=0x84;ram[0x997]=0x84;
    d20::ReverbBridge b;std::vector<d20::ReverbEvent> events;b.handler=[&](const auto&e){events.push_back(e);};
    b.observe(0xc994,1,ram);check(events.empty(),"unrelated write emitted reverb");
    b.observe(0xc995,2,ram);check(events.size()==1&&events[0].tick==2&&events[0].parameters==d20::ReverbParameters{3,4,4},"native flag/value decode failed");
    ram[0x995]=3;b.observe(0xc995,3,ram);check(events.size()==1,"bookkeeping flag emitted duplicate");
    ram[0x995]=8;b.observe(0xc995,4,ram);check(events.size()==2&&events.back().parameters.mode==8,"OFF mapped to program zero");
    ram[0x996]=0xff;b.observe(0xc996,5,ram);check(events.size()==2,"invalid time forwarded");
    ram[0x996]=0x87;ram[0x997]=0x80;b.observe(0xc996,6,ram);check(events.size()==3&&events.back().parameters.time==7&&events.back().parameters.level==0,"time/level endpoints lost");
    check(events[0].parameters==d20::ReverbParameters{3,4,4},"event aliases mutable RAM");
    ram[0x995]=9;b.observe(0xc995,7,ram);check(events.size()==3,"invalid mode wrapped into a valid program");
    std::cout<<"PASS: flagged firmware reverb values, OFF, endpoints, deduplication, immutable events and invalid-value rejection.\n";
}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}}
