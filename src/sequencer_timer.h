#pragma once

#include "startup_devices.h"
#include <utility>

namespace d20 {

// Z180 PRT, manual pp. 37–38 (1991). Advance once per completed CPU
// instruction; individual bus-cycle phase and A18/TOUT are not modeled.
struct SequencerTimer {
    struct Channel {
        Address counter = 0xFFFF;
        Address reload = 0xFFFF;
        Byte highLatch = 0xFF;
        bool highLatched = false;
        bool acknowledgeArmed = false;
        std::uint64_t overflows = 0;
        std::uint64_t acknowledgements = 0;
    };
    std::array<Channel, 2> channels{};
    Byte control = 0;
    unsigned divider = 0;

    std::optional<Byte> read(Byte port) {
        if (port == 0x10) {
            for (auto& channel : channels) channel.acknowledgeArmed = true;
            return control;
        }
        const auto decoded = decode(port);
        if (!decoded) return std::nullopt;
        const auto [index, reg] = *decoded;
        auto& channel = channels[index];
        if (reg >= 2)
            return Byte(channel.reload >> (8 * (reg & 1)));
        if (channel.acknowledgeArmed) {
            if (control & (0x40 << index)) ++channel.acknowledgements;
            control &= ~(0x40 << index);
            channel.acknowledgeArmed = false;
        }
        if (reg == 0) {
            channel.highLatch = channel.counter >> 8;
            channel.highLatched = true;
            return Byte(channel.counter);
        }
        const Byte high = channel.highLatched ? channel.highLatch : Byte(channel.counter >> 8);
        channel.highLatched = false;
        return high;
    }

    bool write(Byte port, Byte value) {
        if (port == 0x10) {
            control = (control & 0xC0) | (value & 0x3F);
            return true;
        }
        const auto decoded = decode(port);
        if (!decoded) return false;
        const auto [index, reg] = *decoded;
        auto& channel = channels[index];
        // Counter writes require down-count disabled (manual write procedure).
        if (reg < 2 && (control & (1 << index))) return false;
        auto& target = reg < 2 ? channel.counter : channel.reload;
        target = reg & 1 ? (target & 0x00FF) | (unsigned(value) << 8)
                         : (target & 0xFF00) | value;
        if (reg < 2) channel.highLatched = false;
        return true;
    }

    void advance(unsigned cycles) {
        const auto total = std::uint64_t(divider) + cycles;
        const auto ticks = total / 20;
        divider = total % 20;
        for (unsigned i = 0; i < channels.size(); ++i) {
            if (!(control & (1 << i))) continue;
            auto& channel = channels[i];
            if (ticks <= channel.counter) {
                channel.counter -= ticks;
                continue;
            }
            const auto remaining = ticks - channel.counter - 1;
            const auto period = unsigned(channel.reload) + 1;
            channel.overflows += 1 + remaining / period;
            channel.counter = channel.reload - remaining % period;
            control |= 0x40 << i;
        }
    }

    std::optional<Byte> interruptVector() const {
        // PRT0 precedes PRT1; both precede serial interrupts.
        if ((control & 0x50) == 0x50) return 0x04;
        if ((control & 0xA0) == 0xA0) return 0x06;
        return std::nullopt;
    }

private:
    static std::optional<std::pair<unsigned, unsigned>> decode(Byte port) {
        if (port >= 0x0C && port <= 0x0F) return std::pair<unsigned, unsigned>{0, port - 0x0C};
        if (port >= 0x14 && port <= 0x17) return std::pair<unsigned, unsigned>{1, port - 0x14};
        return std::nullopt;
    }
};

} // namespace d20
