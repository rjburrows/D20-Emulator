#pragma once
#include "startup_devices.h"
#include <functional>
namespace d20 {
struct PartParameters {
    Byte keyShift=24, fineTune=50, level=100, midiLevel=100, pan=7, expression=100, modulation=0;
    Byte reverb=1, assignMode=0;
    bool hold=false;
    int bend=0; // Signed LA pitch units, 4096 per octave; already range-scaled by firmware.
    bool valid() const {return assignMode<=3&&reverb<=1&&keyShift<=48&&fineTune<=100&&level<=100&&midiLevel<=100&&pan<=14&&expression<=100&&modulation<=127&&bend>=-32768&&bend<=32767;}
    bool operator==(const PartParameters& p) const {
        return assignMode==p.assignMode&&reverb==p.reverb&&keyShift==p.keyShift&&fineTune==p.fineTune&&level==p.level&&midiLevel==p.midiLevel&&pan==p.pan&&expression==p.expression&&modulation==p.modulation&&hold==p.hold&&bend==p.bend;
    }
};
struct PartEvent {std::uint64_t tick=0;unsigned part=0;PartParameters parameters;};
// A/B 1.12 work RAM. Observe the firmware's effective values, never host MIDI.
class PartBridge {
    std::array<PartParameters,9> prior{};
    std::array<bool,9> seen{};
public:
    std::function<void(const PartEvent&)> handler;
    // Parts 0..7 are melodic; part 8 is rhythm. Voice snapshots restore controllers
    // even when no live update was emitted after a stream reset.
    static PartParameters read(unsigned part,const std::array<Byte,0x4000>& ram) {
        const unsigned patch=part*16, runtime=0xa00+part*16, controls=0xa90+part*16;
        PartParameters p;p.keyShift=ram[patch+2];p.fineTune=ram[patch+3];p.pan=ram[patch+9];
        p.assignMode=ram[patch+5];p.reverb=ram[patch+6];p.level=ram[patch+8];p.midiLevel=ram[controls+4];p.expression=ram[runtime+8];p.modulation=ram[runtime+7];p.hold=ram[runtime+6]>=64;
        const unsigned word=unsigned(ram[runtime+10])|(unsigned(ram[runtime+11])<<8);
        p.bend=int(word)-(word>=0x8000?0x10000:0);return p;
    }
    void observe(Address address,std::uint64_t tick,const std::array<Byte,0x4000>& ram) {
        unsigned part=9;
        if(address>=0xc000&&address<0xc090) {
            const auto field=address&15;if(field==2||field==3||field==5||field==6||field==8||field==9)part=(address-0xc000)/16;
        } else if(address>=0xca00&&address<0xca90) {
            // A 16-bit bend store completes at the high byte; ignore its torn low byte.
            const auto field=address&15;if((field>=6&&field<=8)||field==11)part=(address-0xca00)/16;
        } else if(address>=0xca90&&address<0xcb20&&(address&15)==4)part=(address-0xca90)/16;
        if(part>=9)return;
        const auto p=read(part,ram);if(!p.valid()||(seen[part]&&p==prior[part]))return;
        prior[part]=p;seen[part]=true;if(handler)handler({tick,part,p});
    }
};
}
