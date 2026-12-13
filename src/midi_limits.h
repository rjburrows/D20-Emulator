#pragma once
#include <cstdint>

namespace d20 {
inline constexpr unsigned maxMidiMessageBytes = 4096;
inline constexpr unsigned maxSysexFileBytes = 1024 * 1024;

inline bool validHostMidi(const std::uint8_t* bytes, int size) noexcept {
    if (size < 1 || size > int(maxMidiMessageBytes) || bytes[0] < 0x80) return false;
    const auto status = bytes[0];
    if (status == 0xf0) {
        if (size < 3 || bytes[size - 1] != 0xf7) return false;
        --size;
    } else {
        // System common and real-time lengths, zero for reserved statuses and stray EOX.
        constexpr int systemLengths[] = {0,2,3,2,0,0,1,0,1,0,1,1,1,0,1,1};
        const int expected = status >= 0xf0 ? systemLengths[status & 15]
            : (status & 0xe0) == 0xc0 ? 2 : 3;
        if (size != expected) return false;
    }
    for (int i = 1; i < size; ++i)
        if (bytes[i] >= 0x80) return false;
    return true;
}
}
