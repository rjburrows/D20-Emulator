#pragma once
#include "startup_devices.h"

namespace d20 {

// Internal-clock CSI/O receive path used by C 1.11 as a periodic IRQ source.
// The original handler discards TRDR. RXS is held high in this diagnostic;
// no external serial peripheral or bit-level pins are emulated yet.
struct SequencerCsio {
    Byte control = 0x07;
    Byte data = 0xFF;
    unsigned remaining = 0;
    std::uint64_t completed = 0;
    std::uint64_t acknowledged = 0;

    bool writeControl(Byte value) {
        // Fail explicitly for paths outside the evidenced receive-only mode.
        if ((value & 0x10) || ((value & 0x20) && (value & 7) == 7)) return false;
        if (remaining && (value & 0x20) && (value & 7) != (control & 7)) return false;
        const bool wasReceiving = control & 0x20;
        control = (control & 0x80) | (value & 0x67);
        if (!(control & 0x20)) remaining = 0;
        else if (!wasReceiving) remaining = 8 * (20u << (control & 7));
        return true;
    }

    void advance(unsigned cycles) {
        if (!remaining) return;
        if (cycles < remaining) { remaining -= cycles; return; }
        remaining = 0;
        control = (control & ~0x20) | 0x80;
        data = 0xFF;
        ++completed;
        // Excess cycles are not another byte: firmware must re-arm RE.
    }

    Byte readData() {
        if (control & 0x80) ++acknowledged;
        control &= ~0x80;
        return data;
    }

    bool interruptPending() const { return (control & 0xC0) == 0xC0; }
};
} // namespace d20
