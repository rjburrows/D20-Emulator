#pragma once
#include "machine_boards.h"
#include "machine.h"
#include "voice_bridge.h"
#include "rhythm_tone.h"

namespace d20::detail {
// Single-threaded internal scheduler. No host transport, files, or standard I/O.
struct LinkedMachine {
    struct PanelEdge { std::uint64_t tick; unsigned row,column; bool down; };
    struct KeyboardEdge {std::uint64_t tick;unsigned key,data;};
    std::deque<KeyboardEdge> keyboardEdges;
    std::uint64_t keyboardTail=0;
    std::deque<PanelEdge> panelEdges;
    std::uint64_t panelTail = 0;
    VoiceBridge voices;
    PartBridge parts;
    ReverbBridge reverb;
    MasterTuneBridge masterTune;
    ReserveBridge reserves;
    std::shared_ptr<const Firmware> firmwareOwner;
    const Firmware& firmware;
    MainBoard main;
    SequencerBoard sequencer;
    std::deque<Byte> toSequencer;
    std::optional<Byte> toMain;
    struct MidiByte { std::uint64_t tick; Byte value; };
    std::deque<MidiByte> midiInput;
    std::uint64_t midiTail = 0;
    std::uint64_t mainTime = 0, sequencerTime = 0, mainDelivery = 0, sequencerDelivery = 0;
    static constexpr std::uint64_t byteTicks = 3840;
    unsigned mainToSequencer = 0, sequencerToMain = 0;
    unsigned sequencerClockRemainder = 0;
    unsigned abTimerHandlers = 0, batteryWarnings = 0, modeChanges = 0;
    std::optional<Access> mainStop;
    std::function<void(const char*, const std::string&, Address)> onEvent;
    std::function<void()> onSnapshot;
    std::function<void(std::uint64_t,Byte)> midiOut;
    LinkedMachine(const Firmware& images, const BatteryRam* retained = nullptr, bool lowBattery = false,
                  std::function<void(const char*, const std::string&, Address)> events = {})
        : LinkedMachine(std::make_shared<const Firmware>(images), retained, lowBattery, std::move(events)) {}
    LinkedMachine(std::shared_ptr<const Firmware> images, const BatteryRam* retained = nullptr,
                  bool lowBattery = false, std::function<void(const char*, const std::string&, Address)> events = {})
        : firmwareOwner(std::move(images)), firmware(*firmwareOwner),
          main{firmware.main, true}, sequencer{firmware.sequencer, true}, onEvent(std::move(events)) {
        main.presets = &firmware.presets;
        if (retained) main.batteryRam = *retained;
        if (lowBattery) main.batteryAdc = 409; // 2 V, below the ROM threshold.
        main.stopAtServiceLoop = false;
        sequencer.linked = true;
        sequencer.stopAtServiceLoop = false;
        voices.onBegin=[this](unsigned context,std::uint32_t generation){main.la32.beginVoice(context,generation);};
        voices.readRhythmTone=[this](Address pointer){return rhythmTone(pointer,firmware.presets,main.fixedRam,main.batteryRam);};
        main.reset();
        sequencer.reset();
        sequencer.floppy.codec(firmware.sequencer);
        sequencer.midiTransmitByte=[this](Byte value){if(midiOut)midiOut(sequencerTime,value);};
        const auto originalWrite = main.cpu.busWrite8;
        main.cpu.busWrite8 = [this, originalWrite](Address address, Byte value) {
            originalWrite(address,value);
            parts.observe(address,mainTime,main.fixedRam);
            reverb.observe(address,mainTime,main.fixedRam);
            reserves.observe(address,mainTime,main.fixedRam);
            masterTune.observe(address,mainTime,main.fixedRam);
            voices.observe(address,value,mainTime,main.fixedRam);
        };
        event("Boot", retained ? "Warm boot with prior coupled-boot battery RAM" : "Cold boot with fresh battery RAM", main.pc);
        // Service Notes p.17: C uses a 10 MHz crystal / 2 = 5 MHz. A/B
        // uses 12 MHz; retain the fractional 12:5 clock phase. UART byte
        // delivery uses a provisional 320 us interval pending baud validation.
        const auto originalFetch = main.cpu.onFetch;
        main.cpu.onFetch = [this, originalFetch](Address pc) {
            originalFetch(pc);
            if (pc == 0x2A97 && main.bank == 2) {
                if (main.cpu.regFile[0x1C] == 1) ++batteryWarnings;
                const Address sp = main.cpu.regFile[0x18] | (unsigned(main.cpu.regFile[0x19]) << 8);
                const Address ret = main.read(sp) | (unsigned(main.read(sp + 1)) << 8);
                event("A/B check", "Message index " + std::to_string(main.cpu.regFile[0x1C])
                            + "; return address " + std::to_string(ret), pc);
            }
            if (pc == 0x1F84 && ++abTimerHandlers == 1)
                event("A/B timer", "First Timer1 overflow handler entered", pc);
            if (pc == 0x2080) event("A/B", "Original reset vector", pc);
            if (pc == 0x69E5) event("A/B", "Initializing battery RAM from preset ROM", pc);
            if (pc == 0x214E && main.serviceLoopVisits == 1)
                event("A/B", "Firmware service loop reached", pc);
        };
        main.cpu.serialTxCb = [this](Byte value) { toSequencer.push_back(value); };
        sequencer.transmitByte = [this](Byte value) {
            require(!toMain, "C UART wrote a second byte before the first completed");
            toMain = value;
            mainDelivery = sequencerTime + byteTicks;
        };
    }
    LinkedMachine(const LinkedMachine&) = delete;
    LinkedMachine& operator=(const LinkedMachine&) = delete;
    void event(const char* board, const std::string& message, Address pc) {
        if (onEvent) onEvent(board, message, pc);
    }
    std::uint64_t ticks() const { return std::min(mainTime, sequencerTime); }
    bool stopped() const { return bool(mainStop) || bool(sequencer.stop); }
    void step() {
        if (stopped()) return;
        while(!panelEdges.empty() && ticks()>=panelEdges.front().tick) {
            const auto edge=panelEdges.front();panelEdges.pop_front();
            sequencer.panel.set(edge.row,edge.column,edge.down);
        }
        if(!keyboardEdges.empty()&&ticks()>=keyboardEdges.front().tick){
            const auto edge=keyboardEdges.front();keyboardEdges.pop_front();
            // MB63H149 event registers. A/B 1.12 HSI0 ISR 1E84 reads
            // key at 0D7C, then velocity/on flag at 0D7D. Bank 2:873F
            // consumes the event; physical key zero becomes MIDI note 36.
            main.keyboardScanRam[0x17c]=Byte(edge.key);
            main.keyboardScanRam[0x17d]=Byte(edge.data);
            main.cpu.keyboardInterrupt();
        }
        if (mainTime <= sequencerTime) {
            if(const auto edge=main.la32.service(main.pc,main.cpu.regFile[0x4E],main.fixedRam,main.cpu.pc()==0x214e))
                main.cpu.setExtIntLine(*edge);
            const auto before = main.cpu.totalCycles();
            mainStop = main.advance(1);
            mainTime += main.cpu.totalCycles() - before;
        } else {
            if (!midiInput.empty() && sequencerTime >= midiInput.front().tick) {
                sequencer.receiveMidi(midiInput.front().value); midiInput.pop_front();
            }
            if (toMain && sequencerTime >= mainDelivery && main.cpu.serialRxReady()) {
                main.cpu.serialWrite(*toMain);
                toMain.reset();
                sequencer.internalPorts[5] |= 0x02;
                ++sequencerToMain;
                event("C -> A/B", "UART byte " + std::to_string(main.cpu.sbuf), main.pc);
            }
            if (!toSequencer.empty() && sequencerTime >= sequencerDelivery && !sequencer.receivedByte
                && (sequencer.internalPorts[1] & 0x40)) {
                sequencer.receivedByte = toSequencer.front();
                toSequencer.pop_front();
                sequencer.internalPorts[5] |= 0x80;
                sequencerDelivery = sequencerTime + byteTicks;
                ++mainToSequencer;
                event("A/B -> C", "ASCI1 byte " + std::to_string(*sequencer.receivedByte), sequencer.cpu.PC);
            }
            if (sequencer.cpu.PC == 0x0080 && sequencer.instructions < 2)
                event("C", "Original reset path", sequencer.cpu.PC);
            if (sequencer.cpu.PC == 0x0BDA)
                event("C", "Initializing LCD controller", sequencer.cpu.PC);
            if (sequencer.cpu.PC == 0x0373 && sequencer.serviceLoopVisits == 0)
                event("C", "Firmware service loop reached", sequencer.cpu.PC);
            const auto modeBefore = sequencer.mmu.translate(0x88FE) == 0x208FE
                ? sequencer.mappedByte(0x88FE) : std::nullopt;
            const auto interruptsBefore = sequencer.timerInterrupts;
            const auto csioBefore = sequencer.csioInterrupts;
            const unsigned scaled = sequencer.step() * 12 + sequencerClockRemainder;
            sequencerTime += scaled / 5;
            sequencerClockRemainder = scaled % 5;
            const auto modeAfter = sequencer.mmu.translate(0x88FE) == 0x208FE
                ? sequencer.mappedByte(0x88FE) : std::nullopt;
            if (modeBefore && modeAfter && modeBefore != modeAfter && sequencer.cpu.M1PC >= 0x0151) {
                if (modeChanges++ < 32)
                    event("C display", "Mode " + std::to_string(*modeBefore) + " -> " + std::to_string(*modeAfter), sequencer.cpu.M1PC);
                if ((*modeBefore & 8) && !(*modeAfter & 8))
                    event("C LCD", "Original firmware released display hold", sequencer.cpu.M1PC);
            }
            if (interruptsBefore == 0 && sequencer.timerInterrupts == 1)
                event("C timer", "First timer interrupt accepted; entering original handler", sequencer.cpu.PC);
            if (csioBefore == 0 && sequencer.csioInterrupts == 1)
                event("C CSI/O", "First clocked receive interrupt; entering original panel/LCD handler", sequencer.cpu.PC);
            if (sequencer.instructions % 8192 == 0) if (onSnapshot) onSnapshot();
        }
    }
};
}
