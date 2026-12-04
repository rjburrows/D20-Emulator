#pragma once
#include <array>
#include <atomic>
#include <bitset>
#include <cstddef>
#include <cstdint>

// Observation only: audio-thread writer, message-thread reader. No queues,
// allocations, locks, firmware access or ownership of MIDI messages.
class IncomingNotes final {
public:
    using Keys = std::bitset<128>;
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free,
                  "Keyboard feedback requires lock-free atomics");
    void reset() noexcept {
        for (auto& note : notes) note.store(0, std::memory_order_relaxed);
    }
    void observe(const unsigned char* data, int size) noexcept {
        if (size == 1 && data[0] == 0xff) { reset(); return; }
        if (size != 3 || data[1] >= 128 || data[2] >= 128) return;
        const unsigned kind = data[0] & 0xf0;
        if (data[0] < 0x80 || data[0] >= 0xf0) return;
        const auto channel = std::uint32_t(1) << (data[0] & 15);
        if (kind == 0x90 && data[2] != 0)
            notes[data[1]].fetch_or(channel | (channel << 16), std::memory_order_relaxed);
        else if (kind == 0x80 || kind == 0x90)
            notes[data[1]].fetch_and(~channel, std::memory_order_relaxed);
        else if (kind == 0xb0 && (data[1] == 120 || data[1] == 123))
            for (auto& note : notes) note.fetch_and(~(channel | (channel << 16)), std::memory_order_relaxed);
    }
    // Retain a short note until one UI refresh, even if its off arrived in the
    // same audio block. Held channel bits survive the read. One UI reader only.
    Keys consume() noexcept {
        Keys keys;
        for (std::size_t n = 0; n < notes.size(); ++n)
            keys[n] = notes[n].fetch_and(0xffffu, std::memory_order_relaxed) != 0;
        return keys;
    }
private:
    std::array<std::atomic<std::uint32_t>,128> notes{};
};
