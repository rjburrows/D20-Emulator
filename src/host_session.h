#pragma once
#include "audio_diagnostics.h"
#include "underrun_trace.h"
#include "rendered_fifo.h"
#include "session_state.h"
#include "audio_transport.h"
#include "worker_wake.h"
#include "sound_renderer.h"
#include "panel_controls.h"
#include "midi_stream.h"
#include "direct_sysex_output.h"
#include "sysex_input.h"
#include "sysex_capture.h"
#include <functional>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <future>
#include <optional>

namespace d20 {
void retainBackgroundReaderModule();
// Host adapter: bounded commands, one machine owner, copied views. The Machine
// and management paths stay off processBlock; noexcept transport methods form
// the realtime boundary. Explicit offline rendering alone may wait for audio.
class HostSession {
public:
    enum class Action { Load, ColdReset, WarmReset, MultiPerf, Restore, Relink, Defaults, PanelTap, ValueSlider, PanelHoldDown, PanelHoldUp, KeyboardKey, MasterVolume, MidiImport, FloppyInsert, FloppyEject, ToolsSnapshot };
    enum class AudioStatus { Unavailable, Ready, Running };
    enum class AudioScheduling { NotRequested, WindowsAudio, Unavailable, MacWorkgroupRequested };
    struct View {
        MachineSnapshot machine;
        std::string status = "Select firmware and preset ROM folders";
        SoundRenderer::VoiceDiagnostics voices;
        std::string floppyError, lastAudioError, floppyMessage,romLoadError,romDefaultsMessage;
        bool romLoading=false, restoringState=false, physicalFloppyWrite=false;
        // A value of zero means a previous state exists without a save timestamp.
        std::optional<std::int64_t> previousStateTime;
        SessionState::Startup startup=SessionState::Startup::initialized;
        std::string previousStateFile;
        unsigned masterVolume=1023;
        AudioDiagnostics timings;
        LossReport losses;
        unsigned traceOverflows=0;
        unsigned audioSampleRate=0, audioBlockFrames=0, peakRenderMicros=0, peakWaitMicros=0, peakAudioQueue=0, peakRenderedQueue=0, peakMidiQueue=0;
        std::uint64_t streamBlocks=0, streamUnderrunFrames=0, streamDroppedBlocks=0, streamRecoveries=0;
        std::uint64_t transportRecoveries=0;
        bool directInterrupted = false;
        bool captureIncomplete = false;
        std::uint64_t recoveredReleases = 0;
        unsigned capturedSysexBytes=0,midiOutputErrors=0,directSysexErrors=0,queuedSysexFiles=0;
        SysexInput::View sysexInput;
        bool loaded = false, busy = false, audioReady = false, reverbReady = false;
        AudioStatus audioStatus = AudioStatus::Unavailable;
        AudioScheduling audioScheduling = AudioScheduling::NotRequested;
        std::uint64_t completed = 0, audioBlocks = 0, transportTicks = 0, droppedBlocks = 0, droppedMidi = 0, underrunFrames = 0;
    };
    using Loader = std::function<Firmware(const SessionState&)>;
    // A shared loader has process lifetime and identical behavior across instances.
    using SharedLoader = Firmware (*)(const SessionState&);
    using RendererFactory = std::function<std::unique_ptr<SoundRenderer>(const Firmware&)>;
    using DefaultsReader=std::function<SessionState()>;
    using DefaultsWriter=std::function<void(const SessionState&,bool)>;
    explicit HostSession(Loader loader = {}, RendererFactory renderer = {}, unsigned romTimeoutMs=10000,DefaultsReader defaultsReader={},DefaultsWriter defaultsWriter={},SharedLoader startupLoader=nullptr,
                         std::function<void(SessionState&)> startupReader={}, std::function<bool(bool)> schedulingHook={});
    ~HostSession();
    HostSession(const HostSession&) = delete;
    HostSession& operator=(const HostSession&) = delete;
    bool submit(Action action, std::shared_ptr<const Firmware> firmware = {},
                std::shared_ptr<const SessionState> saved = {});
    bool tapPanel(unsigned row,unsigned column,const PanelBinding* release=nullptr);
    bool holdPanel(unsigned row,unsigned column,bool down);
    bool setValueSlider(unsigned value);
    bool keyboardKey(unsigned note,bool down);
    bool setMasterVolume(unsigned value);
    bool insertFloppy(const FloppyState&, const FloppyState* expected = nullptr,
                      std::future<std::string>* completion = nullptr);
    bool ejectFloppy(std::future<std::string>* completion = nullptr);
    void setFloppyWriter(std::function<void(const FloppyState&)>);

    bool importSysex(std::shared_ptr<const std::vector<Byte>>,bool filePacing=true, std::optional<std::uint64_t> expectedGeneration={});
    bool receiveSysex(const Byte*,unsigned);
    void partialSysex(unsigned);
    void sysexAssemblyError(const std::string&);
    void resetSysexInput();
    void setSafeSysexPacing(bool);
    void sysexSourceChanged(bool directOnly = false);
    unsigned sysexRoute() const noexcept { return inputRoute.load(std::memory_order_acquire); }
    static bool directOnly(unsigned route) noexcept { return (route & 1u) != 0; }
    void setSysexOutput(DirectSysexOutput::Sink);
    bool awaitDirectSysexOutput(std::chrono::milliseconds timeout) { return directSysex.awaitDrained(timeout); }
    SysexCapture::Snapshot captureSnapshot() const { return sysexCapture.snapshot(); }
    std::vector<Byte> capturedSysex() const { return captureSnapshot().bytes; }
    void clearSysexCapture();
    bool readMidi(MidiMessage&,std::uint64_t gen,std::uint64_t stream,std::uint64_t end,unsigned latency,unsigned& byteBudget, MidiReleases* recovery=nullptr) noexcept;
    std::uint64_t soundRevision() const noexcept { return soundChanges.load(std::memory_order_acquire); }
    std::shared_ptr<const SessionState> soundSnapshot() const;
    std::shared_ptr<const SessionState> savedState() const;
    std::future<std::shared_ptr<const ToolsMemory>> toolsSnapshot();
    void cancelRomLoad();
    bool restoreApplied(const std::shared_ptr<const SessionState>&) const;
    void clearRestoreError();
    void rejectProjectState(const std::string&);
    void reportError(const std::string& message);
    View view() const;
    // A save must span a quiet interval, including the final UART drain.
    std::optional<std::uint64_t> resumeTicket(bool replacing) const;
    std::uint64_t startStream(bool running=true);
    std::uint64_t audioGeneration() const noexcept { return generation.load(std::memory_order_acquire); }
    bool enqueueAudio(const AudioBlock& block) noexcept;
    bool awaitOfflineAudio(std::uint64_t ticket,std::uint64_t generation);
    // Audio consumer only. Late/missing packets are silent; no locks/waits.
    void readAudio(float* left,float* right,unsigned frames,std::uint64_t sampleStart,
                   std::uint64_t generation,std::uint64_t stream,unsigned latency) noexcept;
private:
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    struct Command {
        Action action;
        std::shared_ptr<const Firmware> firmware;
        std::shared_ptr<const SessionState> saved;
        unsigned first=0, second=0;
        std::shared_ptr<const std::vector<Byte>> midi;
        std::uint64_t romEpoch=0;
        std::shared_ptr<std::promise<std::shared_ptr<const ToolsMemory>>> snapshot;
        std::optional<PanelBinding> panelRelease;
        std::optional<FloppyState> expectedFloppy;
        std::shared_ptr<std::promise<std::string>> floppyCompletion;
    };
    bool input(Action,unsigned,unsigned,const PanelBinding* release=nullptr, std::future<std::string>* completion=nullptr);
    void work();
    // Returns true when a transactional relink has already booted the new machine.
    bool applyLifecycleCommand(const Command&,std::unique_ptr<Machine>&,std::unique_ptr<SoundRenderer>&,
                               SessionState&,bool& savedStateChanged,std::string& status);
    std::shared_ptr<const Firmware> loadBounded(const SessionState&,std::uint64_t epoch,SessionState* resolved=nullptr,bool defaults=false,unsigned saveDefaults=0,std::string* warning=nullptr);
    mutable std::mutex mutex;
    WorkerWake wake;
    std::condition_variable offlineReady;
    bool offlineWaiting = false;
    std::uint64_t streamUnderrunBase=0, streamDropBase=0, streamRecoveryBase=0;
    std::deque<Command> commands;
    View published;
    bool quitting = false;
    Loader loader;
    SharedLoader startupLoader;
    std::function<void(SessionState&)> readStartup;
    RendererFactory rendererFactory;
    unsigned romTimeoutMs;
    DefaultsReader defaultsReader;
    DefaultsWriter defaultsWriter;
    std::shared_ptr<std::atomic<std::uint64_t>> romLoadEpoch=std::make_shared<std::atomic<std::uint64_t>>(0);
    std::shared_ptr<const SessionState> saved, pendingRestore;
    // Exact request identity prevents a superseded worker from resolving a newer save.
    std::weak_ptr<const SessionState> appliedRestore;
    std::unique_ptr<UnderrunTrace> lossTrace=std::make_unique<UnderrunTrace>();
    std::atomic<unsigned> traceOverflows{0};
    std::unique_ptr<AudioInputQueue> audioQueue=std::make_unique<AudioInputQueue>();
    std::unique_ptr<MidiWireQueue<32768>> midiOutput=std::make_unique<MidiWireQueue<32768>>();
    MidiWireEvent midiReading{};bool midiReadingValid=false;
    MidiStream midiReader;std::uint64_t midiReadGeneration=0,midiReadStream=0;
    SysexCapture sysexCapture;
    DirectSysexOutput directSysex;
    std::function<void(const FloppyState&)> floppyWriter;
    unsigned pendingImportCount=0; // Protected by mutex.
    unsigned pendingKeyboardCount=0; // Commands plus scheduled scanner edges; protected by mutex.
    // Odd generations reserve SysEx for the direct AU port. A new generation
    // invalidates host echoes still waiting in the audio queue.
    std::atomic<std::uint64_t> soundChanges{0};
    std::atomic<unsigned> inputRoute{0};
    SysexInput sysexInput; // Selected-port FIFO; protected by mutex.
    std::atomic<bool> sysexWake{false};
    std::uint64_t transferRevision=0;
    bool hostSysexPending=false;
    bool sysexResetPending=false,sysexFileInFlight=false;
    std::unique_ptr<RenderedFifo> outputQueue = std::make_unique<RenderedFifo>();
    std::uint64_t readingGeneration = 0, readingStream = 0, readingOrigin = 0;
    std::atomic<std::uint64_t> missingFrames{0};
    std::uint64_t processedTicket = 0; // Protected by mutex.
    enum class TransportFault : unsigned { None, InvalidBlock, InputFull, OutputFull, Worker };
    static_assert(std::atomic<TransportFault>::is_always_lock_free);
    std::atomic<std::uint64_t> workerProgress{0};
    std::atomic<TransportFault> transportFault{TransportFault::None};
    bool streamRunning=false; // Guarded by mutex.
    std::atomic<std::uint64_t> generation{0}, stream{0}, droppedAudio{0};
    std::function<bool(bool)> schedulingHook;
    std::thread worker;
};
}
