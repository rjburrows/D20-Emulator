#pragma once
#include "startup_devices.h"
namespace d20 {
// Natural DSP voice-end feedback plus provisional forced-recycle acknowledgements.
// Generation checks and idle-boundary delivery prevent a late completion from
// freeing a newly reassigned context. Original 0400/EXTINT firmware frees slots;
// the adapter never patches running RAM. Full physical partial/ramp timing is
// not modelled by this context-level bridge.
class La32Preview {
    std::optional<Byte> pending;
    bool line = false;
    std::array<std::uint32_t,32> generations{},ended{};
    bool natural=false;
    unsigned pendingOwner=0;
    std::uint32_t pendingGeneration=0;
public:
    unsigned statusReads = 0, naturalCompletions=0;
    void beginVoice(unsigned context,std::uint32_t generation) {
        if(context>=32)return;
        generations[context]=generation;ended[context]=0;
        if(natural&&pending&&pendingOwner==context&&pendingGeneration!=generation)pending.reset();
    }
    void completeVoices(const std::array<std::uint32_t,32>& completions) {
        for(unsigned i=0;i<32;++i)if(completions[i]&&completions[i]==generations[i])ended[i]=completions[i];
    }
    std::optional<bool> service(Address pc,Byte context,const std::array<Byte,0x4000>& ram,bool idle=false) {
        if(line&&!pending) {line=false;return false;} // preserve a falling edge
        if(line||pending)return std::nullopt;
        // Deliver natural end notifications at an idle instruction boundary,
        // after the firmware has committed all physical owners for a dispatch.
        if(idle)for(unsigned context=0;context<32;++context)if(ended[context]&&ended[context]==generations[context]) {
            for(unsigned slot=0;slot<32;++slot) {
                const auto flags=ram[0xc40+2*slot];
                if(ram[0xc81+2*slot]!=context || !(flags&0x60) || (flags&0x80))continue;
                pending=Byte((slot+1)&31);natural=true;pendingOwner=context;pendingGeneration=ended[context];line=true;return true;
            }
            ended[context]=0;
        }
        if(pc!=0x68CB&&pc!=0x68D0)return std::nullopt;
        for(unsigned slot=0;slot<32;++slot) {
            const auto flags=ram[0xC40+2*slot];
            if(ram[0xC81+2*slot]!=context || !(flags&0x60) || (flags&0x80)) continue;
            pending=Byte((slot+1)&31);natural=false;line=true;return true;
        }
        return std::nullopt;
    }
    Byte readStatus(const std::array<Byte,0x4000>* ram=nullptr) {
        if(!pending)return 0x80;
        const auto value=*pending;pending.reset();
        if(natural) {
            const unsigned slot=(unsigned(value)+31)&31;
            if(pendingGeneration!=generations[pendingOwner] || (ram&&((*ram)[0xc81+2*slot]!=pendingOwner||((*ram)[0xc40+2*slot]&0x80))))return 0x80;
            ++naturalCompletions;
        }
        ++statusReads;return value;
    }
};
}
