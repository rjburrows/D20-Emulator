#include "sequencer_timer.h"
#include <iostream>
#include <stdexcept>

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}
void word(d20::SequencerTimer& timer, unsigned port, unsigned value) {
    check(timer.write(port, value & 255) && timer.write(port + 1, value >> 8), "word write failed");
}
int main() {
    try {
        d20::SequencerTimer t;
        check(t.read(0x10) == 0 && t.read(0x0C) == 255 && t.read(0x0D) == 255
              && t.read(0x16) == 255 && t.read(0x17) == 255, "reset values");
        for (const auto port : {0x00, 0x11, 0x18})
            check(!t.read(port) && !t.write(port, 0), "reserved port accepted");
        t.advance(12345);
        check(t.channels[0].counter == 0xFFFF && !t.interruptVector(), "disabled timer counted");
        t = {};
        word(t, 0x0C, 1); word(t, 0x0E, 3);
        t.write(0x10, 1);
        check(!t.write(0x0C, 2), "counter write accepted during counting");
        t.advance(19); check(t.channels[0].counter == 1, "divider fired early");
        t.advance(1); check(t.channels[0].counter == 0 && !(t.control & 0x40), "zero dwell missing");
        t.advance(20);
        check(t.channels[0].counter == 3 && t.channels[0].overflows == 1 && (t.control & 0x40), "reload or overflow");
        check(!t.interruptVector(), "masked interrupt raised");
        t.write(0x10, 0x11);
        check(t.interruptVector() == 4 && (t.control & 0x40), "enable lost pending overflow");
        t.read(0x0C);
        check(t.interruptVector() == 4, "counter-only read acknowledged interrupt");
        t.read(0x10); t.read(0x0E);
        check(t.interruptVector() == 4, "reload read acknowledged interrupt");
        t.read(0x0D);
        check(!t.interruptVector() && t.channels[0].acknowledgements == 1, "TCR/high read did not acknowledge");
        t.advance(80);
        check(t.channels[0].overflows == 2 && t.interruptVector() == 4, "period or reassertion");
        t.read(0x0C);
        check(t.interruptVector() == 4, "old acknowledgement reused");
        t.read(0x10); t.read(0x0C);
        check(!t.interruptVector(), "TCR/low read did not acknowledge");
        t.write(0x10, 0xC0);
        check(t.control == 0 && !t.interruptVector(), "software set read-only flags");
        const auto frozen = t.channels[0].counter;
        t.advance(10000); check(t.channels[0].counter == frozen, "stop gate failed");
        t = {};
        word(t, 0x0C, 0x0100); t.write(0x10, 1);
        check(t.read(0x0C) == 0, "low read incorrect");
        t.advance(20);
        check(t.read(0x0D) == 1 && t.read(0x0D) == 0, "high-byte latch crossed rollover");
        t.write(0x10, 0); word(t, 0x0C, 0x1234);
        check(t.read(0x0D) == 0x12, "stopped counter write left stale latch");
        t = {};
        word(t, 0x0C, 0); word(t, 0x0E, 0);
        word(t, 0x14, 0); word(t, 0x16, 0);
        t.write(0x10, 0x33); t.advance(60);
        check(t.channels[0].overflows == 3 && t.channels[1].overflows == 3
              && t.interruptVector() == 4, "dual-channel zero reload or priority");
        t.read(0x10); t.read(0x0C);
        check(t.interruptVector() == 6, "channel 0 acknowledgement cleared channel 1");
        t.read(0x14);
        check(!t.interruptVector() && t.channels[1].acknowledgements == 1, "channel 1 acknowledgement");
        d20::SequencerTimer fine;
        word(fine, 0x0C, 16); word(fine, 0x0E, 7);
        word(fine, 0x14, 12); word(fine, 0x16, 4); fine.write(0x10, 0x33);
        auto bulk = fine;
        for (unsigned i = 0; i < 100001; ++i) fine.advance(1);
        bulk.advance(100001);
        check(fine.divider == bulk.divider && fine.control == bulk.control, "chunking changed clock phase");
        for (unsigned i = 0; i < 2; ++i)
            check(fine.channels[i].counter == bulk.channels[i].counter
                  && fine.channels[i].overflows == bulk.channels[i].overflows, "chunking changed counter state");
        t = {};
        check(t.control == 0 && t.divider == 0 && t.channels[0].counter == 0xFFFF
              && t.channels[1].reload == 0xFFFF && t.channels[0].overflows == 0, "reset retained timer state");
        std::cout << "PASS: timer reset, divider, reload, zero period, stop gate, acknowledgement, latch, dual priority and chunking.\n";
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n'; return 1;
    }
}
