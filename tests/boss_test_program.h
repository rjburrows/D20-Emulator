#pragma once
#include <cstdint>
#include <vector>
// Original test microcode, NOT a Roland ROM or an approximation of its effects.
// Each program is a stereo delay. Different banks choose different delays;
// level zero is silent. This exercises interpreter/routing/lifecycle mechanics.
inline std::vector<std::uint8_t> bossTestProgram() {
    std::vector<std::uint8_t> rom(32768);
    for(unsigned mode=0;mode<8;++mode)for(unsigned level=0;level<8;++level)for(unsigned time=0;time<2;++time) {
        const unsigned base=mode*4096+level*512+time*256;
        for(unsigned cycle=0;cycle<256;cycle+=4){rom[base+cycle+1]=0x16;rom[base+cycle+3]=0x10;}
        if(!level)continue;
        const unsigned delay=256+mode*64+level*16+time*2048;
        const auto instruction=[&](unsigned cycle,unsigned address,unsigned a,unsigned b){rom[base+cycle]=std::uint8_t(address);rom[base+cycle+1]=std::uint8_t(a);rom[base+cycle+2]=std::uint8_t((address>>8)|0x40);rom[base+cycle+3]=std::uint8_t(b);};
        instruction(0,0,1,0x10);instruction(0x80,0x2000,1,0x10);
        instruction(0xb8,(0x4000-delay)&0x3fff,2,0xf0);
        instruction(0xdc,(0x6000-delay)&0x3fff,2,0xf0);
    }
    return rom;
}
