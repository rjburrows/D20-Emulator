#include "sequencer_csio.h"
#include <iostream>
#include <stdexcept>
void check(bool condition, const char* why) { if (!condition) throw std::runtime_error(why); }
int main() {
    try {
        d20::SequencerCsio c;
        check(c.control == 7 && !c.interruptPending(), "CSI reset");
        c.advance(100000); check(c.completed == 0, "inactive CSI completed a byte");
        check(!c.writeControl(0x74) && !c.writeControl(0x67), "unsupported duplex or external clock accepted");
        for (unsigned rate = 0; rate < 7; ++rate) {
            c = {}; check(c.writeControl(0x60 | rate), "valid rate rejected");
            const auto period = 8 * (20u << rate);
            c.advance(period - 1);
            check((c.control & 0x20) && !c.interruptPending(), "byte completed early");
            c.advance(1);
            check((c.control & 0xA0) == 0x80 && c.completed == 1 && c.interruptPending(), "byte completion or interrupt");
            check(c.readData() == 0xFF && !c.interruptPending() && c.acknowledged == 1, "TRDR acknowledgement");
            c.readData(); check(c.acknowledged == 1, "duplicate acknowledgement");
            c.advance(period*2); check(c.completed == 1, "receiver rearmed itself");
        }
        c = {}; c.writeControl(0x24); c.advance(2560);
        check(c.completed == 1 && !c.interruptPending(), "EIE mask");
        c.writeControl(0x44); check(c.interruptPending(), "EIE lost pending end flag");
        c.writeControl(0); check(c.control == 0x80, "control write cleared read-only EF");
        c.readData(); c.writeControl(0x80); check(c.control == 0, "control write set EF");
        c.writeControl(0x64); c.advance(100);
        check(!c.writeControl(0x65) && c.remaining == 2460, "changed speed during receive");
        c.writeControl(0x64); check(c.remaining == 2460, "control rewrite restarted byte");
        c.writeControl(0x44); c.advance(10000);
        check(c.remaining == 0 && !c.interruptPending() && c.completed == 1, "cancel gate");
        c.writeControl(0x64); c.advance(100000);
        check(c.completed == 2, "overshoot completed more than one armed byte");
        auto fine = d20::SequencerCsio{}; fine.writeControl(0x64);
        auto bulk = fine;
        for (unsigned i=0;i<3000;++i) fine.advance(1);
        bulk.advance(3000);
        check(fine.control == bulk.control && fine.completed == bulk.completed && fine.remaining == bulk.remaining, "clock chunking changed result");
        c = {}; check(c.control == 7 && c.completed == 0 && c.acknowledged == 0 && c.remaining == 0, "reset retained CSI state");
        std::cout << "PASS: CSI/O receive clocks, mask, acknowledgement, rearm, cancel, invalid modes and chunking.\n";
    } catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
