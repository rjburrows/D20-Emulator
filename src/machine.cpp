#include "machine.h"
#include "machine_internal.h"

namespace d20 {
Machine::Machine(const Firmware& firmware) : state(std::make_unique<detail::LinkedMachine>(firmware)) {}
Machine::Machine(const Firmware& firmware, const BatteryRam& retained)
    : state(std::make_unique<detail::LinkedMachine>(firmware, &retained)) {}
Machine::Machine(std::shared_ptr<const Firmware> firmware, const BatteryRam* retained)
    : state(std::make_unique<detail::LinkedMachine>(std::move(firmware), retained)) {}
Machine::~Machine() = default;
void Machine::reset(bool retainBatteryRam) {
    const auto retained = state->main.batteryRam;
    auto replacement = std::make_unique<detail::LinkedMachine>(state->firmware, retainBatteryRam ? &retained : nullptr);
    if(state->sequencer.floppy.present())replacement->sequencer.floppy.insert(state->sequencer.floppy.bytes(),state->sequencer.floppy.protectedMedia());
    replacement->voices.handler = state->voices.handler;
    replacement->midiOut = state->midiOut;
    replacement->parts.handler = state->parts.handler;
    replacement->reverb.handler = state->reverb.handler;
    replacement->reserves.handler = state->reserves.handler;
    replacement->masterTune.handler = state->masterTune.handler;
    replacement->main.valueAdc = state->main.valueAdc;
    replacement->main.valueStartAdc = state->main.valueAdc;
    state = std::move(replacement);
    fault.clear();
}
void Machine::runUntil(std::uint64_t targetTicks) {
    if (!fault.empty()) return;
    try {
        while (!state->stopped() && state->ticks() < targetTicks) state->step();
        const auto stop = state->mainStop ? state->mainStop : state->sequencer.stop;
        if (stop) {
            std::ostringstream message;
            message << (state->mainStop ? "A/B " : "C ") << stop->operation
                    << " 0x" << std::hex << stop->address << " at PC 0x" << stop->pc;
            fault = message.str();
        }
    } catch (const std::exception& error) {
        fault = error.what();
    }
}
void Machine::setPanelSwitch(unsigned row, unsigned column, bool down) {
    if (row >= 5 || column >= 8) throw std::out_of_range("D-20 panel switch outside 5 x 8 matrix");
    state->sequencer.panel.set(row, column, down);
}
std::uint64_t Machine::tapPanelSwitch(unsigned row,unsigned column,const PanelBinding* release) {
    if(row>=5 || column>=8 || (release && (release->row>=5 || release->column>=8)))
        throw std::out_of_range("Panel switch outside matrix");
    if(state->panelEdges.size()>=(release?63u:64u))throw std::runtime_error("Panel input queue full");
    const auto start=std::max(state->ticks(),state->panelTail);
    state->panelEdges.push_back({start,row,column,true});
    state->panelEdges.push_back({start+1'440'000,row,column,false});
    state->panelTail=start+2'160'000;
    if(release) {
        state->panelEdges.push_back({state->panelTail,release->row,release->column,false});
        state->panelTail+=720'000;
    }
    return state->panelTail+1'440'000;
}
std::uint64_t Machine::holdPanelSwitch(unsigned row,unsigned column,bool down) {
    if(row>=5 || column>=8)throw std::out_of_range("Panel switch outside matrix");
    if(state->panelEdges.size()>=64)throw std::runtime_error("Panel input queue full");
    const auto start=std::max(state->ticks(),state->panelTail);
    state->panelEdges.push_back({start,row,column,down});
    state->panelTail=start+720'000;return state->panelTail+1'440'000;
}
std::uint64_t Machine::setKeyboardKey(unsigned note,bool down,unsigned velocity){
    if(note<36||note>96||velocity<1||velocity>127)throw std::out_of_range("Local keyboard note/velocity outside supported range");
    if(state->keyboardEdges.size()>=128)throw std::runtime_error("Local keyboard input queue full");
    const auto tick=std::max({state->ticks(),state->keyboardTail,state->panelTail});
    state->keyboardEdges.push_back({tick,note-36,down?0x80u|velocity:0u});
    state->keyboardTail=tick+120'000;return state->keyboardTail;
}
unsigned Machine::queuedKeyboardKeys()const noexcept{return unsigned(state->keyboardEdges.size());}
std::uint64_t Machine::setValueSlider(unsigned value) {
    if(value>1023)throw std::out_of_range("Value slider outside 10-bit ADC range");
    state->main.valueStartAdc=state->main.valueLevel();
    state->main.valueSlewStart=state->main.cpu.totalCycles();
    state->main.valueAdc=value;
    const int delta=int(value)-int(state->main.valueStartAdc);
    return state->ticks()+std::uint64_t(delta<0?-delta:delta)*12000+12'000'000;
}
void Machine::setMidiOutputHandler(std::function<void(std::uint64_t,Byte)> handler){state->midiOut=std::move(handler);}
unsigned Machine::queuedMidiBytes() const{return unsigned(state->midiInput.size());}
std::uint64_t Machine::midiInputReadyTick()const noexcept{return state->midiTail;}
bool Machine::queueMidi(std::uint64_t startTick, const Byte* bytes, unsigned size,std::uint64_t sysexGapTicks) {
    if (!bytes || !size || size > 4096 || state->midiInput.size() + size > 4096) return false;
    auto tick = std::max({startTick, state->ticks(), state->midiTail});
    for (unsigned i = 0; i < size; ++i) {
        tick += detail::LinkedMachine::byteTicks; state->midiInput.push_back({tick, bytes[i]});if(bytes[i]==0xf7)tick+=sysexGapTicks;
    }
    state->midiTail = tick; return true;
}
void Machine::insertFloppy(const std::vector<Byte>& bytes,bool protect){state->sequencer.floppy.insert(bytes,protect);}
void Machine::ejectFloppy(){state->sequencer.floppy.eject();}
bool Machine::floppyDirty()const{return state->sequencer.floppy.dirty;}
void Machine::clearFloppyDirty(){state->sequencer.floppy.dirty=false;}
const std::vector<Byte>& Machine::floppyBytes()const{return state->sequencer.floppy.bytes();}
// Control decisions and firmware error detection must stay current even
// between full display snapshots.
void Machine::updateActivity(MachineSnapshot& out) const {
    out.ticks = state->ticks();
    out.lcd = state->sequencer.lcd;
    out.panelLeds = state->sequencer.leds.rows;
    out.midiRxOverruns = state->sequencer.midiRxOverruns;
    out.floppyBusy = state->sequencer.floppy.busy();
    out.fault = fault;
}
MachineSnapshot Machine::snapshot() const {
    return {state->ticks(), state->main.pc, state->sequencer.cpu.PC,
            state->main.instructions, state->sequencer.instructions,
            state->main.factoryInitializations, state->sequencer.midiTxBytes,
            state->sequencer.lcd, fault, state->sequencer.midiRxBytes, state->sequencer.midiRxReads,
            state->sequencer.midiRxOverruns, state->main.voiceWrites, state->voices.noteOns, state->voices.noteOffs, state->main.la32.statusReads, state->main.valueAdc, state->sequencer.leds.rows, ReverbBridge::read(state->main.fixedRam), MasterTuneBridge::read(state->main.fixedRam), ReserveBridge::read(state->main.fixedRam),state->main.la32.naturalCompletions,
            state->sequencer.floppy.present(),state->sequencer.floppy.busy(),state->sequencer.floppy.protectedMedia(),
            state->sequencer.floppy.reads,state->sequencer.floppy.writes,
            state->sequencer.ram[0x34d0]<=0x69?40u+2u*state->sequencer.ram[0x34d0]:0u,state->voices.partNoteStarts};
}
void Machine::completeVoices(const VoiceCompletions& completions) {state->main.la32.completeVoices(completions);}
void Machine::setVoiceHandler(std::function<void(const VoiceEvent&)> handler) { state->voices.handler=std::move(handler); }
void Machine::setPartHandler(std::function<void(const PartEvent&)> handler) { state->parts.handler=std::move(handler); }
void Machine::setReverbHandler(std::function<void(const ReverbEvent&)> handler) { state->reverb.handler=std::move(handler); }
void Machine::setReserveHandler(std::function<void(const ReserveEvent&)> handler) {state->reserves.handler=std::move(handler);}
void Machine::setMasterTuneHandler(std::function<void(const MasterTuneEvent&)> handler) { state->masterTune.handler=std::move(handler); }
std::uint64_t Machine::batteryRevision() const noexcept { return state->main.batteryRevision; }
std::uint64_t Machine::soundRevision() const noexcept { return state->main.soundRevision; }
SoundEdits Machine::soundEdits() const {
    SoundEdits result;
    const auto& ram=state->main.fixedRam;
    auto out=result.bytes.begin();
    for(unsigned part=0; part<SoundEdits::parts; ++part)
        out=std::copy_n(ram.begin()+part*SoundEdits::stride,SoundEdits::timbreSize,out);
    std::copy_n(ram.begin()+SoundEdits::toneOffset,SoundEdits::parts*SoundEdits::toneSize,out);
    return result;
}

// Project recall only, after firmware boot and before the first audio block.
void Machine::restoreSoundEdits(const SoundEdits& edits) {
    auto& ram=state->main.fixedRam;
    ++state->main.soundRevision;
    auto in=edits.bytes.begin();
    for(unsigned part=0; part<SoundEdits::parts; ++part) {
        std::copy_n(in,SoundEdits::timbreSize,ram.begin()+part*SoundEdits::stride);
        in+=SoundEdits::timbreSize;
        state->parts.observe(0xc002+part*SoundEdits::stride,state->mainTime,ram);
    }
    std::copy(in,edits.bytes.end(),ram.begin()+SoundEdits::toneOffset);
}

const BatteryRam& Machine::batteryView() const noexcept { return state->main.batteryRam; }
BatteryRam Machine::batteryRam() const { return state->main.batteryRam; }
std::uint64_t Machine::ticks() const noexcept { return state->ticks(); }
std::shared_ptr<const ToolsMemory> Machine::toolsMemory(std::uint64_t generation) const {
    auto copy=std::make_shared<ToolsMemory>();copy->ticks=state->ticks();copy->generation=generation;
    copy->battery=state->main.batteryRam;copy->temporary=state->main.fixedRam;
    copy->sequencer=state->sequencer.ram;copy->presets=state->firmware.presets;
    return copy;
}
}
