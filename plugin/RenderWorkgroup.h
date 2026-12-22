#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>

#if JUCE_MAC
// One host context producer and one render-thread consumer. Each owns one
// slot. The third slot holds the latest replacement, including an empty group.
class RenderWorkgroup {
    juce::AudioWorkgroup groups[3];
    static constexpr unsigned changed=4;
    std::atomic<unsigned> exchange{1};
    unsigned producer=0, consumer=2;
    juce::WorkgroupToken token;
    bool requested=false;
public:
    void publish(const juce::AudioWorkgroup& group) {
        groups[producer]=group;
        producer=exchange.exchange(producer|changed,std::memory_order_acq_rel)&~changed;
    }
    // Token creation, replacement and release all run on the same worker.
    bool update(bool realtime) {
        if (exchange.load(std::memory_order_acquire)&changed) {
            token.reset();
            requested=false;
            consumer=exchange.exchange(consumer,std::memory_order_acq_rel)&~changed;
        }
        if (!realtime) {
            token.reset();
            requested=false;
        } else if (!requested && groups[consumer]) {
            groups[consumer].join(token);
            requested=true; // JUCE does not expose the OS join result.
        }
        return requested;
    }
};
#endif
