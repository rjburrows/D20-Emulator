#include "mcs96_cpu.h"
#include <array>
#include <algorithm>
#include <iostream>
#include <stdexcept>
void check(bool c,const char* why) { if(!c) throw std::runtime_error(why); }
struct Fixture {
    Mcs96Cpu cpu;
    std::array<uint8_t,65536> mem{};
    unsigned seen=99, calls=0, irq=0;
    Fixture(unsigned channel,unsigned sample,bool callback=true) {
        const std::array<uint8_t,13> code{0xA1,0,0xFF,0x18,0xB1,2,8,0xFB,0xB1,uint8_t(8|channel),2,0x27,0xFE};
        std::copy(code.begin(),code.end(),mem.begin()+0x2080);
        mem[0x2002]=0x40;mem[0x2003]=0x20;
        const std::array<uint8_t,7> handler{0xB0,2,0x1C,0xB0,3,0x1D,0xF0};
        std::copy(handler.begin(),handler.end(),mem.begin()+0x2040);
        cpu.busRead8=[&](uint16_t a){return mem[a];};
        cpu.busWrite8=[&](uint16_t a,uint8_t v){mem[a]=v;};
        cpu.onFetch=[&](uint16_t pc){if(pc==0x2040)++irq;};
        if(callback)cpu.analogInputCb=[&,sample](unsigned channel){seen=channel;++calls;return uint16_t(sample);};
        cpu.reset();
    }
};
int main() {
 try {
    for(unsigned channel=0;channel<8;++channel) {
        Fixture f(channel,614);
        for(unsigned n=0;n<50 && !f.cpu.ad_done;++n) f.cpu.run(1);
        check(f.cpu.ad_done && (f.cpu.ad_result&8) && f.irq==0,"conversion busy/deadline");
        check(f.calls==1 && f.seen==channel,"callback channel or sampling count");
        f.cpu.run(1000);
        check(!f.cpu.ad_done && !(f.cpu.ad_result&8) && f.irq==1,"completion IRQ");
        const unsigned got=f.cpu.regFile[0x1C]|(unsigned(f.cpu.regFile[0x1D])<<8);
        check(got==((614<<6)|channel),"10-bit result alignment or channel metadata");
        f.cpu.reset();check(!f.cpu.ad_done && f.cpu.ad_result==0,"reset kept conversion");
    }
    Fixture unbound(4,614,false);unbound.cpu.run(2000);
    check(unbound.cpu.regFile[0x1D]==0 && unbound.calls==0,"unbound default changed");
    Fixture saturated(4,65535);saturated.cpu.run(2000);
    check(saturated.cpu.regFile[0x1D]==255,"ADC input did not saturate at 10 bits");
    Fixture low(4,409);low.cpu.run(2000);
    check(low.cpu.regFile[0x1D]==102,"low battery conversion byte");
    Fixture healthy(4,614);healthy.cpu.run(2000);
    check(healthy.cpu.regFile[0x1D]==153 && low.cpu.regFile[0x1D]==102,"ADC instance isolation");
    std::cout << "PASS: ADC all channels, busy/completion IRQ, alignment, reset, default, saturation and battery samples.\n";
 } catch(const std::exception& e) {std::cerr << "FAIL: " << e.what() << '\n';return 1;}
}
