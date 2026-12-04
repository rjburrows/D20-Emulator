#include "master_tune_bridge.h"
#include <iostream>
#include <stdexcept>
#include <vector>
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(){
    std::array<d20::Byte,0x4000> ram{};ram[0x994]=64;
    d20::MasterTuneBridge bridge;std::vector<d20::MasterTuneEvent> events;bridge.handler=[&](const auto&e){events.push_back(e);};
    bridge.observe(0xc994,1,ram);bridge.observe(0xd100,2,ram);check(events.empty(),"torn pitch word forwarded");
    bridge.observe(0xd101,3,ram);check(events.size()==1&&events[0].parameters.pitchDelta==0&&events[0].tick==3,"initial completed tuning missing");
    bridge.observe(0xd101,4,ram);check(events.size()==1,"duplicate tuning emitted");
    ram[0x994]=0;ram[0x1100]=0x55;ram[0x1101]=0xff;bridge.observe(0xd101,5,ram);check(events.size()==2&&events.back().parameters.pitchDelta==-171,"negative offset decoded incorrectly");
    ram[0x994]=255;ram[0x1100]=168;ram[0x1101]=0;bridge.observe(0xd101,6,ram);check(events.size()==3&&events.back().parameters.value==127,"bookkeeping bit/range incorrect");
    ram[0x1100]=169;bridge.observe(0xd101,7,ram);check(events.size()==3,"inconsistent firmware offset accepted");
    check(events[0].parameters.value==64,"event aliases mutable RAM");
    std::cout<<"PASS: completed tuning words, signed endpoints, immutable snapshots, bookkeeping, deduplication and invalid offsets.\n";
}
