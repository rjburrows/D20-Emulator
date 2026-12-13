#pragma once
#include "FloppyManager.h"
#include "d20_tools.h"
#include "tools_snapshot.h"
namespace d20::tools {
void publishExport(const juce::File&, const Bytes&, const Cancel&);
}

class ToolsManager {
public:
    struct View {
        bool busy=false;std::uint64_t completed=0,activitySerial=0;
        juce::String status="Choose an external file, mounted floppy or current instance";
        std::shared_ptr<const d20::tools::Document> document;
        std::shared_ptr<const std::string> preview;
        std::vector<std::string> mountedNames;
    };
    struct SysexFileView {bool busy=false, accepted=false;std::uint64_t acceptedCount=0;std::uint64_t completed=0;juce::String status;};
    SysexFileView sysexFileView() const;
    bool importSysexFile(const juce::File&);
    void cancelSysexFile();
    using Reader=std::function<d20::tools::Bytes(const juce::File&)>;
    explicit ToolsManager(d20::HostSession&,unsigned readTimeoutMs=10000,Reader={},Reader sysexReader={});
    ~ToolsManager();
    View view()const;
    bool load(const juce::File&);
    bool live();
    bool mounted(const juce::File& cli,const d20::FloppyState&);
    bool selectMounted(const std::string&);
    bool exportD110(const juce::File& folder,const d20::tools::D110Options&);
    bool exportMidi(const juce::File&,const d20::tools::Options&,const juce::File& factory={});
    void cancel();void stop();
private:
    enum class Action{Load,Live,Mounted,Select,Midi,D110,Sysex};
    struct Job {Action action;juce::File file,cli,factory;std::optional<d20::FloppyState> floppy;std::string name;d20::tools::Options options;d20::tools::D110Options d110;std::uint64_t token=0,generation=0;};
    bool enqueue(Job);
    void work();
    d20::tools::Bytes read(const juce::File&,const d20::tools::Cancel&,Reader={})const;

    d20::HostSession& session;
    unsigned readTimeoutMs;
    Reader sourceReader, sysexReader;
    mutable std::mutex mutex;std::condition_variable wake;std::deque<Job> jobs;
    View current;SysexFileView sysexFile;std::atomic<std::uint64_t> epoch{0};bool quitting=false;
    std::thread worker;
};
