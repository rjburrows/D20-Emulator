#pragma once
#include <array>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <type_traits>
namespace d20 {
// Keep audio delayed by at least one callback so the worker can produce it.
// A half-block margin and a 10 ms floor cover the Windows low-latency path.
constexpr unsigned audioPipelineLatency(unsigned sampleRate, unsigned blockSize, bool windows) noexcept {
    if (!windows)
        return std::max(2048u, 2u * blockSize);
    const unsigned minimum = (sampleRate + 99u) / 100u;
    return std::max(minimum, blockSize + (blockSize + 1u) / 2u);
}

struct MidiEvent {
    std::uint64_t tick = 0;
    std::uint16_t size = 0,offset=0;
    std::array<std::uint8_t, 3> data{};
};
struct AudioBlock {
    std::uint64_t generation = 0, stream = 0, start = 0, end = 0;
    std::uint64_t ticket = 0;
    unsigned sampleRate = 0, samples = 0;
    std::uint64_t sampleStart = 0;
    unsigned count = 0;
    std::array<MidiEvent, 128> events{};
    unsigned byteCount=0;
    std::array<std::uint8_t,8192> bytes{};
    void copyUsedFrom(const AudioBlock& other) noexcept {
        generation=other.generation; stream=other.stream; start=other.start; end=other.end;
        ticket=other.ticket; sampleRate=other.sampleRate; samples=other.samples;
        sampleStart=other.sampleStart; count=other.count; byteCount=other.byteCount;
        std::copy_n(other.events.begin(),count,events.begin());
        std::copy_n(other.bytes.begin(),byteCount,bytes.begin());
    }
};
struct RenderedAudio {
    std::uint64_t generation = 0, stream = 0, sampleStart = 0;
    unsigned frames = 0;
    std::array<float,512> stereo{}; // 256 frames per packet
};
// One audio producer, one worker consumer. Fixed storage, no locks/allocations.
template<class T, unsigned Capacity> class SpscRing {
    static_assert(Capacity >= 2);
    static_assert(std::is_trivially_copyable_v<T>);
    static_assert(std::atomic<unsigned>::is_always_lock_free);
public:
    bool push(const T& item) noexcept {
        return pushWith([&](T& slot){slot=item;});
    }
    template<class Write> bool pushWith(Write writeItem) noexcept {
        const auto next = (write.load(std::memory_order_relaxed) + 1) % Capacity;
        if (next == read.load(std::memory_order_acquire)) return false;
        writeItem(items[write.load(std::memory_order_relaxed)]);
        write.store(next, std::memory_order_release); return true;
    }
    bool pop(T& item) noexcept {
        return popWith([&](const T& slot){item=slot;});
    }
    template<class Read> bool popWith(Read readItem) noexcept {
        const auto current = read.load(std::memory_order_relaxed);
        if (current == write.load(std::memory_order_acquire)) return false;
        readItem(items[current]); read.store((current+1)%Capacity, std::memory_order_release); return true;
    }
    bool empty() const noexcept { return read.load(std::memory_order_relaxed) == write.load(std::memory_order_acquire); }
private:
    std::array<T, Capacity> items{};
    alignas(64) std::atomic<unsigned> read{0};
    alignas(64) std::atomic<unsigned> write{0};
};
}
