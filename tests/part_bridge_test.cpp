#include "part_bridge.h"
#include <stdexcept>
#include <iostream>
#include <vector>
void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
int main(){
    std::array<d20::Byte,0x4000> ram{};for(unsigned p=0;p<8;++p){ram[p*16+2]=24;ram[p*16+3]=50;ram[p*16+8]=100;ram[p*16+9]=7;ram[0xa94+p*16]=100;ram[0xa08+p*16]=100;}
    d20::PartBridge bridge;std::vector<d20::PartEvent> events;bridge.handler=[&](const auto&e){events.push_back(e);};
    bridge.observe(0xcb80,1,ram);check(events.empty(),"note write emitted part control");
    ram[0xa0a]=0xfe;bridge.observe(0xca0a,2,ram);check(events.empty(),"torn bend word emitted");ram[0xa0b]=0xef;bridge.observe(0xca0b,3,ram);
    check(events.size()==1&&events.back().parameters.bend==-4098&&events.back().tick==3,"signed bend decode/order failed");bridge.observe(0xca0b,4,ram);check(events.size()==1,"duplicate update emitted");
    ram[0x19]=14;bridge.observe(0xc019,5,ram);check(events.size()==2&&events.back().part==1&&events.back().parameters.pan==14,"part pan isolation failed");
    ram[0xa94]=0;bridge.observe(0xca94,6,ram);check(events.back().part==0&&events.back().parameters.midiLevel==0,"effective level not captured");check(events[0].parameters.midiLevel==100,"event aliases mutable RAM");
    ram[3]=255;bridge.observe(0xc003,7,ram);check(events.size()==3,"invalid boot parameter forwarded");
    ram[3]=75;ram[0xa06]=127;ram[0xa07]=99;ram[0xa08]=50;bridge.observe(0xca06,8,ram);check(events.back().parameters.hold&&events.back().parameters.modulation==99&&events.back().parameters.expression==50,"effective controller snapshot failed");
    ram[6]=1;bridge.observe(0xc006,9,ram);check(events.back().parameters.reverb==1,"melodic reverb switch missing");
    const auto count=events.size();ram[6]=2;bridge.observe(0xc006,10,ram);check(events.size()==count,"invalid part reverb accepted");
    ram[6]=1;ram[5]=2;bridge.observe(0xc005,11,ram);check(events.back().parameters.assignMode==2,"assign mode not observed");
    const auto modes=events.size();ram[5]=4;bridge.observe(0xc005,12,ram);check(events.size()==modes,"invalid assign mode accepted");
    std::cout<<"PASS: firmware parameter isolation, effective values, immutable snapshots, completed signed bend words, deduplication and invalid-value rejection.\n";
}
