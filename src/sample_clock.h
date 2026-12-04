#pragma once
#include <cstdint>
#include <cmath>
#include <stdexcept>
namespace d20 {
// Rational 12 MHz master clock. Accumulate samples, never instruction overshoot.
class SampleClock {
public:
    void reset(double hz) {
        if (!std::isfinite(hz) || hz < 8000 || hz > 384000 || std::floor(hz) != hz)
            throw std::invalid_argument("Sample rate must be integral Hz in 8000..384000");
        rate = static_cast<std::uint64_t>(hz); ticks = remainder = 0;
    }
    std::uint64_t position() const noexcept { return ticks; }
    std::uint64_t at(std::uint32_t samples) const noexcept {
        return ticks + samples * (12'000'000 / rate) + (remainder + samples * (12'000'000 % rate)) / rate;
    }
    void advance(std::uint32_t samples) noexcept {
        ticks = at(samples); remainder = (remainder + samples * (12'000'000 % rate)) % rate;
    }
private:
    std::uint64_t rate = 48000, ticks = 0, remainder = 0;
};
}
