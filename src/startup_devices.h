#pragma once
#include <string_view>
#include "floppy_controller.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace d20 {

using Byte = std::uint8_t;
using Address = std::uint16_t;
using Rom = std::array<Byte, 0x10000>;
using PresetRom = std::array<Byte, 0x20000>;
constexpr std::uint32_t sequencerRamBase = 0x20000;
using SequencerRam = std::array<Byte, 0x18000>;

struct SequencerMmu {
    Byte commonBase = 0;
    Byte bankBase = 0;
    Byte boundaries = 0xF0;

    std::uint32_t translate(Address address) const {
        const unsigned page = address >> 12;
        if (page < (boundaries & 0x0F))
            return address;
        const unsigned base = page >= (boundaries >> 4) ? commonBase : bankBase;
        return (address + (base << 12)) & 0xFFFFF;
    }
};

// Channel 0 memory-to-memory modes used at boot and by native floppy saves.
// A burst completes before the next CPU instruction. Cycle timing, requests
// and interrupts are outside this startup model.
struct StartupDma {
    std::uint32_t transferredBytes = 0;

    std::optional<Byte> read(Byte port) const {
        if (port >= 0x20 && port <= 0x27)
            return registers_[port - 0x20];
        if (port == 0x30)
            return masterEnabled_ ? 0x33 : 0x32;
        if (port == 0x31)
            return mode_ | 0xC1;
        return std::nullopt;
    }

    bool write(Byte port, Byte value, SequencerRam& ram) {
        if (port >= 0x20 && port <= 0x27) {
            registers_[port - 0x20] = (port == 0x22 || port == 0x25) ? value & 0x0F : value;
            return true;
        }
        if (port == 0x31) {
            mode_ = value & 0x3E;
            return true;
        }
        if (port != 0x30 || (value & 0x0C) || (value & 0xA0) == 0x80)
            return false;
        if ((value & 0x50) != 0x40)
            return true; // DE0 set and DWE0 clear are both required to start.
        if (mode_ != 0x00 && mode_ != 0x02 && mode_ != 0x16)
            return false;

        const bool backward = mode_ == 0x16;
        const std::uint32_t source = addressAt(0);
        const std::uint32_t destination = addressAt(3);
        const unsigned countWord = registers_[6] | (registers_[7] << 8);
        const unsigned count = countWord == 0 ? 0x10000 : countWord;
        const auto fits = [&](std::uint32_t address) {
            if (address < sequencerRamBase || address >= sequencerRamBase + ram.size())
                return false;
            const auto offset = address - sequencerRamBase;
            return count <= (backward ? offset + 1 : ram.size() - offset);
        };
        if (!fits(source) || !fits(destination))
            return false;

        // Read every byte in transfer order, since the boot fill overlaps
        // source and destination and intentionally propagates the seed byte.
        for (unsigned i = 0; i < count; ++i) {
            const auto from = (backward ? source - i : source + i) - sequencerRamBase;
            const auto to = (backward ? destination - i : destination + i) - sequencerRamBase;
            ram[to] = ram[from];
        }
        setAddress(0, backward ? source - count : source + count);
        setAddress(3, backward ? destination - count : destination + count);
        registers_[6] = registers_[7] = 0;
        transferredBytes += count;
        masterEnabled_ = true;
        return true;
    }

private:
    std::uint32_t addressAt(unsigned index) const {
        return registers_[index] | (registers_[index + 1] << 8) | (registers_[index + 2] << 16);
    }

    void setAddress(unsigned index, std::uint32_t address) {
        for (unsigned lane = 0; lane < 3; ++lane)
            registers_[index + lane] = static_cast<Byte>(address >> (lane * 8));
    }

    std::array<Byte, 8> registers_{};
    Byte mode_ = 0;
    bool masterEnabled_ = false;
};

// Compatibility name for existing reset/no-media probes.
using NoDiskFloppy=FloppyController;

// The C ROM initializes the display with command writes to 0x80, then
// writes each visible row through 0x81. This model captures that write path.
class StartupLcd {
public:
    StartupLcd() { display_.fill(' '); }

    bool command(Byte value) {
        if (value & 0x80) {
            address_ = value & 0x7F;
            characterRamSelected_ = false;
        } else if (value & 0x40) {
            address_ = value & 0x3F;
            characterRamSelected_ = true;
        } else if (value == 0x01) {
            display_.fill(' ');
            address_ = 0;
            characterRamSelected_ = false;
        } else if (value == 0x08 || value == 0x0C) {
            enabled_ = (value & 4) != 0;
        } else if (value != 0x30 && value != 0x38 && value != 0x06) {
            return false;
        }
        return true;
    }

    void write(Byte value) {
        if (characterRamSelected_) {
            characterRam_[address_] = value & 0x1F;
            address_ = (address_ + 1) & 0x3F;
        } else {
            display_[address_] = static_cast<char>(value);
            address_ = (address_ + 1) & 0x7F;
        }
    }

    const std::array<Byte, 64>& characterRam() const { return characterRam_; }
    bool sameDisplay(const StartupLcd& other) const {
        return enabled_==other.enabled_&&display_==other.display_&&characterRam_==other.characterRam_;
    }

    std::string_view rowView(unsigned index) const noexcept {
        return enabled_ && index < 2 ? std::string_view(display_.data() + 0x40 * index, 16)
                                     : std::string_view("                ");
    }
    std::string row(unsigned index) const { return std::string(rowView(index)); }

private:
    std::array<char, 128> display_{};
    std::array<Byte, 64> characterRam_{};
    Byte address_ = 0;
    bool characterRamSelected_ = false;
    bool enabled_ = false;
};

// Channel 1 memory-to-LCD transfer used for glyph setup. The diagnostic
// completes the requested bytes atomically without DREQ1 timing.
struct LcdUploadDma {
    unsigned transferredBytes = 0;
    bool masterEnabled = false;

    bool write(Byte port, Byte value, Byte control, const Rom& rom,
               const SequencerRam& ram, StartupLcd& lcd) {
        if ((port >= 0x28 && port <= 0x2C) || port == 0x2E || port == 0x2F) {
            registers_[port - 0x28] = port == 0x2A ? value & 0x0F : value;
            return true;
        }
        if (port != 0x30 || (value & 0xA0) != 0x80 || (value & 0x08) || (control & 3))
            return false;
        const unsigned source = registers_[0] | (registers_[1] << 8) | (registers_[2] << 16);
        const unsigned destination = registers_[3] | (registers_[4] << 8);
        const unsigned countWord = registers_[6] | (registers_[7] << 8);
        const unsigned count = countWord ? countWord : 0x10000;
        if (destination != 0x81)
            return false;
        const bool fromRom = source < rom.size() && count <= rom.size() - source;
        const bool fromRam = source >= sequencerRamBase
            && source - sequencerRamBase < ram.size()
            && count <= ram.size() - (source - sequencerRamBase);
        if (!fromRom && !fromRam)
            return false;
        for (unsigned i = 0; i < count; ++i)
            lcd.write(fromRom ? rom[source + i] : ram[source - sequencerRamBase + i]);
        for (unsigned i = 0; i < 3; ++i)
            registers_[i] = static_cast<Byte>((source + count) >> (8 * i));
        registers_[6] = registers_[7] = 0;
        transferredBytes += count;
        masterEnabled = true;
        return true;
    }

private:
    std::array<Byte, 8> registers_{};
};

} // namespace d20
