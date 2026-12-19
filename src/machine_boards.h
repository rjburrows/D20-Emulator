#pragma once
#include "sound_edits.h"
#include "la32_preview.h"
// Internal bus models shared by the machine and diagnostic probes.
#include "mcs96_cpu.h"
#include "startup_devices.h"
#include "sequencer_timer.h"
#include "sequencer_csio.h"
#include "panel_matrix.h"
#include "panel_leds.h"
extern "C" {
#include "z180.h"
}

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace d20::detail {
using d20::Address;
using d20::Byte;
using d20::Rom;
using BatteryRam = std::array<Byte, 0x8000>;

struct Access {
    std::string_view operation;
    Address address;
    Address pc;
    Byte value = 0;
};

inline void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}

// Boot-only mappings from the D-10 board layout and D-20 ROM evidence.
// The write-only latches capture startup values pending device routing.
struct MainBoard {
    const Rom& rom;
    bool startup = false;
    const d20::PresetRom* presets = nullptr;
    bool stopAtServiceLoop = true;
    Mcs96Cpu cpu{};
    std::array<Byte, 0x4000> fixedRam{};
    BatteryRam batteryRam{};
    std::uint64_t batteryRevision=0, soundRevision=0;
    std::array<Byte, 0x200> keyboardScanRam{};
    std::array<Byte, 0x104> voiceRegisters{};
    std::array<Byte, 0xC0> voiceEventRegisters{};
    unsigned voiceWrites = 0;
    mutable La32Preview la32;
    Byte bank = 0;
    Byte outputLatch = 0;
    Byte latch0280 = 0;
    Byte latch0800 = 0;
    Byte latch0900 = 0;
    Address pc = 0;
    unsigned instructions = 0;
    unsigned factoryInitializations = 0;
    unsigned valueAdc = 0, valueStartAdc = 0;
    std::uint64_t valueSlewStart = 0;
    unsigned valueLevel() const {
        const int delta=int(valueAdc)-int(valueStartAdc);
        const auto duration=std::uint64_t(delta<0?-delta:delta)*12000;
        if(!duration)return valueAdc;
        const auto elapsed=std::min(cpu.totalCycles()-valueSlewStart,duration);
        return unsigned(int(valueStartAdc)+int(std::int64_t(delta)*std::int64_t(elapsed)/std::int64_t(duration)));
    }
    unsigned batteryAdc = 614; // Nominal 3 V battery, 5 V reference, 10-bit ADC.
    unsigned serviceLoopVisits = 0;

    Byte read(Address address) const {
        if(startup && address==0x0400) return la32.readStatus(&fixedRam);
        if (startup && address >= 0x0C00 && address < 0x0E00)
            return keyboardScanRam[address - 0x0C00];
        if (address >= 0x1000 && address < 0x8000)
            return rom[address];
        if (address >= 0x8000 && address < 0xC000 && bank < 4)
            return rom[bank * 0x4000 + address - 0x8000];
        if (startup && address >= 0x8000 && address < 0xC000 && (bank == 0x20 || bank == 0x21))
            return batteryRam[(bank - 0x20) * 0x4000 + address - 0x8000];
        if (startup && presets && address >= 0x8000 && address < 0xC000 && bank >= 0x28 && bank <= 0x2F)
            return (*presets)[(bank - 0x28) * 0x4000 + address - 0x8000];
        // Empty M-256 card socket: pulled-up data bus, no writable storage.
        if(startup && address>=0x8000 && address<0xC000 && (bank==0x30 || bank==0x31))return 0xFF;
        if (address >= 0xC000)
            return fixedRam[address - 0xC000];
        throw Access{"memory read", address, pc};
    }

    void write(Address address, Byte value) {
        if (address == 0x0100)
            bank = value;
        else if (address == 0x0200)
            outputLatch = value;
        else if (startup && address == 0x0280)
            latch0280 = value;
        else if (startup && address == 0x0800)
            latch0800 = value;
        else if (startup && address == 0x0900)
            latch0900 = value;
        else if (startup && address >= 0x0C00 && address < 0x0E00)
            keyboardScanRam[address - 0x0C00] = value;
        else if (startup && address >= 0x8000 && address < 0xC000 && (bank == 0x20 || bank == 0x21)) {
            auto& byte=batteryRam[(bank - 0x20) * 0x4000 + address - 0x8000];
            if(byte!=value){byte=value;++batteryRevision;}
        }
        else if(startup && address>=0x8000 && address<0xC000 && (bank==0x30 || bank==0x31)) {
            // No card is mounted; writes cannot persist.
        }
        else if (address >= 0xC000) {
            const unsigned offset = address - 0xC000;
            if (SoundEdits::contains(offset) && fixedRam[offset] != value)
                ++soundRevision;
            fixedRam[offset] = value;
        }
        else if (startup && address >= 0x0400 && address < 0x04C0) {
            voiceEventRegisters[address - 0x0400] = value; ++voiceWrites;
        }
        else if (startup && (address >= 0x04C0 && address <= 0x05C3)) {
            voiceRegisters[address - 0x04C0] = value;
            ++voiceWrites;
        }
        else
            throw Access{"memory write", address, pc, value};
    }

    void reset() {
        cpu.busRead8 = [this](Address address) { return read(address); };
        cpu.busWrite8 = [this](Address address, Byte value) { write(address, value); };
        cpu.onFetch = [this](Address address) {
            pc = address;
            ++instructions;
            if (address == 0x69E5)
                ++factoryInitializations;
            if (startup && address == 0x214E && ++serviceLoopVisits == 2 && stopAtServiceLoop)
                throw Access{"firmware service loop", address, pc};
        };
        // D-10 family input model: battery OK and 32 kHz sample-clock level.
        // 64,000 edges/s at nominal 12 MHz gives a 375-clock full period.
        if (startup) cpu.analogInputCb = [this](unsigned channel) { return std::uint16_t(channel == 4 ? batteryAdc : channel == 3 ? valueLevel() : 0); };
        if (startup) cpu.inP0Cb = [this] {
            const auto phase = cpu.totalCycles() % 375;
            return Byte(0x80 | (phase >= 188 ? 0x10 : 0));
        };
        // A/B 1.12 waits for both P1.2 edges at 0x671E/0x6721 when
        // committing LA32 voice registers. Provisional 32 kHz clock, like P0.4.
        // This is the adapter's abstracted synchronization input, not a full
        // electrical model of the reverb gate array. Boot writes P1=e0; an
        // enabled reverb later releases P1.2, but OFF need not do so. Do not let
        // that output latch clamp our clock and wedge the original voice loop
        // after a warm/project restore. All other pins retain latch semantics.
        if (startup) {
            cpu.port1ReadOverrideMask = 0x04;
            cpu.inP1Cb = [this] {
                return Byte(0xFB | (cpu.totalCycles() % 375 >= 188 ? 0x04 : 0));
            };
        }
        la32=La32Preview{};
        cpu.reset();
        pc = cpu.pc();
        require(pc == 0x2080, "unexpected 8097BH reset vector");
    }

    std::optional<Access> advance(int cycles) {
        try {
            cpu.run(cycles);
        } catch (const Access& access) {
            return access;
        }
        return std::nullopt;
    }

    Access run() {
        reset();
        if (const auto access = advance(2'000'000))
            return *access;
        throw std::runtime_error("A/B reset trace reached cycle limit");
    }
};

// The C-board ROM is directly mapped at reset. Model only the internal I/O
// registers touched before the first external access.
struct SequencerBoard {
    const Rom& rom;
    bool startup = false;
    bool linked = false;
    bool stopAtServiceLoop = true;
    Z180Context cpu{};
    std::optional<Access> stop{};
    Byte interruptTrapControl = 0x01;
    Byte interruptVectorLow = 0;
    std::array<Byte, 0x40> internalPorts{};
    d20::SequencerRam ram{};
    d20::SequencerMmu mmu{};
    d20::StartupDma dma{};
    d20::SequencerTimer timer{};
    unsigned timerInterrupts = 0;
    d20::SequencerCsio csio{};
    unsigned csioInterrupts = 0;
    unsigned midiTxCycles = 0, midiTxBytes = 0;
    Byte midiTransmitting=0;
    std::function<void(Byte)> midiTransmitByte;
    unsigned midiRxBytes = 0, midiRxReads = 0, midiRxOverruns = 0;
    std::optional<Byte> midiReceived{};
    d20::StartupLcd lcd{};
    d20::LcdUploadDma lcdDma{};
    d20::NoDiskFloppy floppy{};
    d20::PanelMatrix panel{};
    d20::PanelLeds leds{};
    Byte panelSelect = 0;
    Byte panelOutput = 0;
    unsigned instructions = 0;
    unsigned serviceLoopVisits = 0;
    std::optional<Byte> receivedByte{};
    Byte receivedLatch=0;
    std::function<void(Byte)> transmitByte{};

    void receiveMidi(Byte value) {
        if (!(internalPorts[0] & 0x40)) return; // Receiver disabled.
        ++midiRxBytes;
        if (midiReceived) { internalPorts[4] |= 0x40; ++midiRxOverruns; return; }
        midiReceived = value; internalPorts[4] |= 0x80;
    }

    Byte unmapped(std::string_view operation, Address address, Byte value = 0) {
        if (!stop)
            stop = Access{operation, address, cpu.M1PC, value};
        return 0;
    }

    Byte readPort(Address address) {
        if (address == 0x34)
            return interruptTrapControl;
        if(address==0x38)return mmu.commonBase;
        if(address==0x39)return mmu.bankBase;
        if(address==0x3a)return mmu.boundaries;
        if (startup) {
            if (address == 0x0A) return csio.control;
            if (address == 0x0B) return csio.readData();
            if (linked && address == 0x08) {
                if (!midiReceived) return 0;
                const auto value = *midiReceived; midiReceived.reset();
                internalPorts[4] &= ~0x80; ++midiRxReads; return value;
            }
            if (linked && address == 0x09) {
                // RDR1 remains readable when empty; the floppy load path
                // explicitly flushes it before re-enabling interboard RX.
                const Byte value = receivedByte.value_or(receivedLatch);
                receivedLatch=value;
                receivedByte.reset();
                internalPorts[5] &= ~0x80;
                return value;
            }
            if (address < 0x06)
                return internalPorts[address];
            if (address < 0x40) {
                if (const auto value = timer.read(static_cast<Byte>(address))) return *value;
            }
            if (address < 0x40) {
                if (const auto value = dma.read(static_cast<Byte>(address)))
                    return *value | (address == 0x30 && lcdDma.masterEnabled ? 1 : 0);
            }
            const auto port = static_cast<Byte>(address);
            if (port == 0xC0)
                return panel.read(panelSelect);
            if (const auto value = floppy.read(port))
                return *value;
        }
        return unmapped("I/O read", address);
    }

    void writePort(Address address, Byte value) {
        switch (address) {
        case 0x33: interruptVectorLow = value & 0xE0; return;
        case 0x34: interruptTrapControl = value; return;
        case 0x36: internalPorts[address] = value; return;
        default: break;
        }
        if (startup) {
            if (address == 0x0A) {
                if (!csio.writeControl(value)) unmapped("CSI/O configuration", address, value);
                return;
            }
            if (linked && address == 0x06) {
                require(!midiTxCycles, "ASCI0 transmitter overwritten before completion");
                internalPorts[4] &= ~0x02;
                midiTransmitting=value;
                midiTxCycles = 1600; // 320 us at the C board's 5 MHz clock.
                return;
            }
            if (linked && address == 0x07 && transmitByte) {
                internalPorts[5] &= ~0x02;
                transmitByte(value);
                return;
            }
            if (address < 0x40 && timer.write(static_cast<Byte>(address), value)) return;
            if (address < 0x40 && lcdDma.write(static_cast<Byte>(address), value,
                                             internalPorts[0x32], rom, ram, lcd))
                return;
            if (address < 0x40 && dma.write(static_cast<Byte>(address), value, ram))
                return;
            switch (address) {
            case 0x00: case 0x01: case 0x02: case 0x03:
            case 0x32:
                // Boot configures these before using the serial or DMA devices.
                if (linked && address == 0 && (value & 8)) internalPorts[4] &= ~0x70;
                internalPorts[address] = value;
                return;
            case 0x04: case 0x05: // ASCI interrupt enables. Transmit data register is empty.
                internalPorts[address] = (value & 0x09)
                    | (linked ? internalPorts[address] & 0xF6 : 0x02);
                return;
            case 0x38: mmu.commonBase = value; return;
            case 0x39: mmu.bankBase = value; return;
            case 0x3A: mmu.boundaries = value; return;
            default: break;
            }
            // The external decoder on the CPU board uses low address lines.
            const auto port = static_cast<Byte>(address);
            if (floppy.write(port, value))
                return;
            switch (port) {
            case 0x80: if (lcd.command(value)) return; break;
            case 0x81: lcd.write(value); return;
            case 0xA0: panelOutput = value; leds.data(value); return;
            case 0xC0: panelSelect = value; leds.select(value); return;
            default: break;
            }
        }
        unmapped("I/O write", address, value);
    }

    std::optional<Byte> mappedByte(Address address) const {
        const auto physical = startup ? mmu.translate(address) : address;
        if (physical < (startup ? rom.size() : 0x8000))
            return rom[physical];
        if (startup && physical >= d20::sequencerRamBase && physical < d20::sequencerRamBase + ram.size())
            return ram[physical - d20::sequencerRamBase];
        return std::nullopt;
    }

    Byte readMemory(Address address) {
        if (const auto value = mappedByte(address))
            return *value;
        return unmapped("memory read", address);
    }

    void writeMemory(Address address, Byte value) {
        const auto physical = mmu.translate(address);
        if (startup && physical >= d20::sequencerRamBase && physical < d20::sequencerRamBase + ram.size())
            ram[physical - d20::sequencerRamBase] = value;
        else
            unmapped("memory write", address, value);
    }

    void reset() {
        cpu.memParam = cpu.ioParam = this;
        cpu.memRead = [](void* context, Address address) -> Byte {
            return static_cast<SequencerBoard*>(context)->readMemory(address);
        };
        cpu.memWrite = [](void* context, Address address, Byte value) {
            static_cast<SequencerBoard*>(context)->writeMemory(address, value);
        };
        cpu.ioRead = [](void* context, Address address) {
            return static_cast<SequencerBoard*>(context)->readPort(address);
        };
        cpu.ioWrite = [](void* context, Address address, Byte value) {
            static_cast<SequencerBoard*>(context)->writePort(address, value);
        };
        Z180RESET(&cpu);
        if (linked)
            internalPorts[4] = internalPorts[5] = 0x02;
        require(cpu.PC == 0, "unexpected Z180 reset vector");
    }

    unsigned step() {
        if (startup && cpu.PC == 0x0373 && ++serviceLoopVisits == 2 && stopAtServiceLoop) {
            stop = Access{"firmware service loop", cpu.PC, cpu.PC};
            return 0;
        }
        if (startup) {
            const Byte status = internalPorts[5];
            const bool receiveIrq = (status & 0x88) == 0x88 && (internalPorts[1] & 0x40);
            const bool transmitIrq = (status & 0x03) == 0x03 && (internalPorts[1] & 0x20);
            if (const auto vector = timer.interruptVector()) {
                if (cpu.IFF1 && !cpu.defer_int) ++timerInterrupts;
                Z180INT_IM2(&cpu, interruptVectorLow | *vector);
            } else if (csio.interruptPending()) {
                if (cpu.IFF1 && !cpu.defer_int) ++csioInterrupts;
                Z180INT_IM2(&cpu, interruptVectorLow | 0x0C);
            } else if (linked && (((internalPorts[4] & 3) == 3 && (internalPorts[0] & 0x20))
                       || ((internalPorts[4] & 0x88) == 0x88 && (internalPorts[0] & 0x40)))) {
                Z180INT_IM2(&cpu, interruptVectorLow | 0x0E);
            } else if (linked && (receiveIrq || transmitIrq))
                Z180INT_IM2(&cpu, interruptVectorLow | 0x10);
            else
                Z180NOINT(&cpu);
        }
        // libz180 does not implement SLP. Inspect the mapped opcode bytes
        // without recording speculative reads as device accesses.
        require(mappedByte(cpu.PC) != 0xED || mappedByte(Address(cpu.PC + 1)) != 0x76,
                "Z180 SLP requires sleep and wake semantics");
        const auto cycles = Z180Execute(&cpu);
        if (startup) timer.advance(cycles);
        // Independent startup remains an unclocked-CSI reference fixture.
        if (linked) csio.advance(cycles);
        if (midiTxCycles) {
            if (cycles >= midiTxCycles) { midiTxCycles = 0; internalPorts[4] |= 2; ++midiTxBytes;if(midiTransmitByte)midiTransmitByte(midiTransmitting); }
            else midiTxCycles -= cycles;
        }
        ++instructions;
        require(cpu.UFO == 0, "Z180 encountered an illegal opcode");
        return cycles;
    }

    Access run() {
        reset();
        for (unsigned i = 0; i < 10'000; ++i) {
            step();
            if (stop)
                return *stop;
        }
        throw std::runtime_error("C reset trace reached instruction limit");
    }
};

}
