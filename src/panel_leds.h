#pragma once
#include "startup_devices.h"
#include <string_view>
namespace d20 {
// C-board IC13/IC15 latch path: blank A0, select C0, write A0 LED data.
// Retain each row's driven value, not the transient multiplex blank.
struct PanelLeds {
    std::array<Byte,6> rows{};
    int selected=-1;
    void select(Byte value) {
        selected=-1;
        const unsigned mask=(~unsigned(value))&63;
        for(unsigned row=0;row<6;++row)if(mask==(1u<<row))selected=int(row);
    }
    void data(Byte value) {
        if(selected>=0) {rows[unsigned(selected)]=value;selected=-1;}
    }
};
// Service Notes p.20: SLR55VC3F red; TLGS126 red/green. Bits: 1 red, 2 green.
inline Byte panelLamp(std::string_view id,const std::array<Byte,6>& rows) {
    if(id=="mode")return (rows[3]&0x60)?1:0;
    if(id=="multi")return (rows[3]&0x20)?1:0;
    if(id=="performance")return (rows[3]&0x40)?1:0;
    if(id=="keyTranspose")return (rows[3]&0x10)?1:0;
    if(id=="startStop")return Byte(((rows[3]&0x02)?1:0)|((rows[3]&0x04)?2:0));
    if(id=="synth")return (rows[4]&0x10)?1:0;
    if(id=="rhythm")return (rows[4]&0x20)?1:0;
    if(id=="sequencer")return (rows[4]&0x40)?1:0;
    if(id=="ab")return Byte(((rows[2]&0x20)?1:0)|((rows[2]&0x04)?2:0));
    if(id.size()==7 && id.substr(0,6)=="number" && id[6]>='1'&&id[6]<='8') {
        const unsigned number=unsigned(id[6]-'1'),row=number/3,position=number%3;
        return Byte(((rows[row]&(1u<<(3+position)))?1:0)|((rows[row]&(1u<<position))?2:0));
    }
    return 0; // No invented activity for switches without a mapped LED circuit.
}
}
