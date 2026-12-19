#pragma once
#include <array>
#include <cstdint>

namespace d20 {
// Only firmware timbre and tone bytes persist. Ignore controller and scratch writes.
struct SoundEdits {
    static constexpr unsigned timbreSize=10, toneSize=246, parts=8;
    static constexpr unsigned stride=16, toneOffset=0x1e4;
    static constexpr bool contains(unsigned offset) noexcept {
        return (offset < parts*stride && offset%stride < timbreSize)
            || (offset >= toneOffset && offset < toneOffset + parts*toneSize);
    }
    std::array<std::uint8_t,parts*(timbreSize+toneSize)> bytes{};
};
}
