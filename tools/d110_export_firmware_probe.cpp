// Optional, headless receiver check. External Di-111 bus/LCD fixture required;
// see docs/d110-export.md. No renderer, ROM patches or receiver RAM injection.
#include "d110_bus.h"
#include "mcs96_cpu.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>
using Bytes = std::vector<uint8_t>;

static Bytes read(const char* path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error(std::string("Missing input: ") + path);
    return {std::istreambuf_iterator<char>(input), {}};
}
int main(int argc, char** argv) {
    try {
        if (argc != 4) throw std::runtime_error("usage: probe FIRMWARE PRESETS EXPORTED.syx");
        const auto firmware = read(argv[1]), presets = read(argv[2]), sysex = read(argv[3]);
        if (firmware.size() != 32768 || presets.size() != 131072 || (sysex.size() != 18448 && sysex.size()!=360))
            throw std::runtime_error("Expected 32 KB firmware, 128 KB presets and common/Rhythm export");
        D110Bus bus;
        Mcs96Cpu cpu;
        bus.setFirmwareRom(firmware.data(), firmware.size());
        bus.setPresetsRom(presets.data(), presets.size());
        cpu.busRead8 = [&](uint16_t address) { return bus.read(address); };
        cpu.busWrite8 = [&](uint16_t address, uint8_t value) { bus.write(address, value); };
        bool clock = false;
        cpu.inP0Cb = [&] { return uint8_t(0x80 | (clock ? 0x10 : 0)); };
        const auto tick = [&] { cpu.run(3840); clock = !clock; };
        const auto run = [&](unsigned ticks) { while (ticks--) tick(); };
        const auto send = [&](const Bytes& frame) {
            for (auto byte : frame) {
                unsigned wait = 0;
                while (!cpu.serialRxReady()) {
                    tick();
                    if (++wait > 3125) throw std::runtime_error("UART stalled");
                }
                cpu.serialWrite(byte);
                tick();
            }
            run(160); // 51.2 ms between blocks, in emulated time.
        };
        // Original factory initialization gesture; only firmware writes its RAM.
        bus.setButton(0, true, false);
        cpu.reset(); run(15625);
        bus.setButton(0, false, false); run(2500);
        bus.setButton(0, true, true); run(1250);
        bus.setButton(0, false, true); run(12500);
        cpu.reset(); run(15625);
        std::cout << "Boot PC=" << std::hex << cpu.pc() << " unit="
                  << unsigned(bus.rams[0x2db6]) << std::dec << '\n';
        const auto before = bus.rams;
        unsigned frames = 0;
        size_t cursor = 0;
        while (cursor < sysex.size()) {
            const auto start = cursor;
            while (cursor < sysex.size() && sysex[cursor] != 247) ++cursor;
            if (cursor == sysex.size()) throw std::runtime_error("Unterminated SysEx");
            ++cursor;
            const Bytes frame(sysex.begin() + start, sysex.begin() + cursor);
            const unsigned count = unsigned(frame.size()) - 10;
            if (count > 256 || frame.size() < 11 || frame[0] != 240 || frame[1] != 65
                || frame[3] != 22 || frame[4] != 18)
                throw std::runtime_error("Not an expected D-110 DT1 frame");
            const unsigned area = frame[5], offset = frame[6] * 128 + frame[7];
            const unsigned ram = area == 8 ? 0x4000 + offset
                               : area == 5 ? 0x2994 + offset
                               : area == 3 ? 0x2000 + offset : 0xffff;
            if (ram + count > bus.rams.size()) throw std::runtime_error("Unexpected destination");
            send(frame);
            for (unsigned i = 0; i < count; ++i)
                if (bus.rams.at(ram + i) != frame[8 + i])
                    throw std::runtime_error("Firmware mismatch: frame " + std::to_string(frames)
                                             + ", RAM " + std::to_string(ram + i));
            ++frames;
        }
        const bool rhythmOnly=sysex.size()==360;
        if (frames != (rhythmOnly?2u:70u) || !std::equal(before.begin(), before.begin() + 0x2000, bus.rams.begin()))
            throw std::runtime_error("Wrong frame count or Patch memory changed");
        if(rhythmOnly){
            if(sysex[5]!=3||sysex[6]!=1||sysex[7]!=0x10||sysex[271]!=3||sysex[272]!=3||sysex[273]!=0x10)throw std::runtime_error("Rhythm addresses differ from manual 03 01 10 / 03 03 10");
            unsigned changed=0;for(unsigned i=0x2090;i<0x21e4;++i)if(before[i]!=bus.rams[i])++changed;std::cout<<"Rhythm bytes changed from factory: "<<changed<<'\n';
            for(unsigned key:{24u,36u,38u,60u,108u}){const unsigned at=0x2090+(key-24)*4;std::cout<<"Key "<<key<<": tone="<<unsigned(bus.rams[at])<<" level="<<unsigned(bus.rams[at+1])<<" pan="<<unsigned(bus.rams[at+2])<<" output="<<unsigned(bus.rams[at+3])<<'\n';}
            std::cout<<"PASS: exact Rhythm export, 2 UART messages, all 340 bytes at D-110 rhythm RAM 2090..21E3; Patch memory unchanged; UART overruns="<<cpu.serialOverrunCount()<<'\n';return 0;
        }
        std::cout << "PASS: 70 original-firmware UART DT1 messages; all 17748 destination bytes match; "
                  << "Patch memory unchanged; UART overruns=" << cpu.serialOverrunCount() << '\n';
        Bytes badChecksum(sysex.begin(), sysex.begin() + 266);
        badChecksum[8] ^= 1;
        const auto firstByte = bus.rams[0x4000];
        send(badChecksum);
        if (bus.rams[0x4000] != firstByte) throw std::runtime_error("Bad checksum accepted");
        auto wrongDevice = Bytes(sysex.begin(), sysex.begin() + 266);
        wrongDevice[2] = 17; wrongDevice[8] ^= 1; wrongDevice[264] = badChecksum[264] ^ 1;
        unsigned sum = 0;
        for (unsigned i = 5; i < 264; ++i) sum += wrongDevice[i];
        wrongDevice[264] = uint8_t((-sum) & 127);
        send(wrongDevice);
        if (bus.rams[0x4000] != firstByte) throw std::runtime_error("Wrong device accepted");
        std::cout << "PASS: original firmware ignores bad checksum and wrong destination device\n";
#ifdef D20_PROBE_LCD
        // Optional read-only accessor on external LCD fixture:
        // const u8* characterRamForProbe() const { return ddram; }
        const auto click = [&](unsigned bit, bool sc1) {
            bus.setButton(int(bit), true, sc1); run(625);
            bus.setButton(int(bit), false, sc1); run(625);
        };
        click(7, false); click(5, false); click(7, true);
        for (unsigned i = 0; i < 5; ++i) click(3, false);
        for (unsigned value = 0; value < 8; ++value) {
            send({240,65,16,22,18,3,0,6,uint8_t(value),uint8_t((128-9-value)&127),247});
            const auto* text = bus.lcd.characterRamForProbe();
            const auto line = std::string(reinterpret_cast<const char*>(text + 40), 16);
            const auto expected = value < 2 ? "OutputAssign=MIX" : "OutputAssign=  " + std::to_string(value - 1);
            if (bus.rams[0x2006] != value || line != expected)
                throw std::runtime_error("Unexpected original-firmware output assignment: " + line);
            std::cout << "Output raw=" << value << " LCD=" << line << '\n';
        }
#endif
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
