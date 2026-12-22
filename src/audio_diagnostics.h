#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace d20 {
// Fixed-size histogram, 50 us upper bounds with a final overflow bin.
struct AudioDiagnostics {
    unsigned p95Micros=0, p99Micros=0, peakCallbackJitter=0, lateBlocks=0;
    unsigned lateCallbacks=0,catchUpCallbacks=0;
    bool workerStalled=false;
};
class AudioTimings {
    std::array<unsigned, 512> bins{};
    unsigned count=0, previousFrames=0;
    std::uint64_t previousTime=0;
public:
    void record(AudioDiagnostics& result, unsigned render, unsigned wait,
                std::uint64_t time, unsigned samples, unsigned rate, bool realtime) {
        if (!rate || !samples || !realtime) { previousTime=0; return; }
        if (previousTime && time>=previousTime) {
            const auto expected=1000000ull*previousFrames/rate;
            const auto delta=time-previousTime;
            if (delta>expected+expected/2) ++result.lateCallbacks;
            if (delta<expected/2) ++result.catchUpCallbacks;
            result.peakCallbackJitter=std::max(result.peakCallbackJitter,
                unsigned(std::min<std::uint64_t>(UINT32_MAX,delta>expected?delta-expected:expected-delta)));
        }
        previousTime=time;
        previousFrames=samples;
        if ((std::uint64_t(render)+wait)*rate>1000000ull*samples) ++result.lateBlocks;
        ++bins[std::min(511u, (render ? (render-1)/50 : 0))];
        if (++count<256) return;
        unsigned total=0;
        for (unsigned i=0; i<bins.size(); ++i) {
            total+=bins[i];
            if (total*100>=95*count && (total-bins[i])*100<95*count) result.p95Micros=(i+1)*50;
            if (total*100>=99*count) { result.p99Micros=(i+1)*50; break; }
        }
        count=0;
        bins.fill(0);
    }
};
}
