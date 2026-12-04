#include "host_session.h"
#include <chrono>
#include <iostream>
#include <stdexcept>
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
d20::HostSession::View done(d20::HostSession& session, unsigned count) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < deadline) {
        auto view = session.view();
        if (view.completed >= count) { check(view.machine.fault.empty(), view.status.c_str()); return view; }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    throw std::runtime_error("worker ROM test timeout");
}
void display(const d20::HostSession::View& view, bool perf) {
    check(view.machine.lcd.row(0) == (perf ? "I-A11 SPLIT C4  " : "Part1      CH 01") &&
          view.machine.lcd.row(1) == (perf ? "<Initial Patch> " : "I-A11:AcouPiano1"), "worker LCD mismatch");
}
int main() {
    try {
        auto firmware = std::make_shared<d20::Firmware>();
        check(bool(std::cin.read(reinterpret_cast<char*>(firmware->main.data()), firmware->main.size())) &&
              bool(std::cin.read(reinterpret_cast<char*>(firmware->sequencer.data()), firmware->sequencer.size())) &&
              bool(std::cin.read(reinterpret_cast<char*>(firmware->presets.data()), firmware->presets.size())) &&
              std::cin.peek() == std::char_traits<char>::eof(), "expected validated firmware images");
        d20::HostSession first, second;
        check(first.submit(d20::HostSession::Action::Load, firmware), "load failed");
        check(second.submit(d20::HostSession::Action::Load, firmware), "second load failed");
        firmware.reset(); // Queued command owns the supplied images.
        display(done(first, 1), false); display(done(second, 1), false);
        for (unsigned i = 0; i < 3; ++i) {
            check(first.submit(d20::HostSession::Action::MultiPerf), "panel rejected");
            auto view = done(first, i+2); display(view, i%2 == 0);
            check(view.machine.ticks >= 72'000'000 + (i+1)*24'000'000, "panel rewound time");
            check(view.machine.factoryInitializations == 1, "panel rebooted machine");
        }
        display(second.view(), false);
        check(first.submit(d20::HostSession::Action::WarmReset), "warm reset rejected");
        auto warm = done(first, 5); display(warm, true);
        check(warm.machine.factoryInitializations == 0, "warm boot ran factory init");
        check(first.submit(d20::HostSession::Action::ColdReset), "cold reset rejected");
        auto cold = done(first, 6); display(cold, false);
        check(cold.machine.factoryInitializations == 1, "cold boot skipped factory init");
        std::cout << "PASS: host worker real-ROM boot, two instances, repeated panel input, warm/cold reset.\n";
    } catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
