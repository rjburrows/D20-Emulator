#include "UserDefault.h"
#include "RomLoader.h"
#include "PluginProcessor.h"

#include "DefaultWriter.h"
namespace d20::startup {
juce::File folder() { return romLocationFile().getSiblingFile("Defaults"); }
juce::File path() { return folder().getChildFile("D20-AB1.12-C1.11.defaultstate"); }
static juce::File marker() { return folder().getChildFile("start-with-default"); }
static juce::File extraBlock() { return folder().getChildFile("extra-audio-block"); }
bool stabilityBuffer() { return extraBlock().existsAsFile(); }
bool setStabilityBuffer(bool enabled) {
    Writer writer;
    if (!writer.acquired) return false;
    return enabled ? extraBlock().create().wasOk() : extraBlock().deleteFile();
}
bool resumeOnLaunch() { return !marker().existsAsFile(); }
bool setResumeOnLaunch(bool resume) {
    Writer writer;
    if (!writer.acquired) return false;
    return resume ? marker().deleteFile() : marker().create().wasOk();
}

// One switch byte and the existing versioned D20Session payload. Cover the
// switch, volume and timestamp as well as the codec's individual RAM hashes.
DefaultInfo read(const juce::File& file, SessionState& sound) {
    if (!file.exists()) return {};
    const DefaultInfo invalid{true};
    if (!file.existsAsFile() || file.getSize()<=0) return invalid;
    juce::FileInputStream stream(file);
    constexpr int digestSize=32, limit=64*1024;
    const auto length=stream.getTotalLength();
    if (!stream.openedOk() || length<=digestSize+1 || length>limit) return invalid;
    juce::MemoryBlock data;
    if (stream.readIntoMemoryBlock(data,limit+1)!=size_t(length) || stream.getStatus().failed()) return invalid;
    const auto* bytes=static_cast<const Byte*>(data.getData());
    const auto size=data.getSize()-digestSize;
    if (bytes[0]>1 || !juce::SHA256(bytes,size).getRawData().matches(bytes+size,digestSize)) return invalid;
    try {
        auto state=decodeState(bytes+1,int(size-1));
        if (!state.battery || !state.edits || state.savedAtMs<=0 || state.floppy ||
            !state.firmwareFolder.empty() || !state.presetFolder.empty()) return invalid;
        sound=std::move(state);
        return {true,true,bytes[0]==1,sound.savedAtMs};
    } catch (const std::exception&) { return invalid; }
}

juce::String write(const juce::File& file,const SessionState& sound,bool enabled) {
    if (file.getParentDirectory().createDirectory().failed()) return "Cannot create the user default folder.";
    juce::MemoryBlock data;
    try { data=encodeState(sound); }
    catch (const std::runtime_error& e) { return juce::String("Cannot save the user default. ")+e.what(); }
    const Byte mode=enabled ? 1 : 0;
    data.insert(&mode,1,0);
    const auto hash=juce::SHA256(data).getRawData();
    data.append(hash.getData(),hash.getSize());
    juce::TemporaryFile temp(file);
    SessionState verified;
    if (!temp.getFile().replaceWithData(data.getData(),data.getSize()) ||
        !read(temp.getFile(),verified).valid || !temp.overwriteTargetFileWithTemporary())
        return "Could not verify or replace the user default.";
    return {};
}

juce::String confirmation(Action action,bool exists) {
    juce::String question;
    if (action==Action::save && exists)
        question="Replace the shared default for this firmware with the current sound memory?";
    else if (action==Action::restore)
        question="Replace this instance's current sound memory and volume with the saved user default?";
    else if (action==Action::clear)
        question="Delete the shared default for this firmware? Existing instances and projects keep their sounds.";
    return question;
}

static void adopt(SessionState& target,const SessionState& sound) {
    target.battery=sound.battery;
    target.edits=sound.edits;
    target.masterVolume=sound.masterVolume;
    target.startup=SessionState::Startup::user;
}

void applyStartup(SessionState& selected) {
    SessionState sound;
    const auto info=read(path(),sound);
    if (info.enabled) adopt(selected,sound);
    else if (info.exists && !info.valid) selected.startup=SessionState::Startup::invalid;
}
}

bool D20Processor::defaultReady(const d20::HostSession::View& view) const {
    const auto& input=view.sysexInput;
    return view.loaded && !view.busy && !view.restoringState && !view.romLoading &&
           view.machine.fault.empty() && !view.queuedSysexFiles && !input.inFlight &&
           !input.queuedFrames && !input.partialBytes && !tools->sysexFileView().busy;
}

juce::String D20Processor::changeDefault(d20::startup::Action action,bool confirmed) {
    using namespace d20::startup;
    if ((action==Action::save || action==Action::restore) && unresolvedState())
        return "Resolve or discard the previous state in Config first.";
    const auto file=path();
    Writer writer;
    if (!writer.acquired) return "Cannot lock the user default folder. Check permissions or try again.";
    if (action==Action::clear) {
        if (!confirmed) return "Confirm clearing the user default.";
        return file.deleteFile() ? juce::String{} : "Could not clear the user default.";
    }
    d20::SessionState sound;
    if (action!=Action::save && !read(file,sound).valid) return "Save a valid user default first.";
    if (action==Action::enable || action==Action::disable) return write(file,sound,action==Action::enable);
    if (!defaultReady(session.view())) return "Wait for initialization and SysEx transfers to finish.";
    const auto current=session.soundSnapshot();
    if (!current || !current->battery || !current->edits || current->firmwareFolder.empty() ||
        current->presetFolder.empty()) return "Wait for the instrument to finish loading.";
    if (action==Action::restore) {
        if (!confirmed) return "Confirm restoring the user default.";
        auto next=std::make_shared<d20::SessionState>(*current);
        adopt(*next,sound);
        next->manualDefault=true;
        if (!session.submit(d20::HostSession::Action::Relink,{},next)) return "Cannot restore the user default now.";
        return {};
    }
    if (file.exists() && !confirmed) return "Confirm replacing the user default.";
    // Copy just the sound fields. Session media and paths stay instance-local.
    adopt(sound,*current);
    sound.savedAtMs=juce::Time::currentTimeMillis();
    return write(file,sound,true);
}
