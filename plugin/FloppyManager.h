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
    struct View {
        bool ready = false, busy = true, floppyActive = false;
        juce::String executable, rememberedLocation, status = "Native File Operations Disabled";
        std::uint64_t completed = 0, activitySerial = 0;
        int physicalDrive = -1;
        bool recoveryPending = false, recoveryFolderAvailable = false;
        juce::String recoveryFilename, saveError;
    };
    explicit FloppyManager(d20::HostSession&, juce::File shutdownRecoveryFolder = {});
    ~FloppyManager();
    View view() const;
    bool locate(const juce::File&,bool remember=true);
    bool create(const juce::File&);
    bool selectDrive(int drive);
    bool capturePhysicalForPanel(unsigned column);
    static bool isDiskSelection(const d20::MachineSnapshot&, unsigned row, unsigned column);
    bool insert(const juce::File&,bool protect=false);
    bool eject();
    bool refresh(const juce::File&,bool protect=false);
    bool saveAs(const juce::File&);
    bool exportFiles(const juce::File&);
    bool putFile(const juce::File&);
    void persist(const d20::FloppyState&);
    void stop();
    const juce::File& recoveryFolder() const noexcept { return shutdownRecoveryFolder; }
    static std::map<std::string,std::vector<d20::Byte>> inspectFiles(const juce::File& cli,const std::vector<d20::Byte>& image,std::function<bool()> cancelled={});
private:
    enum class Action {Probe,Create,Insert,Eject,Refresh,Save,SaveAs,Export,Put,SelectDrive,CapturePhysical,WritePhysical,SaveRecovery};
    struct Job {Action action;juce::File file;std::optional<d20::FloppyState> media;bool protect=false;int drive=-1;unsigned panelColumn=0;};
    bool enqueue(Job, bool finishingImport = false);
    bool enqueueLocked(Job, bool finishingImport);
    void writePhysical(const juce::File&, const d20::FloppyState&);
    void exportRecovery(const juce::File&);
    static bool writesMedia(Action);
    juce::String preserveRecovery(const std::vector<d20::Byte>&);
    void work();
    juce::String virtualOperation(const juce::File&, const Job&);
    void mount(const d20::FloppyState&, const d20::FloppyState* expected = nullptr);
    void ejectMounted();
    std::shared_ptr<const std::vector<d20::Byte>> capturePhysical(const juce::File&, int, juce::String* captureName = nullptr);
    void commitPhysical(const juce::File&, const d20::FloppyState&);
    static juce::File resolve(const juce::File&);
    static juce::String invoke(const juce::File&,const juce::StringArray&,int timeout=10000, const std::function<bool()>& cancelled = {});
    static std::shared_ptr<const std::vector<d20::Byte>> readImage(const juce::File&);
    static juce::String hash(const std::vector<d20::Byte>&);
    void writeImage(const juce::File&,const std::vector<d20::Byte>&,bool replace);
    using NativeHashes=std::map<juce::String,juce::String>;
    void mirror(const juce::File&,const juce::File&,const std::vector<d20::Byte>&,const NativeHashes* acceptedEdits=nullptr);
    void refreshImage(const juce::File&,const Job&);
    static void exportImage(const juce::File&,const juce::File&,const juce::File&,std::function<bool()> cancelled={});
    d20::HostSession& session;
    const juce::File shutdownRecoveryFolder;
    mutable std::mutex mutex;std::condition_variable wake;std::deque<Job> jobs;
    View current;
    bool physicalWriteReserved = false; // protected by mutex until completion
    std::shared_ptr<const std::vector<d20::Byte>> recoveryImage;
    std::atomic<bool> quitting{false};
    std::thread worker;
};
