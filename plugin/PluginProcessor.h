#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "host_session.h"
#include "sample_clock.h"
#include "FloppyManager.h"
#include "ToolsManager.h"
#include "IncomingNotes.h"
#include "UserDefault.h"
#include "RenderWorkgroup.h"
class D20Processor final : public juce::AudioProcessor,private juce::MidiInputCallback, private juce::Timer {
public:
    explicit D20Processor(juce::File recoveryFolder = {});
    ~D20Processor() override;
    bool setSysexMidiInput(const juce::String&);
    bool setSysexMidiOutput(const juce::String&);
    void resetIncomingSysex();
    bool importSysexFile(const juce::File&);
    juce::String sysexInputId,sysexOutputId;
    const juce::String getName() const override { return "D-20 Emulator"; }
    void prepareToPlay(double, int) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layout) const override;
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    double getTailLengthSeconds() const override { return 10; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    void restoreState(const void* bytes, int size, const juce::String& fileName);
    bool saveResume(juce::PropertySet&);
    std::uint64_t unresolvedState();
    bool discardState(std::uint64_t confirmedRequest);
    bool defaultReady(const d20::HostSession::View&) const;
    juce::String changeDefault(d20::startup::Action, bool confirmed=false);
    bool loadFolders(const juce::File& firmware, const juce::File& presets);
    bool requestStabilityBuffer(bool enabled);
    bool stabilityRequested() const noexcept { return extraRequested.load(); }
    bool stabilityActive() const noexcept { return extraActive.load(); }
private:
    std::atomic<bool> extraRequested{false},extraActive{false};
#if JUCE_MAC
    RenderWorkgroup group;
public:
    void audioWorkgroupContextChanged(const juce::AudioWorkgroup& next) override { group.publish(next); }
#endif
public:
    d20::HostSession session;
    std::shared_ptr<FloppyManager> floppies;
    std::shared_ptr<ToolsManager> tools;
    struct MidiRejections {
        std::atomic<std::uint64_t> invalid{0}, capacity{0}, unavailable{0}, output{0}, direct{0};
    };
    const MidiRejections& midiRejections() const noexcept { return rejectionCounts; }
    std::uint64_t rejectedMidiCount() const noexcept { return rejectedMidi.load(std::memory_order_relaxed); }
    unsigned pipelineLatencySamples() const noexcept { return outputLatency.load(std::memory_order_relaxed); }
    unsigned editorZoom = 100; // Message-thread UI only; host DPI scaling stays independent.
    bool showKeyboard = true; // Message-thread UI preference; survives editor reopening only.
    IncomingNotes::Keys consumeIncomingNotes() noexcept { return incomingNotes.consume(); }
private:
    friend struct D20MidiInputTest;
    // Host serialization and recovery only. Never acquired by audio or emulation.
    struct Recovery {
        std::uint64_t id=0;
        juce::MemoryBlock original;
        std::shared_ptr<const d20::SessionState> request;
    } recovery;
    std::uint64_t nextRequest=0;
    bool unresolvedLocked();
    void writeStateLocked(juce::MemoryBlock&);
    std::mutex stateCacheMutex;
    std::weak_ptr<const d20::SessionState> encodedSnapshot;
    juce::MemoryBlock encodedState;
    void selectSysexSource(const juce::String&);
    void timerCallback() override;
    bool watchesProject() const noexcept {
        return wrapperType==wrapperType_AudioUnit || wrapperType==wrapperType_VST3;
    }
    std::uint64_t notifiedImports = 0, notifiedSounds = 0;
    bool watchingImport = false;
    unsigned collectMidi(const juce::MidiBuffer&, int samples);
    void submitBlock(unsigned rejected);
    void deliverMidi(juce::MidiBuffer&, unsigned samples);
    d20::MidiMessage outgoing;
    d20::MidiReleases outputRecovery;
    IncomingNotes incomingNotes;
    d20::AudioBlock block;
    juce::MidiBuffer midiOutputReserve;
    std::uint64_t noteGeneration = 0;
    void handleIncomingMidiMessage(juce::MidiInput*,const juce::MidiMessage&) override;
    void handlePartialSysexMessage(juce::MidiInput*,const juce::uint8*,int,double) override;
    void handleSysexInputError(juce::MidiInput*,const juce::String&) override;
    std::unique_ptr<juce::MidiInput> sysexInput;
    d20::SampleClock sampleClock;
    std::uint64_t streamId = 0;
    MidiRejections rejectionCounts;
    std::atomic<std::uint64_t> rejectedMidi{0};
    bool standaloneStartup = true; // Standalone state and editor creation use the message thread.
    bool prepared = false;
    unsigned outputRate = 48000;
    std::atomic<unsigned> outputLatency{2048};
    std::uint64_t outputSample = 0, audioTicket = 0;
};

namespace d20 {
bool readStateFile(const juce::File&, juce::MemoryBlock&);
bool saveResume(juce::AudioProcessor&, juce::PropertySet&);
bool canReset(juce::AudioProcessor&);
void restoreResume(juce::AudioProcessor&, const juce::String&);
void loadStandaloneStateFile(juce::AudioProcessor&, const juce::MemoryBlock&, const juce::File&);
}
