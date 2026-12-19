#pragma once
#include "audio_transport.h"

namespace d20 {
// Single render producer and audio consumer. A run describes consecutive
// samples, regardless of how many host callbacks produced them. Publish a
// marker only on discontinuities, before publishing the corresponding data.
class RenderedFifo {
    struct Run {
        std::uint64_t index, generation, stream, sampleStart;
    };
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
public:
    static constexpr unsigned capacity = 32768;

    bool push(const RenderedAudio& packet, unsigned* depth) noexcept {
        const auto begin = written.load(std::memory_order_relaxed);
        const auto used = begin - consumed.load(std::memory_order_acquire);
        if (!packet.frames || packet.frames > packet.stereo.size()/2 || used + packet.frames > capacity)
            return false;
        if (!begin || packet.generation != producer.generation || packet.stream != producer.stream
            || packet.sampleStart != producer.sampleStart + (begin - producer.index)) {
            const Run next{begin, packet.generation, packet.stream, packet.sampleStart};
            if (!boundaries.push(next)) return false;
            producer = next;
        }
        const unsigned offset = begin % capacity;
        const auto first = std::min(packet.frames, capacity - offset);
        std::copy_n(packet.stereo.data(), 2*first, samples.data()+2*offset);
        std::copy_n(packet.stereo.data()+2*first, 2*(packet.frames-first), samples.data());
        *depth = unsigned(used) + packet.frames;
        written.store(begin + packet.frames, std::memory_order_release);
        return true;
    }

    // Read a bounded snapshot. The caller clears both channels beforehand.
    // Future samples stay in the FIFO. Discard late or superseded samples.
    unsigned read(float* left, float* right, unsigned frames, std::uint64_t start,
                  std::uint64_t generation, std::uint64_t stream, unsigned latency) noexcept {
        auto pos = consumed.load(std::memory_order_relaxed);
        const auto end = written.load(std::memory_order_acquire);
        unsigned copied = 0;
        while (pos < end) {
            if (!pending) pending = boundaries.pop(nextRun);
            if (pending && pos == nextRun.index) {
                current = nextRun;
                pending = boundaries.pop(nextRun);
            }
            const auto limit = pending ? std::min(end, nextRun.index) : end;
            if (!(generation & 1) || current.generation != generation || current.stream != stream) {
                pos = limit;
                continue;
            }
            const auto due = current.sampleStart + (pos - current.index) + latency;
            if (due >= start + frames) break;
            if (due < start) {
                pos += std::min(limit-pos, start-due);
                continue;
            }
            const unsigned offset = pos % capacity;
            const unsigned dest = unsigned(due-start);
            const auto count = std::min({unsigned(limit-pos), capacity-offset, frames-dest});
            for (unsigned i=0; i<count; ++i) {
                left[dest+i] = samples[2*(offset+i)];
                right[dest+i] = samples[2*(offset+i)+1];
            }
            copied += count;
            pos += count;
        }
        consumed.store(pos, std::memory_order_release);
        return copied;
    }
private:
    std::array<float, 2*capacity> samples{};
    SpscRing<Run,129> boundaries;
    alignas(64) std::atomic<std::uint64_t> written{0};
    Run producer{};
    alignas(64) std::atomic<std::uint64_t> consumed{0};
    Run current{}, nextRun{};
    bool pending = false;
};
}
