#include "mcs96_cpu.h"
#include <array>
#include <algorithm>
#include <iostream>
#include <stdexcept>
void check(bool value,const char* why){if(!value)throw std::runtime_error(why);}
struct Fixture {
    Mcs96Cpu cpu;
    std::array<uint8_t,65536> memory{};
    Fixture(bool overrideClock,bool clockHigh){
        // Write the OFF boot latch, read pins, then spin. No Roland ROM bytes.
        const std::array<uint8_t,8> program{0xb1,0xe0,0x0f,0xb0,0x0f,0x40,0x27,0xfe};
        std::copy(program.begin(),program.end(),memory.begin()+0x2080);
        cpu.busRead8=[&](uint16_t address){return memory[address];};
        cpu.inP1Cb=[clockHigh]{return uint8_t(clockHigh?0xff:0xfb);};
        cpu.port1ReadOverrideMask=overrideClock?4:0;
        cpu.reset();
    }
};
int main(){try{
    Fixture generic(false,true);generic.cpu.run(300);
    check(generic.cpu.regFile[0x40]==0xe0,"generic latch behavior changed");
    Fixture high(true,true);high.cpu.run(300);
    check(high.cpu.regFile[0x40]==0xe4&&high.cpu.port1==0xe0,"clock read changed latch or unrelated pins");
    Fixture low(true,false);low.cpu.run(300);
    check(low.cpu.regFile[0x40]==0xe0,"clock low edge lost");
    high.cpu.reset();high.cpu.run(300);
    check(high.cpu.regFile[0x40]==0xe4&&high.cpu.port1==0xe0,"reset lost board clock configuration");
    Fixture edges(true,false);
    // Wait for high, wait for low, then mark completion.
    const std::array<uint8_t,14> both{0xb1,0xe0,0x0f,0x32,0x0f,0xfd,0x3a,0x0f,0xfd,0xb1,0x55,0x40,0x27,0xfe};
    std::copy(both.begin(),both.end(),edges.memory.begin()+0x2080);
    edges.cpu.inP1Cb=[&]{return uint8_t(0xfb|(edges.cpu.totalCycles()%375>=188?4:0));};
    edges.cpu.run(1500);
    check(edges.cpu.regFile[0x40]==0x55&&edges.cpu.port1==0xe0,"OFF latch blocked clock handshake");
    Fixture isolated(false,true);isolated.cpu.run(300);
    check(isolated.cpu.regFile[0x40]==0xe0,"board override leaked across instances");
    std::cout<<"PASS: board clock pin override, both edges with OFF latch, unchanged GPIO/default, reset and isolation.\n";
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
