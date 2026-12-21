#pragma once
#include <array>
#include <cstdint>

namespace d20 {
// Recover only lost releases. A note-off must not lift a genuine sustain pedal.
// Never synthesize a pedal-down event from discarded input.
struct MidiReleases {
    using Byte = std::uint8_t;
    unsigned channels = 0, pedals = 0, panic = 0;
    std::array<std::array<std::uint64_t,2>,16> keys{};

    bool remember(const Byte* msg, int size) noexcept {
        if (size != 3 || msg[1] >= 128 || msg[2] >= 128) return false;
        const unsigned ch = msg[0] & 15, mask = 1u << ch;
        const auto type = msg[0] & 0xf0;
        if (type == 0x80 || (type == 0x90 && !msg[2])) {
            keys[ch][msg[1]/64] |= std::uint64_t(1) << (msg[1]%64);
            channels |= mask;
        } else if (type == 0xb0 && msg[1] == 64 && msg[2] < 64) {
            pedals |= mask;
        } else if (type == 0xb0 && (msg[1] == 120 || msg[1] == 123)) {
            panic |= mask;
        } else return false;
        return true;
    }
    bool pending() const noexcept { return channels || pedals || panic; }
    void merge(const MidiReleases& other) noexcept {
        pedals |= other.pedals;
        panic |= other.panic;
        channels |= other.channels;
        for (unsigned ch=0; ch<16; ++ch) if (other.channels & (1u<<ch)) {
            keys[ch][0] |= other.keys[ch][0];
            keys[ch][1] |= other.keys[ch][1];
        }
    }
    template<class Send> void drain(Send send) {
        if (!pending()) return;
        for (unsigned ch=0; ch<16; ++ch) {
            const auto mask = 1u << ch;
            if (channels & mask) {
                for (unsigned key=0; key<128; ++key) {
                    auto& word = keys[ch][key/64];
                    const auto bit = std::uint64_t(1) << (key%64);
                    if (!(word & bit)) continue;
                    if (!send(Byte(0x80|ch),Byte(key))) return;
                    word &= ~bit;
                }
                channels &= ~mask;
            }
            if ((panic & mask) && !send(Byte(0xb0|ch),123)) return;
            panic &= ~mask;
            if ((pedals & mask) && !send(Byte(0xb0|ch),64)) return;
            pedals &= ~mask;
        }
    }
};
}
