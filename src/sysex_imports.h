#pragma once
#include "machine.h"
#include "sysex_input.h"
#include <algorithm>
#include <deque>

namespace d20 {
// Worker-owned cursor over files validated by HostSession::importSysex.
// Files and selected-port messages both use the firmware UART and pacing gate.
class SysexImports {
    struct File {
        std::shared_ptr<const std::vector<Byte>> bytes;
        bool paced;
    };
    std::deque<File> files;
    unsigned offset = 0;
public:
    bool empty() const noexcept { return files.empty(); }
    void append(const std::shared_ptr<const std::vector<Byte>>& bytes, bool paced) {
        files.push_back({bytes, paced});
    }
    void clear(unsigned& pending) {
        pending -= unsigned(files.size());
        files.clear();
        offset = 0;
    }
    void feed(Machine& machine, SysexInput& input, unsigned& pending, bool& inFlight) {
        if (machine.queuedMidiBytes() || machine.ticks() < machine.midiInputReadyTick()) return;
        input.complete();
        inFlight = false;
        if (input.stopped()) return;
        if (files.empty()) {
            if (const auto* frame = input.front()) {
                if (machine.queueMidi(machine.ticks(), frame->data(), unsigned(frame->size()), input.gapTicks(*frame)))
                    input.sent();
                else
                    input.firmwareError("Could not queue a complete SysEx frame");
            }
            return;
        }
        const auto& file = files.front();
        const auto& bytes = *file.bytes;
        const auto begin = bytes.begin() + offset;
        const auto end = std::find(begin, bytes.end(), Byte(0xf7));
        if (end == bytes.end()) {
            input.firmwareError("Incomplete SysEx file frame");
            return;
        }
        const auto count = unsigned(end - begin) + 1;
        const auto gap = file.paced ? SysexInput::safeGapTicks : 0;
        if (!machine.queueMidi(machine.ticks(), bytes.data()+offset, count, gap)) {
            input.firmwareError("SysEx import queue full");
            return;
        }
        inFlight = true;
        offset += count;
        if (offset == bytes.size()) {
            files.pop_front();
            offset = 0;
            --pending;
        }
    }
};
}
