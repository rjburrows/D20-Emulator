#pragma once
#include "machine.h"
#include <string_view>

namespace d20 {
// A physical write needs an explicit confirmation and a firmware completion.
// Controller idle alone is insufficient between sectors.
class PhysicalWrite {
public:
    static constexpr auto timeout = 90 * Machine::ticksPerSecond;
    void confirm(std::string_view page, std::uint64_t ticks) noexcept {
        if (page.find("Disk Save  Sure?") == 0 || page.find("DiskDelete Sure?") == 0
            || page.find("DiskFormat Sure?") == 0)
            deadline = ticks + timeout;
    }
    void cancel() noexcept { deadline = 0; }
    bool pending() const noexcept { return deadline != 0; }
    bool completed(std::string_view page, std::uint64_t ticks) const noexcept {
        return pending() && ticks < deadline && page.find("Complete") == 0;
    }
    const char* failure(std::string_view page, std::uint64_t ticks) noexcept {
        if (!pending()) return nullptr;
        const char* reason = nullptr;
        if (ticks >= deadline) reason = "Physical floppy write timed out. Disk update was not confirmed.";
        else if (page.find("Protect") != std::string_view::npos) reason = "Physical floppy is write-protected.";
        else if (page.find("Error") != std::string_view::npos || page.find("Part1") == 0)
            reason = "Firmware did not confirm the physical floppy write.";
        if (reason) cancel();
        return reason;
    }
private:
    std::uint64_t deadline = 0;
};
}
