#include "mcs96_cpu.h"
#include <array>
#include <algorithm>
#include <iostream>
#include <stdexcept>
void check(bool condition, const char* why) { if (!condition) throw std::runtime_error(why); }
constexpr unsigned period = 24 * 65536;
struct Fixture {
    std::array<uint8_t, 65536> memory{};
    Mcs96Cpu cpu;
    unsigned handlers = 0;
    Fixture(bool peripheralEnable = true, bool maskEnable = true) {
        // Synthetic reset: stack, IOC1 gate, interrupt mask, EI, self-loop.
        const std::array<uint8_t,13> setup{0xA1,0x00,0xFF,0x18,
            0xB1,uint8_t(peripheralEnable ? 4 : 0),0x16,
            0xB1,uint8_t(maskEnable ? 1 : 0),0x08,0xFB,0x27,0xFE};
        std::copy(setup.begin(), setup.end(), memory.begin()+0x2080);
        memory[0x2000] = 0x40; memory[0x2001] = 0x20;
        // Handler reads IOS1 twice and Timer1 once, then returns.
        const std::array<uint8_t,10> handler{0xB0,0x16,0x42,0xB0,0x16,0x43,0xA0,0x0A,0x44,0xF0};
        std::copy(handler.begin(),handler.end(),memory.begin()+0x2040);
        cpu.busRead8 = [&](uint16_t a) { return memory[a]; };
        cpu.busWrite8 = [&](uint16_t a,uint8_t v) { memory[a]=v; };
        cpu.onFetch = [&](uint16_t pc) { if (pc==0x2040) ++handlers; };
        cpu.reset();
    }
    void fine(unsigned cycles) {
        const auto end = cpu.totalCycles()+cycles;
        while(cpu.totalCycles()<end) cpu.run(1);
    }
};
int main() {
    try {
        Fixture f;
        f.cpu.run(period-100);
        check(f.cpu.totalCycles()<period && f.cpu.timer1_overflows==0 && f.handlers==0, "timer overflowed early");
        f.cpu.run(1000);
        check(f.cpu.timer1_overflows==1 && f.handlers==1, "missing Timer1 vector dispatch");
        check((f.cpu.regFile[0x42]&0x20) && f.cpu.regFile[0x43]==0 && !(f.cpu.ios1&0x20), "IOS1 overflow/read-clear");
        check((unsigned(f.cpu.regFile[0x44]) | unsigned(f.cpu.regFile[0x45])<<8)<100, "timer counter did not wrap");
        f.cpu.run(period*2);
        check(f.cpu.timer1_overflows==3 && f.handlers==3, "periodic IRQ did not reassert");
        Fixture gate(false); gate.cpu.run(period+1000);
        check(gate.cpu.timer1_overflows==1 && gate.handlers==0 && (gate.cpu.ios1&0x20), "IOC1 mask or unmasked status flag");
        Fixture masked(true,false); masked.cpu.run(period+1000);
        check(masked.cpu.timer1_overflows==1 && masked.handlers==0 && (masked.cpu.ios1&0x20), "INT_MASK gate");
        const auto beforeReset = f.cpu.totalCycles();
        f.cpu.reset();
        check(f.cpu.base_timer1==beforeReset && f.cpu.timer1_overflows==0 && !(f.cpu.ios1&0x20), "reset retained timer phase or flag");
        f.cpu.run(period-100);
        check(f.cpu.timer1_overflows==0, "reset did not start a full timer period");
        f.cpu.run(1000); check(f.cpu.timer1_overflows==1 && f.handlers==4, "reset timer IRQ did not restart");
        Fixture fine, bulk;
        fine.fine(period*2+2000); bulk.cpu.run(int(fine.cpu.totalCycles()));
        check(fine.cpu.timer1_overflows==bulk.cpu.timer1_overflows && fine.handlers==bulk.handlers
            && fine.cpu.ios1==bulk.cpu.ios1, "scheduler chunk size changed timer events");
        Fixture other;
        check(other.cpu.timer1_overflows==0 && other.handlers==0, "timer state leaked across instances");
        std::cout << "PASS: 8097BH Timer1 boundary, vector, IOS1 read-clear, IOC1/CPU masks, reset, chunking and instance isolation.\n";
    } catch(const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
