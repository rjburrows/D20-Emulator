// All storage is beside the isolated D20_TEST_ROM_LOCATIONS fixture.
namespace defaultTests {
using namespace d20::startup;
using Host=juce::AudioProcessor;
using State=d20::SessionState;
std::unique_ptr<D20Processor> make(Host::WrapperType wrapper) {
    Host::setTypeOfNextNewPlugin(wrapper);
    auto p=std::make_unique<D20Processor>();
    Host::setTypeOfNextNewPlugin(Host::wrapperType_Undefined);
    return p;
}

void storage() {
    check(confirmation(Action::save,false).isEmpty() && confirmation(Action::save,true).startsWith("Replace") &&
          confirmation(Action::restore,true).contains("instance's current sound memory") &&
          confirmation(Action::clear,true).startsWith("Delete") && confirmation(Action::disable,true).isEmpty(),
          "confirmation policy or apostrophe");
    State sound,decoded;
    check(!read(path(),decoded).exists && resumeOnLaunch(),"unexpected default");
    sound.battery=std::make_shared<d20::BatteryRam>();
    sound.edits=std::make_shared<d20::SoundEdits>();
    sound.masterVolume=317;
    sound.savedAtMs=1796234491000;
    check(write(path(),sound,true).isEmpty() && read(path(),decoded).enabled &&
          decoded.masterVolume==317,"default round trip");
    juce::MemoryBlock original;
    check(path().loadFileAsData(original),"read default");
    auto bad=sound;
    bad.battery.reset();
    check(write(path(),bad,true).isNotEmpty() && read(path(),decoded).enabled,"failed replacement destroyed file");
    auto corrupt=original;
    corrupt[0]=0;
    auto reject=[&](const juce::MemoryBlock& bytes){
        check(path().replaceWithData(bytes.getData(),bytes.getSize()),"corrupt fixture");
        const auto info=read(path(),decoded);
        check(info.exists && !info.valid && !info.enabled,"accepted damaged default");
    };
    reject(corrupt);
    reject(juce::MemoryBlock(original.getData(),original.getSize()/2));
    reject(juce::MemoryBlock(65537,true));
    auto wrong=original;
    auto* begin=static_cast<char*>(wrong.getData());
    const std::string profile="AB1.12-C1.11";
    auto* pos=std::search(begin,begin+wrong.getSize(),profile.begin(),profile.end());
    check(pos!=begin+wrong.getSize(),"profile missing");
    pos[5]='9';
    const auto hash=juce::SHA256(begin,wrong.getSize()-32).getRawData();
    std::memcpy(begin+wrong.getSize()-32,hash.getData(),32);
    reject(wrong);
    auto p=make(Host::wrapperType_VST3);
    check(p->changeDefault(Action::save).isNotEmpty(),"saved before boot");
    check(p->changeDefault(Action::clear).isNotEmpty() && path().exists(),"cleared without confirmation");
    check(p->changeDefault(Action::clear,true).isEmpty() && !path().exists(),"damaged default not cleared");
    std::cout<<"PASS: default storage bounds, hash, firmware, failed replacement and clear guards.\n";
}

void config(D20Processor& p,bool valid,bool damaged=false) {
    const auto output=juce::SystemStats::getEnvironmentVariable("D20_DEFAULT_SCREENSHOTS",{});
    const bool standalone=p.wrapperType==Host::wrapperType_Standalone;
    for (unsigned zoom=75;zoom<=250;zoom+=25) {
        p.editorZoom=zoom;
        std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
        auto* button=dynamic_cast<juce::TextButton*>(editor->findChildWithID("menu.config"));
        button->onClick();
        auto* overlay=dynamic_cast<SettingsOverlay*>(editor->findChildWithID("settings.dialog"));
        auto& page=overlay->page(0);
        auto enabled=[&](const char* id){
            auto* c=page.findChildWithID(id);
            check(c && page.getLocalBounds().contains(c->getBounds()),id);
            return c->isEnabled();
        };
        auto* footer=dynamic_cast<juce::Label*>(editor->findChildWithID("panel.status"));
        const auto provenance=p.session.view().startup;
        check(footer && footer->getText().contains(provenance==State::Startup::user ? "Loaded User Default"
            : damaged ? "invalid user default" : "Initialised Memory"),"default status");
        check(enabled("default.restore")==valid && enabled("default.mode")==valid &&
              enabled("default.clear")==(valid||damaged) && enabled("default.save")==p.session.view().loaded,
              "default controls inconsistent");
        check(bool(page.findChildWithID("default.standalone"))==standalone,"launch setting leaked");
        if (standalone && valid && output.isNotEmpty()) {
            auto image=editor->createComponentSnapshot(editor->getLocalBounds());
            auto stream=juce::File(output).getChildFile(juce::String(zoom)+".png").createOutputStream();
            check(stream && juce::PNGImageFormat().writeImageToStream(image,*stream),"default screenshot");
        }
    }
    p.editorZoom=100;
}

auto ready(D20Processor& p) {
    for (int n=0;n<10000;++n) {
        auto v=p.session.view();
        if (!v.busy && v.loaded) return v;
        check(v.romLoadError.empty(),v.romLoadError.c_str());
        juce::Thread::sleep(2);
    }
    throw std::runtime_error("startup timeout");
}
void change(D20Processor& p,Action action,bool confirmed=false) {
    const auto error=p.changeDefault(action,confirmed);
    check(error.isEmpty(),error.toRawUTF8());
}
struct Changes final : juce::AudioProcessorListener {
    unsigned count=0;
    void audioProcessorParameterChanged(juce::AudioProcessor*,int,float) override {}
    void audioProcessorChanged(juce::AudioProcessor*,const ChangeDetails& details) override {
        if (details.nonParameterStateChanged) ++count;
    }
};

void native(const juce::File& firmware,const juce::File& presets) {
    State folders;
    folders.firmwareFolder=firmware.getFullPathName().toStdString();
    folders.presetFolder=presets.getFullPathName().toStdString();
    d20::saveRomLocations(folders);
    auto first=make(Host::wrapperType_Standalone);
    check(ready(*first).machine.factoryInitializations==1,"initial memory");
    config(*first,false);
    const auto tone=sysexPacket(0x12,{8,0,0,'D','E','F','A','U','L','T',' ','0','1'});
    auto play=[](D20Processor& p,const auto& packet){
        p.setNonRealtime(true);
        p.prepareToPlay(48000,480);
        juce::AudioBuffer<float> audio(2,480);
        juce::MidiBuffer midi;
        midi.addEvent(packet.data(),int(packet.size()),0);
        for(int n=0;n<100;++n){p.processBlock(audio,midi);midi.clear();}
        p.releaseResources();
    };
    play(*first,tone);
    for (auto* name:{"bank2","number3"}) {
        const auto* key=d20::panelBinding(name);
        const auto count=first->session.view().completed;
        check(key && first->session.tapPanel(key->row,key->column),"select startup sound");
        done(*first,unsigned(count+1));
    }
    play(*first,sysexPacket(0x11,{8,0,0,0,0,10}));
    const auto selected=first->session.view().machine.lcd.row(1);
    std::cout<<"Selected "<<selected<<std::endl;
    check(selected.find("ElecOrgan3")!=std::string::npos,"panel selection");
    check(first->session.setMasterVolume(413),"volume");
    done(*first,3);
    auto blocked=first->session.view();
    blocked.queuedSysexFiles=1;
    check(!first->defaultReady(blocked),"save during queued file");
    blocked.queuedSysexFiles=0;
    blocked.sysexInput.inFlight=true;
    check(!first->defaultReady(blocked),"save during UART drain");
    change(*first,Action::save);
    config(*first,true);
    const auto saved=first->session.savedState();
    const auto originalHash=juce::SHA256(path());
    check(first->changeDefault(Action::save).isNotEmpty() && originalHash==juce::SHA256(path()),
          "cancelled replacement changed the original");
    check(first->changeDefault(Action::restore).isNotEmpty(),"no restore prompt");
    auto rejected=make(Host::wrapperType_AudioUnit);
    rejected->setStateInformation("bad",3);
    for (int n=0;n<5000 && rejected->session.view().busy;++n) juce::Thread::sleep(2);
    check(!rejected->session.view().loaded && !rejected->session.view().romLoadError.empty(),
          "malformed project silently loaded default");
    auto au=make(Host::wrapperType_AudioUnit);
    auto v=ready(*au);
    check(v.startup==State::Startup::user && v.masterVolume==413 && !v.machine.factoryInitializations &&
          au->session.savedState()->edits->bytes==saved->edits->bytes,"standalone to AU");
    std::cout<<"After startup "<<v.machine.lcd.row(1)<<std::endl;
    check(v.machine.lcd.row(1)==selected,"lost startup selection");
    config(*au,true);
    play(*au,sysexPacket(0x11,{8,0,0,0,0,10}));
    check(au->session.capturedSysex()==tone,"firmware default readback");
    juce::MemoryBlock project;
    au->getStateInformation(project);
    auto volume=[](D20Processor& p,unsigned value){
        const auto count=p.session.view().completed;
        check(p.session.setMasterVolume(value),"set volume");
        check(done(p,unsigned(count+1)).masterVolume==value,"volume update");
    };
    volume(*au,512);
    change(*au,Action::save,true);
    auto vst=make(Host::wrapperType_VST3);
    check(ready(*vst).masterVolume==512 && ready(*first).masterVolume==413,"AU to VST3 or isolation");
    volume(*vst,619);
    change(*vst,Action::save,true);
    check(vst->session.view().masterVolume==619,"save changed live gain");
    auto restore=[&](D20Processor& p){p.setStateInformation(project.getData(),int(project.getSize()));};
    auto isolated=make(Host::wrapperType_Standalone);
    check(ready(*isolated).masterVolume==619,"no previous session fallback");
    auto resume=make(Host::wrapperType_Standalone);
    restore(*resume);
    check(done(*resume,1).masterVolume==413,"standalone resume");
    check(setResumeOnLaunch(false),"standalone preference");
    auto fresh=make(Host::wrapperType_Standalone);
    restore(*fresh);
    check(ready(*fresh).masterVolume==619,"VST3 to standalone");
    fresh->restoreState(project.getData(),int(project.getSize()),"Manual.d20state");
    check(done(*fresh,1).masterVolume==413 && fresh->session.view().previousStateFile=="Manual.d20state","explicit file");
    auto host=make(Host::wrapperType_AudioUnit);
    restore(*host);
    juce::MemoryBlock pending;
    host->getStateInformation(pending);
    check(pending==project,"host save during startup lost project");
    check(done(*host,1).masterVolume==413 && host->session.view().previousStateTime.has_value(),"DAW priority");
    auto lost=*saved;
    lost.firmwareFolder="/missing/D20";
    auto unavailable=d20::encodeState(lost);
    host->setStateInformation(unavailable.getData(),int(unavailable.getSize()));
    check(!done(*host,2).loaded && host->session.savedState()->firmwareFolder==lost.firmwareFolder,"failed project lost");
    juce::MemoryBlock retained;
    host->getStateInformation(retained);
    check(host->unresolvedState() && retained==unavailable,"unresolved host data lost");
    check(host->loadFolders(juce::File(saved->firmwareFolder),juce::File(saved->presetFolder)),"relink not queued");
    check(done(*host,3).loaded && !host->unresolvedState() &&
          host->session.savedState()->edits->bytes==saved->edits->bytes,"relink lost temporary edits");
    const auto workingFile=fresh->session.savedState();
    fresh->restoreState(unavailable.getData(),int(unavailable.getSize()),"Missing.d20state");
    const auto afterFailure=done(*fresh,2);
    check(afterFailure.loaded && !afterFailure.romLoadError.empty() &&
          fresh->session.savedState()->battery==workingFile->battery &&
          fresh->session.savedState()->edits==workingFile->edits &&
          afterFailure.masterVolume==workingFile->masterVolume,"failed import replaced live instrument");
    check(fresh->unresolvedState() && fresh->loadFolders(firmware,presets),"manual relink rejected");
    check(done(*fresh,3).loaded && !fresh->unresolvedState() &&
          fresh->session.savedState()->edits->bytes==saved->edits->bytes,"manual relink lost edits");
    change(*au,Action::disable);
    auto initialized=make(Host::wrapperType_Standalone);
    restore(*initialized);
    check(ready(*initialized).masterVolume==1023,"initialised standalone launch");
    Changes listener;
    auto blank=make(Host::wrapperType_VST3);
    check(ready(*blank).masterVolume==1023,"disabled default");
    const auto image=std::make_shared<const std::vector<d20::Byte>>(d20::FloppyController::imageSize,0xe5);
    std::future<std::string> mounted;
    check(blank->session.insertFloppy({image,"private.img",true,false,{}},nullptr,&mounted) &&
          mounted.wait_for(std::chrono::seconds(10))==std::future_status::ready && mounted.get().empty(),
          "private default floppy fixture");
    const auto checkpoint=blank->session.view().completed;
    const auto revision=blank->session.soundRevision();
    blank->addListener(&listener);
    change(*blank,Action::restore,true);
    check(done(*blank,unsigned(checkpoint+1)).masterVolume==619,"manual disabled restore");
    const auto media=blank->session.savedState()->floppy;
    check(media && media->writeProtected && media->path=="private.img" && *media->image==*image,
          "manual restore changed floppy");
    check(blank->session.soundRevision()>revision,"manual restore lost host notification");
    D20MidiInputTest::notify(*blank);
    D20MidiInputTest::notify(*blank);
    check(listener.count==1,"restore notification missing or duplicated");
    const auto* key=d20::panelBinding("number2");
    check(key && blank->session.tapPanel(key->row,key->column),"panel notification tap");
    done(*blank,unsigned(checkpoint+2));
    play(*blank,sysexPacket(0x11,{8,0,0,0,0,10}));
    D20MidiInputTest::notify(*blank);
    blank->removeListener(&listener);
    check(listener.count==2,"panel edit did not notify host");
    change(*au,Action::enable);
    // An explicit restore revalidates ROMs transactionally, without changing
    // the running machine when the configured firmware disappears.
    const auto working=blank->session.savedState();
    auto missing=*working;
    missing.firmwareFolder="/missing/D20";
    const auto before=blank->session.view().completed;
    missing.manualDefault=true;
    check(blank->session.submit(d20::HostSession::Action::Relink,{},std::make_shared<State>(missing)),"manual restore fixture");
    check(!done(*blank,unsigned(before+1)).romLoadError.empty() &&
          blank->session.savedState()->battery==working->battery,"failed default discarded sounds");
    check(path().replaceWithText("invalid"),"damage fixture");
    auto damaged=make(Host::wrapperType_AudioUnit);
    check(ready(*damaged).startup==State::Startup::invalid,"invalid fallback");
    config(*damaged,false,true);
    check(blank->changeDefault(Action::restore,true).isNotEmpty() && ready(*blank).masterVolume==619,"invalid restore replaced state");
    change(*au,Action::save,true);
    change(*blank,Action::clear,true);
    check(!path().exists() && ready(*blank).masterVolume==619 && ready(*au).masterVolume==512,"clear isolation");
    check(setResumeOnLaunch(true),"reset fixture preference");
    std::cout<<"PASS: D-20 startup defaults across three wrappers, firmware RQ1, launch and project precedence.\n";
}
}
