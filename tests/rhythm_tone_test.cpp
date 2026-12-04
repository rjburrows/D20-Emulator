#include "rhythm_tone.h"
#include "voice_bridge.h"
#include <iostream>
#include <stdexcept>
void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
int main(){
 d20::PresetRom preset{};std::array<d20::Byte,0x4000> ram{};std::array<d20::Byte,0x8000> battery{};
 preset[0x1200]='T';preset[0x120c]=5;for(unsigned i=0;i<58;++i){preset[0x120e + i]=d20::Byte(i);preset[0x1248+i]=d20::Byte(i+1);}
 auto tone=d20::rhythmTone(0x1200,preset,ram,battery);check(tone[0]=='T'&&tone[14]==0&&tone[72]==0&&tone[130]==1&&tone[188]==1,"compressed active/muted partial decoding failed");
 battery[0x80]='U';ram[0x994]='E';check(d20::rhythmTone(0x8080,preset,ram,battery)[0]=='U'&&d20::rhythmTone(0xc994,preset,ram,battery)[0]=='E',"memory/edit tone source failed");
 bool rejected=false;try{d20::rhythmTone(0x4000,preset,ram,battery);}catch(const std::runtime_error&){rejected=true;}check(rejected,"invalid preset pointer accepted");
 d20::VoiceBridge bridge;d20::VoiceEvent event;unsigned events=0;bridge.readRhythmTone=[&](d20::Address pointer){check(pointer==0x1200,"wrong firmware tone pointer");return tone;};bridge.handler=[&](const auto&e){event=e;++events;};
 ram[0xbc0]=6;ram[0x10c6]=48;ram[0xc0]=79;ram[0xc1]=88;ram[0xc2]=14;ram[0xb10]=0;ram[0xb11]=0x12;
 bridge.observe(0xcb80,0,1,ram);bridge.observe(0xcba0,121,2,ram);bridge.observe(0xcb20,0x80,3,ram);bridge.observe(0xcbe0,0,4,ram);
 check(events==1&&event.on&&event.part==8&&event.key==0&&event.rhythmNote==36&&event.rhythmTimbre==79&&event.rhythmLevel==88&&event.rhythmPan==14&&event.tone[0]=='T',"rhythm snapshot/slot/setup mapping failed");
 tone[0]='X';ram[0xc1]=0;check(event.tone[0]=='T'&&event.rhythmLevel==88,"rhythm event aliases live data");bridge.observe(0xcbe0,64,5,ram);check(events==2&&!event.on&&event.key==0,"hi-hat key release was not preserved");
 ram[0xc0]=127;bridge.observe(0xcb81,36,6,ram);bridge.observe(0xcba1,100,7,ram);bridge.observe(0xcb21,0x80,8,ram);ram[0xbc1]=6;bridge.observe(0xcbe1,0,9,ram);check(events==2,"OFF setup emitted a rhythm note");
 std::cout<<"PASS: compressed/memory/edited rhythm tones, pointer bounds, immutable per-drum metadata and firmware hat key release.\n";
}
