#pragma once
#include "startup_devices.h"
namespace d20 {
// Service Notes panel board: five active-low SWS rows, eight SWD columns.
struct PanelMatrix {
    std::array<Byte, 5> pressed{};
    void set(unsigned row, unsigned column, bool down) {
        if (row >= pressed.size() || column >= 8) return;
        if (down) pressed[row] |= 1 << column;
        else pressed[row] &= ~(1 << column);
    }
    Byte read(Byte select) const {
        Byte result = 0xFF;
        for (unsigned row = 0; row < pressed.size(); ++row)
            if (!(select & (1 << row))) result &= ~pressed[row];
        return result;
    }
    void releaseAll() { pressed.fill(0); }
};
} // namespace d20
