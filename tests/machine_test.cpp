#include "machine.h"
#include <iostream>
#include <stdexcept>

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
int main() {
    // Both CPUs loop without device I/O. The caller may destroy or change ROMs.
    d20::Firmware images;
    images.main[0x2080] = 0x27; images.main[0x2081] = 0xFE; // 8097 SJMP self
    images.sequencer[0] = 0x18; images.sequencer[1] = 0xFE; // Z180 JR self
    d20::BatteryRam retained{}; retained[0x80] = 42; retained.back() = 0xAA;
    d20::Machine restored(images, retained);
    check(restored.batteryRam() == retained, "battery import did not retain exact RAM");
    retained[0x80] = 7;
    check(restored.batteryRam()[0x80] == 42, "battery import aliases caller memory");
    d20::Machine whole(images), chunks(images), isolated(images);
    images.main.fill(0); images.sequencer.fill(0);
    whole.runUntil(120'000);
    for (unsigned ticks = 1; ticks <= 120'000; ticks += 137) chunks.runUntil(ticks);
    chunks.runUntil(120'000);
    const auto a = whole.snapshot(), b = chunks.snapshot();
    check(whole.ticks()==a.ticks&&chunks.ticks()==b.ticks,"lightweight clock differs from snapshot");
    const auto tools=whole.toolsMemory(17);
    check(tools->ticks==a.ticks&&tools->generation==17&&whole.toolsMemory()->generation==0,"snapshot identity or default changed");
    check(a.fault.empty() && b.fault.empty(), "owned ROMs or synthetic execution failed");
    check(a.ticks == b.ticks && a.mainPc == b.mainPc && a.sequencerPc == b.sequencerPc
          && a.mainInstructions == b.mainInstructions && a.sequencerInstructions == b.sequencerInstructions,
          "chunk boundaries changed scheduler result");
    check(isolated.snapshot().ticks == 0 && isolated.snapshot().mainInstructions == 0,
          "instances share mutable execution state");
    d20::SoundEdits edits;
    edits.bytes.fill(43);
    const auto revision = isolated.soundRevision();
    isolated.restoreSoundEdits(edits);
    check(isolated.soundRevision()!=revision && isolated.soundEdits().bytes==edits.bytes,
          "project restore did not invalidate sound revision");
    const auto memory = isolated.toolsMemory();
    for (unsigned offset=0; offset<memory->temporary.size(); ++offset)
        check(d20::SoundEdits::contains(offset)==(memory->temporary[offset]==43),
              "sound revision address filter differs from recall layout");
    whole.runUntil(10);
    check(whole.snapshot().ticks == a.ticks, "past target rewound machine");
    bool rejected = false;
    try { whole.setPanelSwitch(5, 0, true); } catch (const std::out_of_range&) { rejected = true; }
    check(rejected, "invalid panel input accepted");
    whole.setPanelSwitch(3, 5, true);
    whole.reset(true);
    check(whole.snapshot().ticks == 0 && whole.snapshot().fault.empty(), "warm reset did not reset execution");
    whole.runUntil(120'000);
    check(whole.snapshot().mainInstructions == a.mainInstructions, "reset callback lifetime invalid");
    whole.reset();
    check(whole.batteryRam() == d20::BatteryRam{}, "cold reset did not clear battery RAM");
    // An actual unsupported C I/O access stops execution and stays stopped.
    d20::Firmware bad;
    bad.main[0x2080] = 0x27; bad.main[0x2081] = 0xFE;
    bad.sequencer[0] = 0xDB; bad.sequencer[1] = 0x7F; // IN A,(7f)
    d20::Machine stopped(bad);
    stopped.runUntil(1000);
    const auto fault = stopped.snapshot();
    check(!fault.fault.empty(), "unmapped I/O did not report fault");
    stopped.runUntil(2000);
    check(stopped.snapshot().ticks == fault.ticks, "faulted machine continued running");
    stopped.reset();
    check(stopped.snapshot().fault.empty(), "reset did not clear fault");
    std::cout << "PASS: machine ROM ownership, instance isolation, deterministic chunks, reset, input bounds and sticky faults.\n";
}
