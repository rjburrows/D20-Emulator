#include "sample_clock.h"
#include "audio_transport.h"
#include <iostream>
#include <algorithm>
#include <thread>
#include <stdexcept>
void check(bool ok, const char* m) { if (!ok) throw std::runtime_error(m); }
int main() {
    for (const unsigned rate : {8000u, 44100u, 48000u, 88200u, 96000u, 192000u, 384000u}) {
        d20::SampleClock whole, chunks; whole.reset(rate); chunks.reset(rate);
        const auto total = rate*61u;
        whole.advance(total);
        unsigned remaining = total;
        while (remaining) { const auto count = std::min(remaining, 137u); chunks.advance(count); remaining -= count; }
        check(whole.position() == 61ull*12'000'000 && chunks.position() == whole.position(), "clock drift/chunk dependence");
        check(chunks.at(1) >= chunks.position(), "clock offset moved backwards");
    }
    for (const double bad : {0.0, 7999.0, 44100.5, 400000.0}) {
        bool rejected = false; try { d20::SampleClock clock; clock.reset(bad); } catch (const std::invalid_argument&) { rejected = true; }
        check(rejected, "invalid clock accepted");
    }
    d20::SpscRing<unsigned, 3> small; unsigned out;
    check(!small.pop(out) && small.push(1) && small.push(2) && !small.push(3), "ring capacity/empty behavior");
    check(small.pop(out) && out == 1 && small.push(3) && small.pop(out) && out == 2 && small.pop(out) && out == 3, "ring wrap/order");
    check(!d20::preferQueuedAudio(0,false) && !d20::preferQueuedAudio(1,false)
          && d20::preferQueuedAudio(2,false) && !d20::preferQueuedAudio(8,true),
          "audio backlog policy must alternate with controls without reordering ordinary single-block work");
    d20::SpscRing<unsigned, 257> concurrent;
    std::thread producer([&] { for (unsigned i = 0; i < 100000; ++i) while (!concurrent.push(i)) std::this_thread::yield(); });
    for (unsigned i = 0; i < 100000; ++i) { while (!concurrent.pop(out)) std::this_thread::yield(); check(out == i, "SPSC concurrent ordering"); }
    producer.join(); check(concurrent.empty(), "ring did not drain");
    std::cout << "PASS: rational clock across seven rates/irregular blocks, invalid rates, queue saturation/wrap and concurrent FIFO.\n";
}
