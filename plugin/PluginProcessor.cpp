#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "RomLoader.h"
#include "HostMidiBuffer.h"
#include "StateCodec.h"
#include "la_renderer.h"
#include <cstring>
#include <stdexcept>
#include <utility>

namespace {
juce::File standaloneSettingsFile() {
    // Match JUCE's default StandaloneFilterApp settings location.
    juce::PropertiesFile::Options options;
    options.applicationName = JucePlugin_Name;
    options.filenameSuffix = ".settings";
    options.osxLibrarySubFolder = "Application Support";
   #if JUCE_LINUX || JUCE_BSD
    options.folderName = "~/.config";
   #endif
    return options.getDefaultFile();
}
}
namespace {
d20::Firmware readSessionRoms(const d20::SessionState& state, bool shareConcurrent) {
    const auto firmware=juce::String::fromUTF8(state.firmwareFolder.c_str());
    const auto presets=juce::String::fromUTF8(state.presetFolder.c_str());
    if (!juce::File::isAbsolutePath(firmware) || !juce::File::isAbsolutePath(presets))
        throw std::runtime_error("Select both ROM folders to restore this session");
    return d20::loadFirmware(juce::File(firmware), juce::File(presets), shareConcurrent);
}
}
D20Processor::D20Processor(juce::File recoveryFolder) : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
    session([](const d20::SessionState& state) {
        return readSessionRoms(state, false);
    }, [](const d20::Firmware& f) -> std::unique_ptr<d20::SoundRenderer> {
        return f.pcm ? std::make_unique<d20::LaRenderer>(f) : nullptr;
    },10000,[]{return d20::loadRomLocations();},[](const d20::SessionState& state,bool replace){d20::saveRomLocations(state,replace);},
      [](const d20::SessionState& state){return readSessionRoms(state, true);},d20::startup::applyStartup
#if JUCE_MAC
      ,[this](bool active){ return group.update(active); }
#endif
    ) {
    extraRequested.store(d20::startup::stabilityBuffer());
    floppies=std::make_shared<FloppyManager>(session,std::move(recoveryFolder));
    tools=std::make_shared<ToolsManager>(session);
    std::weak_ptr<FloppyManager> weak=floppies;
    session.setFloppyWriter([weak](const d20::FloppyState& media){if(auto manager=weak.lock())manager->persist(media);});
    session.submit(d20::HostSession::Action::Defaults);
    if (watchesProject()) startTimer(100);
}
D20Processor::~D20Processor(){stopTimer();if(tools)tools->stop();sysexInput.reset();session.setSysexOutput({});session.setFloppyWriter({});if(floppies)floppies->stop();}
bool D20Processor::setSysexMidiInput(const juce::String& identifier){
    auto input=identifier.isEmpty()?nullptr:juce::MidiInput::openDevice(identifier,this);
    if(identifier.isNotEmpty()&&!input)return false;
    sysexInput = std::move(input);
    selectSysexSource(identifier);
    if (sysexInput) sysexInput->start();
    return true;
}

void D20Processor::selectSysexSource(const juce::String& identifier) {
    sysexInputId = identifier;
    session.sysexSourceChanged(wrapperType == wrapperType_AudioUnit && identifier.isNotEmpty());
}
bool D20Processor::setSysexMidiOutput(const juce::String& identifier){
    auto output=identifier.isEmpty()?nullptr:juce::MidiOutput::openDevice(identifier);
    if(identifier.isNotEmpty()&&!output)return false;
    try {
        if(output){auto shared=std::shared_ptr<juce::MidiOutput>(std::move(output));session.setSysexOutput([shared](const d20::MidiMessage& message){shared->sendMessageNow(juce::MidiMessage(message.data.data(),int(message.size)));});}
        else session.setSysexOutput({});
    } catch (const std::exception&) { return false; }
    sysexOutputId=identifier;return true;
}
void D20Processor::resetIncomingSysex(){
    // Message thread, sender stopped. Never destroy a native input in its callback.
    if(sysexInput)sysexInput->resetPendingSysex();
    session.resetSysexInput();
}
void D20Processor::handleSysexInputError(juce::MidiInput*,const juce::String& reason){session.sysexAssemblyError(reason.toStdString());}
void D20Processor::handleIncomingMidiMessage(juce::MidiInput*,const juce::MidiMessage& message){
    if(!message.isSysEx())return;
    if (!session.receiveSysex(message.getRawData(), unsigned(message.getRawDataSize()))) {
        rejectionCounts.direct.fetch_add(1, std::memory_order_relaxed);
        rejectedMidi.fetch_add(1, std::memory_order_relaxed);
    }
}
void D20Processor::handlePartialSysexMessage(juce::MidiInput*,const juce::uint8*,int size,double){if(size>0)session.partialSysex(unsigned(size));}
bool D20Processor::isBusesLayoutSupported(const BusesLayout& layout) const {
    return layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() && layout.getMainInputChannelSet().isDisabled();
}
bool D20Processor::requestStabilityBuffer(bool enabled) {
    if (!d20::startup::setStabilityBuffer(enabled)) return false;
    extraRequested.store(enabled);
    return true;
}
void D20Processor::prepareToPlay(double hz, int maxBlock) {
    prepared = false; incomingNotes.reset(); streamId = session.startStream();
    try {
        sampleClock.reset(hz);
        if(hz>192000 || maxBlock<0 || maxBlock>8192) throw std::runtime_error("Dry audio preview supports up to 192 kHz and 8192 frames");
        outputRate=unsigned(hz);
        outputSample=0;
#if JUCE_WINDOWS
        constexpr bool windowsAudio = true;
#else
        constexpr bool windowsAudio = false;
#endif
        const bool extra=extraRequested.load() && maxBlock>0;
        const auto latency=d20::audioPipelineLatency(outputRate, unsigned(maxBlock), windowsAudio, extra);
        extraActive.store(extra);
        outputLatency.store(latency,std::memory_order_relaxed);
        midiOutputReserve.ensureSize(d20::HostMidiBuffer::storageBytes);
        setLatencySamples(int(latency));prepared = true;
    }
    catch (const std::exception& error) { session.reportError(error.what()); }
}
void D20Processor::releaseResources() { prepared = false; incomingNotes.reset(); session.startStream(false); }
bool D20Processor::importSysexFile(const juce::File& file) {
    if (!tools->importSysexFile(file)) return false;
    watchingImport = true;
    startTimer(75);
    return true;
}

void D20Processor::timerCallback() {
    // Only poll an atomic counter while idle. Coalesce worker changes on the
    // message thread, including direct MIDI when the editor is closed.
    const auto revision = session.soundRevision();
    if (!watchingImport && revision == notifiedSounds) return;
    const auto file = tools->sysexFileView();
    if (file.busy) return;
    const auto view = session.view();
    if (view.queuedSysexFiles || view.sysexInput.inFlight) return;
    watchingImport = false;
    if (!watchesProject()) stopTimer();
    if (notifiedImports == file.acceptedCount && notifiedSounds == revision) return;
    notifiedSounds = revision;
    notifiedImports = file.acceptedCount;
    updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
}

unsigned D20Processor::collectMidi(const juce::MidiBuffer& midi, int samples) {
    unsigned invalid = 0, capacity = 0;
    block.sysexRoute = session.sysexRoute();
    const bool directOnly = d20::HostSession::directOnly(block.sysexRoute);
    for (const auto metadata : midi) {
        const auto size = metadata.numBytes;
        // Logic may echo fragments or whole packets from the same IAC bus.
        // Ignore these before validation and before consuming any event slots.
        if (directOnly && size > 0 && (metadata.data[0] == 0xf0 || metadata.data[0] == 0xf7))
            continue;
        if (block.count == block.events.size()
            || (size > 3 && block.byteCount + unsigned(size) > block.bytes.size())) {
            if (metadata.samplePosition >= 0 && metadata.samplePosition < samples
                && block.releases.remember(metadata.data, size))
                incomingNotes.observe(metadata.data, size);
            ++capacity;
            continue;
        }
        if (!d20::validHostMidi(metadata.data, size)
            || metadata.samplePosition < 0 || metadata.samplePosition >= samples) {
            ++invalid;
            continue;
        }
        incomingNotes.observe(metadata.data, size);
        auto& event = block.events[block.count++];
        event.tick = sampleClock.at(static_cast<std::uint32_t>(metadata.samplePosition));
        event.size = static_cast<std::uint16_t>(size);
        if (size > 3) {
            event.offset = std::uint16_t(block.byteCount);
            std::memcpy(block.bytes.data() + block.byteCount, metadata.data, std::size_t(size));
            block.byteCount += unsigned(size);
        } else {
            std::copy_n(metadata.data, size, event.data.begin());
        }
    }
    if (invalid) rejectionCounts.invalid.fetch_add(invalid, std::memory_order_relaxed);
    if (capacity) rejectionCounts.capacity.fetch_add(capacity, std::memory_order_relaxed);
    return invalid + capacity;
}

void D20Processor::submitBlock(unsigned rejected) {
    const bool accepted = (block.generation & 1) && session.enqueueAudio(block);
    if (!accepted && block.count) {
        rejectionCounts.unavailable.fetch_add(block.count, std::memory_order_relaxed);
        rejected += block.count;
    }
    // Waiting is permitted only for the host's explicit offline mode.
    if (accepted && !block.realtime && !session.awaitOfflineAudio(block.ticket, block.generation))
        session.reportError("Offline render stopped before audio was ready");
    if (rejected) rejectedMidi.fetch_add(rejected, std::memory_order_relaxed);
}

void D20Processor::deliverMidi(juce::MidiBuffer& midi, unsigned samples) {
    const auto latency = pipelineLatencySamples();
    midi.clear();
    auto& message = outgoing;
    auto byteBudget = d20::HostMidiBuffer::wireByteBudget;
    unsigned rejectedOutput = 0;
    const auto read = [&] {
        return session.readMidi(message,block.generation,streamId,outputSample+samples,
                                latency,byteBudget,&outputRecovery);
    };
    bool available = read();
    if (available || outputRecovery.pending()) {
        d20::HostMidiBuffer output(midi,midiOutputReserve,block.realtime);
        int offset = 0;
        bool full = false;
        do {
            if (!full) outputRecovery.drain([&](std::uint8_t status, std::uint8_t key) {
                const std::uint8_t bytes[]{status,key,0};
                return output.append(bytes,3,offset);
            });
            if (!available) break;
            offset = message.sampleStart>outputSample ? int(message.sampleStart-outputSample) : 0;
            if (!output.append(message.data.data(),message.size,offset)) {
                full = true;
                ++rejectedOutput;
                outputRecovery.remember(message.data.data(),int(message.size));
            }
            available=read();
        } while (available || outputRecovery.pending());
    }
    if (rejectedOutput) {
        rejectionCounts.output.fetch_add(rejectedOutput, std::memory_order_relaxed);
        rejectedMidi.fetch_add(rejectedOutput, std::memory_order_relaxed);
    }
}

void D20Processor::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) {
    audio.clear();
    if (prepared && audio.getNumSamples() > 0) {
        block.count=0;block.byteCount=0;
        if (block.releases.pending()) block.releases = {};
        block.generation = session.audioGeneration(); block.stream = streamId;
        if (noteGeneration != block.generation) { incomingNotes.reset(); noteGeneration = block.generation; }
        block.ticket=++audioTicket;
        block.realtime=!isNonRealtime();
        block.sampleRate=outputRate;block.samples=unsigned(audio.getNumSamples());block.sampleStart=outputSample;
        block.start = sampleClock.position(); block.end = sampleClock.at(static_cast<std::uint32_t>(audio.getNumSamples()));
        const auto rejected = collectMidi(midi, audio.getNumSamples());
        sampleClock.advance(static_cast<std::uint32_t>(audio.getNumSamples()));
        submitBlock(rejected);
        const auto latency=pipelineLatencySamples();
        session.readAudio(audio.getWritePointer(0),audio.getWritePointer(1),unsigned(audio.getNumSamples()),outputSample,
                          block.generation,streamId,latency);
        deliverMidi(midi, block.samples);
        outputSample+=unsigned(audio.getNumSamples());
    }
    else midi.clear();
}
juce::AudioProcessorEditor* D20Processor::createEditor() {
    if (wrapperType == wrapperType_Standalone) standaloneStartup = false;
    return new D20Editor(*this);
}
bool D20Processor::unresolvedLocked() {
    if (recovery.id && session.restoreApplied(recovery.request)) recovery={};
    return recovery.id!=0;
}
std::uint64_t D20Processor::unresolvedState() {
    const std::lock_guard lock(stateCacheMutex);
    unresolvedLocked();
    return recovery.id;
}
bool D20Processor::discardState(std::uint64_t confirmedRequest) {
    const std::lock_guard lock(stateCacheMutex);
    if (!confirmedRequest || !unresolvedLocked() || recovery.id!=confirmedRequest || session.view().busy)
        return false;
    if (!session.view().loaded && recovery.request && !recovery.request->manualFile) {
        // A missing-ROM host restore can leave only an inactive candidate.
        // Do not write that candidate back after explicit discard.
        if (!session.submit(d20::HostSession::Action::Restore,{},std::make_shared<d20::SessionState>()))
            return false;
    }
    recovery={};
    session.clearRestoreError();
    return true;
}
bool D20Processor::loadFolders(const juce::File& firmware, const juce::File& presets) {
    const std::lock_guard lock(stateCacheMutex);
    const bool retry=unresolvedLocked() && recovery.request;
    auto state=std::make_shared<d20::SessionState>(*(retry ? recovery.request : session.savedState()));
    state->firmwareFolder=firmware.getFullPathName().toStdString();
    state->presetFolder=presets.getFullPathName().toStdString();
    if (!session.submit(d20::HostSession::Action::Relink, {}, state)) return false;
    if (retry) {
        recovery.request=state;
        recovery.id=++nextRequest;
    }
    return true;
}
void D20Processor::getStateInformation(juce::MemoryBlock& data) {
    const std::lock_guard lock(stateCacheMutex);
    if (unresolvedLocked() && !(recovery.request && recovery.request->manualFile)) {
        data=recovery.original; // Empty if the host exceeded the retention limit.
        return;
    }
    writeStateLocked(data);
}
bool D20Processor::saveResume(juce::PropertySet& settings) {
    const std::lock_guard lock(stateCacheMutex);
    if (wrapperType!=wrapperType_Standalone || unresolvedLocked()) return false;
    const auto file=tools->sysexFileView();
    if (file.busy) return false;
    const bool replacing=settings.getValue("filterState").isNotEmpty();
    const auto ticket=session.resumeTicket(replacing);
    if (!ticket) return false;
    juce::String encoded;
    try {
        juce::MemoryBlock data;
        writeStateLocked(data);
        if (!data.getSize() || data.getSize()>d20::stateLimit) return false;
        const auto decoded=d20::decodeState(data.getData(),int(data.getSize()));
        if (replacing && !decoded.battery) return false;
        encoded=data.toBase64Encoding();
        juce::MemoryBlock check;
        if (encoded.isEmpty() || !check.fromBase64Encoding(encoded) || check!=data) return false;
    } catch (const std::exception&) {
        return false;
    }
    const auto after=tools->sysexFileView();
    if (after.busy || after.completed!=file.completed || session.resumeTicket(replacing)!=ticket)
        return false;
    settings.setValue("filterState",encoded);
    return true;
}
void D20Processor::writeStateLocked(juce::MemoryBlock& data) {
    const auto state = session.savedState();
    if (wrapperType == wrapperType_Standalone) {
        auto snapshot = *state;
        snapshot.savedAtMs = juce::Time::currentTimeMillis();
        data = d20::encodeState(snapshot);
    } else {
        // Published snapshots are immutable. A new snapshot, including a pending
        // restore, must always supersede the previous project's bytes.
        if (encodedSnapshot.lock() != state) {
            encodedState = d20::encodeState(*state);
            encodedSnapshot = state;
        }
        data = encodedState;
    }
}
void D20Processor::setStateInformation(const void* bytes, int size) {
    restoreState(bytes, size, {});
}
void D20Processor::restoreState(const void* bytes, int size, const juce::String& fileName) {
    // Old previews stored only this marker; there is no RAM to recover.
    constexpr char legacy[] = "D20-SHELL-1";
    if (bytes && size == sizeof(legacy) && std::memcmp(bytes, legacy, sizeof(legacy)) == 0) return;
    const std::lock_guard lock(stateCacheMutex);
    const bool manual=fileName.isNotEmpty();
    const bool resume=wrapperType==wrapperType_Standalone && !manual && std::exchange(standaloneStartup,false);
    if (resume && !d20::startup::resumeOnLaunch()) return;
    if (manual && unresolvedLocked()) {
        session.reportError("Relink ROMs or discard the unresolved state in Config before importing.");
        return;
    }
    const bool preserve=!manual && (watchesProject() || resume);
    if (preserve) {
        recovery={};
        recovery.id=++nextRequest;
        if (bytes && size>0 && size<=d20::stateLimit)
            recovery.original.replaceAll(bytes,size_t(size));
    }
    try {
        auto state=d20::decodeState(bytes,size);
        if (resume && !state.battery && !state.floppy && state.firmwareFolder.empty() && state.presetFolder.empty()) {
            recovery={};
            return;
        }
        state.loadedFileName=fileName.replaceCharacters("\r\n\t","   ").toStdString();
        state.manualFile=manual;
        if (resume && state.savedAtMs==0)
            state.savedAtMs=standaloneSettingsFile().getLastModificationTime().toMilliseconds();
        auto restored=std::make_shared<const d20::SessionState>(std::move(state));
        // Keep a decoded manual candidate for explicit folder repair. Its source
        // file remains the backup and Save As continues to use the live instrument.
        if (manual) recovery.id=++nextRequest;
        if (preserve || manual) recovery.request=restored;
        // Manual imports have a file on disk. Boot a candidate before swapping it in.
        using Action=d20::HostSession::Action;
        if (!session.submit(manual ? Action::Relink : Action::Restore,{},restored))
            throw std::runtime_error("Could not queue restored session");
    } catch (const std::exception& error) {
        if (preserve) session.rejectProjectState(error.what());
        else session.reportError(error.what());
    }
}
bool d20::readStateFile(const juce::File& file,juce::MemoryBlock& data) {
    juce::FileInputStream in(file);
    const auto size=in.getTotalLength();
    if (!in.openedOk() || size<=0 || size>stateLimit) return false;
    data.reset();
    return in.readIntoMemoryBlock(data,stateLimit+1)==size_t(size) && in.getStatus().wasOk();
}
bool d20::saveResume(juce::AudioProcessor& processor,juce::PropertySet& settings) {
    return static_cast<D20Processor&>(processor).saveResume(settings);
}
bool d20::canReset(juce::AudioProcessor& processor) {
    auto& p=static_cast<D20Processor&>(processor);
    if (!p.unresolvedState()) return true;
    p.session.reportError("Resolve or discard the previous state in Config before resetting.");
    return false;
}
void d20::restoreResume(juce::AudioProcessor& processor,const juce::String& encoded) {
    if (encoded.isEmpty()) return;
    // JUCE allocates from the length prefix. Bound both the text and decoded size first.
    if (encoded.length()<=8+(8*stateLimit+5)/6) {
        const auto prefix=encoded.upToFirstOccurrenceOf(".",false,false);
        const int size=prefix.length()<=6 ? prefix.getIntValue() : 0;
        juce::MemoryBlock data;
        if (size>0 && size<=stateLimit && prefix==juce::String(size)
            && encoded.length()==prefix.length()+1+(8*size+5)/6
            && data.fromBase64Encoding(encoded) && data.toBase64Encoding()==encoded) {
            processor.setStateInformation(data.getData(),size);
            return;
        }
    }
    processor.setStateInformation(nullptr,0);
}
void d20::loadStandaloneStateFile(juce::AudioProcessor& processor, const juce::MemoryBlock& bytes,
                                  const juce::File& file) {
    // The private standalone wrapper only creates a D20Processor.
    static_cast<D20Processor&>(processor).restoreState(bytes.getData(), int(bytes.getSize()), file.getFileName());
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new D20Processor; }
