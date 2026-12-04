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
        if (firmware.size() != 32768 || presets.size() != 131072 || sysex.size() != 8512)
            throw std::runtime_error("Expected 32 KB firmware, 128 KB presets and 8,512-byte Performance bank");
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
            const unsigned ram = area == 6 ? offset : 0xffff;
            if (ram + count > bus.rams.size()) throw std::runtime_error("Unexpected destination");
            send(frame);
            for (unsigned i = 0; i < count; ++i)
                if (bus.rams.at(ram + i) != frame[8 + i])
                    throw std::runtime_error("Firmware mismatch: frame " + std::to_string(frames)
                                             + ", RAM " + std::to_string(ram + i));
            ++frames;
        }

        if(frames!=32)throw std::runtime_error("expected 32 Performance bank frames");
        std::cout<<"control="<<unsigned(bus.rams[0x2db5])<<" selected="<<unsigned(bus.rams[0x2db9])<<"\n";
        const auto records=bus.rams;
        const auto click=[&](unsigned bit,bool sc1){bus.setButton(int(bit),true,sc1);run(625);bus.setButton(int(bit),false,sc1);run(625);};
        click(7,false);click(6,false);click(1,false);click(1,true);

        for(unsigned slot=0;slot<64;++slot){
            if(slot){if(slot%8==0){click(2,false);for(unsigned i=0;i<7;++i)click(1,true);}else click(1,false);}run(625);
            const auto* patch=records.data()+slot*128;
            if(bus.rams[0x2db9]!=slot)throw std::runtime_error("panel selected wrong Patch slot");
            for(unsigned i=0;i<9;++i)if(bus.rams[0x2d98+i]!=patch[13+i])throw std::runtime_error("applied reserve differs");
            for(unsigned i=0;i<3;++i)if(bus.rams[0x2d95+i]!=patch[10+i])throw std::runtime_error("applied reverb differs");
            if(std::string(reinterpret_cast<const char*>(bus.rams.data()+0x2dab),10)!=std::string(reinterpret_cast<const char*>(patch),10))throw std::runtime_error("program change did not apply stored Performance name");
            for(unsigned part=0;part<8;++part){
                for(unsigned field=0;field<12;++field)if(bus.rams[0x2000+part*16+field]!=patch[31+part*12+field])throw std::runtime_error("applied Patch part differs at slot="+std::to_string(slot)+" part="+std::to_string(part)+" field="+std::to_string(field));
                if(bus.rams[0x2da1+part]!=patch[22+part])throw std::runtime_error("applied Patch channel differs");
            }
            if(bus.rams[0x2da9]!=16)throw std::runtime_error("Rhythm channel not OFF");
        }
        std::cout<<"PASS: all 8192 stored Performance bank bytes and 64 applied patches match; two-part channels/ranges/levels/reserves/reverb and all unused parts/rhythm verified through original firmware; overruns="<<cpu.serialOverrunCount()<<"\n";
    } catch (const std::exception& error) {std::cerr<<"FAIL: "<<error.what()<<'\n';return 1;}
}
