#include "mcs96_cpu.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace {

using Byte = std::uint8_t;
using Address = std::uint16_t;
using Program = std::array<Byte, 0x10000>;

constexpr Address resetVector = 0x2080;
constexpr Address patternInit = 0x187F;
constexpr Address patternInitEnd = 0x18C3;
constexpr Address pointerTable = 0x9700;
constexpr Address firstSlot = 0x9740;
constexpr Address templateStart = 0x1BC9;
constexpr std::size_t slotCount = 32;
constexpr std::size_t slotSize = 294;
constexpr std::size_t recordSize = 45;
constexpr std::size_t terminatorSize = 3;
constexpr Address ramEnd = firstSlot + slotCount * slotSize;

struct ReachedStop {};

std::runtime_error atAddress(const char* message, Address address) {
    std::ostringstream description;
    description << message << " at 0x" << std::hex << address;
    return std::runtime_error(description.str());
}

// Temporary bus for the isolated experiment. Reads and writes outside the
// relevant mappings are errors so open bus behavior cannot hide missing I/O.
class ProbeBus {
public:
    ProbeBus(const Program& program, Address entry) : program_(program) {
        ram_.fill(0xA5);
        const Address displacement = entry - (resetVector + 3);
        // MCS-96 LJMP (relative, little-endian). Overlay only the reset fetch.
        resetJump_ = {0xE7, static_cast<Byte>(displacement),
                      static_cast<Byte>(displacement >> 8)};
    }

    Byte read(Address address) const {
        if (address >= resetVector && address < resetVector + resetJump_.size())
            return resetJump_[address - resetVector];
        if (address >= 0x0100 && address < 0x8000)
            return program_[address];
        if (address >= pointerTable && address < ramEnd)
            return ram_[address - pointerTable];
        throw atAddress("unmapped read", address);
    }

    void write(Address address, Byte value) {
        if (address < pointerTable || address >= ramEnd)
            throw atAddress("unmapped write", address);
        ram_[address - pointerTable] = value;
    }

private:
    const Program& program_;
    std::array<Byte, 3> resetJump_{};
    std::array<Byte, ramEnd - pointerTable> ram_{};
};

std::size_t runUntil(ProbeBus& bus, Address stop) {
    Mcs96Cpu cpu;
    cpu.busRead8 = [&bus](Address address) { return bus.read(address); };
    cpu.busWrite8 = [&bus](Address address, Byte value) { bus.write(address, value); };
    std::size_t instructions = 0;
    cpu.onFetch = [&](Address pc) {
        if (pc == stop)
            throw ReachedStop{};
        if (++instructions > 100'000)
            throw atAddress("instruction limit exceeded", pc);
    };
    cpu.reset();
    try {
        cpu.run(2'000'000);
    } catch (const ReachedStop&) {
        return instructions;
    }
    throw atAddress("cycle limit exceeded", cpu.pc());
}

void checkPatternInit(const Program& program) {
    ProbeBus bus(program, patternInit);
    const auto instructions = runUntil(bus, patternInitEnd);

    for (std::size_t slot = 0; slot < slotCount; ++slot) {
        const Address pointer = pointerTable + 2 * slot;
        const Address expected = firstSlot + slotSize * slot;
        const Address actual = bus.read(pointer) | (bus.read(pointer + 1) << 8);
        if (actual != expected)
            throw atAddress("wrong rhythm slot pointer", pointer);
        for (std::size_t i = 0; i < slotSize; ++i) {
            // Once the firmware sees the end marker, it repeats the final triple.
            const auto offset = i < recordSize ? i
                : recordSize - terminatorSize + (i - recordSize) % terminatorSize;
            if (bus.read(actual + i) != program[templateStart + offset])
                throw atAddress("wrong rhythm slot byte", actual + i);
        }
    }
    std::cout << "PASS: D-20 A/B routine 0x187F -> 0x18C3 ("
              << instructions << " instructions including entry jump).\n"
              << "Verified " << slotCount << " pointers and " << slotCount * slotSize
              << " rhythm RAM bytes.\n";
}

void selfTest() {
    constexpr Address entry = 0x1000;
    constexpr std::array<Byte, 10> programBytes{
        0xA1, 0x00, 0x97, 0x24, // LD RW24,#0x9700
        0xB1, 0x5A, 0x1C,       // LDB R1C,#0x5A
        0xC6, 0x24, 0x1C        // STB R1C,[RW24]
    };
    Program program{};
    std::copy(programBytes.begin(), programBytes.end(), program.begin() + entry);
    ProbeBus bus(program, entry);
    if (runUntil(bus, entry + programBytes.size()) != 4 || bus.read(pointerTable) != 0x5A)
        throw std::runtime_error("synthetic CPU/bus test failed");
    std::cout << "PASS: synthetic 8097BH program wrote the expected RAM byte.\n";
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--self-test") {
            selfTest();
            return 0;
        }
        if (argc != 1)
            throw std::runtime_error("usage: mainboard-probe [--self-test]");

        Program program{};
        if (!std::cin.read(reinterpret_cast<char*>(program.data()), program.size())
            || std::cin.peek() != std::char_traits<char>::eof() || std::cin.bad())
            throw std::runtime_error("expected exactly 65536 program bytes on stdin");
        checkPatternInit(program);
    } catch (const std::exception& error) {
        std::cerr << "mainboard-probe: " << error.what() << '\n';
        return 1;
    }
}
