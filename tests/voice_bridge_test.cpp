#include "voice_bridge.h"
#include <vector>
#include <iostream>
#include <stdexcept>
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(){
    d20::VoiceBridge b;std::array<d20::Byte,0x4000> ram{};ram[0x1E4+246]='B';std::vector<d20::VoiceEvent> e;
    b.handler=[&](const auto& v){e.push_back(v);};
    b.observe(0xCBE0,0,1,ram);check(e.empty(),"boot write triggered note");
    b.observe(0xCB80,60,2,ram);b.observe(0xCBA0,100,3,ram);b.observe(0xCB20,0x10,4,ram);b.observe(0xCBE0,0,5,ram);
    check(e.size()==1&&e[0].on&&e[0].part==1&&e[0].tone[0]=='B'&&e[0].tick==5,"note assembly failed");
    ram[0x1E4+246]='C';check(e[0].tone[0]=='B',"tone aliases mutable RAM");
    b.observe(0xCBE0,0,6,ram);check(e.size()==1,"duplicate start");
    b.observe(0xCB80,62,7,ram);check(e.size()==2&&!e[1].on&&e[1].key==60,"steal failed to release prior voice");
    b.observe(0xCBA0,127,8,ram);b.observe(0xCBE0,0,9,ram);b.observe(0xCBE0,0x40,10,ram);b.observe(0xCBE0,0x40,11,ram);
    check(e.size()==4&&e[2].on&&!e[3].on&&e[3].key==62,"release pairing failed");
    check(e[0].generation==1&&e[1].generation==1&&e[2].generation==2,"dispatch generations do not distinguish reuse");
    check(e[1].forcedRelease&&!e[3].forcedRelease,"reassignment and gate release conflated");
    b.observe(0xCB81,255,12,ram);b.observe(0xCBA1,100,13,ram);b.observe(0xCB21,0,14,ram);b.observe(0xCBE1,0,15,ram);check(e.size()==4,"invalid key enabled");
    b.observe(0xcb84,60,13,ram);b.observe(0xcba4,100,14,ram);b.observe(0xcb24,0,15,ram);b.observe(0xcbe4,0,16,ram);
    b.observe(0xcb84,255,17,ram);check(!e.back().on&&!e.back().forcedRelease,"invalid-key context clear must respect sustain");
    b.readRhythmTone=[](d20::Address p){check(p==0xd105,"wrong click tone pointer");d20::Tone t{};t[0]='M';return t;};
    ram[0xb10]=5;ram[0xb11]=0xd1;ram[0xbc2]=0;ram[0x10c0]=0;ram[0x10c1]=0x80;
    b.observe(0xcb82,22,16,ram);b.observe(0xcba2,95,17,ram);b.observe(0xcb22,0x80,18,ram);b.observe(0xcbe2,0,19,ram);
    check(e.back().metronome&&e.back().key==22&&e.back().tone[0]=='M',"firmware metronome sentinel filtered as invalid drum");
    const auto count=e.size();ram[0x10c1]=0;b.observe(0xcb83,22,20,ram);b.observe(0xcba3,95,21,ram);b.observe(0xcb23,0x80,22,ram);b.observe(0xcbe3,0,23,ram);check(e.size()==count,"ordinary out-of-range drum accepted as click");
    std::cout<<"PASS: firmware voice assembly, immutable tone snapshot, duplicate suppression, stealing and releases.\n";
}
