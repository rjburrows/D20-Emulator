#pragma once
#include "startup_devices.h"
#include <functional>
namespace d20 {
struct MasterTuneParameters {
    Byte value=64;
    int pitchDelta=0; // Signed LA pitch units, 4096 per octave.
    bool valid() const {
        const int n=(int(value)-64)*171;
        return value<=127 && pitchDelta==(n>=0?n/64:-((-n+63)/64));
    }
};
struct MasterTuneEvent {std::uint64_t tick=0;MasterTuneParameters parameters;};
// A/B 1.12 routine at 3A52: (C994 * 171 - 0x2AC0) arithmetic >> 6,
// stored as a signed word at D100. Emit only after its high byte completes.
class MasterTuneBridge {
    MasterTuneParameters prior{};bool seen=false;
public:
    std::function<void(const MasterTuneEvent&)> handler;
    static MasterTuneParameters read(const std::array<Byte,0x4000>& ram) {
        const unsigned word=unsigned(ram[0x1100])|(unsigned(ram[0x1101])<<8);
        return {Byte(ram[0x994]&0x7f),int(word)-(word>=0x8000?65536:0)};
    }
    void observe(Address address,std::uint64_t tick,const std::array<Byte,0x4000>& ram) {
        if(address!=0xd101)return;
        const auto p=read(ram);
        if(!p.valid()||(seen&&p.value==prior.value&&p.pitchDelta==prior.pitchDelta))return;
        prior=p;seen=true;if(handler)handler({tick,p});
    }
};
}
