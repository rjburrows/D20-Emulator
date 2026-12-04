#include "reserve_bridge.h"
#include <iostream>
#include <stdexcept>
#include <vector>
void check(bool ok,const char*s){if(!ok)throw std::runtime_error(s);}
int main(){std::array<d20::Byte,0x4000> ram{};d20::ReserveBridge b;std::vector<d20::ReserveEvent> e;b.handler=[&](const auto&v){e.push_back(v);};
 b.observe(0xc997,1,ram);check(e.empty(),"unrelated write forwarded");ram[0x998]=0x84;ram[0x999]=28;b.observe(0xc998,2,ram);check(e.size()==1&&e[0].parameters.partials[0]==4,"reserve flags decode");
 ram[0x999]=29;b.observe(0xc999,3,ram);check(e.size()==1,"over-budget transient forwarded");ram[0x999]=27;b.observe(0xc999,4,ram);check(e.size()==2,"valid reserve update missing");b.observe(0xc999,5,ram);check(e.size()==2,"duplicate reserve update");check(e[0].parameters.partials[1]==28,"mutable reserve snapshot");std::cout<<"PASS: reserve range/sum, bookkeeping flags, immutable snapshots and deduplication.\n";}
