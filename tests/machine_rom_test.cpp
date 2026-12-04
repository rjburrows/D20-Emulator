#include "machine.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void display(const d20::Machine& machine, bool performance) {
    const auto s = machine.snapshot();
    check(s.fault.empty(), s.fault.c_str());
    check(s.lcd.row(0) == (performance ? "I-A11 SPLIT C4  " : "Part1      CH 01")
          && s.lcd.row(1) == (performance ? "<Initial Patch> " : "I-A11:AcouPiano1"),
          "machine API LCD differs from expected firmware display");
}
void toggles(d20::Machine& machine, bool initiallyPerformance = false) {
    for (unsigned index = 0; index < 3; ++index) {
        const auto now = machine.snapshot().ticks;
        machine.setPanelSwitch(3, 5, true);
        machine.runUntil(now + 1'440'000);
        machine.setPanelSwitch(3, 5, false);
        machine.runUntil(now + 24'000'000);
        display(machine, (index % 2 == 0) != initiallyPerformance);
    }
}
int main() {
    try {
        d20::Firmware firmware;
        check(bool(std::cin.read(reinterpret_cast<char*>(firmware.main.data()), firmware.main.size()))
              && bool(std::cin.read(reinterpret_cast<char*>(firmware.sequencer.data()), firmware.sequencer.size()))
              && bool(std::cin.read(reinterpret_cast<char*>(firmware.presets.data()), firmware.presets.size()))
              && std::cin.peek() == std::char_traits<char>::eof(), "expected A/B, C and preset images");
        d20::Machine machine(firmware), chunked(firmware);
        machine.runUntil(72'000'000);
        for (std::uint64_t tick = 250'000; tick <= 72'000'000; tick += 250'000) chunked.runUntil(tick);
        display(machine, false); display(chunked, false);
        const auto a = machine.snapshot(), b = chunked.snapshot();
        check(a.mainInstructions == b.mainInstructions && a.sequencerInstructions == b.sequencerInstructions
              && a.ticks == b.ticks && machine.batteryRam() == chunked.batteryRam(),
              "real-ROM chunking changed machine state");
        check(a.factoryInitializations == 1, "cold boot skipped factory initialization");
        const auto retained = machine.batteryRam();
        toggles(machine);
        display(chunked, false); // Second instance is unaffected by input.
        machine.reset(true);
        machine.runUntil(72'000'000);
        display(machine, true); // Firmware restores the mode retained before reset.
        const auto warm = machine.batteryRam();
        check(machine.snapshot().factoryInitializations == 0
              && std::equal(retained.begin()+0x80, retained.begin()+0x80+246, warm.begin()+0x80),
              "warm reset changed retained tone or ran factory initialization");
        toggles(machine, true);
        machine.reset();
        machine.runUntil(72'000'000);
        display(machine, false);
        check(machine.snapshot().factoryInitializations == 1, "cold reset failed to initialize again");
        d20::Machine midi(firmware);
        midi.runUntil(72'000'000);
        const d20::Byte program[] = {0xC0, 1};
        check(midi.queueMidi(72'000'000, program, 2), "MIDI queue rejected program change");
        midi.runUntil(84'000'000);
        auto midiView = midi.snapshot();
        check(midiView.fault.empty() && midiView.midiRxReads == 2 && midiView.lcd.row(1) == "I-A12:AcouPiano2", "firmware MIDI program change failed");
        const auto writesBefore = midiView.voiceWrites;
        const d20::Byte notes[] = {0x90, 60, 100, 0x80, 60, 0};
        check(midi.queueMidi(84'000'000, notes, 6), "MIDI queue rejected note");
        midi.runUntil(96'000'000);
        midiView = midi.snapshot();
        check(midiView.fault.empty() && midiView.midiRxReads == 8 && midiView.midiRxOverruns == 0
              && midiView.voiceWrites > writesBefore, "firmware MIDI note handling failed");
        std::cout << "PASS: original firmware consumes MIDI program change and note on/off, updates LCD and writes voice registers.\n";
        std::cout << "PASS: machine API real-ROM cold/warm/cold reset, tone retention, chunk equivalence, two-instance isolation and repeated Multi/Perf.\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n'; return 1;
    }
}
