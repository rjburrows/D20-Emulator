#pragma once
#include "midi_release.h"
#include <memory>
#include "midi_limits.h"
#include <array>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <type_traits>
namespace d20 {
// Keep audio delayed by at least one callback so the worker can produce it.
// A half-block margin and a 10 ms floor cover the Windows low-latency path.
constexpr unsigned audioPipelineLatency(unsigned sampleRate, unsigned blockSize, bool windows, bool extra=false) noexcept {
    const auto margin=extra ? blockSize : 0u;
    if (!windows)
        return margin+std::max(2048u, 2u * blockSize);
    const unsigned minimum = (sampleRate + 99u) / 100u;
    return margin+std::max(minimum, blockSize + (blockSize + 1u) / 2u);
}

// Two pending blocks indicate that the render worker has missed at least one
// callback interval. Alternate with deferrable controls until it catches up.
constexpr bool preferQueuedAudio(unsigned queuedBlocks, bool deferredPreviousControl) noexcept {
    return queuedBlocks > 1 && !deferredPreviousControl;
}

struct MidiEvent {
    std::uint64_t tick = 0;
    std::uint16_t size = 0,offset=0;
    std::array<std::uint8_t, 3> data{};
};
struct AudioDescriptor {
    std::uint64_t generation = 0, stream = 0, start = 0, end = 0;
    std::uint64_t ticket = 0, queuedMicros = 0;
    unsigned sampleRate = 0, samples = 0;
    std::uint64_t sampleStart = 0;
    unsigned sysexRoute = 0;
    bool realtime = false;
    unsigned count = 0;
    std::array<MidiEvent, 128> events{};
    unsigned byteCount=0;
    static constexpr unsigned payloadLimit = 8192;
    MidiReleases releases;
    bool validLayout() const noexcept {
        if (count > events.size() || byteCount > payloadLimit || end < start) return false;
        auto previous = start;
        for (unsigned i=0; i<count; ++i) {
            const auto& event = events[i];
            if (!event.size || event.size > maxMidiMessageBytes || event.tick < previous || event.tick >= end)
                return false;
            previous = event.tick;
            if (event.size > 3 && unsigned(event.offset) + event.size > byteCount) return false;
        }
        return true;
    }
    void copyUsedFrom(const AudioDescriptor& other) noexcept {
        sysexRoute = other.sysexRoute;
        generation=other.generation; stream=other.stream; start=other.start; end=other.end;
        ticket=other.ticket; queuedMicros=other.queuedMicros; sampleRate=other.sampleRate; samples=other.samples;
        sampleStart=other.sampleStart; realtime=other.realtime; count=other.count; byteCount=other.byteCount;
        std::copy_n(other.events.begin(),count,events.begin());
        if (other.releases.pending() || releases.pending()) releases = other.releases;
    }
};
struct AudioBlock : AudioDescriptor {
    std::array<std::uint8_t,payloadLimit> bytes{};
};
struct RenderedAudio {
    std::uint64_t generation = 0, stream = 0, sampleStart = 0;
    unsigned frames = 0;
    static constexpr unsigned capacity = 256;
    std::array<float,2*capacity> stereo{};
};
// One audio producer, one worker consumer. Fixed storage, no locks/allocations.
template<class T, unsigned Capacity> class SpscRing {
    static_assert(Capacity >= 2);
    static_assert(std::is_trivially_copyable_v<T>);
    static_assert(std::atomic<unsigned>::is_always_lock_free);
public:
    bool push(const T& item, unsigned* depth = nullptr) noexcept {
        return pushWith([&](T& slot){slot=item;}, depth);
    }
    template<class Write> bool pushWith(Write writeItem, unsigned* depth = nullptr) noexcept {
        const auto current = write.load(std::memory_order_relaxed);
        const auto next = (current + 1) % Capacity;
        const auto readIndex = read.load(std::memory_order_acquire);
        if (next == readIndex) return false;
        writeItem(items[current]);
        if (depth) *depth = (next + Capacity - readIndex) % Capacity;
        write.store(next, std::memory_order_release);
        return true;
    }
    bool discard() noexcept { return popWith([](const T&) {}); }
    bool pop(T& item) noexcept {
        return popWith([&](const T& slot){item=slot;});
    }
    template<class Read> bool popWith(Read readItem) noexcept {
        const auto current = read.load(std::memory_order_relaxed);
        if (current == write.load(std::memory_order_acquire)) return false;
        readItem(items[current]); read.store((current+1)%Capacity, std::memory_order_release); return true;
    }
    // Consumer-side observation of pending slots before the next dequeue.
    unsigned pending() const noexcept {
        const auto current = read.load(std::memory_order_relaxed);
        return (write.load(std::memory_order_acquire) + Capacity - current) % Capacity;
    }
    bool empty() const noexcept { return read.load(std::memory_order_relaxed) == write.load(std::memory_order_acquire); }
private:
    std::array<T, Capacity> items{};
    alignas(64) std::atomic<unsigned> read{0};
    alignas(64) std::atomic<unsigned> write{0};
};

// The descriptor queue publishes and retires the corresponding payload bytes.
// Even 64 maximum-size blocks fit. Ordinary MIDI leaves the pool untouched.
class AudioInputQueue {
    static constexpr unsigned slots = 64;
    static constexpr unsigned capacity = slots * AudioDescriptor::payloadLimit;
    SpscRing<AudioDescriptor, slots+1> queue;
    // Default initialization deliberately avoids touching 512 KiB per instance.
    std::unique_ptr<std::uint8_t[]> pool{new std::uint8_t[capacity]};
    alignas(64) unsigned writeOffset = 0;
    alignas(64) unsigned readOffset = 0;
public:
    bool empty() const noexcept { return queue.empty(); }
    unsigned pending() const noexcept { return queue.pending(); }
    bool push(const AudioBlock& block, std::uint64_t time) noexcept {
        if (block.count > block.events.size() || block.byteCount > block.bytes.size()) return false;
        return queue.pushWith([&](AudioDescriptor& slot) {
            slot.copyUsedFrom(block);
            slot.queuedMicros = time;
            if (!block.byteCount) return;
            const auto first = std::min(block.byteCount, capacity-writeOffset);
            std::copy_n(block.bytes.data(), first, pool.get()+writeOffset);
            std::copy_n(block.bytes.data()+first, block.byteCount-first, pool.get());
            writeOffset = (writeOffset+block.byteCount)%capacity;
        });
    }
    bool pop(AudioBlock& block) noexcept {
        return queue.popWith([&](const AudioDescriptor& slot) {
            block.copyUsedFrom(slot);
            if (!slot.byteCount) return;
            const auto first = std::min(slot.byteCount, capacity-readOffset);
            std::copy_n(pool.get()+readOffset, first, block.bytes.data());
            std::copy_n(pool.get(), slot.byteCount-first, block.bytes.data()+first);
            readOffset = (readOffset+slot.byteCount)%capacity;
        });
    }
};
}
