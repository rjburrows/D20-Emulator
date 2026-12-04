#include "la32_preview.h"
#include <stdexcept>
#include <iostream>
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(){
    std::array<d20::Byte,0x4000> ram{};d20::La32Preview a,b;
    ram[0xC40]=0x20;ram[0xC81]=3;
    check(!a.service(0x214E,3,ram),"ack outside verified wait");
    check(!a.service(0x68D0,4,ram),"ack for another context");
    const auto before=ram;check(a.service(0x68D0,3,ram)==true,"matching voice not acknowledged");
    check(ram==before,"handshake modified firmware RAM");
    check(!a.service(0x68D0,3,ram),"duplicate pending interrupt");
    check(a.readStatus()==1&&a.statusReads==1,"wrong slot status");
    check(a.service(0x68D0,3,ram)==false,"missing falling edge");
    check(b.statusReads==0&&b.readStatus()==0x80,"instances share status");
    ram[0xC40]=0x40;
    check(a.service(0x68D0,3,ram)==true&&a.readStatus()==1,"releasing PCM voice not acknowledged");
    check(a.service(0x68D0,3,ram)==false,"missing release-ack falling edge");
    ram[0xC40]=0x80;check(!a.service(0x68D0,3,ram),"inactive voice acknowledged");
    ram[0xC40+62]=0x28;ram[0xC81+62]=7;
    check(a.service(0x68CB,7,ram)==true&&a.readStatus()==0,"slot 31 wrap encoding incorrect");
    d20::La32Preview natural;ram.fill(0);ram[0xc40]=0x20;ram[0xc81]=3;
    std::array<std::uint32_t,32> ends{};natural.beginVoice(3,7);ends[3]=7;natural.completeVoices(ends);
    check(!natural.service(0x214e,0,ram),"natural completion arrived during uncommitted dispatch");
    check(natural.service(0x214e,0,ram,true)==true,"natural voice end not signalled");
    natural.beginVoice(3,8);check(natural.readStatus(&ram)==0x80,"stale pending completion freed replacement voice");
    check(natural.service(0x214e,0,ram,true)==false,"stale completion missing falling edge");
    natural.completeVoices(ends);check(!natural.service(0x214e,0,ram,true),"old generation accepted");
    ends[3]=8;natural.completeVoices(ends);const auto untouched=ram;
    check(natural.service(0x214e,0,ram,true)==true&&natural.readStatus(&ram)==1,"current generation not completed");
    check(ram==untouched&&natural.naturalCompletions==1,"natural feedback patched RAM or lost count");
    check(natural.service(0x214e,0,ram,true)==false,"natural IRQ lacks falling edge");ram[0xc40]=0x80;
    check(!natural.service(0x214e,0,ram,true),"already freed physical slot completed twice");
    std::cout<<"PASS: LA32 preview status, matching allocated slot, IRQ edges, no RAM patches and isolation.\n";
}
