#include "machine_internal.h"
#include "mcs96_cpu.h"
#include "startup_devices.h"
#include "boot_trace.h"
#include "sequencer_timer.h"
#include "sequencer_csio.h"
#include "panel_matrix.h"
extern "C" {
#include "z180.h"
}

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace {

using namespace d20::detail;

void printAccess(std::string_view board, unsigned instructions, const Access& access) {
    std::cout << board << ": " << instructions << " instructions, checkpoint is "
              << access.operation << " 0x" << std::hex << access.address
              << " at PC 0x" << access.pc;
    if (access.operation.find("write") != std::string_view::npos)
        std::cout << " (value 0x" << unsigned(access.value) << ')';
    std::cout << std::dec << '\n';
}

BatteryRam runLinked(const Rom& program, const Rom& sequencerRom, const d20::PresetRom& presets, bool events,
                     const BatteryRam* retained = nullptr, bool panelTest = false, bool lowBattery = false, bool interactive = false) {
    const d20::BootTrace trace(events);
    d20::detail::LinkedMachine machine(d20::Firmware{program, sequencerRom, presets}, retained, lowBattery,
        [&](const char* board, const std::string& message, Address pc) { trace.event(board, message, pc); });
    auto& main = machine.main;
    auto& sequencer = machine.sequencer;
    auto& mainTime = machine.mainTime;
    auto& sequencerTime = machine.sequencerTime;
    auto& mainToSequencer = machine.mainToSequencer;
    auto& sequencerToMain = machine.sequencerToMain;
    auto& abTimerHandlers = machine.abTimerHandlers;
    auto& batteryWarnings = machine.batteryWarnings;
    bool pressed = false, released = false;
    auto& mainStop = machine.mainStop;
    std::uint64_t budget = 72'000'000;
    std::optional<std::uint64_t> releaseAt;
    bool initialReady = false;
    const auto snapshot = [&] {
        trace.state(std::min(mainTime, sequencerTime), main.pc, sequencer.cpu.PC, main.bank,
                    main.instructions, sequencer.instructions, mainToSequencer, sequencerToMain,
                    sequencer.lcd, sequencer.timer.channels[0].overflows, sequencer.timerInterrupts,
                    sequencer.csio.completed, sequencer.csioInterrupts, sequencer.lcdDma.transferredBytes,
                    main.cpu.timer1_overflows, abTimerHandlers, main.fixedRam[0xF50E - 0xC000],
                    main.factoryInitializations, retained != nullptr, sequencer.midiTxBytes);
    };
    machine.onSnapshot = snapshot;
    while (!machine.stopped()) {
        const auto now = std::min(mainTime, sequencerTime);
        if (now >= budget) {
            if (!interactive) break;
            if (!initialReady) {
                require(sequencer.lcd.row(0) == "Part1      CH 01" && sequencer.lcd.row(1) == "I-A11:AcouPiano1",
                        "interactive boot did not reach Part1");
                initialReady = true;
            }
            snapshot();
            trace.ready();
            std::string command;
            if (!std::getline(std::cin, command) || command == "quit") break;
            if (command != "tap") {
                trace.event("Control", "Unknown command; expected tap or quit", sequencer.cpu.PC);
                continue;
            }
            sequencer.panel.set(3, 5, true);
            releaseAt = now + 1'440'000;
            budget = now + 24'000'000;
            trace.event("Panel", "Multi/Perf pressed on retained machine", sequencer.cpu.PC);
        }
        if (releaseAt && now >= *releaseAt) {
            sequencer.panel.set(3, 5, false); releaseAt.reset();
            trace.event("Panel", "Multi/Perf released", sequencer.cpu.PC);
        }
        if (panelTest && !pressed && now >= 48'000'000) {
            require(sequencer.lcd.row(0) == "Part1      CH 01" && sequencer.lcd.row(1) == "I-A11:AcouPiano1",
                    "panel test started before normal boot display");
            sequencer.panel.set(3, 5, true); // SW13: Multi/Perf, SWS3/SWD5.
            pressed = true;
            trace.event("Panel", "Multi/Perf pressed (SW13, SWS3/SWD5)", sequencer.cpu.PC);
        }
        if (panelTest && pressed && !released && now >= 49'440'000) {
            sequencer.panel.set(3, 5, false);
            released = true;
            trace.event("Panel", "Multi/Perf released", sequencer.cpu.PC);
        }
        machine.step();
    }
    snapshot();
    if (sequencer.readMemory(0x88FE) & 0x08)
        trace.event("C LCD", "Display hold bit remains set at RAM 0x88FE; normal refresh is gated by firmware 0x0AD8", sequencer.cpu.PC);
    if (mainStop) printAccess("A/B link", main.instructions, *mainStop);
    if (sequencer.stop) printAccess("C link", sequencer.instructions, *sequencer.stop);
    std::cout << "Battery ADC byte: " << unsigned(main.read(0xF50E)) << ", warning requests: " << batteryWarnings << "\n";
    std::cout << "A/B factory initializations: " << main.factoryInitializations << "\n";
    std::cout << "A/B Timer1 overflows: " << main.cpu.timer1_overflows << ", handler entries: " << abTimerHandlers << "\n";
    std::cout << "AB flags AB/B6/D7: " << unsigned(main.cpu.regFile[0xAB]) << "/"
              << unsigned(main.cpu.regFile[0xB6]) << "/" << unsigned(main.cpu.regFile[0xD7]) << "\n";
    std::cout << "C flags 8814/881E/881F/88FF: " << unsigned(sequencer.readMemory(0x8814)) << "/"
              << unsigned(sequencer.readMemory(0x881E)) << "/" << unsigned(sequencer.readMemory(0x881F))
              << "/" << unsigned(sequencer.readMemory(0x88FF))
              << "; LCD mode 88FE: " << unsigned(sequencer.readMemory(0x88FE))
              << "; LCD DMA total: " << sequencer.lcdDma.transferredBytes << "\n";
    std::cout << "CSI/O completions: " << sequencer.csio.completed
              << ", accepted interrupts: " << sequencer.csioInterrupts
              << ", acknowledgements: " << sequencer.csio.acknowledged << "\n";
    std::cout << "Timer 0 overflows: " << sequencer.timer.channels[0].overflows
              << ", accepted timer interrupts: " << sequencer.timerInterrupts
              << ", acknowledgements: " << sequencer.timer.channels[0].acknowledgements << "\n";
    std::cout << "Link A/B -> C: " << mainToSequencer << " bytes\n"
              << "Link C -> A/B: " << sequencerToMain << " bytes\n"
              << "LCD |" << sequencer.lcd.row(0) << "|\n"
              << "LCD |" << sequencer.lcd.row(1) << "|\n";
    require(sequencer.csioInterrupts > 0 && sequencer.csio.acknowledged > 0
            && sequencer.csio.acknowledged <= sequencer.csioInterrupts
            && sequencer.csioInterrupts - sequencer.csio.acknowledged <= 1,
            "linked firmware did not service clocked receive interrupts");
    require(sequencer.timerInterrupts > 0
            && sequencer.timer.channels[0].acknowledgements > 0
            && sequencer.timer.channels[0].acknowledgements <= sequencer.timerInterrupts
            && sequencer.timerInterrupts - sequencer.timer.channels[0].acknowledgements <= 1,
            "linked firmware did not handle and acknowledge timer interrupts");
    require(mainToSequencer > 0 && sequencerToMain > 0, "inter-board UART exchange did not occur");
    if (sequencer.stop) {
        std::ostringstream boundary;
        boundary << "Stopped at unmodeled C " << sequencer.stop->operation << " 0x"
                 << std::hex << sequencer.stop->address << " at PC 0x" << sequencer.stop->pc;
        trace.end(boundary.str());
    }
    else if (mainStop)
        trace.end("Stopped at unmodeled A/B memory access " + std::to_string(mainStop->address));
    else {
        require(abTimerHandlers > 0 && !(sequencer.readMemory(0x88FE) & 8),
                "linked boot did not enable normal LCD refresh");
        if (interactive)
            require(initialReady, "interactive session ended before boot");
        else if (panelTest)
            require(pressed && released && sequencer.lcd.row(0) == "I-A11 SPLIT C4  "
                    && sequencer.lcd.row(1) == "<Initial Patch> ",
                    "Multi/Perf press did not select the Performance display");
        else
            require(sequencer.lcd.row(0) == "Part1      CH 01" && sequencer.lcd.row(1) == "I-A11:AcouPiano1",
                    "linked boot did not reach the factory Part1 display");
        require((lowBattery ? batteryWarnings > 0 : batteryWarnings == 0), "battery warning did not match ADC input");
        require(main.factoryInitializations == (retained ? 0u : 1u), "retained RAM was reinitialized");
        if (retained)
            require(std::equal(retained->begin() + 0x80, retained->begin() + 0x80 + 246,
                               main.batteryRam.begin() + 0x80), "warm boot did not preserve the initialized tone");
        trace.end(interactive ? "Interactive session closed." : panelTest ? "Multi/Perf test complete: original firmware selected the Performance display."
                  : retained ? "Warm boot verified: battery RAM retained, factory initialization skipped, Part1 display ready."
                  : "Boot reached factory Part1 / AcouPiano1 display. Six-second capture complete.");
    }
    return main.batteryRam;
}

void selfTest() {
    Rom program{};
    program[0xC004] = 0x5A;
    MainBoard main{program};
    main.write(0x0100, 3);
    main.write(0xFFFE, 0x12);
    require(main.read(0x8004) == 0x5A && main.read(0xFFFE) == 0x12,
            "A/B bank window or fixed RAM test failed");
    MainBoard retained{program, true};
    retained.write(0x0100, 0x20);
    retained.write(0x8000, 0x35);
    retained.write(0x0100, 0x21);
    retained.write(0x8000, 0x57);
    retained.reset();
    retained.write(0x0100, 0x20);
    require(retained.read(0x8000) == 0x35 && retained.read(0xC000) == 0,
            "battery RAM bank aliases work RAM or was lost on reset");
    retained.write(0x0100, 0x21);
    require(retained.read(0x8000) == 0x57, "battery RAM banks alias");

    // Synthetic code exercises Z180-specific IN0, MLT, and OUT0.
    Rom z180Program{0xED, 0x38, 0x34,       // IN0 A,(0x34)
                    0x01, 0x03, 0x07,       // LD BC,0x0703
                    0xED, 0x4C,             // MLT BC
                    0xED, 0x39, 0x33,       // OUT0 (0x33),A (only upper bits are writable)
                    0xED, 0x09, 0xC0};      // OUT0 (0xC0),C
    SequencerBoard sequencer{z180Program};
    const auto stop = sequencer.run();
    require(sequencer.instructions == 5 && sequencer.cpu.R1.br.A == 1
            && sequencer.interruptVectorLow == 0
            && stop.pc == 11 && stop.address == 0xC0 && stop.value == 21,
            "Z180 IN0, MLT, or OUT0 test failed");
    std::cout << "PASS: A/B bank and stack RAM, Z180 IN0/MLT/OUT0.\n";

    SequencerBoard serial{program, true};
    serial.linked = true;
    serial.reset();
    require(serial.readPort(5) == 2, "ASCI reset transmitter is not empty");
    serial.internalPorts[5] = 0x82;
    serial.writePort(5, 0x09);
    require(serial.readPort(5) == 0x8B, "ASCI status write changed read-only flags");
    serial.receivedByte = 0x57;
    require(serial.readPort(9) == 0x57 && !serial.receivedByte
            && serial.readPort(5) == 0x0B, "ASCI receive did not consume data and clear RDRF");
    Byte sent = 0;
    serial.transmitByte = [&](Byte value) { sent = value; };
    serial.writePort(7, 0xA6);
    require(sent == 0xA6 && serial.readPort(5) == 0x09,
            "ASCI transmitter did not deliver byte and clear TDRE");
    // IM2 vector table at 0050 routes ASCI1 to 1234 with a writable stack.
    Rom irqRom{};
    irqRom[0x50] = 0x34; irqRom[0x51] = 0x12;
    SequencerBoard irq{irqRom, true};
    irq.linked = true; irq.reset();
    irq.mmu = {0x18, 0x18, 0xC8};
    irq.cpu.R1.wr.SP = 0xFF00; irq.cpu.IFF1 = 1; irq.cpu.IFF2 = 1;
    irq.interruptVectorLow = 0x40;
    irq.internalPorts[1] = 0x40;
    irq.internalPorts[5] = 0x82; // RDRF set but RX interrupt disabled.
    irq.step();
    require(irq.cpu.PC == 1, "ASCI raised disabled receive interrupt");
    irq.internalPorts[5] |= 8;
    irq.step();
    require(irq.cpu.PC == 0x1234, "ASCI receive IM2 vector dispatch failed");
    std::cout << "PASS: ASCI receive, transmit, read-only flags, IRQ gating and IM2 vector.\n";
    // Both sources pending: timer wins; serial remains asserted after timer ack.
    irqRom[0x44] = 0x00; irqRom[0x45] = 0x20;
    irq.cpu.IFF1 = 1; irq.cpu.defer_int = 0;
    irq.timer.write(0x0C, 0); irq.timer.write(0x0D, 0);
    irq.timer.write(0x10, 0x11); irq.timer.advance(20);
    irq.step();
    require(irq.cpu.PC == 0x2000 && irq.timerInterrupts == 1,
            "timer IM2 vector did not take priority over ASCI1");
    irq.timer.read(0x10); irq.timer.read(0x0C);
    irq.cpu.IFF1 = 1; irq.cpu.defer_int = 0;
    irq.step();
    require(irq.cpu.PC == 0x1234, "timer acknowledgement lost pending serial IRQ");
    std::cout << "PASS: timer IM2 priority and serial IRQ after acknowledgement.\n";
    irqRom[0x4C] = 0x00; irqRom[0x4D] = 0x30;
    irq.csio.writeControl(0x64); irq.csio.advance(2560);
    irq.cpu.IFF1 = 1; irq.cpu.defer_int = 0;
    irq.step();
    require(irq.cpu.PC == 0x3000 && irq.csioInterrupts == 1,
            "CSI/O IM2 vector did not take priority over ASCI1");
    irq.csio.readData(); irq.cpu.IFF1 = 1; irq.cpu.defer_int = 0;
    irq.step();
    require(irq.cpu.PC == 0x1234, "CSI/O acknowledgement lost serial IRQ");
    std::cout << "PASS: CSI/O IM2 priority and serial delivery after TRDR read.\n";



    irqRom[0x4E] = 0x21; irqRom[0x4F] = 0x43;
    SequencerBoard midi{irqRom, true}; midi.linked = true; midi.reset();
    midi.mmu = {0x18, 0x18, 0xC8}; midi.cpu.R1.wr.SP = 0xFF00;
    midi.writePort(0, 0x20); midi.writePort(6, 0xFE);
    require(midi.midiTxCycles == 1600 && midi.readPort(4) == 0, "ASCI0 transmit did not clear TDRE");
    midi.step(); require(midi.midiTxCycles > 0 && midi.midiTxBytes == 0, "ASCI0 completed too early");
    for (unsigned i = 0; i < 1024 && midi.midiTxCycles; ++i) midi.step();
    require(midi.midiTxBytes == 1 && midi.readPort(4) == 2, "ASCI0 completion did not reassert TDRE");
    midi.writePort(4, 1); midi.writePort(1, 0x20); midi.writePort(5, 1);
    midi.interruptVectorLow = 0x40; midi.cpu.IFF1 = 1; midi.step();
    require(midi.cpu.PC == 0x4321, "ASCI0 transmit IM2 priority failed");
    midi.writePort(4, 0); midi.cpu.IFF1 = 1; midi.cpu.defer_int = 0; midi.step();
    require(midi.cpu.PC == 0x1234, "ASCI0 interrupt masking lost ASCI1 request");
    std::cout << "PASS: MIDI OUT ASCI0 completion, TDRE, vector, priority and masking.\n";

    midi.receiveMidi(0x90); require(!midi.midiReceived, "disabled MIDI receiver accepted byte");
    midi.writePort(0, 0x40); midi.writePort(4, 8); midi.receiveMidi(0x90);
    require((midi.readPort(4) & 0x88) == 0x88, "MIDI RX ready/enable missing");
    midi.cpu.IFF1 = 1; midi.cpu.defer_int = 0; midi.step();
    require(midi.cpu.PC == 0x4321, "MIDI RX IM2 dispatch/priority failed");
    require(midi.readPort(8) == 0x90 && !(midi.readPort(4) & 0x80) && midi.midiRxReads == 1, "MIDI RDR consumption failed");
    midi.receiveMidi(1); midi.receiveMidi(2);
    require(midi.midiRxOverruns == 1 && (midi.readPort(4) & 0x40), "MIDI overrun not reported");
    midi.writePort(0, 0x48);
    require(!(midi.readPort(4) & 0x70) && midi.readPort(8) == 1, "MIDI error reset/retained byte failed");
    std::cout << "PASS: MIDI IN receive gate, RDRF, IM2, consumption, overrun and EFR.\n";

    Rom pinProgram{};
    pinProgram[0x2080] = 0x27; pinProgram[0x2081] = 0xFE; // SJMP self
    MainBoard pins{pinProgram, true}; pins.reset();
    require(pins.cpu.inP0Cb && pins.cpu.inP0Cb() == 0x80, "main input battery/sample reset level");
    require(!pins.advance(200) && pins.cpu.inP0Cb() == 0x90, "main sample-clock input did not rise");
    require(!pins.advance(160) && pins.cpu.inP0Cb() == 0x80, "main sample-clock input did not fall");
    std::cout << "PASS: mainboard battery/sample input levels through CPU stepping.\n";

    const d20::SequencerMmu normal{0x18, 0x18, 0xC8};
    const d20::SequencerMmu disk{0x18, 0x08, 0x85};
    require(normal.translate(0x7FFF) == 0x7FFF && normal.translate(0x8000) == 0x20000
            && normal.translate(0xC000) == 0x24000 && disk.translate(0x5000) == 0xD000,
            "C-board MMU translation failed");
    SequencerBoard memory{program, true};
    memory.writePort(0x3A, 0x88);
    for (const Byte base : {0x18, 0x20, 0x28}) {
        memory.writePort(0x38, base);
        memory.writeMemory(0x8000, base);
    }
    for (const Byte base : {0x18, 0x20, 0x28}) {
        memory.writePort(0x38, base);
        require(memory.readMemory(0x8000) == base, "C-board RAM banks alias");
    }
    d20::StartupLcd lcd;
    require(lcd.command(0x0C) && lcd.command(0xC0), "LCD rejected startup commands");
    lcd.write('A');
    require(lcd.row(0) == std::string(16, ' ') && lcd.row(1) == "A               ",
            "LCD wrote to the wrong row");
    require(lcd.command(0x01) && lcd.row(1) == std::string(16, ' '), "LCD did not clear");
    require(lcd.command(0x7F), "LCD rejected character RAM address");
    lcd.write(0xFF);
    lcd.write(0x12);
    require(lcd.characterRam()[63] == 0x1F && lcd.characterRam()[0] == 0x12
            && lcd.row(1) == std::string(16, ' '), "LCD character RAM wrap or isolation failed");
    require(lcd.command(0x01) && lcd.characterRam()[0] == 0x12,
            "LCD clear erased character RAM");
    std::cout << "PASS: C-board normal and disk MMU maps, LCD addressing and clear.\n";

    d20::NoDiskFloppy floppy;
    require(floppy.write(0xE1, 0x44) && floppy.read(0xE1) == 0x44
            && floppy.write(0xE2, 0x03) && floppy.read(0xE2) == 0x40
            && floppy.write(0xE3, 0x08) && floppy.setup == 0x08
            && !floppy.read(0xE0) && !floppy.write(0xE0, 0),
            "floppy register or no-disk status test failed");
    std::cout << "PASS: floppy control readback, no-disk status and unmapped data port.\n";

    d20::StartupDma dma;
    d20::SequencerRam dmaRam{};
    dmaRam[3] = 0xA5;
    constexpr std::array<Byte, 8> transfer{3, 0, 2, 2, 0, 2, 3, 0};
    for (std::size_t i = 0; i < transfer.size(); ++i)
        require(dma.write(0x20 + i, transfer[i], dmaRam), "DMA register write failed");
    require(dma.write(0x31, 0x16, dmaRam) && dma.write(0x30, 0x70, dmaRam)
            && dmaRam[2] == 0 && dma.read(0x30) == 0x32,
            "DMA ignored the channel write-enable gate");
    require(dma.write(0x30, 0x62, dmaRam) && dma.transferredBytes == 3
            && dmaRam[0] == 0xA5 && dmaRam[1] == 0xA5 && dmaRam[2] == 0xA5
            && dma.read(0x20) == 0 && dma.read(0x23) == 0xFF && dma.read(0x26) == 0
            && dma.read(0x30) == 0x33, "DMA reverse overlap or completion failed");
    require(!dma.write(0x30, 0x62, dmaRam) && dma.transferredBytes == 3,
            "DMA accepted an out-of-range restart");
    std::cout << "PASS: DMA gate, reverse overlap, terminal count and bounds.\n";

    d20::LcdUploadDma glyphDma;
    d20::StartupLcd glyphLcd;
    Rom glyphRom{};
    glyphRom[0x0100] = 0x1B;
    glyphRom[0x0101] = 0x0E;
    constexpr std::array<Byte, 8> glyphTransfer{0, 1, 0, 0x81, 0, 0, 2, 0};
    for (unsigned i = 0; i < glyphTransfer.size(); ++i) {
        if (i != 5)
            require(glyphDma.write(0x28 + i, glyphTransfer[i], 0x08, glyphRom, dmaRam, glyphLcd),
                    "LCD DMA register write failed");
    }
    require(glyphLcd.command(0x40)
            && glyphDma.write(0x30, 0x93, 0x08, glyphRom, dmaRam, glyphLcd)
            && glyphDma.transferredBytes == 2
            && glyphLcd.characterRam()[0] == 0x1B && glyphLcd.characterRam()[1] == 0x0E,
            "LCD DMA did not transfer the ROM pixels");
    std::cout << "PASS: retained RAM bank isolation and LCD character DMA.\n";
}

void verifyNoDiskRoutine(const Rom& sequencerRom) {
    constexpr Address returnAddress = 0x0068;
    SequencerBoard board{sequencerRom, true};
    board.reset();
    board.mmu = {0x18, 0x08, 0x85};
    board.cpu.PC = 0x6A6E;
    board.cpu.R1.wr.SP = 0x8A00;
    board.writeMemory(0x8A00, static_cast<Byte>(returnAddress));
    board.writeMemory(0x8A01, returnAddress >> 8);
    for (unsigned steps = 0; steps < 16 && !board.stop && board.cpu.PC != returnAddress; ++steps)
        board.step();
    require(!board.stop && board.cpu.PC == returnAddress && (board.cpu.R1.br.F & F_C)
            && board.readMemory(0x9716) == 1,
            "C firmware did not take the no-disk branch");
    std::cout << "PASS: C ROM media check returned the Insert Disk error.\n";
}

// Explicit seeded-buffer test, performed after the independent boot assertions.
// It proves the ROM refresh pipeline, not normal idle-screen selection.
void verifyLcdRefresh(SequencerBoard& board) {
    const std::string first = "LCD PIPELINE OK ";
    const std::string second = "FIRMWARE ACTIVE ";
    for (unsigned i = 0; i < 16; ++i) {
        board.writeMemory(0x89A0 + i, first[i]);
        board.writeMemory(0x89B0 + i, second[i]);
    }
    board.stop.reset(); board.stopAtServiceLoop = false; board.linked = true;
    board.internalPorts[4] = board.internalPorts[5] = 2;
    board.cpu.IFF1 = 1;
    board.csio = {}; board.csio.writeControl(0x64);
    const auto transferred = board.lcdDma.transferredBytes;
    const auto invoke = [&](Address entry) {
        board.cpu.PC = entry; board.cpu.R1.wr.SP = 0xFF00;
        board.writeMemory(0xFF00, 0x68); board.writeMemory(0xFF01, 0);
        for (unsigned n = 0; n < 1000 && !board.stop && board.cpu.PC != 0x0068; ++n) board.step();
        require(!board.stop && board.cpu.PC == 0x0068, "LCD ROM helper did not return");
    };
    board.cpu.R1.wr.HL = 0x89A0;
    invoke(0x0B58); // Queue two rows through the original driver.
    for (unsigned n = 0; n < 5000 && board.readMemory(0x88FF); ++n) invoke(0x0B40);
    require(board.lcd.row(0) == first && board.lcd.row(1) == second
            && board.readMemory(0x88FF) == 0 && board.lcdDma.transferredBytes == transferred + 32
            && board.csioInterrupts > 0,
            "seeded ROM LCD refresh did not complete two rows through CSI/O and DMA");
    std::cout << "PASS: seeded LCD buffer refreshed both rows through original ROM, CSI/O and DMA.\n";
}

void runStartup(const Rom& program, const Rom& sequencerRom, const d20::PresetRom& presets) {
    MainBoard main{program, true};
    main.presets = &presets;
    SequencerBoard sequencer{sequencerRom, true};
    main.reset();
    sequencer.reset();
    std::optional<Access> mainStop;
    // Interleave bounded instruction slices. This diagnostic uses CPU
    // cycles as budgets. It does not establish the hardware clock ratio.
    for (unsigned slice = 0; slice < 65'536 && !(mainStop && sequencer.stop); ++slice) {
        if (!mainStop)
            mainStop = main.advance(256);
        if (!sequencer.stop) {
            for (unsigned cycles = 0, steps = 0; cycles < 256 && steps < 256 && !sequencer.stop; ++steps)
                cycles += sequencer.step();
        }
    }
    if (mainStop)
        printAccess("A/B startup", main.instructions, *mainStop);
    else
        std::cout << "A/B startup: " << main.instructions << " instructions, last PC 0x"
                  << std::hex << main.pc << " bank 0x" << unsigned(main.bank) << std::dec << '\n';
    if (sequencer.stop)
        printAccess("C startup", sequencer.instructions, *sequencer.stop);
    else
        std::cout << "C startup: " << sequencer.instructions << " instructions, last PC 0x"
                  << std::hex << sequencer.cpu.PC << std::dec << '\n';
    std::cout << "A/B voice-register writes: " << main.voiceWrites << '\n'
              << "C startup DMA bytes: " << sequencer.dma.transferredBytes << '\n'
              << "A/B factory initializations: " << main.factoryInitializations << '\n'
              << "LCD DMA bytes: " << sequencer.lcdDma.transferredBytes << '\n'
              << "LCD |" << sequencer.lcd.row(0) << "|\n"
              << "LCD |" << sequencer.lcd.row(1) << "|\n";
    require(mainStop && sequencer.stop, "startup probe reached slice limit");
    require(main.voiceWrites == 92 && main.voiceRegisters[0x05C1 - 0x04C0] == 0xC0
            && main.voiceRegisters[0] == 0xFF && main.voiceRegisters[0x0543 - 0x04C0] == 0x80,
            "A/B voice setup diverged");
    require(main.latch0280 == 0x2E && main.latch0800 == 0x08 && main.latch0900 == 0x08
            && std::equal(main.keyboardScanRam.begin(), main.keyboardScanRam.begin() + 0x100,
                          program.begin() + 0xC1E3)
            && main.keyboardScanRam[0x17F] == 0x08
            && main.batteryRam[0x7FFE] == 0x55 && main.batteryRam[0x7FFF] == 0xAA,
            "A/B startup did not initialize keyboard scan RAM and battery RAM");
    require(mainStop->operation == "firmware service loop" && main.factoryInitializations == 1,
            "A/B cold boot did not reach its service loop");
    require(sequencer.lcd.row(0) == "* Roland  D-20 *"
            && sequencer.lcd.row(1) == " LA Synthesizer ",
            "C firmware did not write the startup banner");
    require(sequencer.floppy.setup == 0x08 && sequencer.floppy.control == 0x40
            && sequencer.floppy.driveSelect == 0 && sequencer.timer.channels[0].reload == 0x0516,
            "C startup did not configure the floppy controller and timer reload");
    constexpr auto fillStart = 0x37820 - d20::sequencerRamBase;
    constexpr auto fillEnd = 0x37FF0 - d20::sequencerRamBase;
    constexpr auto firstReadback = 0x2343C - d20::sequencerRamBase;
    const auto erased = [](Byte value) { return value == 0xFF; };
    require(sequencer.dma.transferredBytes == 2004
            && std::all_of(sequencer.ram.begin() + fillStart, sequencer.ram.begin() + fillEnd, erased)
            && std::all_of(sequencer.ram.begin() + firstReadback,
                           sequencer.ram.begin() + firstReadback + 4, erased),
            "C startup DMA fill or readback diverged");
    require(sequencer.lcdDma.transferredBytes == 64
            && std::equal(sequencer.lcd.characterRam().begin(), sequencer.lcd.characterRam().end(),
                          sequencerRom.begin() + 0x0C6E),
            "C firmware did not upload the original custom glyphs");
    require(sequencer.stop->operation == "firmware service loop",
            "C firmware did not reach its service loop");
    MainBoard warm{program, true};
    warm.presets = &presets;
    warm.batteryRam = main.batteryRam;
    warm.reset();
    const auto warmStop = warm.advance(16'000'000);
    require(warmStop && warmStop->operation == "firmware service loop"
            && warm.factoryInitializations == 0
            && std::equal(main.batteryRam.begin() + 0x80, main.batteryRam.begin() + 0x80 + 246,
                          warm.batteryRam.begin() + 0x80),
            "A/B warm boot did not preserve the initialized tone and RAM signature");
    std::cout << "PASS: A/B cold initialization and warm boot retained battery RAM.\n"
              << "PASS: C firmware uploaded all 64 original LCD glyph bytes.\n";
    verifyNoDiskRoutine(sequencerRom);
    verifyLcdRefresh(sequencer);
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--self-test") {
            selfTest();
            return 0;
        }
        const bool interactiveWarm = argc == 2 && std::string_view(argv[1]) == "--interactive-warm-events";
        const bool interactive = interactiveWarm || (argc == 2 && std::string_view(argv[1]) == "--interactive-events");
        const bool panelTest = argc == 2 && std::string_view(argv[1]) == "--panel-events";
        const bool lowBattery = argc == 2 && std::string_view(argv[1]) == "--low-battery-events";
        const bool warm = interactiveWarm || (argc == 2 && std::string_view(argv[1]) == "--warm-events");
        const bool events = interactive || panelTest || warm || lowBattery || (argc == 2 && std::string_view(argv[1]) == "--events");
        const bool linked = events || (argc == 2 && std::string_view(argv[1]) == "--linked");
        const bool startup = linked || (argc == 2 && std::string_view(argv[1]) == "--startup");
        require(argc == 1 || startup, "usage: reset-probe [--self-test|--startup|--linked|--events|--panel-events|--warm-events|--low-battery-events]");
        Rom program{}, sequencerRom{};
        d20::PresetRom presets{};
        require(bool(std::cin.read(reinterpret_cast<char*>(program.data()), program.size()))
                && bool(std::cin.read(reinterpret_cast<char*>(sequencerRom.data()), sequencerRom.size()))
                && (!startup || bool(std::cin.read(reinterpret_cast<char*>(presets.data()), presets.size())))
                && (interactive || std::cin.peek() == std::char_traits<char>::eof()) && !std::cin.bad(),
                "expected A/B and C images plus the preset ROM for startup");

        if (startup) {
            if (linked) {
                if (warm) {
                    const auto retained = runLinked(program, sequencerRom, presets, false);
                    runLinked(program, sequencerRom, presets, events, &retained, false, false, interactive);
                } else runLinked(program, sequencerRom, presets, events, nullptr, panelTest, lowBattery, interactive);
            }
            else runStartup(program, sequencerRom, presets);
            return 0;
        }
        MainBoard main{program};
        const auto mainStop = main.run();
        printAccess("A/B reset at 0x2080", main.instructions, mainStop);
        require(mainStop.operation == "memory write" && mainStop.address == 0x05C2
                && mainStop.pc == 0x83D5 && mainStop.value == 0 && main.bank == 3,
                "A/B reset diverged from the A/B 1.12 checkpoint");

        SequencerBoard sequencer{sequencerRom};
        const auto sequencerStop = sequencer.run();
        printAccess("C reset at 0x0000", sequencer.instructions, sequencerStop);
        require(sequencerStop.operation == "I/O write" && sequencerStop.address == 0x00C0
                && sequencerStop.pc == 0x0096 && sequencerStop.value == 0
                && sequencer.interruptTrapControl == 0 && sequencer.interruptVectorLow == 0x40,
                "C reset diverged from the C 1.11 checkpoint");
    } catch (const std::exception& error) {
        std::cerr << "reset-probe: " << error.what() << '\n';
        return 1;
    }
}
