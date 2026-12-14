#pragma once
#include "startup_devices.h"
#include "panel_controls.h"
#include "voice_bridge.h"
#include "reverb_bridge.h"
#include "master_tune_bridge.h"
#include <vector>
#include <memory>
#include <string>

namespace d20 {
using BatteryRam = std::array<Byte, 0x8000>;
// Eight melodic parts. Exclude padding, controllers and CPU scratch space.
struct SoundEdits {
    static constexpr unsigned timbreSize=10, toneSize=246, parts=8;
    std::array<Byte,parts*(timbreSize+toneSize)> bytes{};
};
// Immutable copy made only by the machine owner at an instruction boundary.
// Not a CPU restore format or a replacement for native firmware Save/Load.
struct ToolsMemory {
    std::uint64_t ticks=0,generation=0;
    BatteryRam battery{};
    std::array<Byte,0x4000> temporary{};
    SequencerRam sequencer{};
    PresetRom presets{};
};
struct Firmware {
    Rom main{};
    Rom sequencer{};
    PresetRom presets{};
    std::shared_ptr<const std::vector<Byte>> pcm;
    std::shared_ptr<const std::vector<Byte>> reverb; // Optional, separately verified 32 KiB program ROM.
};
struct MachineSnapshot {
    std::uint64_t ticks = 0;
    Address mainPc = 0, sequencerPc = 0;
    unsigned mainInstructions = 0, sequencerInstructions = 0;
    unsigned factoryInitializations = 0, midiTxBytes = 0;
    StartupLcd lcd;
    std::string fault;
    unsigned midiRxBytes = 0, midiRxReads = 0, midiRxOverruns = 0, voiceWrites = 0;
    unsigned noteOns = 0, noteOffs = 0, la32Acks = 0;
    unsigned valueSlider = 0;
    std::array<Byte,6> panelLeds{};
    ReverbParameters reverb;
    MasterTuneParameters masterTune;
    ReserveParameters reserves;
    unsigned naturalLa32Acks=0;
    bool floppyPresent=false,floppyBusy=false,floppyProtected=false;
    unsigned floppyReads=0,floppyWrites=0;
    unsigned tempoBpm=0; // Current C-board system tempo; 0 means unavailable.
    std::array<unsigned,9> partNoteStarts{};
};
namespace detail { struct LinkedMachine; }
// One owner thread per machine. Immutable firmware may be shared; snapshots own their data.
// This bring-up API is not yet an audio-callback or saved-state contract.
class Machine {
public:
    static constexpr std::uint64_t ticksPerSecond = 12'000'000;
    explicit Machine(const Firmware& firmware);
    Machine(const Firmware& firmware, const BatteryRam& retained);
    explicit Machine(std::shared_ptr<const Firmware> firmware, const BatteryRam* retained = nullptr);
    ~Machine();
    Machine(const Machine&) = delete;
    Machine& operator=(const Machine&) = delete;
    void reset(bool retainBatteryRam = false);
    // Absolute target permits block-size-independent scheduling. Execution ends
    // at the first instruction boundary at/after target, or on a sticky fault.
    void runUntil(std::uint64_t targetTicks);
    void setPanelSwitch(unsigned row, unsigned column, bool down);
    // Serialized 120 ms press / 60 ms gap; returns the settled deadline.
    std::uint64_t tapPanelSwitch(unsigned row,unsigned column,const PanelBinding* release=nullptr);
    // Serialized physical key hold/release, for original multi-key gestures.
    std::uint64_t holdPanelSwitch(unsigned row,unsigned column,bool down);
    std::uint64_t setValueSlider(unsigned value);
    // Queue MIDI wire bytes; first byte completes 320 us after the requested
    // start, subsequent bytes serialize at 31.25 kbit/s. Owner thread only.
    bool queueMidi(std::uint64_t startTick, const Byte* bytes, unsigned size,std::uint64_t sysexGapTicks=0);
    void setMidiOutputHandler(std::function<void(std::uint64_t,Byte)>);
    unsigned queuedMidiBytes() const;
    std::uint64_t midiInputReadyTick() const noexcept;
    void insertFloppy(const std::vector<Byte>&,bool writeProtected);
    void ejectFloppy();
    bool floppyDirty() const;
    void clearFloppyDirty();
    const std::vector<Byte>& floppyBytes() const;
    MachineSnapshot snapshot() const;
    std::uint64_t setKeyboardKey(unsigned note,bool down,unsigned velocity=100);
    unsigned queuedKeyboardKeys() const noexcept; // Machine-owner thread only.
    // Owner-thread hot-path access; avoids copying LCD/diagnostic state.
    std::uint64_t ticks() const noexcept;
    SoundEdits soundEdits() const;
    void restoreSoundEdits(const SoundEdits&);
    BatteryRam batteryRam() const;
    std::uint64_t batteryRevision() const noexcept;
    const std::string& faultMessage() const noexcept { return fault; }
    std::shared_ptr<const ToolsMemory> toolsMemory(std::uint64_t generation=0) const;
    void completeVoices(const VoiceCompletions&); // Owner thread: real DSP lifetime feedback.
    void setVoiceHandler(std::function<void(const VoiceEvent&)> handler);
    void setPartHandler(std::function<void(const PartEvent&)> handler);
    void setReverbHandler(std::function<void(const ReverbEvent&)> handler);
    void setReserveHandler(std::function<void(const ReserveEvent&)> handler);
    void setMasterTuneHandler(std::function<void(const MasterTuneEvent&)> handler);
private:
    std::unique_ptr<detail::LinkedMachine> state;
    std::string fault;
};
}
