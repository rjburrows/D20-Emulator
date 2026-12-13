#include "ToolsManager.h"
#include "ExportInfo.h"
#include "BoundedFile.h"
#include <filesystem>
#if JUCE_MAC
#include <stdio.h>
#elif JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
namespace {
void require(bool c,const std::string& s){if(!c)throw std::runtime_error(s);}
// Workers retain only their request and the pool. An OS read may outlive its instance.
class FileReaders : public std::enable_shared_from_this<FileReaders> {
    struct Request {
        juce::File file;
        ToolsManager::Reader reader;
        d20::tools::Bytes bytes;
        std::exception_ptr error;
        bool done = false;
    };
    std::mutex mutex;
    std::condition_variable work, changed;
    std::deque<std::shared_ptr<Request>> pending;
    unsigned workers = 0, active = 0;

    void run() {
        std::unique_lock<std::mutex> lock(mutex);
        while (work.wait_for(lock, std::chrono::seconds(5), [&] { return !pending.empty(); })) {
            auto request = std::move(pending.front());
            pending.pop_front();
            lock.unlock();
            try { request->bytes = request->reader(request->file); }
            catch (...) { request->error = std::current_exception(); }
            request->reader = {};
            lock.lock();
            request->done = true;
            --active;
            changed.notify_all();
        }
        --workers;
    }

public:
    void cancel(std::atomic<std::uint64_t>& epoch) {
        std::lock_guard<std::mutex> lock(mutex);
        ++epoch;
        changed.notify_all();
    }

    d20::tools::Bytes read(const juce::File& file, ToolsManager::Reader reader,
                           const d20::tools::Cancel& cancelled, unsigned timeout) {
        d20::retainBackgroundReaderModule();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout);
        auto request = std::make_shared<Request>();
        request->file = file;
        request->reader = std::move(reader);
        std::unique_lock<std::mutex> lock(mutex);
        require(changed.wait_until(lock, deadline, [&] { return active < 4 || cancelled(); }),
                "File readers are blocked; make the source available locally and retry");
        require(!cancelled(), "Tools operation cancelled");
        if (active == workers) {
            std::thread([pool = shared_from_this()] { pool->run(); }).detach();
            ++workers;
        }
        pending.push_back(request);
        ++active;
        work.notify_one();
        require(changed.wait_until(lock, deadline, [&] { return request->done || cancelled(); }),
                "Source read timed out; make the file available locally and retry");
        require(!cancelled(), "Tools operation cancelled");
        if (request->error) std::rethrow_exception(request->error);
        return std::move(request->bytes);
    }
};

FileReaders& readers() {
    static auto pool = std::make_shared<FileReaders>();
    return *pool;
}

class BatchExportFolder {
public:
    BatchExportFolder(const juce::File& parent,const juce::String& prefix) {
        require(parent.isDirectory(),"Choose an existing destination folder");
        for(unsigned i=0;i<10000;++i) {
            const auto candidate=parent.getChildFile(prefix+(i?"-"+juce::String(i):juce::String{}));
            std::error_code error;
            if(std::filesystem::create_directory(std::filesystem::u8path(candidate.getFullPathName().toStdString()),error)) {
                folder=candidate;
                return;
            }
            if(error!=std::errc::file_exists)require(!error,"Cannot create export folder: "+error.message());
        }
        throw std::runtime_error("No unused export folder name available for "+prefix.toStdString());
    }
    ~BatchExportFolder(){if(!keep)folder.deleteRecursively();}
    BatchExportFolder(const BatchExportFolder&)=delete;
    BatchExportFolder& operator=(const BatchExportFolder&)=delete;
    const juce::File& path() const {return folder;}
    void finish() noexcept {keep=true;}
private:
    juce::File folder;
    bool keep=false;
};

std::shared_ptr<const d20::ToolsMemory> capture(d20::HostSession& session,const d20::tools::Cancel& cancelled,const char* timeoutMessage) {
    auto future=session.toolsSnapshot();
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(future.wait_for(std::chrono::milliseconds(20))!=std::future_status::ready) {
        require(!cancelled(),"Tools operation cancelled");
        require(std::chrono::steady_clock::now()<deadline,timeoutMessage);
    }
    return future.get();
}
d20::tools::Bytes fileBytes(const juce::File& file){
    require(file.getSize()>0&&file.getSize()<=16*1024*1024,"Input must be 1 byte..16 MiB");juce::FileInputStream stream(file);require(stream.openedOk(),"Could not open source file");d20::tools::Bytes bytes;std::array<std::uint8_t,16384> chunk{};
    while(!stream.isExhausted()){int count=stream.read(chunk.data(),int(chunk.size()));require(count>=0&&(count>0||stream.isExhausted()),"Failed while reading source");bytes.insert(bytes.end(),chunk.begin(),chunk.begin()+count);require(bytes.size()<=16*1024*1024,"Source grew beyond 16 MiB");}return bytes;
}
}
ToolsManager::ToolsManager(d20::HostSession& s, unsigned timeout, Reader reader, Reader midiReader)
    : session(s), readTimeoutMs(timeout), sourceReader(reader ? std::move(reader) : Reader{fileBytes}),
      sysexReader(midiReader ? std::move(midiReader) : Reader{[](const juce::File& file) {
          const auto data = d20::readBoundedFile(file, d20::maxSysexFileBytes);
          require(!data.isEmpty(), "Could not load an empty SysEx file");
          const auto* begin = static_cast<const d20::Byte*>(data.getData());
          return d20::tools::Bytes(begin, begin + data.getSize());
      }}), worker([this] { work(); }) {}
ToolsManager::~ToolsManager(){stop();}
void ToolsManager::stop(){{std::lock_guard<std::mutex> lock(mutex);quitting=true;cancel();jobs.clear();}wake.notify_one();if(worker.joinable())worker.join();}
void ToolsManager::cancel() { readers().cancel(epoch); }
ToolsManager::View ToolsManager::view()const{std::lock_guard<std::mutex> lock(mutex);return current;}
bool ToolsManager::enqueue(Job j){std::lock_guard<std::mutex> lock(mutex);if(quitting||current.busy)return false;j.token=epoch.load();current.busy=true;current.status="Working...";jobs.push_back(std::move(j));wake.notify_one();return true;}
ToolsManager::SysexFileView ToolsManager::sysexFileView() const {
    std::lock_guard<std::mutex> lock(mutex);
    return sysexFile;
}
bool ToolsManager::importSysexFile(const juce::File& file) {
    std::lock_guard<std::mutex> lock(mutex);
    if (quitting || current.busy) return false;
    Job job{Action::Sysex};
    job.file=file;
    job.token=epoch.load();
    job.generation=session.audioGeneration();
    jobs.push_back(std::move(job));
    current.busy=true;
    sysexFile.busy=true;
    sysexFile.accepted=false;
    sysexFile.status="Reading " + file.getFileName() + "…";
    wake.notify_one();
    return true;
}
void ToolsManager::cancelSysexFile() {
    std::lock_guard<std::mutex> lock(mutex);
    if (sysexFile.busy) cancel();
    else sysexFile.status.clear();
}
bool ToolsManager::load(const juce::File& f){Job j{Action::Load};j.file=f;return enqueue(std::move(j));}
bool ToolsManager::live(){return enqueue(Job{Action::Live});}
bool ToolsManager::mounted(const juce::File& cli,const d20::FloppyState& f){Job j{Action::Mounted};j.cli=cli;j.floppy=f;return enqueue(std::move(j));}
bool ToolsManager::selectMounted(const std::string& n){Job j{Action::Select};j.name=n;return enqueue(std::move(j));}
bool ToolsManager::exportD110(const juce::File& folder,const d20::tools::D110Options& options){Job j{Action::D110};j.file=folder;j.d110=options;return enqueue(std::move(j));}
bool ToolsManager::exportMidi(const juce::File& f,const d20::tools::Options& o,const juce::File& factory){Job j{Action::Midi};j.file=f;j.options=o;j.factory=factory;return enqueue(std::move(j));}
d20::tools::Bytes ToolsManager::read(const juce::File& file, const d20::tools::Cancel& cancelled,
                                      Reader overrideReader) const {
    return readers().read(file, overrideReader ? std::move(overrideReader) : sourceReader,
                          cancelled, readTimeoutMs);
}

void d20::tools::publishExport(const juce::File& file, const Bytes& bytes, const Cancel& cancelled) {
    require(!file.exists(), "Output already exists; choose a new filename");
    require(file.getParentDirectory().isDirectory(), "Output folder does not exist");
    juce::TemporaryFile temp(file);
    require(temp.getFile().replaceWithData(bytes.data(), bytes.size()), "Could not write temporary output");
    require(!cancelled(), "Tools operation cancelled");
    const auto source = std::filesystem::u8path(temp.getFile().getFullPathName().toStdString());
    const auto target = std::filesystem::u8path(file.getFullPathName().toStdString());
    // Publish on the same volume, refusing a competing destination atomically.
    std::error_code error;
#if JUCE_MAC
    if (renamex_np(source.c_str(), target.c_str(), RENAME_EXCL) != 0)
        error = std::error_code(errno, std::generic_category());
#elif JUCE_WINDOWS
    if (!MoveFileW(source.c_str(), target.c_str()))
        error = std::error_code(int(GetLastError()), std::system_category());
#else
    std::filesystem::create_hard_link(source, target, error);
#endif
    require(!error, "Could not publish output without overwriting: " + error.message());
}

void ToolsManager::work(){
    std::map<std::string,d20::tools::Bytes> mountedFiles;
    std::deque<std::string> activity;
    for(;;){Job job;View next;std::optional<std::map<std::string,d20::tools::Bytes>> mountedUpdate;{std::unique_lock<std::mutex> lock(mutex);wake.wait(lock,[&]{return quitting||!jobs.empty();});if(quitting)return;job=std::move(jobs.front());jobs.pop_front();next=current;}
        auto cancelled=[&]{return epoch.load()!=job.token;};
        if (job.action==Action::Sysex) {
            juce::String status;
            bool accepted=false;
            try {
                auto bytes=read(job.file,cancelled,sysexReader);
                if (job.file.hasFileExtension("mid;midi"))
                    bytes=d20::tools::midiSysexForImport(bytes);
                auto payload=std::make_shared<const d20::tools::Bytes>(std::move(bytes));
                std::lock_guard<std::mutex> lock(mutex);
                if (!cancelled())
                    accepted=session.importSysex(std::move(payload),true,job.generation);
                status=accepted?"SysEx queued at MIDI speed": "SysEx import rejected. Check the instance and input status, then retry.";
            } catch (const std::exception& error) {
                status=error.what();
            } catch (...) {
                status="Unexpected SysEx file error";
            }
            std::lock_guard<std::mutex> lock(mutex);
            if (quitting) return;
            sysexFile.status=cancelled()?"SysEx file import cancelled":status;
            sysexFile.accepted=accepted;
            if (accepted) ++sysexFile.acceptedCount;
            sysexFile.busy=false;
            ++sysexFile.completed;
            current.busy=false;
            continue;
        }
        const auto previousDocument=next.document;
        const auto retainPrevious=[&]{next.document=previousDocument;};
        const auto info=[&](std::string message,const juce::String& status){
            if(message.size()>8000)message.resize(8000);
            activity.push_back("["+juce::Time::getCurrentTime().toString(false,true,true,true).toStdString()+"] "+std::move(message));std::size_t count=0;for(const auto& entry:activity)count+=entry.size()+2;
            while(activity.size()>48||count>32000){count-=activity.front().size()+2;activity.pop_front();}
            std::string log;for(const auto& entry:activity)log+=entry+"\n\n";
            auto text=std::make_shared<const std::string>(std::move(log));
            std::lock_guard<std::mutex> lock(mutex);if(quitting)return;
            current.preview=text;current.status=status;++current.activitySerial;
            next.preview=std::move(text);next.activitySerial=current.activitySerial;
        };
        try{
            if(job.action==Action::Load)info("Opening source: "+job.file.getFileName().toStdString(),"Opening source...");
            else if(job.action==Action::Live)info("Capturing current D-20 instance...","Capturing current instance...");
            else if(job.action==Action::Mounted)info("Reading mounted floppy files...","Reading mounted floppy...");
            else if(job.action==Action::Select)info("Selecting source: "+job.name,"Selecting source...");
            else if(job.action==Action::Midi)info("Starting "+export_info::midiKind(job.options)+" MIDI export: "+job.file.getFileName().toStdString(),"Preparing MIDI export...");
            else if(job.action==Action::D110)info("Capturing current D-20 stored memory for D-110 export...","Capturing current instance...");
            std::shared_ptr<d20::tools::Document> doc;
            if(job.action==Action::Load){doc=std::make_shared<d20::tools::Document>(d20::tools::inspect(read(job.file,cancelled),job.file.getFileName().toStdString(),cancelled));doc->provenance=job.file.getFullPathName().toStdString();}
            else if(job.action==Action::Live)
                doc=std::make_shared<d20::tools::Document>(d20::tools::liveDocument(*capture(session,cancelled,"Current-instance snapshot timed out")));
            else if(job.action==Action::Mounted){require(job.floppy&&job.floppy->image,"No floppy mounted");auto files=FloppyManager::inspectFiles(job.cli,*job.floppy->image,cancelled);require(!cancelled(),"Tools operation cancelled");require(!files.empty(),"Mounted floppy contains no recognized native files");mountedUpdate=std::move(files);next.mountedNames.clear();for(auto& f:*mountedUpdate)next.mountedNames.push_back(f.first);doc=std::make_shared<d20::tools::Document>(d20::tools::inspect(mountedUpdate->begin()->second,mountedUpdate->begin()->first,cancelled));doc->provenance="Immutable mounted floppy image snapshot";}
            else if(job.action==Action::Select){auto f=mountedFiles.find(job.name);require(f!=mountedFiles.end(),"Mounted file is unavailable; capture the floppy again");doc=std::make_shared<d20::tools::Document>(d20::tools::inspect(f->second,f->first,cancelled));doc->provenance="Immutable mounted floppy image snapshot";}
            if(doc){next.document=doc;info("Source ready: "+doc->name+" ("+doc->kind+")","Source ready");}
            if(job.action==Action::D110){
                const auto source=d20::tools::liveDocument(*capture(session,cancelled,"Current-instance capture timed out"));
                const auto bundle=d20::tools::exportD110Files(source,job.d110,cancelled);
                std::string selection="D-110 export: "+export_info::d110Selection(job.d110)+"\nFormat: "+(job.d110.midi?"Standard MIDI":"Raw SysEx")+" | Device ID: "+juce::String::toHexString(int(job.d110.device)).paddedLeft('0',2).toUpperCase().toStdString();
                if(job.d110.blocks&8)selection+=" | Performance channel: "+std::to_string(job.d110.channel+1);
                if(job.d110.blocks&4)selection+="\nRhythm Setup: saved D-20 area 09 -> D-110 03 01 10 (keys 24-108). Write edited keys on the D-20 before exporting.";
                info(selection,"D-110 conversion complete");
                BatchExportFolder batch(job.file,"D20-D110");
                const auto& destination=batch.path();
                info("Saving "+std::to_string(bundle.files.size())+" D-110 files...","Saving D-110 files...");
                unsigned saved=0;std::size_t totalBytes=0;
                for(const auto& file:bundle.files){require(!cancelled(),"Tools operation cancelled");d20::tools::publishExport(destination.getChildFile(file.name), file.bytes, cancelled);totalBytes+=file.bytes.size();++saved;info("Written to batch: "+export_info::d110File(file),"Saved "+juce::String(saved)+" of "+juce::String(bundle.files.size())+" files");}
                require(!cancelled(),"Tools operation cancelled");batch.finish();
                std::string summary="D-110 export complete: "+std::to_string(saved)+" files, "+export_info::size(totalBytes)+"\nSaved folder: "+destination.getFullPathName().toStdString();for(const auto& note:bundle.notes)summary+="\n"+note;
                info(summary,"D-110 export complete");next.status="Saved D-110 export: "+destination.getFullPathName();
            }
            if(job.action==Action::Midi){
                require(bool(next.document),"Choose a source first");
                auto options=job.options;
                d20::tools::Bytes factory;
                if(job.factory!=juce::File{}) {
                    factory=read(job.factory,cancelled);
                    require(!factory.empty(),"Factory tone ROM is empty");
                    d20::tools::validateFactory(factory);
                }
                if((factory.empty()||options.tempo==0)&&session.view().loaded) {
                    const auto memory=capture(session,cancelled,"Export settings snapshot timed out");
                    if(factory.empty())factory.assign(memory->presets.begin(),memory->presets.end());
                    if(!options.tempo) {
                        const unsigned rawTempo=memory->sequencer[0x34d0];
                        require(rawTempo<=0x69,"Invalid current D-20 tempo; supply a BPM override");
                        options.capturedTempo=40+2*rawTempo;
                        info("Using current D-20 tempo: "+std::to_string(options.capturedTempo)+" BPM","Using current D-20 tempo");
                    }
                }
                const auto files=d20::tools::exportMidiFiles(*next.document,options,factory,cancelled);
                if(d20::tools::midiBatch(job.options)){
                    BatchExportFolder batch(job.file,"D20-Rhythm");
                    const auto& destination=batch.path();
                    unsigned saved=0,notes=0;std::size_t totalBytes=0;
                    info("Saving "+std::to_string(files.size())+" rhythm MIDI files...","Saving rhythm MIDI files...");
                    for(const auto& file:files){require(!cancelled(),"Tools operation cancelled");auto bytes=d20::tools::encodeMidi(file.midi);d20::tools::publishExport(destination.getChildFile(file.name), bytes, cancelled);unsigned count=0,end=0;for(const auto& track:file.midi.tracks)end=std::max(end,track.end);for(const auto& track:file.midi.tracks)for(const auto& event:track.events)if(event.bytes.size()==3&&(event.bytes[0]&240)==144&&event.bytes[2])++count;notes+=count;totalBytes+=bytes.size();++saved;info("Written to batch: "+file.name+" | Notes: "+std::to_string(count)+" | Length: "+export_info::number(double(end)/file.midi.ppq)+" beats | "+export_info::size(bytes.size()),"Saved "+juce::String(saved)+" of "+juce::String(files.size())+" files");}
                    require(!cancelled(),"Tools operation cancelled");batch.finish();
                    info(export_info::midiKind(job.options)+" MIDI export complete: "+std::to_string(saved)+" files | Notes: "+std::to_string(notes)+" | "+export_info::size(totalBytes)+"\nOne file per pattern; rhythm chain "+(job.options.includeChain?"saved separately":"not included")+"\nTempo: "+export_info::number(export_info::tempo(files.front().midi))+" BPM | Rhythm channel: "+std::to_string(job.options.channel+1)+" | Rhythm gate: "+std::to_string(job.options.gate)+" ticks\nSource: "+next.document->name+"\nSaved folder: "+destination.getFullPathName().toStdString(),"Rhythm export complete");
                }else{
                    const auto& file=files.front();auto data=d20::tools::encodeMidi(file.midi);info("Decoded "+export_info::midiKind(job.options)+" MIDI; writing output...","Writing MIDI file...");require(!cancelled(),"Tools operation cancelled");d20::tools::publishExport(job.file, data, cancelled);
                    info(export_info::midiKind(job.options)+" MIDI saved\nSource: "+next.document->name+"\n"+export_info::midiSummary(file.midi,file.options,data.size())+"\nSaved file: "+job.file.getFullPathName().toStdString(),"MIDI export complete");
                }
            }
            require(!cancelled(),"Tools operation cancelled");if(job.action!=Action::D110)next.status=job.action==Action::Midi?"Saved: "+job.file.getFileName():"Ready - source data unchanged";
        }catch(const std::exception& error){retainPrevious();next.status=error.what();info(std::string(cancelled()?"Operation cancelled: ":"Operation failed: ")+error.what()+"\nPrevious source retained."+((job.action==Action::D110||(job.action==Action::Midi&&d20::tools::midiBatch(job.options)))?" Incomplete batch output is removed.":""),next.status);}
        catch(...){retainPrevious();next.status="Unexpected Tools error; previous source retained";info("Operation failed; previous source retained. Please retry.",next.status);}
        {std::lock_guard<std::mutex> lock(mutex);if(quitting)return;if(cancelled()){current.status="Tools operation cancelled";current.busy=false;++current.completed;}else{if(mountedUpdate)mountedFiles=std::move(*mountedUpdate);next.busy=false;next.completed=current.completed+1;current=std::move(next);}}
    }
}
