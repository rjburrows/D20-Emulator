#pragma once
#include "startup_devices.h"
#include <algorithm>
#include <stdexcept>
namespace d20 {
// Decode the selected compressed preset header, or copy firmware's uncompressed
// rhythm tone-temp buffer. The pointer comes from CB10, not from host MIDI.
inline std::array<Byte,246> rhythmTone(Address pointer,const PresetRom& presets,const std::array<Byte,0x4000>& ram,const std::array<Byte,0x8000>& battery) {
    std::array<Byte,246> tone{};
    if(pointer>=0x8000 && unsigned(pointer)<=0xc000-tone.size()) {std::copy_n(battery.begin()+pointer-0x8000,tone.size(),tone.begin());return tone;}
    if(pointer>=0xc000 && unsigned(pointer)<=0x10000-tone.size()) {
        std::copy_n(ram.begin()+pointer-0xc000,tone.size(),tone.begin());return tone;
    }
    if(pointer<0x1200||unsigned(pointer)+14>0x4000)throw std::runtime_error("Unsupported firmware rhythm tone pointer");
    unsigned position=pointer;std::copy_n(presets.begin()+position,14,tone.begin());position+=14;
    for(unsigned p=0;p<4;++p) {
        if(p && !(tone[12]&(1u<<p)))std::copy_n(tone.begin()+14+(p-1)*58,58,tone.begin()+14+p*58);
        else {if(position+58>0x4000)throw std::runtime_error("Rhythm preset extends outside bank");std::copy_n(presets.begin()+position,58,tone.begin()+14+p*58);position+=58;}
    }
    return tone;
}
}
