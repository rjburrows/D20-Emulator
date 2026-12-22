#include "PluginProcessor.h"
#include "RomLoader.h"
#include "panel_controls.h"
#include "tools_snapshot.h"
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
using Bytes = std::vector<d20::Byte>;
using Messages = std::vector<Bytes>;
void check(bool ok, const char* why) { if (!ok) throw std::runtime_error(why); }
struct Event { Bytes bytes; double ms; };
struct Capture {
    std::vector<Event> events;
    std::vector<Event> lastPlayback;
    Messages sysex() const {
        Messages result;
        for (const auto& e : events) if (e.bytes[0] == 0xf0) result.push_back(e.bytes);
        return result;
    }
    Messages channel() const {
        Messages result;
        for (const auto& e : events) if (e.bytes[0] < 0xf0) result.push_back(e.bytes);
        return result;
    }
};
struct MachineFixture : Capture {
    d20::Machine machine;
    d20::MidiStream parser;
    unsigned starts = 0;
    std::vector<d20::VoiceEvent> voices;
    explicit MachineFixture(const std::shared_ptr<const d20::Firmware>& images) : machine(*images) {
        machine.setMidiOutputHandler([this](auto tick, auto byte) {
            parser.byte(byte, [&](const auto& message) {
                events.push_back({Bytes(message.data.begin(), message.data.begin() + message.size), double(tick) / 12000});
            });
        });
        machine.setVoiceHandler([this](const auto& e) { if (e.on && !e.metronome) {++starts;voices.push_back(e);} });
        run(6000);
    }
    void run(unsigned ms) {
        machine.runUntil(machine.snapshot().ticks + ms * 12000ull);
        check(machine.snapshot().fault.empty(), "MIDI OUT firmware fault");
    }
    void tap(const char* id) {
        const auto* b = d20::panelBinding(id); check(b, "unknown test button");
        machine.runUntil(machine.tapPanelSwitch(b->row, b->column) + 1200000);
    }
    void hold(const char* id, bool down) {
        const auto* b = d20::panelBinding(id); check(b, "unknown held test button");
        machine.runUntil(machine.holdPanelSwitch(b->row, b->column, down) + 1200000);
    }
    void midi(const Bytes& bytes) {
        check(machine.queueMidi(machine.snapshot().ticks, bytes.data(), unsigned(bytes.size())), "test MIDI queue rejected");
    }
    std::string row(unsigned n) const { return machine.snapshot().lcd.row(n); }
    unsigned noteOns() const { return starts; }
    void clear() { events.clear(); }
    void healthy() const {
        check(parser.errors == 0 && machine.snapshot().midiRxOverruns == 0, "firmware MIDI framing/receive overrun");
    }
    d20::tools::Document document() const { return d20::tools::liveDocument(*machine.toolsMemory()); }
};
struct ProcessorFixture : Capture {
    unsigned rate, frames;
    std::uint64_t sample = 0, generation;
    Bytes pending;
    std::mutex sinkMutex;
    Messages direct;
    // Destroy/join the worker before destroying callback-owned capture storage.
    D20Processor processor;
    ProcessorFixture(const std::shared_ptr<const d20::Firmware>& images, unsigned hz) : rate(hz), frames(hz / 100) {
        check(processor.session.submit(d20::HostSession::Action::Load, images), "processor ROM load rejected");
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (!processor.session.view().loaded || processor.session.view().busy) {
            check(std::chrono::steady_clock::now() < deadline, "processor MIDI test load timeout");
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        processor.session.setSysexOutput([this](const auto& message) {
            std::lock_guard<std::mutex> lock(sinkMutex);
            direct.emplace_back(message.data.begin(), message.data.begin() + message.size);
        });
        processor.setNonRealtime(true);
        processor.prepareToPlay(rate, int(frames));
        generation = processor.session.audioGeneration();
        run(300);
    }
    ~ProcessorFixture() { processor.session.setSysexOutput({}); processor.releaseResources(); }
    void run(unsigned ms) {
        check(ms % 10 == 0, "test run must use whole host blocks");
        for (unsigned i = 0; i < ms / 10; ++i) {
            juce::AudioBuffer<float> audio(2, int(frames)); juce::MidiBuffer midi;
            if (!pending.empty()) { midi.addEvent(pending.data(), int(pending.size()), 0); pending.clear(); }
            processor.processBlock(audio, midi);
            for (const auto e : midi) {
                check(e.samplePosition >= 0 && e.samplePosition < int(frames), "host MIDI timestamp outside audio block");
                events.push_back({Bytes(e.data, e.data + e.numBytes), double(sample + unsigned(e.samplePosition)) * 1000 / rate});
            }
            sample += frames;
        }
    }
    void tap(const char* id) {
        const auto* b = d20::panelBinding(id); check(b, "unknown processor test button");
        check(processor.session.tapPanel(b->row, b->column), "processor test tap rejected"); run(300);
    }
    void hold(const char* id, bool down) {
        const auto* b = d20::panelBinding(id); check(b, "unknown processor test hold");
        check(processor.session.holdPanel(b->row, b->column, down), "processor hold rejected"); run(300);
    }
    void midi(const Bytes& bytes) {
        // Each short message is a separate host event, not one concatenated message.
        check(pending.empty(), "test input not drained"); pending = bytes;
    }
    std::string row(unsigned n) const { return processor.session.view().machine.lcd.row(n); }
    unsigned noteOns() const { return processor.session.view().machine.noteOns; }
    void clear() {
        check(processor.session.awaitDirectSysexOutput(std::chrono::seconds(5)), "direct SysEx output did not drain");
        events.clear(); std::lock_guard<std::mutex> lock(sinkMutex); direct.clear();
    }
    void healthy() {
        check(processor.session.awaitDirectSysexOutput(std::chrono::seconds(5)), "direct SysEx output did not drain");
        const auto view = processor.session.view();
        if (!view.machine.fault.empty() || view.machine.midiRxOverruns || view.midiOutputErrors
            || view.droppedMidi || view.droppedBlocks || view.underrunFrames
            || processor.session.audioGeneration() != generation)
            std::cerr << "MIDI diagnostics: status=" << view.status << " rx=" << view.machine.midiRxOverruns
                      << " out=" << view.midiOutputErrors << " midi=" << view.droppedMidi
                      << " blocks=" << view.droppedBlocks << " underrun=" << view.underrunFrames
                      << " recoveries=" << view.transportRecoveries << " last error=" << view.lastAudioError
                      << " callbacks=" << view.audioBlocks << " sample=" << sample
                      << " generation=" << generation << '/' << processor.session.audioGeneration() << '\n';
        check(view.machine.fault.empty() && !view.machine.midiRxOverruns && !view.midiOutputErrors
              && !view.droppedMidi && !view.droppedBlocks && !view.underrunFrames
              && processor.session.audioGeneration() == generation, "host MIDI OUT lost data or restarted audio");
        std::lock_guard<std::mutex> lock(sinkMutex);
        check(direct == sysex(), "direct SysEx sink differs from host output or contains short messages");
    }
    d20::tools::Document document() {
        auto future=processor.session.toolsSnapshot();
        for(unsigned i=0;i<500&&future.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready;++i)run(10);
        check(future.wait_for(std::chrono::milliseconds(0))==std::future_status::ready,"owner snapshot timeout");
        auto snapshot=future.get();check(snapshot->generation==generation,"snapshot belongs to another generation");
        return d20::tools::liveDocument(*snapshot);
    }
};

template<class F> void page(F& t, const char* name) {
    t.tap("midi");
    for (unsigned i = 0; i < 40; ++i) {
        if (t.row(0).find(name) != std::string::npos) return;
        t.tap("displayUp");
    }
    throw std::runtime_error(std::string("missing firmware MIDI page: ") + name);
}
template<class F> void setting(F& t, const char* value) {
    // The selected value blinks on the original LCD; inspect a complete cycle.
    for (unsigned i = 0; i < 12; ++i) {
        if (t.row(1).find(value) != std::string::npos) return;
        t.run(100);
    }
    throw std::runtime_error(std::string("dump setting did not become ") + value);
}
void validDump(const Bytes& p, unsigned address, unsigned size) {
    check(p.size() == size + 10 && p[0] == 0xf0 && p[1] == 0x41 && p[2] == 0x10
          && p[3] == 0x16 && p[4] == 0x12 && p.back() == 0xf7, "automatic dump framing/length/ID incorrect");
    check((unsigned(p[5]) << 16 | unsigned(p[6]) << 8 | p[7]) == address, "automatic dump destination incorrect");
    unsigned sum = 0;
    for (unsigned i = 5; i + 1 < p.size(); ++i) { check(p[i] < 128, "status byte in DT1 payload"); sum += p[i]; }
    check((sum & 127) == 0, "automatic dump checksum incorrect");
}
template<class F> Messages autoDump(F& t, bool performance) {
    if (performance) t.tap("mode");
    const auto* name = performance ? "Patch Dump" : "Timbre Dump";
    page(t, name); t.tap("valueDown"); setting(t, "OFF");
    t.tap("exit"); t.clear(); t.tap("number2"); t.run(1200);
    check(t.sysex().empty(), "disabled automatic dump emitted SysEx");
    page(t, name); t.tap("valueUp"); setting(t, "ON");
    t.tap("exit"); t.clear(); t.tap("number3"); t.run(1500);
    auto frames = t.sysex();
    check(frames.size() == (performance ? 3u : 2u), "enabled automatic dump frame count incorrect");
    validDump(frames[0], performance ? 0x030400 : 0x030000, performance ? 38 : 10);
    validDump(frames[1], 0x040000, 246);
    if (performance) {
        validDump(frames[2], 0x040176, 246);
        const auto messages = t.channel();
        check(std::count(messages.begin(), messages.end(), Bytes{0xc0, 2}) == 1, "patch selection program change missing/duplicated");
    }
    t.healthy();
    page(t, name); t.tap("valueDown"); t.tap("exit"); t.clear(); t.tap("number4"); t.run(1500);
    check(t.sysex().empty(), "automatic dump did not stop after disabling"); t.healthy();
    return frames;
}

template<class F> void resetStart(F& t) {
    t.hold("stop", true); t.tap("start"); t.hold("stop", false);
}
template<class F> Messages replay(F& t, unsigned internalStarts, unsigned mask) {
    t.clear(); const auto before = t.noteOns(); resetStart(t); t.run(5000); t.tap("stop"); t.run(2500);
    check(t.noteOns() - before == internalStarts, "sequencer mute did not isolate internal voices");
    const auto messages = t.channel();
    for (unsigned ch = 0; ch < 2; ++ch) {
        const Bytes on{d20::Byte(0x90 | ch), d20::Byte(ch ? 69 : 65), d20::Byte(ch ? 90 : 100)};
        const Bytes off{on[0], on[1], 0};
        const bool external = (mask & (1u << ch)) != 0;
        check(std::count(messages.begin(), messages.end(), on) == (external ? 1 : 0), "muted/unmuted track MIDI note-on wrong");
        check(std::count(messages.begin(), messages.end(), off) == (external ? 1 : 0), "muted/unmuted track MIDI note-off wrong");
        if (external) {
            double start = -1, stop = -1;
            for (const auto& e : t.events) { if (e.bytes == on) start = e.ms; if (e.bytes == off) stop = e.ms; }
            check(start >= 0 && stop - start > 220 && stop - start < 290, "external MIDI recorded gate/timestamp incorrect");
        }
    }
    check(t.sysex().empty(), "ordinary sequencer output became SysEx"); t.healthy();
    t.lastPlayback=t.events;
    // The original Stop settles at the measure boundary; inspect a later window.
    t.clear(); t.run(2200);
    for (const auto& e : t.events) check(e.bytes[0] >= 0xf0, "channel messages continue after sequencer Stop");
    t.healthy(); return messages;
}
template<class F> std::vector<Messages> sequence(F& t) {
    t.tap("sequencer"); t.tap("edit");
    for (unsigned i = 0; i < 4; ++i) t.tap("displayUp");
    t.tap("enter"); t.tap("enter"); t.tap("cursorRight"); t.tap("start"); t.run(2200);
    t.midi({0x90, 65, 100}); t.run(10); t.midi({0x91, 69, 90}); t.run(240);
    t.midi({0x80, 65, 64}); t.run(10); t.midi({0x81, 69, 64}); t.run(500);
    t.tap("stop"); t.run(2500); t.tap("exit");
    const auto document=t.document();d20::tools::Options options;options.rhythm=false;
    const auto exported=d20::tools::exportMidi(document,options);
    check(exported.tracks.size()==3,"live Tools export lost recorded lanes");
    for(unsigned lane=0;lane<2;++lane){const auto& events=exported.tracks[lane+1].events;
        check(events.size()==2&&events[0].bytes==Bytes({d20::Byte(0x90|lane),d20::Byte(lane?69:65),d20::Byte(lane?90:100)})
              &&events[1].bytes==Bytes({d20::Byte(0x90|lane),d20::Byte(lane?69:65),0}),"live Tools export differs from original recorded note data");
        check(events[1].tick-events[0].tick>=44&&events[1].tick-events[0].tick<=54,"live Tools note gate differs from recorded duration");}
    std::vector<Messages> result;
    result.push_back(replay(t, 2, 0));
    t.tap("number1"); result.push_back(replay(t, 1, 1));
    t.tap("number2"); result.push_back(replay(t, 0, 3));
    std::vector<d20::tools::Event> expected;
    for(unsigned lane=1;lane<exported.tracks.size();++lane)for(const auto& e:exported.tracks[lane].events)expected.push_back(e);
    std::stable_sort(expected.begin(),expected.end(),[](const auto& a,const auto& b){return a.tick<b.tick;});
    std::vector<Event> actual;for(const auto& e:t.lastPlayback)if((e.bytes[0]&0xf0)==0x90)actual.push_back(e);
    check(actual.size()==expected.size(),"Tools export/firmware playback note count differs");
    for(unsigned i=0;i<expected.size();++i){check(actual[i].bytes==expected[i].bytes,"Tools export note/order differs from firmware UART playback");
        const double decodedMs=double(expected[i].tick-expected[0].tick)*500.0/96;
        check(std::abs((actual[i].ms-actual[0].ms)-decodedMs)<8,"Tools export relative timing differs from original sequencer UART");}
    t.tap("number1"); result.push_back(replay(t, 1, 2));
    t.tap("number2"); result.push_back(replay(t, 2, 0));
    return result;
}
void snapshotMapping(MachineFixture& t){
    auto doc=t.document();
    for(const auto address:std::vector<std::array<unsigned,3>>{{5,0,64},{5,512,64},{7,0,64},{7,3000,64},{8,0,246},{8,256,246},{8,8192,246},{4,246,246},{4,492,246}}){
        unsigned a=address[0],offset=address[1],count=address[2];Bytes query{0xf0,0x41,0x10,0x16,0x11,d20::Byte(a),d20::Byte(offset/128),d20::Byte(offset%128),0,d20::Byte(count/128),d20::Byte(count%128)};unsigned sum=0;for(unsigned i=5;i<query.size();++i)sum+=query[i];query.push_back(d20::Byte((-sum)&127));query.push_back(0xf7);
        t.clear();t.midi(query);t.run(800);auto frames=t.sysex();check(frames.size()==1,"firmware did not answer snapshot mapping RQ1");
        auto expected=Bytes(doc.areas.at(a).data.begin()+offset,doc.areas.at(a).data.begin()+offset+count);
        check(Bytes(frames[0].begin()+8,frames[0].end()-2)==expected,"Tools snapshot memory mapping differs from firmware RQ1");
    }
    t.healthy();std::cout<<"PASS: Tools retained-tone/timbre/patch and 246-byte temporary-tone mapping equals original firmware RQ1 data.\n";
}
void patternPlayback(MachineFixture& t,const d20::Firmware& firmware){
    MachineFixture receiver(std::make_shared<const d20::Firmware>(firmware));
    t.tap("rhythm");
    for(unsigned id:{63u,0u}){
        t.tap(id==63?"bank8":"bank1");t.tap(id==63?"number8":"number1");
        d20::tools::Options options;options.mode=d20::tools::Options::Mode::Pattern;options.pattern=id;
        auto midi=d20::tools::exportMidi(t.document(),options,{firmware.presets.begin(),firmware.presets.end()});
        std::vector<d20::tools::Event> expected;for(const auto& e:midi.tracks[1].events)if(e.bytes[0]==0x99)expected.push_back(e);
        check(!expected.empty(),"firmware pattern fixture has no decoded hits");t.voices.clear();t.tap("start");t.run(2500);
        std::vector<d20::VoiceEvent> actual;for(const auto& e:t.voices)if(e.part==8)actual.push_back(e);
        check(actual.size()>=expected.size(),"original firmware pattern playback missing hits");
        for(unsigned i=0;i<expected.size();++i){
            // CBA0 contains firmware-curved synthesis velocity, not MIDI
            // velocity. Pass the exported raw hit through a second original
            // receiver before comparing the two firmware voice paths.
            receiver.voices.clear();receiver.midi(expected[i].bytes);receiver.run(40);
            check(!receiver.voices.empty(),"exported pattern hit did not reach original firmware MIDI receiver");const auto& received=receiver.voices.back();
            if(actual[i].rhythmNote!=received.rhythmNote||actual[i].velocity!=received.velocity)std::cerr<<"pattern="<<id<<" event="<<i<<" actual="<<actual[i].rhythmNote<<'/'<<actual[i].velocity<<" received="<<received.rhythmNote<<'/'<<received.velocity<<'\n';
            check(actual[i].rhythmNote==received.rhythmNote&&actual[i].velocity==received.velocity,"Tools pattern note/velocity differs between original pattern and MIDI playback");
            const double decodedMs=double(expected[i].tick-expected[0].tick)*500.0/96;
            check(std::abs(double(actual[i].tick-actual[0].tick)/12000-decodedMs)<8,"Tools pattern timing differs from original ROM playback");}
        t.tap("stop");t.run(2500);
    }
    std::cout<<"PASS: Tools user and factory pattern notes/velocities/relative timing match original firmware audio dispatch.\n";
}
}
int main(int argc, char** argv) {
    try {
        if (argc == 1) { std::cout << "SKIP: supply owned firmware/preset folders for MIDI OUT firmware/processor regression.\n"; return 77; }
        check(argc == 3, "usage: D20MidiOutputTest FIRMWARE_DIRECTORY PRESET_DIRECTORY");
        juce::ScopedJuceInitialiser_GUI initialise;
        const auto settings = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("d20-midi-test", ".xml", false);
#if JUCE_WINDOWS
        _putenv_s("D20_TEST_ROM_LOCATIONS", settings.getFullPathName().toRawUTF8());
#else
        setenv("D20_TEST_ROM_LOCATIONS", settings.getFullPathName().toRawUTF8(), 1);
#endif
        const auto images = std::make_shared<const d20::Firmware>(d20::loadFirmware(juce::File(argv[1]), juce::File(argv[2])));
        MachineFixture timbre(images), patch(images), song(images);
        snapshotMapping(timbre);
        MachineFixture patterns(images);patternPlayback(patterns,*images);
        const auto timbreExpected = autoDump(timbre, false), patchExpected = autoDump(patch, true);
        const auto songExpected = sequence(song);
        std::cout << "PASS: original Timbre/Patch Dump OFF/ON/OFF, DT1 addresses/lengths/checksums and two-track internal/external mute routing, note gates and Stop.\n";
        for (unsigned rate : {48000u, 96000u}) {
            // Keep calling each prepared processor continuously: leaving one idle
            // while testing another intentionally exercises host-suspend recovery.
            { ProcessorFixture a(images, rate);
              check(autoDump(a, false) == timbreExpected, "host Timbre Dump payload differs from firmware UART"); }
            { ProcessorFixture b(images, rate);
              check(autoDump(b, true) == patchExpected, "host Patch Dump payload differs from firmware UART"); }
            { ProcessorFixture c(images, rate);
              check(sequence(c) == songExpected, "host sequencer short messages differ from firmware UART"); }
            std::cout << "PASS: actual processor host MIDI OUT and direct SysEx sink parity at " << rate << " Hz, sample offsets, no losses/overruns/stream resets.\n";
        }
        return 0;
    } catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
