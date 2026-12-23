#include "sysex_imports.h"
#include "battery_snapshots.h"
#include "physical_write.h"
#include "host_session.h"
#include "panel_leds.h"
#include <stdexcept>
#include <chrono>
#include <map>
#include <tuple>
#include <unordered_map>
#if defined(__APPLE__)
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <mach-o/loader.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <avrt.h>
#endif

namespace d20 {
WorkerWake::WorkerWake() {
#if defined(_WIN32)
    event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!event) throw std::runtime_error("Could not create audio worker event");
#elif defined(__APPLE__)
    event = dispatch_semaphore_create(0);
    if (!event) throw std::runtime_error("Could not create audio worker semaphore");
#endif
}
WorkerWake::~WorkerWake() {
#if defined(_WIN32)
    CloseHandle(event);
#elif defined(__APPLE__)
    dispatch_release(static_cast<dispatch_semaphore_t>(event));
#endif
}
void WorkerWake::signal() noexcept {
    if (pending.exchange(true, std::memory_order_acq_rel)) return;
#if defined(_WIN32)
    SetEvent(event);
#elif defined(__APPLE__)
    dispatch_semaphore_signal(static_cast<dispatch_semaphore_t>(event));
#else
    event.notify_one();
#endif
}
bool WorkerWake::wait(std::optional<std::chrono::milliseconds> timeout) {
#if defined(_WIN32)
    if (WaitForSingleObject(event, timeout ? static_cast<DWORD>(timeout->count()) : INFINITE) != WAIT_OBJECT_0)
        return false;
#elif defined(__APPLE__)
    const auto deadline = timeout
        ? dispatch_time(DISPATCH_TIME_NOW, std::chrono::duration_cast<std::chrono::nanoseconds>(*timeout).count())
        : DISPATCH_TIME_FOREVER;
    if (dispatch_semaphore_wait(static_cast<dispatch_semaphore_t>(event), deadline) != 0)
        return false;
#else
    // The generic developer build retries if a CV notification races the wait.
    std::unique_lock<std::mutex> lock(mutex);
    event.wait_for(lock, timeout.value_or(std::chrono::milliseconds(4)),
                   [&] { return pending.load(std::memory_order_acquire); });
#endif
    return pending.exchange(false, std::memory_order_acq_rel);
}

namespace {
// Per-thread CPU excludes descheduling. Windows accounting is quantised.
std::uint64_t workerCpuMicros() noexcept {
#if defined(_WIN32)
    FILETIME created,exited,kernel,user;
    if (!GetThreadTimes(GetCurrentThread(),&created,&exited,&kernel,&user)) return 0;
    const auto ticks=[](FILETIME t) {return (std::uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;};
    return (ticks(kernel)+ticks(user))/10;
#elif defined(CLOCK_THREAD_CPUTIME_ID) || defined(__APPLE__)
    timespec ts{};
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID,&ts)!=0) return 0;
    return std::uint64_t(ts.tv_sec)*1000000+std::uint64_t(ts.tv_nsec)/1000;
#else
    return 0;
#endif
}
std::uint64_t monotonicMicros() noexcept {
    return std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
#if defined(_WIN32)
class WindowsRenderScheduling {
public:
    ~WindowsRenderScheduling() { leave(); }

    HostSession::AudioScheduling enter(std::uint64_t streamId) noexcept {
        if (!task && failedStream!=streamId) {
            DWORD taskIndex=0;
            // Use the Audio profile so the worker cooperates with a DAW or
            // device callback already running at Pro Audio priority.
            task=AvSetMmThreadCharacteristicsW(L"Audio",&taskIndex);
            if (!task) failedStream=streamId;
        }
        return task ? HostSession::AudioScheduling::WindowsAudio
                    : HostSession::AudioScheduling::Unavailable;
    }

    void leave() noexcept {
        if (task && AvRevertMmThreadCharacteristics(task)) task=nullptr;
    }

    bool active() const noexcept { return task!=nullptr; }

private:
    HANDLE task=nullptr;
    std::uint64_t failedStream=0;
};

bool canDeferForAudio(HostSession::Action action) noexcept {
    using Action=HostSession::Action;
    return action==Action::ToolsSnapshot || action==Action::MasterVolume || action==Action::ValueSlider;
}
#endif
bool romLoad(HostSession::Action action) {
    return action == HostSession::Action::Defaults || action == HostSession::Action::Relink
        || action == HostSession::Action::Restore;
}
bool hasPreviousState(const SessionState& state) {
    return state.battery || !state.firmwareFolder.empty() || !state.presetFolder.empty();
}
bool panelInput(HostSession::Action action) {
    return action==HostSession::Action::KeyboardKey || action==HostSession::Action::PanelTap || action==HostSession::Action::ValueSlider
        || action==HostSession::Action::PanelHoldDown || action==HostSession::Action::PanelHoldUp
        || action==HostSession::Action::MasterVolume || action==HostSession::Action::MidiImport || action==HostSession::Action::FloppyInsert || action==HostSession::Action::FloppyEject || action==HostSession::Action::ToolsSnapshot;
}
std::uint64_t framesForTicks(std::uint64_t ticks,unsigned sampleRate) noexcept {
    // Round down to the containing sample. Split the quotient and remainder
    // to avoid multiplying a long-running transport's full tick count.
    return (ticks/Machine::ticksPerSecond)*sampleRate
        +(ticks%Machine::ticksPerSecond)*sampleRate/Machine::ticksPerSecond;
}
}
HostSession::HostSession(Loader inputLoader, RendererFactory factory,unsigned timeoutMs,DefaultsReader readDefaults,DefaultsWriter writeDefaults,SharedLoader sharedLoader,
                         std::function<void(SessionState&)> startupReader, std::function<bool(bool)> schedule)
    : loader(std::move(inputLoader)), startupLoader(std::move(sharedLoader)), readStartup(std::move(startupReader)), rendererFactory(std::move(factory)), romTimeoutMs(timeoutMs), defaultsReader(std::move(readDefaults)), defaultsWriter(std::move(writeDefaults)), saved(std::make_shared<const SessionState>()), schedulingHook(std::move(schedule)), worker([this] { work(); }) {}
HostSession::~HostSession() {
    { std::lock_guard<std::mutex> lock(mutex); romLoadEpoch->fetch_add(1,std::memory_order_relaxed);quitting = true; commands.clear(); }
    wake.signal(); worker.join();
}
bool HostSession::submit(Action action, std::shared_ptr<const Firmware> firmware,
                         std::shared_ptr<const SessionState> restore) {
    std::lock_guard<std::mutex> lock(mutex);
    if (panelInput(action) || quitting || (action != Action::Restore && commands.size() >= 8)
        || (action == Action::Load && !firmware) || ((action == Action::Restore || action==Action::Relink) && !restore)) return false;
    if (restore && restore->manualDefault && (pendingRestore || published.busy || !commands.empty()
        || pendingImportCount || sysexInput.active() || sysexFileInFlight)) return false;
    if (romLoad(action)) {
        romLoadEpoch->fetch_add(1,std::memory_order_relaxed);
        published.romLoadError.clear();
    }
    if (action == Action::Restore) {
        // A host state replaces pending controls. Preserve it immediately if the
        // host asks for state again before the worker has loaded the ROM files.
        pendingImportCount-=unsigned(std::count_if(commands.begin(),commands.end(),[](const auto& c){return c.action==Action::MidiImport;}));
        pendingKeyboardCount-=unsigned(std::count_if(commands.begin(),commands.end(),[](const auto& c){return c.action==Action::KeyboardKey;}));
        commands.clear(); pendingRestore = restore;
    }
    generation.store((generation.load(std::memory_order_relaxed) + 2) & ~std::uint64_t(1), std::memory_order_release);
    transportFault.store(TransportFault::None,std::memory_order_release);
    commands.push_back({action, std::move(firmware), std::move(restore)});
    commands.back().romEpoch=romLoadEpoch->load(std::memory_order_relaxed);
    wake.signal(); return true;
}
namespace {
// A blocked filesystem read cannot be portably interrupted. Abandoned readers
// own all their inputs/results, and a process-wide cap bounds their resources.
std::atomic<unsigned> romReaders{0};
void retainReaderCode(){
#if defined(__APPLE__)
    // OS reads cannot always be cancelled. A timed-out reader may outlive its
    // AU instance: prevent the host unmapping its executing module meanwhile.
    // Executables (standalone/tests) already live for the whole process.
    static const bool retained=[] {
        Dl_info info{};
        if(!dladdr(&romReaders,&info)||!info.dli_fbase)throw std::runtime_error("Could not establish ROM reader module lifetime");
        if(static_cast<const mach_header*>(info.dli_fbase)->filetype==MH_EXECUTE)return true;
        auto* module=dlopen(info.dli_fname,RTLD_LAZY|RTLD_LOCAL|RTLD_NOLOAD|RTLD_NODELETE);
        if(!module)throw std::runtime_error("Could not retain ROM reader module safely");
        return true;
    }();
    (void)retained;
#elif defined(_WIN32)
    static const bool retained=[] {
        HMODULE module=nullptr;
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&romReaders),&module))throw std::runtime_error("Could not retain ROM reader module safely");
        return true;
    }();
    (void)retained;
#endif
}
struct RomResult {
    std::atomic<unsigned> waiters{0};
    std::mutex mutex;
    std::condition_variable wake;
    bool done=false;
    std::shared_ptr<const Firmware> firmware;
    std::exception_ptr error;
    SessionState resolved;
    std::string warning;
};
// A relink can update the default paths while an earlier startup is reading.
std::atomic<std::uint64_t> romDefaultsRevision{0};
using RomRequestKey = std::tuple<bool, std::uint64_t, std::string, std::string>;
using PendingRomRequests = std::map<RomRequestKey, std::shared_ptr<RomResult>>;
std::mutex romRequestsMutex;
std::unordered_map<HostSession::SharedLoader, PendingRomRequests> romRequests;

}
void retainBackgroundReaderModule(){retainReaderCode();}
bool HostSession::restoreApplied(const std::shared_ptr<const SessionState>& request) const {
    std::lock_guard<std::mutex> lock(mutex);
    return request && appliedRestore.lock()==request;
}
void HostSession::clearRestoreError() {
    std::lock_guard<std::mutex> lock(mutex);
    published.romLoadError.clear();
}
void HostSession::rejectProjectState(const std::string& error) {
    std::lock_guard<std::mutex> lock(mutex);
    // A malformed project must not silently finish a provisional startup.
    // Keep an already running instrument or a queued valid restore intact.
    if (!published.loaded && !pendingRestore && published.completed==0)
        romLoadEpoch->fetch_add(1,std::memory_order_relaxed);
    published.romLoadError="Project state rejected: "+error;
}
void HostSession::cancelRomLoad(){romLoadEpoch->fetch_add(1,std::memory_order_relaxed);}
std::shared_ptr<const Firmware> HostSession::loadBounded(const SessionState& state,std::uint64_t epoch,SessionState* resolved,bool defaults,unsigned saveDefaults,std::string* warning){
    if(!loader)throw std::runtime_error("No ROM loader configured");
    retainReaderCode();
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(romTimeoutMs);
    const auto checkCancelled=[&] {
        { std::lock_guard<std::mutex> lock(mutex); if (quitting) throw std::runtime_error("ROM loading cancelled"); }
        if (romLoadEpoch->load(std::memory_order_relaxed)!=epoch)
            throw std::runtime_error("ROM loading cancelled");
    };
    checkCancelled();
    const auto shared = saveDefaults==1 || state.manualDefault ? nullptr : startupLoader;
    const RomRequestKey key{defaults,defaults?romDefaultsRevision.load(std::memory_order_acquire):0,
                            state.firmwareFolder,state.presetFolder};
    std::shared_ptr<RomResult> result;
    bool owner=true;
    if (shared) {
        std::lock_guard<std::mutex> lock(romRequestsMutex);
        auto& requests=romRequests[shared];
        const auto existing=requests.find(key);
        if (existing!=requests.end()) {
            result=existing->second;
            owner=false;
        } else {
            result=std::make_shared<RomResult>();
            requests.emplace(key,result);
        }
        ++result->waiters;
    } else {
        result=std::make_shared<RomResult>();
        ++result->waiters;
    }
    struct Waiter {
        RomResult& result;
        ~Waiter() { --result.waiters; }
    } waiter{*result};
    if (owner) {
        const auto finish=[result,shared,key] {
            if (shared) {
                std::lock_guard<std::mutex> lock(romRequestsMutex);
                auto group=romRequests.find(shared);
                group->second.erase(key);
                if (group->second.empty()) romRequests.erase(group);
            }
            { std::lock_guard<std::mutex> lock(result->mutex); result->done=true; }
            result->wake.notify_all();
        };
        bool hasSlot=false;
        try {
            for (;;) {
                if (result->waiters.load(std::memory_order_acquire)==1) checkCancelled();
                auto count=romReaders.load(std::memory_order_relaxed);
                if (count<4 && romReaders.compare_exchange_weak(count,count+1,std::memory_order_acq_rel)) {
                    hasSlot=true;
                    break;
                }
                if (std::chrono::steady_clock::now()>=deadline)
                    throw std::runtime_error("ROM reads are still blocked. Make ROM folders available locally, then retry.");
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            std::thread([result,finish,read=shared?Loader(shared):loader,state,readDefaults=defaultsReader,
                         writeDefaults=defaultsWriter,epochState=romLoadEpoch,epoch,defaults,saveDefaults,shared] {
                struct Release { ~Release() { romReaders.fetch_sub(1,std::memory_order_release); } } release;
                try {
                    auto selected=defaults&&readDefaults?readDefaults():state;
                    const bool empty=defaults&&selected.firmwareFolder.empty()&&selected.presetFolder.empty();
                    // Construct directly on the heap to keep fixed ROM arrays off the reader stack.
                    auto owned=empty?std::make_shared<const Firmware>()
                                    :std::shared_ptr<const Firmware>(new Firmware(read(selected)));
                    std::string note;
                    const bool active=result->waiters.load(std::memory_order_acquire)!=0;
                    if (saveDefaults && writeDefaults && active
                        && (shared || epochState->load(std::memory_order_relaxed)==epoch)) {
                        try {
                            writeDefaults(selected,saveDefaults==1);
                            romDefaultsRevision.fetch_add(1,std::memory_order_release);
                        }
                        catch (const std::exception& error) {
                            note=std::string("ROMs loaded, but shared locations could not be saved: ")+error.what();
                        } catch (...) { note="ROMs loaded, but shared locations could not be saved"; }
                    }
                    std::lock_guard<std::mutex> lock(result->mutex);
                    result->firmware=std::move(owned);
                    result->resolved=std::move(selected);
                    result->warning=std::move(note);
                } catch (...) {
                    std::lock_guard<std::mutex> lock(result->mutex);
                    result->error=std::current_exception();
                }
                finish();
            }).detach();
        } catch (...) {
            if (hasSlot) romReaders.fetch_sub(1,std::memory_order_release);
            { std::lock_guard<std::mutex> lock(result->mutex); result->error=std::current_exception(); }
            finish();
        }
    }
    for(;;){
        checkCancelled();
        std::unique_lock<std::mutex> lock(result->mutex);
        if(result->done){if(result->error)std::rethrow_exception(result->error);if(resolved)*resolved=result->resolved;if(warning)*warning=result->warning;return result->firmware;}
        if(std::chrono::steady_clock::now()>=deadline)throw std::runtime_error("ROM loading timed out. Check folder permissions and download cloud ROM files locally, then retry.");
        result->wake.wait_for(lock,std::chrono::milliseconds(10));
    }
}
bool HostSession::tapPanel(unsigned row,unsigned column,const PanelBinding* release) {
    return wiredPanelPosition(row,column) && (!release || wiredPanelPosition(release->row,release->column))
        && input(Action::PanelTap,row,column,release);
}
bool HostSession::holdPanel(unsigned row,unsigned column,bool down) {
    return wiredPanelPosition(row,column) && input(down?Action::PanelHoldDown:Action::PanelHoldUp,row,column);
}
bool HostSession::keyboardKey(unsigned note,bool down){return note>=36&&note<=96&&input(Action::KeyboardKey,note,down?1:0);}
bool HostSession::setValueSlider(unsigned value) {
    return value<=1023 && input(Action::ValueSlider,value,0);
}
bool HostSession::setMasterVolume(unsigned value) {
    return value<=1023 && input(Action::MasterVolume,value,0);
}
bool HostSession::input(Action action,unsigned first,unsigned second,const PanelBinding* release, std::future<std::string>* completion) {
    std::lock_guard<std::mutex> lock(mutex);
    const bool keyRelease=action==Action::KeyboardKey&&second==0;
    const bool panelRelease = action == Action::PanelHoldUp;
    if(quitting || !published.loaded || (!keyRelease && !panelRelease &&(published.busy || pendingRestore)) || !published.machine.fault.empty())return false;
    if((action==Action::ValueSlider || action==Action::MasterVolume) && !commands.empty() && commands.back().action==action) {
        commands.back().first=first;return true;
    }
    // A hidden editor can release a piano key and a panel latch together.
    if (commands.size() >= ((keyRelease || panelRelease) ? 66u : 64u)) return false;
    // Draining the command queue does not drain the scheduled scanner edges.
    // Bound both stages, preserving one slot for the on-screen key's release.
    if(action==Action::KeyboardKey&&pendingKeyboardCount>=(keyRelease?65u:64u))return false;
    Command command{action,{},{},first,second};
    if(release)command.panelRelease=*release;
    if (completion) {
        command.floppyCompletion = std::make_shared<std::promise<std::string>>();
        *completion = command.floppyCompletion->get_future();
    }
    commands.push_back(std::move(command));if(action==Action::KeyboardKey)++pendingKeyboardCount;wake.signal();return true;
}
bool HostSession::insertFloppy(const FloppyState& media, const FloppyState* expected,
                               std::future<std::string>* completion){
    if(!media.image||media.image->size()!=FloppyController::imageSize)return false;
    std::lock_guard<std::mutex> lock(mutex);if(quitting||!published.loaded||published.busy||published.machine.floppyBusy||pendingRestore||commands.size()>=64)return false;
    auto state=std::make_shared<SessionState>();state->floppy=media;Command c{Action::FloppyInsert,{},state};
    if (expected) c.expectedFloppy = *expected;
    if (completion) {
        c.floppyCompletion = std::make_shared<std::promise<std::string>>();
        *completion = c.floppyCompletion->get_future();
    }
    commands.push_back(std::move(c));wake.signal();return true;
}
bool HostSession::ejectFloppy(std::future<std::string>* completion){return input(Action::FloppyEject,0,0,nullptr,completion);}
void HostSession::setFloppyWriter(std::function<void(const FloppyState&)> writer){std::lock_guard<std::mutex> lock(mutex);floppyWriter=std::move(writer);}
bool HostSession::importSysex(std::shared_ptr<const std::vector<Byte>> bytes,bool filePacing,std::optional<std::uint64_t> expectedGeneration) {
    if(!filePacing)return bytes&&receiveSysex(bytes->data(),unsigned(bytes->size()));
    if(!bytes||!validSysexFile(*bytes))return false;
    std::lock_guard<std::mutex> lock(mutex);
    if(expectedGeneration && *expectedGeneration!=audioGeneration())return false;
    if(sysexInput.active()){sysexInput.reject("File import overlaps selected-port SysEx; use one source at a time");return false;}
    if(sysexInput.stopped())return false;
    if(quitting||!published.loaded||published.busy||pendingRestore||!published.machine.fault.empty()||commands.size()>=64||pendingImportCount>=8)return false;
    ++transferRevision;
    ++pendingImportCount;Command c{Action::MidiImport,{},{}};c.midi=std::move(bytes);c.second=filePacing?1:0;commands.push_back(std::move(c));wake.signal();return true;
}
bool HostSession::receiveSysex(const Byte* bytes,unsigned size){
    std::lock_guard<std::mutex> lock(mutex);
    if(quitting||!published.loaded||published.busy||pendingRestore||!published.machine.fault.empty()){
        sysexInput.reject("SysEx arrived while the D-20 was unavailable or restarting");return false;
    }
    if((pendingImportCount||sysexFileInFlight)&&!sysexResetPending){sysexInput.reject("Selected-port SysEx overlaps a file import; use one source at a time");return false;}
    ++transferRevision;
    const bool accepted=sysexInput.push(bytes,size);
    if (!sysexWake.exchange(true)) wake.signal();
    return accepted;
}
namespace {std::uint64_t midiInputMilliseconds(){return std::uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());}}
void HostSession::sysexAssemblyError(const std::string& reason){
    std::lock_guard<std::mutex> lock(mutex);sysexInput.assemblyError(reason);wake.signal();
}
void HostSession::partialSysex(unsigned size){
    std::lock_guard<std::mutex> lock(mutex);
    if(!published.loaded||published.busy||pendingRestore||!published.machine.fault.empty()){sysexInput.reject("Partial SysEx arrived while the D-20 was unavailable or restarting");return;}
    ++transferRevision;
    sysexInput.partial(size,midiInputMilliseconds());
    if (!sysexWake.exchange(true)) wake.signal();
}
void HostSession::resetSysexInput(){
    std::lock_guard<std::mutex> lock(mutex);++transferRevision;sysexInput.reset();sysexResetPending=true;
    const auto queued=unsigned(std::count_if(commands.begin(),commands.end(),[](const auto& c){return c.action==Action::MidiImport;}));
    commands.erase(std::remove_if(commands.begin(),commands.end(),[](const auto& c){return c.action==Action::MidiImport;}),commands.end());pendingImportCount-=queued;
    sysexWake=true;wake.signal();
}
void HostSession::setSafeSysexPacing(bool safe){std::lock_guard<std::mutex> lock(mutex);sysexInput.setSafePacing(safe);}
void HostSession::sysexSourceChanged(bool exclusive) {
    std::lock_guard<std::mutex> lock(mutex);
    if (exclusive != directOnly(sysexRoute()))
        inputRoute.fetch_add(1, std::memory_order_release);
    if (sysexInput.active()) sysexInput.fail("MIDI input port changed during a SysEx transfer");
}
void HostSession::setSysexOutput(DirectSysexOutput::Sink sink) { directSysex.setSink(std::move(sink)); }
void HostSession::clearSysexCapture() { sysexCapture.clear(); }
bool HostSession::readMidi(MidiMessage& result,std::uint64_t gen,std::uint64_t streamId,std::uint64_t end,unsigned latency,unsigned& byteBudget, MidiReleases* recovery) noexcept {
    if(midiReadGeneration!=gen||midiReadStream!=streamId){midiReader=MidiStream{};midiReadGeneration=gen;midiReadStream=streamId;}
    const auto epoch=MidiWireEvent::epoch(gen,streamId);
    while(byteBudget){
        if (!midiReadingValid) {
            if (!midiOutput->pop(midiReading)) return false;
            midiReadingValid=true;
        }
        if(!(gen&1)||!midiReading.belongsTo(epoch)){--byteBudget;midiReadingValid=false;continue;}
        if(midiReading.sampleStart+latency>=end)return false;
        --byteBudget;
        if (midiReading.afterLoss()) {
            midiReadingValid=false;
            midiReader=MidiStream{};
            if (recovery) recovery->panic=recovery->pedals=0xffff;
            continue;
        }
        bool complete=false;
        midiReader.byte(midiReading.byte(),[&](const MidiMessage& message){result.size=message.size;std::copy_n(message.data.begin(),message.size,result.data.begin());result.generation=gen;result.stream=streamId;result.sampleStart=midiReading.sampleStart+latency;complete=true;});
        midiReadingValid=false;if(complete)return true;
    }
    return false;
}
HostSession::View HostSession::view() const {
    std::lock_guard<std::mutex> lock(mutex);
    auto result = published;result.queuedSysexFiles=pendingImportCount; result.droppedBlocks = droppedAudio.load(std::memory_order_relaxed); result.busy = result.busy || std::any_of(commands.begin(),commands.end(),[](const auto& c){return !panelInput(c.action);});
    if (pendingRestore && hasPreviousState(*pendingRestore)) {
        result.restoringState = true;
        result.previousStateTime = pendingRestore->savedAtMs;
        result.previousStateFile = pendingRestore->loadedFileName;
    }
    result.sysexInput=sysexInput.view();result.sysexInput.inFlight=result.sysexInput.inFlight||sysexFileInFlight;
    result.directInterrupted = directSysex.isInterrupted();
    result.directSysexErrors=directSysex.errorCount();
    result.midiOutputErrors+=result.directSysexErrors;
    const auto last=workerProgress.load(std::memory_order_relaxed);
    result.timings.workerStalled=streamRunning && last && !audioQueue->empty()
        && monotonicMicros()>last+500000;
    result.traceOverflows=traceOverflows.load(std::memory_order_relaxed);
    result.underrunFrames=missingFrames.load(std::memory_order_relaxed);
    result.streamUnderrunFrames=result.underrunFrames-streamUnderrunBase;
    result.streamDroppedBlocks=result.droppedBlocks-streamDropBase;
    result.streamRecoveries=result.transportRecoveries-streamRecoveryBase;
    const auto capture = sysexCapture.status();
    result.capturedSysexBytes = capture & ~SysexCapture::overflow;
    result.captureIncomplete = (capture & SysexCapture::overflow) != 0;
    if (!result.busy && transportFault.load(std::memory_order_acquire) != TransportFault::None) {
        result.status = "Audio queue recovering; sound RAM retained";
        result.audioStatus = AudioStatus::Unavailable;
    }
    return result;
}
std::optional<std::uint64_t> HostSession::resumeTicket(bool replacing) const {
    std::lock_guard lock(mutex);
    if ((replacing && !published.loaded) || published.busy || pendingRestore ||
        published.romLoading || published.physicalFloppyWrite || !published.machine.fault.empty() ||
        !commands.empty() || pendingImportCount || sysexInput.active() || sysexInput.stopped() ||
        sysexResetPending || sysexFileInFlight || hostSysexPending)
        return {};
    return transferRevision;
}
std::shared_ptr<const SessionState> HostSession::soundSnapshot() const {
    std::lock_guard<std::mutex> lock(mutex);
    if (!published.loaded || published.busy || pendingRestore || !commands.empty() ||
        pendingImportCount || sysexInput.active() || sysexFileInFlight || published.physicalFloppyWrite)
        return {};
    return saved;
}
std::shared_ptr<const SessionState> HostSession::savedState() const {
    std::lock_guard<std::mutex> lock(mutex); return pendingRestore ? pendingRestore : saved;
}
std::future<std::shared_ptr<const ToolsMemory>> HostSession::toolsSnapshot(){
    auto promise=std::make_shared<std::promise<std::shared_ptr<const ToolsMemory>>>();auto future=promise->get_future();
    std::lock_guard<std::mutex> lock(mutex);
    if(quitting||!published.loaded||published.busy||pendingRestore||!published.machine.fault.empty()||commands.size()>=64){promise->set_exception(std::make_exception_ptr(std::runtime_error("Current instance is unavailable or busy")));return future;}
    Command c{Action::ToolsSnapshot,{},{}};c.snapshot=promise;commands.push_back(std::move(c));wake.signal();return future;
}
void HostSession::reportError(const std::string& message) {
    std::lock_guard<std::mutex> lock(mutex);
    published.status = message;
    published.lastAudioError = message;
    published.audioStatus = AudioStatus::Unavailable;
}
std::uint64_t HostSession::startStream(bool running) {
    std::lock_guard<std::mutex> lock(mutex);
    streamRunning=running;
    streamUnderrunBase=missingFrames.load(std::memory_order_relaxed);
    streamDropBase=droppedAudio.load(std::memory_order_relaxed);
    streamRecoveryBase=published.transportRecoveries;
    published.timings={};
    published.losses={};
    traceOverflows.store(0,std::memory_order_relaxed);
    workerProgress.store(0);
    published.streamBlocks=0;
    published.peakAudioQueue=published.peakWaitMicros=published.peakRenderMicros=0;
    published.peakRenderedQueue=published.peakMidiQueue=0;
    published.audioSampleRate=published.audioBlockFrames=0;
    published.audioScheduling=AudioScheduling::NotRequested;
    const auto id=stream.fetch_add(1,std::memory_order_acq_rel)+1;
    wake.signal();
    offlineReady.notify_all();
    return id;
}
bool HostSession::enqueueAudio(const AudioBlock& block) noexcept {
    if (!(block.generation & 1) || block.generation != audioGeneration() || block.stream != stream.load(std::memory_order_acquire)) {
        droppedAudio.fetch_add(1,std::memory_order_relaxed);return false;
    }
    const bool invalid = !block.validLayout();
    const auto now=monotonicMicros();
    if (audioQueue->empty()) workerProgress.store(now,std::memory_order_relaxed);
    if (invalid || !audioQueue->push(block, now)) {
        droppedAudio.fetch_add(1,std::memory_order_relaxed);
        transportFault.store(invalid ? TransportFault::InvalidBlock : TransportFault::InputFull, std::memory_order_release);
        generation.fetch_and(~std::uint64_t(1),std::memory_order_release);
        wake.signal();
        return false;
    }
    wake.signal();
    return true;
}
bool HostSession::awaitOfflineAudio(std::uint64_t ticket,std::uint64_t gen) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    std::unique_lock<std::mutex> lock(mutex);
    const auto awaitedStream=stream.load(std::memory_order_relaxed);
    offlineWaiting = true;
    // Offline callbacks can wake the render worker without a real-time lock constraint.
    if (processedTicket < ticket) wake.signal();
    while (processedTicket < ticket && gen == audioGeneration()
           && awaitedStream == stream.load(std::memory_order_relaxed) && !quitting) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) break;
        // The callback can invalidate the generation without taking this mutex.
        offlineReady.wait_until(lock, std::min(deadline, now + std::chrono::milliseconds(100)));
    }
    offlineWaiting = false;
    return processedTicket >= ticket && gen == audioGeneration()
        && awaitedStream == stream.load(std::memory_order_relaxed) && !quitting;
}
void HostSession::readAudio(float* left,float* right,unsigned frames,std::uint64_t sampleStart,
                            std::uint64_t gen,std::uint64_t streamId,unsigned latency) noexcept {
    if (!(gen & 1) || gen != audioGeneration()) {
        outputQueue->read(left, right, frames, sampleStart, 0, streamId, latency);
        return;
    }
    if (gen != readingGeneration || streamId != readingStream) {
        readingGeneration = gen;
        readingStream = streamId;
        readingOrigin = sampleStart;
    }
    const auto copied = outputQueue->read(left, right, frames, sampleStart, gen, streamId, latency);
    const auto firstDue = readingOrigin + latency;
    const auto grace = sampleStart < firstDue ? std::min<std::uint64_t>(frames, firstDue-sampleStart) : 0;
    if (copied + grace < frames) {
        const unsigned missing=frames-grace-copied;
        missingFrames.fetch_add(missing,std::memory_order_relaxed);
        if (!lossTrace->notify({gen,streamId,sampleStart+grace+copied-latency,monotonicMicros(),missing}))
            traceOverflows.fetch_add(1,std::memory_order_relaxed);
    }
}
bool HostSession::applyLifecycleCommand(const Command& command,std::unique_ptr<Machine>& machine,
                                        std::unique_ptr<SoundRenderer>& renderer,SessionState& active,
                                        bool& savedStateChanged,std::string& status) {
    const auto action=command.action;
    if (romLoad(action)) {
        std::lock_guard<std::mutex> lock(mutex);
        published.romLoading = true;
        if (action!=Action::Defaults) published.romLoadError.clear();
    }

    if(action==Action::Relink || action==Action::Defaults) {
        // Keep the current machine and state until the replacement boots.
        auto next=command.saved ? *command.saved : SessionState{};
        std::string warning;
        const auto firmware=loadBounded(next,command.romEpoch,&next,action==Action::Defaults,
                                        action==Action::Relink && !next.manualDefault && !next.manualFile,&warning);
        {
            std::lock_guard<std::mutex> lock(mutex);
            published.romDefaultsMessage=warning;
        }
        if(action==Action::Defaults && next.firmwareFolder.empty() && next.presetFolder.empty()) {
            status="Select firmware and preset ROM folders";
            return false;
        }
        // Share the ROM read, never another instance's startup selection.
        const bool fresh=action==Action::Defaults || (!next.battery && !machine && !next.manualFile);
        if (readStartup && fresh) readStartup(next);
        if (romLoadEpoch->load(std::memory_order_relaxed)!=command.romEpoch)
            throw std::runtime_error("ROM loading cancelled");
        auto newRenderer=rendererFactory ? rendererFactory(*firmware) : nullptr;
        auto replacement=std::make_unique<Machine>(firmware,next.battery.get());
        if (next.manualDefault) {
            next.floppy=active.floppy;
            next.savedAtMs=0;
            next.loadedFileName.clear();
        }
        if(next.floppy)replacement->insertFloppy(*next.floppy->image,next.floppy->writeProtected);
        replacement->runUntil(72'000'000);
        if (next.battery && !fresh && !next.manualDefault && replacement->snapshot().factoryInitializations)
            throw std::runtime_error("Firmware rejected the saved battery memory");
        if ((fresh || next.manualDefault) && next.startup==SessionState::Startup::user &&
            (!replacement->faultMessage().empty() || replacement->snapshot().factoryInitializations)) {
            if (next.manualDefault) throw std::runtime_error("User default failed firmware validation");
            next.battery.reset();
            next.edits.reset();
            next.masterVolume=1023;
            next.startup=SessionState::Startup::invalid;
            replacement=std::make_unique<Machine>(firmware);
            replacement->runUntil(72'000'000);
        }
        if(!replacement->faultMessage().empty())throw std::runtime_error(replacement->faultMessage());
        if(romLoadEpoch->load(std::memory_order_relaxed)!=command.romEpoch)
            throw std::runtime_error("ROM loading cancelled");
        machine=std::move(replacement);
        renderer=std::move(newRenderer);
        next.manualFile=false;
        active=std::move(next);
        savedStateChanged=true;
        return true;
    }

    if(action==Action::Restore) {
        // A DAW restore replaces the persisted state even when its ROMs are missing.
        renderer.reset();
        machine.reset();
        active=*command.saved;
        savedStateChanged=true;
        if(active.firmwareFolder.empty() && active.presetFolder.empty() && !active.battery) {
            status="Select firmware and preset ROM folders";
            return false;
        }
        if(!loader)throw std::runtime_error("No ROM loader configured");
        std::string warning;
        const auto firmware=loadBounded(active,command.romEpoch,nullptr,false,2,&warning);
        {
            std::lock_guard<std::mutex> lock(mutex);
            published.romDefaultsMessage=warning;
        }
        if(rendererFactory)renderer=rendererFactory(*firmware);
        machine=std::make_unique<Machine>(firmware,active.battery.get());
    } else if(action==Action::Load) {
        auto newRenderer=rendererFactory ? rendererFactory(*command.firmware) : nullptr;
        auto replacement=std::make_unique<Machine>(command.firmware);
        renderer=std::move(newRenderer);
        machine=std::move(replacement);
        active=command.saved ? *command.saved : SessionState{};
        savedStateChanged=true;
    } else if(!machine) {
        throw std::runtime_error("Load ROMs before using panel controls");
    } else if(action!=Action::MultiPerf) {
        active.startup=SessionState::Startup::initialized;
        machine->reset(action==Action::WarmReset);
    }
    return false;
}

namespace {
struct RenderTimeline {
    std::uint64_t audioOrigin=0, machineOrigin=0, lastEnd=0, sampleOrigin=0, inputSampleEnd=0;
    std::uint64_t generation=0, stream=0, renderedFrames=0;
    unsigned rate=32000;
    bool rendering=false;
    RenderedAudio packet;
    unsigned fillFrames=0, peakRendered=0, peakMidi=0;
    AudioTimings timings;
    unsigned renderWindowFrames=0, renderWindowPeak=0, previousRenderPeak=0;

    void anchor(const AudioBlock& block, std::uint64_t ticks) noexcept {
        timings={};
        audioOrigin=lastEnd=block.start;
        machineOrigin=ticks;
        sampleOrigin=block.sampleStart;
        generation=block.generation;
        stream=block.stream;
        rate=block.sampleRate;
        renderedFrames=fillFrames=peakRendered=peakMidi=0;
        renderWindowFrames=renderWindowPeak=previousRenderPeak=0;
    }

    void recordBlock(HostSession::View& view, const AudioBlock& block,
                     unsigned renderMicros, unsigned waitMicros, unsigned queueDepth) noexcept {
        timings.record(view.timings,renderMicros,waitMicros,block.queuedMicros,
                       block.samples,block.sampleRate,block.realtime);
        ++view.streamBlocks;
        view.peakWaitMicros=std::max(view.peakWaitMicros,waitMicros);
        view.peakAudioQueue=std::max({view.peakAudioQueue,queueDepth,1u});
        view.peakRenderedQueue=std::max(view.peakRenderedQueue,peakRendered);
        view.peakMidiQueue=std::max(view.peakMidiQueue,peakMidi);
        view.audioSampleRate=block.sampleRate;
        view.audioBlockFrames=block.samples;
        renderWindowFrames+=block.samples;
        renderWindowPeak=std::max(renderWindowPeak,renderMicros);
        if (renderWindowFrames>=block.sampleRate) {
            previousRenderPeak=renderWindowPeak;
            renderWindowFrames=renderWindowPeak=0;
        }
        view.peakRenderMicros=std::max(previousRenderPeak,renderWindowPeak);
    }
};
}
void HostSession::work() {
    std::unique_ptr<Machine> machine;
    RenderTimeline transport;
    SessionState active;
    BatterySnapshots snapshots;
    std::uint64_t publishedBatteryRevision=0, publishedSoundRevision=0;
    bool savedStateChanged=false;
    std::unique_ptr<SoundRenderer> renderer;
    auto audioStatus = AudioStatus::Unavailable;
    const auto rendererStatus=[&](bool running) {
        audioStatus = running ? AudioStatus::Running : AudioStatus::Ready;
        if (renderer && renderer->hasReverb())
            return running ? "LA32 + BOSS Reverb Running" : "LA32 + BOSS Reverb preview ready";
        return running ? "Dry LA32 Running" : "Dry LA32 preview ready";
    };
    AudioBlock audio;
    std::string floppyMessage;
    PhysicalWrite physicalWrite;
    std::string floppyError;
    const auto syncFloppy = [&] {
        if (!machine || !active.floppy || !machine->floppyDirty()) return;
        const auto snapshot = machine->snapshot();
        if (snapshot.floppyBusy) return;
        auto& media = *active.floppy;
        const bool physical = media.link && media.link->physicalDrive >= 0;
        if (physical && !physicalWrite.completed(snapshot.lcd.rowView(0), snapshot.ticks)) return;

        // Publish a recoverable project image even if asynchronous persistence fails.
        media.image = std::make_shared<const std::vector<Byte>>(machine->floppyBytes());
        machine->clearFloppyDirty();
        physicalWrite.cancel();
        savedStateChanged = true;
        floppyError.clear();
        std::function<void(const FloppyState&)> writer;
        {
            std::lock_guard<std::mutex> lock(mutex);
            writer = floppyWriter;
        }
        if (writer && media.externalLinked && !media.writeProtected) writer(media);
    };
    MidiStream midiParser;unsigned midiOutputErrors=0;
    MidiReleases releases;
    std::uint64_t recoveredReleases = 0;
    const auto retryReleases = [&] {
        if (!machine || !releases.pending()) return;
        releases.drain([&](Byte status, Byte key) {
            const Byte message[] = {status, key, 0};
            if (!machine->queueMidi(machine->ticks(), message, 3)) return false;
            ++recoveredReleases;
            return true;
        });
    };
    SysexImports imports;
    bool transferActive = false; // Worker-owned, sampled under the command lock.
    const auto feedImport = [&] {
        if (!machine || (!transferActive && !sysexWake.load(std::memory_order_acquire))) return;
        std::lock_guard<std::mutex> lock(mutex);
        sysexInput.checkPartial(midiInputMilliseconds());
        imports.feed(*machine, sysexInput, pendingImportCount, sysexFileInFlight);
    };
    std::deque<std::uint64_t> inputDeadlines;
    bool idleClock=false;
    // Rhythm pulses the transport lamp. Allow two beats at the slowest
    // tempo (40 BPM), plus room for the panel scan. ROM Play holds green.
    constexpr auto transportLampTimeout = Machine::ticksPerSecond * 7 / 2;
    std::uint64_t transportClockUntil = 0;
    Byte previousTransportLamp = 0;
    std::uint64_t panelSettleUntil=0;
    auto lastAudioWall=std::chrono::steady_clock::time_point{};
    auto audioWindow=std::chrono::milliseconds(100);
    const auto audioIsActive=[&] {return lastAudioWall!=std::chrono::steady_clock::time_point{}
        && transport.stream==stream.load(std::memory_order_relaxed)
        && std::chrono::steady_clock::now()-lastAudioWall<audioWindow;};
    const auto relayCompletions=[&] {if(machine&&renderer)machine->completeVoices(renderer->takeVoiceCompletions());};
    const auto pauseForIdle=[&] {
        if(transport.rendering || transport.generation) {
            // A device restart already retired all output for the old stream.
            // Changing generation again would discard the first new block if
            // a pending SysEx import was serviced before it.
            const bool sameStream=transport.stream==stream.load(std::memory_order_acquire);
            if (sameStream)
                generation.store((generation.load(std::memory_order_relaxed)+2)&~std::uint64_t(1),std::memory_order_release);
            transport.rendering=false;
            if (renderer) renderer->silence();
            relayCompletions();
            transport.generation=0;
            if (sameStream) generation.fetch_or(1,std::memory_order_release);
        }
    };
    const auto flushOutput=[&] {
        if(!transport.fillFrames)return;
        transport.packet.frames=transport.fillFrames;
        unsigned depth=0;
        if(!outputQueue->push(transport.packet,&depth)) {
            droppedAudio.fetch_add(1,std::memory_order_relaxed);
            transportFault.store(TransportFault::OutputFull, std::memory_order_release);
            generation.fetch_and(~std::uint64_t(1),std::memory_order_release);
        }
        transport.peakRendered=std::max(transport.peakRendered,depth);
        transport.fillFrames=0;
    };
    const auto renderFrames = [&](std::uint64_t target) {
        if(!renderer || !transport.rendering)return;
        while(transport.renderedFrames<target) {
            if (!transport.fillFrames) {
                transport.packet.generation = transport.generation;
                transport.packet.stream = transport.stream;
                transport.packet.sampleStart = transport.sampleOrigin + transport.renderedFrames;
            }
            const auto room = RenderedAudio::capacity - transport.fillFrames;
            const auto count = unsigned(std::min<std::uint64_t>(room, target - transport.renderedFrames));
            renderer->render(transport.packet.stereo.data() + 2*transport.fillFrames, count);
            relayCompletions();
            transport.fillFrames += count;
            transport.renderedFrames += count;
            if (transport.fillFrames == RenderedAudio::capacity) flushOutput();
        }
    };
    constexpr auto firmwareSlice = Machine::ticksPerSecond / 1000;
    const auto advanceAudio=[&](std::uint64_t target) {
        while(machine->ticks()<target) {
            const auto before=machine->ticks();
            const auto end=std::min(target,before+firmwareSlice);
            retryReleases();
            feedImport();
            machine->runUntil(end);
            const auto& fault=machine->faultMessage();
            if(!fault.empty()||machine->ticks()<=before)throw std::runtime_error(fault.empty()?"Audio CPU stopped":fault);
            const auto delta=end-transport.machineOrigin;
            renderFrames(framesForTicks(delta,transport.rate));
        }
    };
    // Descriptor bounds and ordering were checked before publication.
    const auto deliverHostMidi = [&](const AudioBlock& block) {
        unsigned lost = 0;
        retryReleases();
        for (unsigned i = 0; i < block.count; ++i) {
            const auto& event = block.events[i];
            const auto target = transport.machineOrigin + event.tick - transport.audioOrigin;
            advanceAudio(target);
            const auto* bytes = event.size > 3 ? block.bytes.data()+event.offset : event.data.data();
            if (bytes[0] == 0xf0) {
                std::lock_guard<std::mutex> lock(mutex);
                if (directOnly(block.sysexRoute) || block.sysexRoute != sysexRoute()) continue;
                if (sysexInput.active() || pendingImportCount || sysexFileInFlight) {
                    sysexInput.reject("Host SysEx overlaps a selected-port/file transfer; use one source at a time");
                    ++lost;
                    continue;
                }
                if (sysexInput.stopped()) {
                    ++lost;
                    continue;
                }
                ++transferRevision;
                hostSysexPending=true;
            }
            if (machine->queueMidi(target, bytes, event.size)) continue;
            releases.remember(bytes, event.size);
            ++lost;
            if (bytes[0] == 0xf0) {
                std::lock_guard<std::mutex> lock(mutex);
                sysexInput.reject("Host SysEx exceeded the MIDI wire queue");
            }
        }
        return lost;
    };
    const auto attachRenderer = [&] {
        if(!machine) return;
        midiParser=MidiStream{};
        machine->setMidiOutputHandler([&](std::uint64_t tick,Byte byte){
            if(transport.rendering){const auto delta=tick>transport.machineOrigin?tick-transport.machineOrigin:0;
                const auto sample=transport.sampleOrigin+framesForTicks(delta,transport.rate);
                unsigned depth=0;
                const auto epoch=MidiWireEvent::epoch(transport.generation,transport.stream);
                if (!midiOutput->push({sample,epoch|byte},&depth)) ++midiOutputErrors;
                transport.peakMidi=std::max(transport.peakMidi,depth);
            }
            midiParser.byte(byte,[&](const MidiMessage& message){
                if(message.data[0]==0xf0){
                    if(message.size>=6&&message.data[1]==0x41&&message.data[3]==0x16&&(message.data[4]==0x4e||message.data[4]==0x4f)){
                        std::lock_guard<std::mutex> lock(mutex);sysexInput.firmwareError("D-20 returned a SysEx ERR/RJC reply");
                    }
                    sysexCapture.append(message.data.data(), message.size);
                    directSysex.enqueue(message);
                }
            });
        });
        machine->setVoiceHandler([&](const VoiceEvent& event) {
            if(!transport.rendering || !renderer) return;
            const auto delta=event.tick-transport.machineOrigin;
            renderFrames(framesForTicks(delta,transport.rate));
            renderer->voice(event);
        });
        machine->setPartHandler([&](const PartEvent& event) {
            if(!transport.rendering || !renderer)return;
            const auto delta=event.tick-transport.machineOrigin;
            renderFrames(framesForTicks(delta,transport.rate));
            renderer->part(event);
        });
        machine->setReserveHandler([&](const ReserveEvent& event) {
            if(!transport.rendering || !renderer)return;
            const auto delta=event.tick-transport.machineOrigin;
            renderFrames(framesForTicks(delta,transport.rate));
            renderer->reserve(event);
        });
        machine->setMasterTuneHandler([&](const MasterTuneEvent& event) {
            if(!transport.rendering || !renderer)return;
            const auto delta=event.tick-transport.machineOrigin;
            renderFrames(framesForTicks(delta,transport.rate));
            renderer->masterTune(event);
        });
        machine->setReverbHandler([&](const ReverbEvent& event) {
            if(!transport.rendering || !renderer)return;
            const auto delta=event.tick-transport.machineOrigin;
            renderFrames(framesForTicks(delta,transport.rate));
            renderer->reverb(event);
        });
    };
    // Publish the completed iteration as one view, with its save snapshot
    // available before the completion counter or audio ticket advances.
    const auto publishRomError = [&](const Command& command, const std::string& error) {
        std::lock_guard<std::mutex> lock(mutex);
        // A saved session can supersede the default boot while it reads ROMs.
        // Keep errors from an explicit cancellation of the current request.
        if (command.action==Action::Defaults && !published.romLoadError.empty()) return;
        if (std::none_of(commands.begin(), commands.end(), [&](const Command& next) {
                return romLoad(next.action) && next.romEpoch > command.romEpoch;
            }))
            published.romLoadError = error;
    };
    std::uint64_t nextDiagnosticsSample=0;
    auto audioScheduling=AudioScheduling::NotRequested;
#if defined(_WIN32)
    WindowsRenderScheduling windowsScheduling;
    bool deferredControl=false, realtimeStream=false;
#endif
    unsigned cpuMicros=0;
    const auto publishWork=[&](const Command& command,bool control,bool idleTick,bool failed,
                               unsigned cancelledInputs,unsigned lostMidi,std::string_view status, unsigned renderMicros,
                               unsigned waitMicros, unsigned queueDepth) {
        auto nextSaved = savedStateChanged ? std::make_shared<const SessionState>(active) : nullptr;
        savedStateChanged=false;
        const bool refresh = !renderer || control || idleTick || failed || !audio.realtime
            || audio.sampleStart >= nextDiagnosticsSample || !inputDeadlines.empty()
            || physicalWrite.pending() || transferActive || !machine || !machine->faultMessage().empty();
        std::optional<MachineSnapshot> full;
        if (refresh) full = machine ? machine->snapshot() : MachineSnapshot{};
        std::optional<SoundRenderer::VoiceDiagnostics> voices;
        if (refresh) {
            voices=renderer?renderer->voiceDiagnostics():SoundRenderer::VoiceDiagnostics{};
            if (!control && !idleTick) nextDiagnosticsSample=audio.sampleStart+audio.sampleRate/15;
        }
        std::unique_lock<std::mutex> lock(mutex);
        if (nextSaved) {
            const bool edited = (!control || panelInput(command.action) || command.action==Action::MultiPerf
                                 || (command.saved && command.saved->manualDefault))
                && (saved->battery!=nextSaved->battery || saved->edits!=nextSaved->edits);
            saved = std::move(nextSaved);
            if (edited) soundChanges.fetch_add(1,std::memory_order_release);
        }
        // Recount after CPU work or reset/relink, including preserved machines
        // after failed ROM loads. An in-flight command stays counted until here.
        if (pendingKeyboardCount)
            pendingKeyboardCount=(machine?machine->queuedKeyboardKeys():0)+unsigned(std::count_if(commands.begin(),commands.end(),[](const auto& c){return c.action==Action::KeyboardKey;}));
        published.droppedMidi += lostMidi;
        published.recoveredReleases = recoveredReleases;
        const bool manualFile=control && command.action==Action::Relink && command.saved && command.saved->manualFile;
        if (control && command.saved && !failed && published.romLoadError.empty()
            && (command.action==Action::Restore || command.action==Action::Relink)
            && (!machine || machine->faultMessage().empty()))
            appliedRestore=command.saved;
        if (control && (command.action == Action::Restore || manualFile)) {
            if (pendingRestore == command.saved) pendingRestore.reset();
            published.previousStateTime.reset();
            published.previousStateFile.clear();
            if (!failed && published.romLoadError.empty() && machine && machine->faultMessage().empty()) {
                published.previousStateTime = active.savedAtMs;
                published.previousStateFile = active.loadedFileName;
            }
        } else if (control && (command.action == Action::Defaults || command.action == Action::Relink
                              || command.action == Action::Load || command.action == Action::ColdReset
                              || command.action == Action::WarmReset)
                   && !failed && published.romLoadError.empty()) {
            published.previousStateTime.reset();
            published.previousStateFile.clear();
        }
        if (voices) published.voices=*voices;
        published.startup=active.startup;
        published.masterVolume=active.masterVolume;published.floppyMessage=floppyMessage;
        published.midiOutputErrors=midiOutputErrors+midiParser.errors;
        const auto previousOverruns = published.machine.midiRxOverruns;
        const bool bufferWasFull = published.machine.lcd.rowView(0).find("MIDI Buffer Full") != std::string::npos;
        auto& nextMachine = published.machine;
        if (full) nextMachine = std::move(*full);
        else machine->updateActivity(nextMachine);
        if(nextMachine.midiRxOverruns>previousOverruns)sysexInput.firmwareError("D-20 MIDI UART overrun detected");
        if(nextMachine.lcd.rowView(0).find("MIDI Buffer Full")!=std::string::npos&&!bufferWasFull)
            sysexInput.firmwareError("Original D-20 firmware reported MIDI Buffer Full");
        published.audioStatus = audioStatus;
        published.audioReady = bool(renderer); published.reverbReady = renderer && renderer->hasReverb(); published.loaded = bool(machine); published.status.assign(status);
        published.busy = false;published.romLoading=false;

        if (failed && !control) published.lastAudioError.assign(status);
        if (failed || !nextMachine.fault.empty())
            generation.store(generation.load(std::memory_order_relaxed) & ~std::uint64_t(1), std::memory_order_release);
        published.completed+=cancelledInputs;
        while(!inputDeadlines.empty() && machine && machine->ticks()>=inputDeadlines.front()) {
            inputDeadlines.pop_front();++published.completed;
        }
        if (machine) {
            if (const auto* reason = physicalWrite.failure(nextMachine.lcd.rowView(0), nextMachine.ticks))
                floppyError = reason;
            const auto lamp = panelLamp("startStop", nextMachine.panelLeds);
            if (lamp && lamp != previousTransportLamp)
                transportClockUntil = machine->ticks() + transportLampTimeout;
            previousTransportLamp = lamp;
            if (hostSysexPending && !machine->queuedMidiBytes()) hostSysexPending=false;
            idleClock = releases.pending() || !inputDeadlines.empty() || machine->ticks() < panelSettleUntil
                || sysexInput.needsService(!imports.empty()) || sysexFileInFlight
                || machine->queuedMidiBytes() != 0 || nextMachine.floppyBusy
                || lamp == 2 || machine->ticks() < transportClockUntil || physicalWrite.pending();
        }

        published.physicalFloppyWrite = physicalWrite.pending();
        published.floppyError = floppyError;
        if (control && !panelInput(command.action)) {
            if(command.action!=Action::Defaults)++published.completed;
            if (!failed && machine && published.machine.fault.empty() && commands.empty())
                generation.store(generation.load(std::memory_order_relaxed) | 1, std::memory_order_release);
        } else if(!control && !idleTick) {
            ++published.audioBlocks;
            published.transportTicks = audio.end - transport.audioOrigin;
            if (audio.stream != stream.load(std::memory_order_relaxed)) return;
            published.audioScheduling=audioScheduling;
            workerProgress.store(monotonicMicros(),std::memory_order_relaxed);
            if (audio.realtime)
                lossTrace->record(audio,waitMicros,renderMicros,cpuMicros,published.losses);
            transport.recordBlock(published,audio,renderMicros,waitMicros,queueDepth);
            if(!failed) processedTicket = audio.ticket;
        }
        const bool notifyOffline=offlineWaiting;
        lock.unlock();
        if (notifyOffline) offlineReady.notify_one();
    };

    const auto recoverTransport=[&] {
        // Re-anchor after saturation or a host gap while retaining sound RAM.
        if (transportFault.load(std::memory_order_acquire) == TransportFault::None || !machine || !machine->faultMessage().empty()) return;
        std::lock_guard<std::mutex> lock(mutex);
        if (!commands.empty() || pendingRestore) return;
        switch (transportFault.exchange(TransportFault::None, std::memory_order_acq_rel)) {
            case TransportFault::None: return;
            case TransportFault::InputFull: published.lastAudioError = "Audio input queue full"; break;
            case TransportFault::OutputFull: published.lastAudioError = "Rendered audio queue full"; break;
            case TransportFault::InvalidBlock: published.lastAudioError = "Invalid host audio block"; break;
            case TransportFault::Worker: break; // publishWork retained the exception message.
        }
        transport.rendering=false;
        transport.fillFrames=0;
        if (renderer) { renderer->silence(); relayCompletions(); }
        generation.store((generation.load(std::memory_order_relaxed)+2)|1,std::memory_order_release);
        if (offlineWaiting) offlineReady.notify_one();
        ++published.transportRecoveries;
        published.status="Audio transport recovered; sound RAM retained";
        published.audioStatus=AudioStatus::Unavailable;
    };

    std::string status;
    for (;;) {
#if defined(_WIN32)
        if (!audioIsActive()) windowsScheduling.leave();
#endif
        if (schedulingHook && audioScheduling==AudioScheduling::MacWorkgroupRequested && !audioIsActive()) {
            schedulingHook(false);
            audioScheduling=AudioScheduling::NotRequested;
        }
        recoverTransport();
        Command command{};
        bool control = false, idleTick=false;
        unsigned cancelledInputs=0, queueDepth=0;
        {
            std::unique_lock<std::mutex> lock(mutex);
            // Commands (including replacement ROMs) wake independently of the idle timer.
            bool firmwareTimerDue=false;
            if (!quitting && !sysexWake && commands.empty() && audioQueue->empty()) {
                if (idleClock && (!machine || !machine->faultMessage().empty())) idleClock=false;
                std::optional<std::chrono::milliseconds> timeout;
                bool needsDeadline=idleClock || audioScheduling==AudioScheduling::MacWorkgroupRequested;
#if defined(_WIN32)
                needsDeadline=needsDeadline || windowsScheduling.active();
#endif
                if (needsDeadline) {
                    const auto remaining = audioWindow - std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now()-lastAudioWall);
                    timeout = streamRunning && audioIsActive() ? std::max(remaining, std::chrono::milliseconds(1))
                                              : std::chrono::milliseconds(20);
                }
                lock.unlock();
                firmwareTimerDue = !wake.wait(timeout) && timeout.has_value();
                lock.lock();
            }
            if (quitting) {
                lock.unlock();
                if (schedulingHook) schedulingHook(false);
                return;
            }
            if (sysexResetPending) {
                imports.clear(pendingImportCount);
                sysexResetPending = false;
            }
            transferActive = sysexInput.needsService(!imports.empty()) || sysexFileInFlight;
            if (sysexWake.load(std::memory_order_relaxed)) {
                sysexWake.store(false,std::memory_order_relaxed);
                if (transferActive && machine && machine->faultMessage().empty()) idleClock=true;
            }
            queueDepth=audioQueue->pending();
            bool runControl=!commands.empty();
#if defined(_WIN32)
            const bool deferControl=runControl && streamRunning && realtimeStream && (audioGeneration()&1)
                && transport.stream==stream.load(std::memory_order_relaxed) && canDeferForAudio(commands.front().action) && preferQueuedAudio(queueDepth,deferredControl);
            runControl=runControl && !deferControl;
            deferredControl=deferControl;
#endif
            if (runControl) {
                command = std::move(commands.front()); commands.pop_front(); published.busy = !panelInput(command.action); control = true;
            } else {
                if (!audioQueue->pop(audio)) {
                    if(firmwareTimerDue && idleClock && !audioIsActive())idleTick=true;
                    else continue;
                }
            }
        }
        if (!control && !idleTick && (!machine || audio.generation != audioGeneration()
            || audio.stream != stream.load(std::memory_order_acquire))) {
            droppedAudio.fetch_add(1, std::memory_order_relaxed); continue;
        }
        if (schedulingHook) {
            const bool active=!control && !idleTick && renderer && audio.realtime;
            audioScheduling=schedulingHook(active) ? AudioScheduling::MacWorkgroupRequested
                                                   : AudioScheduling::NotRequested;
        }
#if defined(_WIN32)
        if (!control && !idleTick) {
            realtimeStream=audio.realtime;
            if (renderer && realtimeStream)
                audioScheduling=windowsScheduling.enter(audio.stream);
            else {
                windowsScheduling.leave();
                audioScheduling=AudioScheduling::NotRequested;
            }
        } else if (idleTick || !canDeferForAudio(command.action)
                   || command.action==Action::ToolsSnapshot) {
            windowsScheduling.leave();
        }
#endif
        if(control&&command.action==Action::ToolsSnapshot){
            try {
                if(!machine||!machine->faultMessage().empty())throw std::runtime_error("Current instance is unavailable");
                command.snapshot->set_value(machine->toolsMemory(audioGeneration()));
            }catch(...){command.snapshot->set_exception(std::current_exception());}
            continue; // A read must not pause audio, run CPUs, save RAM or reset transport.
        }
        status.clear();
        audioStatus = AudioStatus::Unavailable;
        const auto cpuStart=(!control && !idleTick && audio.realtime) ? workerCpuMicros() : 0;
        const auto renderStart=std::chrono::steady_clock::now();
        const auto waitMicros = !control && !idleTick
            ? unsigned(std::min<std::uint64_t>(monotonicMicros()-audio.queuedMicros, UINT32_MAX)) : 0u;
        unsigned lostMidi = 0;
        bool failed = false,preparedBoot=false;
        std::string floppyMountError;
        const auto failWork = [&](const char* reason) {
            status = reason;
            failed = command.action != Action::Relink && command.action != Action::Defaults;
            transport.rendering = false;
            if (renderer) renderer->silence();
            // Re-anchor host timeline failures without rebooting a healthy machine.
            if (!control && !idleTick && machine && machine->faultMessage().empty())
                transportFault.store(TransportFault::Worker, std::memory_order_release);
            if (control && romLoad(command.action)) publishRomError(command, status);
        };
        try {
            if(control && !panelInput(command.action)) {
                physicalWrite.cancel();
                releases = {};
                cancelledInputs = unsigned(inputDeadlines.size());
                inputDeadlines.clear();
                idleClock = false;
                panelSettleUntil = transportClockUntil = previousTransportLamp = 0;
                std::lock_guard<std::mutex> lock(mutex);
                if (hostSysexPending || sysexInput.active() || pendingImportCount || sysexFileInFlight)
                    sysexInput.fail("D-20 restart interrupted buffered SysEx");
                hostSysexPending=false;
                sysexFileInFlight=false;
                imports.clear(pendingImportCount);
            }
            if(idleTick) {
                pauseForIdle();retryReleases();feedImport();machine->runUntil(machine->ticks()+240'000);
            } else if(control && panelInput(command.action)) {
                if(!machine)throw std::runtime_error("Load ROMs before panel input");
                idleClock=true;
                if (command.action == Action::PanelTap || command.action == Action::PanelHoldDown) {
                    const auto& start = *panelBinding("start");
                    const auto& stop = *panelBinding("stop");
                    if (command.first == start.row && command.second == start.column)
                        transportClockUntil = machine->ticks() + transportLampTimeout;
                    else if (command.first == stop.row && command.second == stop.column)
                        transportClockUntil = 0;
                }
                if (command.action != Action::MasterVolume)
                    panelSettleUntil = machine->ticks() + Machine::ticksPerSecond / 2;
                if(!audioIsActive())pauseForIdle();
                if(command.action==Action::FloppyInsert||command.action==Action::FloppyEject){
                    syncFloppy();
                    if (machine->snapshot().floppyBusy)
                        floppyMountError = "Floppy is busy; try again when the operation finishes";
                    else if (command.expectedFloppy && (!active.floppy
                             || active.floppy->image != command.expectedFloppy->image
                             || active.floppy->path != command.expectedFloppy->path
                             || active.floppy->link != command.expectedFloppy->link))
                        floppyMountError = "Floppy changed during native-file operation; try again";
                    else if (command.action == Action::FloppyInsert) {
                        physicalWrite.cancel();
                        const auto& media = *command.saved->floppy;
                        machine->insertFloppy(*media.image, media.writeProtected);
                        active.floppy = media;
                        floppyError.clear();
                        floppyMessage = "Floppy inserted";
                        savedStateChanged = true;
                    }
                    else {physicalWrite.cancel();machine->ejectFloppy();active.floppy.reset();floppyError.clear();floppyMessage="No floppy inserted";savedStateChanged=true;}
                    if (!floppyMountError.empty()) floppyError = floppyMessage = floppyMountError;
                    inputDeadlines.push_back(machine->ticks());
                } else if(command.action==Action::MidiImport){
                    imports.append(command.midi, command.second != 0);
                    inputDeadlines.push_back(machine->ticks());
                } else if(command.action==Action::MasterVolume) {
                    savedStateChanged|=active.masterVolume!=command.first;
                    active.masterVolume=command.first;
                    if(renderer)renderer->masterVolume(active.masterVolume);
                    inputDeadlines.push_back(machine->ticks());
                } else if(command.action==Action::KeyboardKey)
                    inputDeadlines.push_back(machine->setKeyboardKey(command.first,command.second!=0));
                else if(command.action==Action::PanelTap) {
                    if (active.floppy && active.floppy->link && active.floppy->link->physicalDrive >= 0
                        && command.first == 0) {
                        if (command.second == 0) physicalWrite.cancel();
                        if (command.second == 7 && !active.floppy->writeProtected) {
                            const auto snapshot=machine->snapshot();
                            physicalWrite.confirm(snapshot.lcd.rowView(0), snapshot.ticks);
                            if (physicalWrite.pending()) floppyError.clear();
                        }
                    }
                    inputDeadlines.push_back(machine->tapPanelSwitch(command.first,command.second,command.panelRelease ? &*command.panelRelease : nullptr));
                }
                else if(command.action==Action::ValueSlider)
                    inputDeadlines.push_back(machine->setValueSlider(command.first));
                else inputDeadlines.push_back(machine->holdPanelSwitch(command.first,command.second,command.action==Action::PanelHoldDown));
            } else if (!control) {
                lastAudioWall=std::chrono::steady_clock::now();
                audioWindow=std::chrono::milliseconds(std::max(100u,audio.sampleRate?4000u*audio.samples/audio.sampleRate:100u));
                if(renderer && (!audio.samples || audio.samples>8192 || audio.sampleRate<8000 || audio.sampleRate>192000))
                    throw std::runtime_error("Unsupported host audio format");
                if (audio.generation != transport.generation || audio.stream != transport.stream) {
                    const bool restart = transport.stream != 0;
                    transport.anchor(audio,machine->ticks());
                    nextDiagnosticsSample=0;
                    if(renderer) {
                        renderer->silence();relayCompletions();renderer->setSampleRate(transport.rate);
                        const auto snapshot=machine->snapshot();
                        renderer->reverb({transport.machineOrigin,snapshot.reverb});
                        renderer->reserve({transport.machineOrigin,snapshot.reserves});
                        renderer->masterTune({transport.machineOrigin,snapshot.masterTune});
                        renderer->masterVolume(active.masterVolume);
                        // Ask the original firmware to release notes left by a stopped stream.
                        for(unsigned ch=0;restart && ch<16;++ch) {
                            const Byte pedal[]={Byte(0xB0|ch),64,0};
                            if (!machine->queueMidi(transport.machineOrigin,pedal,3)) releases.remember(pedal,3);
                            const Byte panic[]={Byte(0xB0|ch),123,0};
                            if (!machine->queueMidi(transport.machineOrigin,panic,3)) releases.remember(panic,3);
                        }
                    }
                    transport.rendering=bool(renderer);
                } else if(renderer && (audio.sampleRate!=transport.rate || audio.sampleStart!=transport.inputSampleEnd)) {
                    throw std::runtime_error("Audio timeline gap; re-anchoring playback");
                }
                if (audio.start < transport.lastEnd) throw std::runtime_error("Host audio timeline moved backwards");
                lostMidi = deliverHostMidi(audio);
                advanceAudio(transport.machineOrigin + audio.end - transport.audioOrigin);
                transport.lastEnd = audio.end;
                if (audio.releases.pending()) releases.merge(audio.releases);
                retryReleases();
                renderFrames(audio.sampleStart+audio.samples-transport.sampleOrigin);
                flushOutput();transport.inputSampleEnd=audio.sampleStart+audio.samples;
            } else {
                if(command.action==Action::Load || command.action==Action::Restore)transport.rendering=false;
                preparedBoot=applyLifecycleCommand(command,machine,renderer,active,savedStateChanged,status);
            }
            if (machine && control && !panelInput(command.action)) {
                transport.rendering=false;if(renderer) {renderer->masterVolume(active.masterVolume);renderer->silence();if(command.action==Action::MultiPerf)relayCompletions();else (void)renderer->takeVoiceCompletions();}transport.fillFrames=0;attachRenderer();
                if(active.floppy&&!machine->snapshot().floppyPresent)machine->insertFloppy(*active.floppy->image,active.floppy->writeProtected);
                const auto start = machine->ticks();
                const bool panel = command.action == Action::MultiPerf;
                if (panel) {
                    machine->setPanelSwitch(3, 5, true); machine->runUntil(start + 1'440'000);
                    machine->setPanelSwitch(3, 5, false);
                }
                if(!preparedBoot)machine->runUntil(start + (panel ? 24'000'000 : 72'000'000));
                if (command.action==Action::Restore && active.battery && machine->snapshot().factoryInitializations) {
                    renderer.reset();
                    machine.reset();
                    throw std::runtime_error("Firmware rejected the saved battery memory");
                }
                status = machine->snapshot().fault;
                active.manualDefault=false;
                if ((command.action==Action::Restore || command.action==Action::Relink ||
                     command.action==Action::Defaults) && active.edits)
                    machine->restoreSoundEdits(*active.edits);
                active.edits = std::make_shared<const SoundEdits>(machine->soundEdits());
                active.battery = snapshots.publish(machine->batteryView());
                publishedBatteryRevision=machine->batteryRevision();
                publishedSoundRevision=machine->soundRevision();
                savedStateChanged=true;
                if (status.empty()) status = renderer ? rendererStatus(false) : "Paused diagnostic - audio and MIDI pending";
            }
            if (machine && (!control || panelInput(command.action))) {
                status = machine->faultMessage();
                if (!active.edits || publishedSoundRevision != machine->soundRevision()) {
                    publishedSoundRevision = machine->soundRevision();
                    const auto edits = machine->soundEdits();
                    // Several firmware writes may have cancelled each other.
                    if (!active.edits || active.edits->bytes != edits.bytes) {
                        active.edits = std::make_shared<const SoundEdits>(edits);
                        savedStateChanged = true;
                    }
                }
                if(publishedBatteryRevision!=machine->batteryRevision()) {
                    publishedBatteryRevision=machine->batteryRevision();
                    active.battery = snapshots.publish(machine->batteryView());
                    savedStateChanged=true;
                }
                if (status.empty()) status = renderer ? rendererStatus(audioIsActive()) : "Panel input ready";
            }
        } catch (const std::exception& error) {
            failWork(error.what());
        } catch (...) {
            failWork(control && romLoad(command.action) ? "Unexpected error loading ROM files"
                : control ? "Unexpected D-20 control error" : "Unexpected audio worker error");
        }
        try {
            syncFloppy();
        } catch (const std::exception& error) {
            floppyError = std::string("Floppy save failed: ") + error.what();
        }
        if (command.floppyCompletion && failed) floppyMountError = status;
        const auto renderMicros=control||idleTick?0u:unsigned(std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now()-renderStart).count());
        const auto cpuEnd=cpuStart ? workerCpuMicros() : 0;
        cpuMicros=cpuEnd>cpuStart ? unsigned(std::min<std::uint64_t>(UINT32_MAX,cpuEnd-cpuStart)) : 0;
        publishWork(command,control,idleTick,failed,cancelledInputs,lostMidi,status,renderMicros,waitMicros,queueDepth);
        if (command.floppyCompletion) {
            command.floppyCompletion->set_value(std::move(floppyMountError));
        }
    }
}
}
