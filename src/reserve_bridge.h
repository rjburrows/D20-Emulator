#pragma once
#include "startup_devices.h"
#include <functional>
namespace d20 {
struct ReserveParameters {
    std::array<Byte,9> partials{};
    bool valid() const {unsigned sum=0;for(auto n:partials){if(n>32)return false;sum+=n;}return sum<=32;}
    bool operator==(const ReserveParameters& p)const{return partials==p.partials;}
};
struct ReserveEvent {std::uint64_t tick=0;ReserveParameters parameters;};
class ReserveBridge {
    ReserveParameters prior{};bool seen=false;
public:
    std::function<void(const ReserveEvent&)> handler;
    static ReserveParameters read(const std::array<Byte,0x4000>& ram) {
        ReserveParameters p;for(unsigned i=0;i<9;++i)p.partials[i]=ram[0x998+i]&0x7f;return p;
    }
    void observe(Address address,std::uint64_t tick,const std::array<Byte,0x4000>& ram) {
        if(address<0xc998||address>0xc9a0)return;
        const auto p=read(ram);if(!p.valid()||(seen&&p==prior))return;
        prior=p;seen=true;if(handler)handler({tick,p});
    }
};
}
