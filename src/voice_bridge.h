#pragma once
#include "startup_devices.h"
#include "part_bridge.h"
#include "reserve_bridge.h"
#include <functional>
#include <algorithm>
namespace d20 {
using VoiceCompletions = std::array<std::uint32_t,32>;
using Tone = std::array<Byte,246>;
struct VoiceEvent {
    std::uint64_t tick = 0;
    std::uint32_t generation=0;
    unsigned slot = 0, part = 0, key = 0, velocity = 0;
    bool on = false, metronome = false, forcedRelease = false;
    ReserveParameters reserves;
    Tone tone{};
    PartParameters parameters;
    unsigned rhythmNote=0, rhythmTimbre=127;
    Byte rhythmLevel=100, rhythmPan=7, rhythmReverb=0;
};
// A/B 1.12 work-RAM tables, established by original-firmware write traces.
// Observe completed writes; never alter CPU state or RAM.
class VoiceBridge {
    struct Slot { Byte key=255, velocity=0, part=255; bool fresh=false, active=false;std::uint32_t generation=0; };
    std::array<Slot,32> slots{};
public:
    unsigned noteOns=0,noteOffs=0;
    std::array<unsigned,9> partNoteStarts{};
    std::function<void(const VoiceEvent&)> handler;
    std::function<void(unsigned,std::uint32_t)> onBegin;
    std::function<Tone(Address)> readRhythmTone;
    void observe(Address address, Byte value, std::uint64_t tick, const std::array<Byte,0x4000>& ram) {
        if (address>=0xCB80 && address<0xCBA0) {
            auto& s=slots[address-0xCB80];
            if (s.active) emit(unsigned(address-0xCB80),s,false,tick,ram,value<128);
            s.key=value; s.velocity=0; s.fresh=true; s.active=false;
        } else if (address>=0xCBA0 && address<0xCBC0) slots[address-0xCBA0].velocity=value;
        else if (address>=0xCB20 && address<0xCB40) slots[address-0xCB20].part=value>>4;
        else if (address>=0xCBE0 && address<0xCC00) {
            const unsigned ix=address-0xCBE0; auto& s=slots[ix];
            if ((value&0x40) && s.active) { emit(ix,s,false,tick,ram); s.active=false; }
            else if (value==0 && s.fresh && s.key<128 && s.velocity>0 && s.velocity<128 && s.part<9) {
                if(s.part==8) {
                    // A start candidate needs a complete, enabled setup entry.
                    // Keys 0/1 are firmware hi-hat keys, not external notes 0/1.
                    const unsigned head=ram[0xbc0+ix];
                    const unsigned offset=head<64?unsigned(ram[0x10c0+head])|(unsigned(ram[0x10c1+head])<<8):0xffff;
                    const bool click=(s.key==22||s.key==23)&&offset==0x8000+s.key-22;
                    if(!click&&(((s.key>1&&s.key<24)||s.key>108)||(head&1)||offset>=85*4||(offset&3)||ram[0x90+offset]>=127)){s.fresh=false;return;}
                }
                if(++s.generation==0)++s.generation;
                if(onBegin)onBegin(ix,s.generation);
                emit(ix,s,true,tick,ram); s.active=true; s.fresh=false;
            }
        }
    }
private:
    void emit(unsigned ix,const Slot& s,bool on,std::uint64_t tick,const std::array<Byte,0x4000>& ram,bool forced=false) {
        if(on){++noteOns;if(s.part<9&&!(s.part==8&&(s.key==22||s.key==23)))++partNoteStarts[s.part];}else ++noteOffs;
        if (!handler) return;
        VoiceEvent e; e.tick=tick;e.generation=s.generation;e.slot=ix;e.part=s.part;e.key=s.key;e.velocity=s.velocity;e.on=on;e.forcedRelease=forced;
        if (on) {
            e.reserves=ReserveBridge::read(ram);
            e.parameters=PartBridge::read(s.part,ram);
            if(s.part<8)std::copy_n(ram.begin()+0x1e4+s.part*246,246,e.tone.begin());
            else {
                const unsigned head=ram[0xbc0+ix];
                if(head>=64 || (head&1))throw std::runtime_error("Invalid rhythm hardware slot chain");
                const unsigned offset=unsigned(ram[0x10c0+head])|(unsigned(ram[0x10c1+head])<<8);
                e.metronome=(s.key==22||s.key==23)&&offset==0x8000+s.key-22;
                if((!e.metronome&&(offset>=85*4 || (offset&3))) || !readRhythmTone)throw std::runtime_error("Invalid rhythm setup offset "+std::to_string(offset)+" key "+std::to_string(s.key)+" context "+std::to_string(ix)+" head "+std::to_string(head));
                if(e.metronome)e.rhythmLevel=ram[0x9c7];
                else {e.rhythmNote=24+offset/4;e.rhythmTimbre=ram[0x90+offset];e.rhythmLevel=ram[0x91+offset];e.rhythmPan=ram[0x92+offset];e.rhythmReverb=ram[0x93+offset];}
                const Address pointer=Address(unsigned(ram[0xb10])|(unsigned(ram[0xb11])<<8));e.tone=readRhythmTone(pointer);
            }
        }
        handler(e);
    }
};
}
