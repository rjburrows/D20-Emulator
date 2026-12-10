#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

namespace d20 {

class HostMidiBuffer {
public:
    static constexpr unsigned wireByteBudget = 8192;
    static constexpr unsigned headerBytes = sizeof(juce::int32) + sizeof(juce::uint16);
    static constexpr unsigned storageBytes = wireByteBudget * (1 + headerBytes);

    // The caller clears the host buffer before constructing the writer.
    HostMidiBuffer(juce::MidiBuffer& output, juce::MidiBuffer& reserve, bool realtime)
        : output(output), realtime(realtime) {
        if (realtime && output.data.getStorageCapacity() < reserve.data.getStorageCapacity())
            output.swapWith(reserve);
        capacity = unsigned(output.data.getStorageCapacity());
    }

    bool append(const void* bytes, unsigned size, int sampleOffset) {
        if (realtime && (full || size + headerBytes > capacity - unsigned(output.data.size()))) {
            full = true;
            return false;
        }
        return output.addEvent(bytes, int(size), sampleOffset);
    }

private:
    juce::MidiBuffer& output;
    bool realtime;
    bool full = false;
    unsigned capacity = 0;
};

}
