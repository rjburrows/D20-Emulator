#pragma once
#include "audio_transport.h"

namespace d20 {
// The audio consumer only enqueues small loss notices. The render worker
// correlates them with the block containing the first missing sample.
struct AudioLoss {
    std::uint64_t generation=0,stream=0,sample=0,observedUs=0;
    unsigned missing=0;
};
struct LossDetail {
    std::uint64_t sample=0;
    unsigned missing=0,budgetUs=0,waitUs=0,wallUs=0,cpuUs=0;
    bool matched=false;
};
struct LossReport {
    std::array<LossDetail,8> recent{};
    unsigned count=0;
};
class UnderrunTrace {
    struct Render {
        std::uint64_t start=0,submitted=0;
        unsigned frames=0,wait=0,wall=0,cpu=0;
    };
    std::array<Render,256> history{};
    unsigned next=0,available=0;
    std::uint64_t generation=0,stream=0;
    SpscRing<AudioLoss,65> notices;
    AudioLoss pending{};
public:
    bool notify(const AudioLoss& loss) noexcept { return notices.push(loss); }
    void record(const AudioDescriptor& block,unsigned wait,unsigned wall,unsigned cpu,
                LossReport& report) noexcept {
        if (stream!=block.stream || generation!=block.generation) {
            stream=block.stream;
            generation=block.generation;
            next=available=0;
        }
        history[next]={block.sampleStart,block.queuedMicros,block.samples,wait,wall,cpu};
        next=(next+1)%256;
        if (available<256) ++available;
        // Bound the amount of diagnostic work per publication even under overload.
        for (unsigned n=0;n<4;++n) {
            if (!pending.missing && !notices.pop(pending)) break;
            if (pending.stream==stream && pending.generation==generation) {
                if (pending.sample>=block.sampleStart+block.samples) break;
                LossDetail entry{pending.sample,pending.missing};
                for (unsigned i=0;i<available;++i) {
                    const auto& r=history[(next+255-i)%256];
                    if (pending.sample<r.start) continue;
                    if (pending.sample-r.start<r.frames) {
                        entry.matched=true;
                        entry.waitUs=r.wait;
                        entry.wallUs=r.wall;
                        entry.cpuUs=r.cpu;
                        if (pending.observedUs>r.submitted)
                            entry.budgetUs=unsigned(std::min<std::uint64_t>(UINT32_MAX,pending.observedUs-r.submitted));
                    }
                    break;
                }
                report.recent[report.count++%report.recent.size()]=entry;
            }
            pending={};
        }
    }
};
}
