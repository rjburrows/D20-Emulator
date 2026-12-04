#pragma once
#include "startup_devices.h"
#include <functional>
namespace d20 {
struct ReverbParameters {
    Byte mode=8, time=0, level=0; // 0..7 program banks, 8 = firmware OFF.
    bool valid() const {return mode<=8 && time<=7 && level<=7;}
    bool operator==(const ReverbParameters& p) const {return mode==p.mode&&time==p.time&&level==p.level;}
};
struct ReverbEvent {std::uint64_t tick=0;ReverbParameters parameters;};
// A/B 1.12 effective settings; bit 7 is firmware bookkeeping, not a value bit.
class ReverbBridge {
    ReverbParameters prior{};bool seen=false;
public:
    std::function<void(const ReverbEvent&)> handler;
    static ReverbParameters read(const std::array<Byte,0x4000>& ram) {
        return {Byte(ram[0x995]&0x7f),Byte(ram[0x996]&0x7f),Byte(ram[0x997]&0x7f)};
    }
    void observe(Address address,std::uint64_t tick,const std::array<Byte,0x4000>& ram) {
        if(address<0xc995||address>0xc997)return;
        const auto p=read(ram);if(!p.valid()||(seen&&p==prior))return;
        prior=p;seen=true;if(handler)handler({tick,p});
    }
};
}
