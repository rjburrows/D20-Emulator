#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_cryptography/juce_cryptography.h>
#include "host_session.h"
#include <deque>
#include <condition_variable>
#include <thread>
#include <map>
class FloppyManager {
public:
    struct View {bool ready=false,busy=true,floppyActive=false;juce::String executable,candidate,status="Looking for FluxEngine CLI";std::uint64_t completed=0,activitySerial=0;};
    explicit FloppyManager(d20::HostSession&);
    ~FloppyManager();
    View view() const;
    bool locate(const juce::File&,bool remember=true);
    bool create(const juce::File&);
    bool insert(const juce::File&,bool protect=false);
    bool refresh(const juce::File&,bool protect=false);
    bool saveAs(const juce::File&);
    bool exportFiles(const juce::File&);
    bool putFile(const juce::File&);
    void persist(const d20::FloppyState&);
    void stop();
    static std::map<std::string,std::vector<d20::Byte>> inspectFiles(const juce::File& cli,const std::vector<d20::Byte>& image,std::function<bool()> cancelled={});
private:
    enum class Action {Probe,Create,Insert,Refresh,Save,SaveAs,Export,Put};
    struct Job {Action action;juce::File file;std::optional<d20::FloppyState> media;bool protect=false;};
    bool enqueue(Job);
    void work();
    void mount(const d20::FloppyState&, const d20::FloppyState* expected = nullptr);
    static juce::File resolve(const juce::File&);
    static juce::String invoke(const juce::File&,const juce::StringArray&,int timeout=10000);
    static std::shared_ptr<const std::vector<d20::Byte>> readImage(const juce::File&);
    static juce::String hash(const std::vector<d20::Byte>&);
    void writeImage(const juce::File&,const std::vector<d20::Byte>&,bool replace);
    using NativeHashes=std::map<juce::String,juce::String>;
    void mirror(const juce::File&,const juce::File&,const std::vector<d20::Byte>&,const NativeHashes* acceptedEdits=nullptr);
    void refreshImage(const juce::File&,const Job&);
    static void exportImage(const juce::File&,const juce::File&,const juce::File&,std::function<bool()> cancelled={});
    d20::HostSession& session;
    mutable std::mutex mutex;std::condition_variable wake;std::deque<Job> jobs;
    View current;bool quitting=false;
    std::thread worker;
};
