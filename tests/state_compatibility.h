#pragma once
namespace compatibility {
using Host=juce::AudioProcessor;
using Bytes=juce::MemoryBlock;

std::unique_ptr<D20Processor> make(Host::WrapperType type) {
    Host::setTypeOfNextNewPlugin(type);
    const juce::ScopeGuard reset{[]{Host::setTypeOfNextNewPlugin(Host::wrapperType_Undefined);}};
    return std::make_unique<D20Processor>();
}

Bytes fixture(const juce::File& root,const juce::String& name) {
    const auto text=root.getChildFile(name+".b64").loadFileAsString().removeCharacters("\r\n");
    juce::MemoryOutputStream out;
    check(text.isNotEmpty() && juce::Base64::convertFromBase64(out,text),"missing or damaged historical input");
    return out.getMemoryBlock();
}

void verify(const d20::SessionState& s,bool edits,bool dated,bool disk,bool user=false) {
    check(s.masterVolume==371 && s.savedAtMs==(dated ? 1700000000123LL : 0),"volume or date changed");
    check(s.firmwareFolder==(user?"":"/D20-Missing/firmware") &&
          s.presetFolder==(user?"":"/D20-Missing/presets"),"folder migration");
    check(s.battery && s.battery->size()==32768 && bool(s.edits)==edits,"sound memory layout");
    for (size_t i=0;i<32768;++i) check((*s.battery)[i]==d20::Byte(i*7+3),"battery byte");
    if (edits) {
        check(s.edits->bytes.size()==2048,"edit layout");
        for (size_t i=0;i<2048;++i) check(s.edits->bytes[i]==d20::Byte(i*11+5),"temporary edit byte");
    }
    check(bool(s.floppy)==disk,"media presence");
    if (disk) {
        const auto& f=*s.floppy;
        check(f.image && f.image->size()==239616 && f.writeProtected && !f.externalLinked &&
              !f.link && f.path=="/D20-Missing/test.img","restored disk must be private");
        for (size_t i=0;i<239616;++i) check(f.image->at(i)==d20::Byte(i*13+9),"disk byte");
    }
}

void wait(D20Processor& p) {
    for (int i=0;i<2000 && p.session.view().busy;++i) juce::Thread::sleep(5);
    check(!p.session.view().busy,"restore timed out");
}
Bytes save(D20Processor& p) { Bytes b; p.getStateInformation(b); return b; }
void restore(D20Processor& p,const Bytes& b) { p.setStateInformation(b.getData(),int(b.getSize())); }
d20::SessionState decode(const Bytes& b) {return d20::decodeState(b.getData(),int(b.getSize()));}

void identity(D20Processor& p) {
    static_assert(JucePlugin_ManufacturerCode==0x526d6964 && JucePlugin_PluginCode==0x44747765);
    check(p.getParameters().isEmpty() && p.getNumPrograms()==1,"automation or program order changed");
    check(p.acceptsMidi() && p.producesMidi() && !p.isMidiEffect(),"MIDI contract changed");
    check(!p.getBusCount(true) && p.getBusCount(false)==1 && p.getBus(false,0)->getName()=="Output","bus order");
    auto layout=p.getBusesLayout();
    using Set=juce::AudioChannelSet;
    check(layout.getMainOutputChannelSet()==Set::stereo() && p.isBusesLayoutSupported(layout),"stereo layout");
    for (const auto& set:{Set::disabled(),Set::mono(),Set::create5point1()}) {
        layout.outputBuses.set(0,set);
        check(!p.isBusesLayoutSupported(layout),"non-stereo output accepted");
    }
}

void hostRecovery(Host::WrapperType type,const Bytes& bank) {
    auto p=make(type);
    identity(*p);
    restore(*p,bank);
    check(save(*p)==bank,"immediate host save lost state");
    wait(*p);
    check(p->unresolvedState() && save(*p)==bank && !p->session.view().romLoadError.empty(),"missing ROM protection");
    auto future=juce::String::fromUTF8(static_cast<const char*>(bank.getData()),int(bank.getSize()))
                    .replace("version=\"1\"","version=\"9\"");
    Bytes unknown(future.toRawUTF8(),future.getNumBytesAsUTF8());
    const auto old=p->unresolvedState();
    restore(*p,unknown);
    check(save(*p)==unknown && !p->discardState(old),"future state or stale confirmation");
    Bytes damaged(bank.getData(),bank.getSize()/2);
    restore(*p,damaged);
    check(save(*p)==damaged && !p->discardState(0),"corrupt project replaced");
    restore(*p,Bytes(d20::stateLimit+1,true));
    check(save(*p).getSize()==0 && p->unresolvedState(),"oversized host data copied");
    check(p->discardState(p->unresolvedState()) && !p->unresolvedState(),"explicit discard failed");
    restore(*p,bank);
    p->session.cancelRomLoad();
    wait(*p);
    check(save(*p)==bank && p->unresolvedState(),"cancelled restore lost recovery");
}

void standalone(const juce::File& root,const juce::String& prefix) {
    auto p=make(Host::wrapperType_Standalone);
    const auto resume=fixture(root,prefix+"resume.txt");
    const auto text=juce::String::fromUTF8(static_cast<const char*>(resume.getData()),int(resume.getSize()));
    juce::PropertySet prefs;
    prefs.setValue("filterState",text);
    d20::restoreResume(*p,text);
    check(!d20::saveResume(*p,prefs),"pending resume overwritten");
    wait(*p);
    check(save(*p)==fixture(root,prefix+"file.xml") && !d20::canReset(*p) && !d20::saveResume(*p,prefs)
          && prefs.getValue("filterState")==text,"failed resume overwritten");
    check(p->discardState(p->unresolvedState()) && d20::canReset(*p),"standalone discard");
    for (auto broken:{"9999999999.X","3.!!!!","1.A"}) {
        auto bad=make(Host::wrapperType_Standalone);
        prefs.setValue("filterState",broken);
        d20::restoreResume(*bad,broken);
        wait(*bad);
        check(!d20::saveResume(*bad,prefs) && prefs.getValue("filterState")==broken,"invalid resume replaced");
    }
    TemporaryFolder temp;
    auto file=temp.folder.getChildFile("example.d20state");
    const auto source=fixture(root,prefix+"file.xml");
    Bytes bytes;
    check(file.replaceWithData(source.getData(),source.getSize()) && d20::readStateFile(file,bytes)
          && bytes==source,"manual state read");
    auto manual=make(Host::wrapperType_Standalone);
    wait(*manual);
    auto previous=manual->session.savedState();
    auto editor=std::unique_ptr<juce::AudioProcessorEditor>(manual->createEditor());
    auto& ui=dynamic_cast<D20Editor&>(*editor);
    manual->sysexInputId="PRIVATE_SENTINEL";
    manual->sysexOutputId="PRIVATE_SENTINEL";
    manual->session.reportError("PRIVATE_SENTINEL");
    manual->session.sysexAssemblyError("PRIVATE_SENTINEL");
    D20DialogTest::startup(ui);
    manual->session.resetSysexInput();
    d20::loadStandaloneStateFile(*manual,bytes,file);
    for(int n=0;n<12;++n) D20DialogTest::startup(ui);
    wait(*manual);
    D20DialogTest::startup(ui);
    check(manual->unresolvedState() && !decode(save(*manual)).battery,"manual failure saved the candidate");
    check(previous==manual->session.savedState() && !manual->session.view().romLoadError.empty(),"failed file changed sound");
    check(manual->discardState(manual->unresolvedState()),"cancel manual retry");
    const auto retained=prefs.getValue("filterState");
    check(!d20::saveResume(*manual,prefs) && prefs.getValue("filterState")==retained,
          "unavailable engine overwrote existing resume");
    prefs.removeValue("filterState");
    check(d20::saveResume(*manual,prefs),"valid standalone save blocked");
    Bytes resaved;
    check(resaved.fromBase64Encoding(prefs.getValue("filterState")) && decode(resaved).savedAtMs>0,
          "standalone timestamp lost");
    auto loaded=make(Host::wrapperType_Standalone);
    wait(*loaded);
    auto rom=std::make_shared<d20::Firmware>(defaultTests::synthetic({}));
    check(loaded->session.submit(d20::HostSession::Action::Load,rom),"resume fixture load");
    wait(*loaded);
    check(loaded->session.view().loaded,"resume fixture boot");
    auto protectedValue=prefs.getValue("filterState");
    const auto before=loaded->session.resumeTicket(true);
    check(before.has_value(),"no quiet resume ticket");
    loaded->session.partialSysex(4);
    check(!d20::saveResume(*loaded,prefs),"partial SysEx auto-saved");
    loaded->session.sysexAssemblyError("interrupted");
    check(!d20::saveResume(*loaded,prefs) && prefs.getValue("filterState")==protectedValue,
          "interrupted SysEx replaced resume");
    loaded->session.resetSysexInput();
    for(int retry=0;retry<200 && !loaded->session.resumeTicket(true);++retry)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    check(before!=loaded->session.resumeTicket(true) && d20::saveResume(*loaded,prefs),"resume after reset");
    Bytes huge(d20::stateLimit+1,true);
    check(file.replaceWithData(huge.getData(),huge.getSize()) && !d20::readStateFile(file,bytes),"oversized manual import");
}

// Separate callbacks restore distinct sessions while each worker is loading.
// Both successful and failed candidates must remain local to their processor.
void parallelRecovery(const Bytes& initial) {
    std::vector<std::unique_ptr<D20Processor>> processors;
    std::vector<Bytes> inputs;
    for(unsigned n=0;n<4;++n) {
        processors.push_back(make(n%2?Host::wrapperType_VST3:Host::wrapperType_AudioUnit));
        auto state=defaultTests::pattern(227+n);
        state.firmwareFolder="/D20-Missing/"+std::to_string(n);
        state.presetFolder="/D20-Missing/presets";
        inputs.push_back(d20::encodeState(state));
    }
    std::promise<void> start;
    auto gate=start.get_future().share();
    std::vector<std::future<void>> tasks;
    for (size_t i=0;i<processors.size();++i) {
        tasks.emplace_back(std::async(std::launch::async,[&,i,gate] {
            gate.wait();
            auto& p=*processors[i];
            for (int n=0;n<3;++n) {
                const auto& bytes=inputs[(i+size_t(n))%inputs.size()];
                restore(p,bytes);
                check(save(p)==bytes,"restore race returned another instance's sound");
                wait(p);
                check(p.unresolvedState() && save(p)==bytes,"failed restore lost original bytes");
            }
        }));
    }
    start.set_value();
    for(auto& task:tasks) task.get();
    for(size_t i=0;i<processors.size();++i) {
        auto& p=*processors[i];
        const auto& latest=inputs[(i+2)%inputs.size()];
        check(save(p)==latest,"another processor changed recovery");
        const auto previous=p.unresolvedState();
        restore(p,initial);
        wait(p);
        check(!p.unresolvedState() && save(p)==initial && !p.discardState(previous),
              "successful restore kept stale recovery");
    }
}

void interruptedRelink() {
    struct Barrier {
        std::promise<void> entered,finished;
        std::promise<void> release;
    };
    auto barrier=std::make_shared<Barrier>();
    auto loader=[barrier](const d20::SessionState& candidate) {
        if(candidate.firmwareFolder=="original") return defaultTests::synthetic(candidate);
        barrier->entered.set_value();
        barrier->release.get_future().wait_for(std::chrono::seconds(8));
        barrier->finished.set_value();
        return defaultTests::synthetic(candidate);
    };
    using Session=d20::HostSession;
    using Action=Session::Action;
    auto host=std::make_unique<Session>(loader);
    auto original=std::make_shared<d20::SessionState>(defaultTests::pattern(417));
    original->firmwareFolder="original";
    check(host->submit(Action::Restore,{},original),"initial restore rejected");
    for(int i=0;i<2000 && host->view().busy;++i) juce::Thread::sleep(5);
    check(host->restoreApplied(original),"initial state not applied");
    auto replacement=std::make_shared<d20::SessionState>(defaultTests::pattern(819));
    replacement->firmwareFolder="blocked";
    check(host->submit(Action::Relink,{},replacement),"relink rejected");
    using namespace std::chrono;
    check(barrier->entered.get_future().wait_for(seconds(3))==std::future_status::ready,"loader never blocked");
    const auto preserved=host->savedState();
    check(!host->restoreApplied(replacement),"premature relink publication");
    const auto before=steady_clock::now();
    host.reset();
    const auto elapsed=steady_clock::now()-before;
    barrier->release.set_value();
    check(barrier->finished.get_future().wait_for(seconds(3))==std::future_status::ready &&
          elapsed<seconds(3),"close waited for blocked ROM reader");
    defaultTests::sameSounds(*original,*preserved);
}

void interruptedResume(const Bytes& bank) {
    TemporaryFolder temp;
    const auto settings=temp.folder.getChildFile("session.settings");
    juce::PropertiesFile::Options options;
    options.storageFormat=juce::PropertiesFile::storeAsXML;
    options.millisecondsBeforeSaving=-1;
    const auto encoded=bank.toBase64Encoding();
    {
        juce::PropertiesFile prefs(settings,options);
        prefs.setValue("filterState",encoded);
        prefs.setValue("audioDevice","preserve");
        check(prefs.save(),"standalone settings write");
        auto p=make(Host::wrapperType_Standalone);
        d20::restoreResume(*p,prefs.getValue("filterState"));
        const auto request=p->unresolvedState();
        p->session.cancelRomLoad();
        check(request && !d20::saveResume(*p,prefs),"interrupted resume replaced settings");
        wait(*p);
        check(p->loadFolders(temp.folder,temp.folder),"missing ROM retry rejected");
        wait(*p);
        check(!p->discardState(request) && save(*p)==bank && !d20::saveResume(*p,prefs),
              "stale confirmation or retry replaced recovery");
    }
    juce::PropertiesFile reopened(settings,options);
    check(reopened.getValue("filterState")==encoded && reopened.getValue("audioDevice")=="preserve",
          "standalone close lost previous settings");
}

void run(const juce::File& root) {
    const auto initial=fixture(root,"battery/initial.xml");
    parallelRecovery(initial);
    interruptedRelink();
    interruptedResume(fixture(root,"edits/bank.xml"));
    auto empty=decode(initial);
    check(!empty.battery && !empty.edits && !empty.floppy && empty.masterVolume==1023 &&
          empty.firmwareFolder.empty() && empty.presetFolder.empty() && !empty.savedAtMs,"initial state changed");
    check(d20::encodeState(empty)==initial,"initial writer changed");
    for (juce::String field:{"floppyPath='orphan'","savedAtMs='bad'","futureData='extra'"}) {
        const auto xml="<D20Session version='1' profile='AB1.12-C1.11' "+field+"/>";
        bool rejected=false;
        try { (void)d20::decodeState(xml.toRawUTF8(),int(xml.getNumBytesAsUTF8())); }
        catch (const std::runtime_error&) { rejected=true; }
        check(rejected,"incomplete or unknown v1 field accepted");
    }
    for (bool edits:{false,true}) {
        juce::String prefix=edits?"edits/":"battery/";
        for (juce::String name:{"bank.xml","file.xml","disk.xml"}) {
            const auto bytes=fixture(root,prefix+name);
            const auto state=decode(bytes);
            verify(state,edits,name!="bank.xml",name=="disk.xml");
            verify(decode(d20::encodeState(state)),edits,name!="bank.xml",name=="disk.xml");
        }
        standalone(root,prefix);
    }
    for (auto type:{Host::wrapperType_VST3,Host::wrapperType_AudioUnit})
        hostRecovery(type,fixture(root,"edits/bank.xml"));
    TemporaryFolder temp;
    auto file=temp.folder.getChildFile("test.defaultstate");
    auto data=fixture(root,"edits/user.bin");
    d20::SessionState user;
    check(file.replaceWithData(data.getData(),data.getSize()) && d20::startup::read(file,user).enabled,"historical default");
    verify(user,true,true,false,true);
    check(d20::startup::write(file,user,false).isEmpty(),"save default");
    const auto info=d20::startup::read(file,user);
    check(info.valid && !info.enabled,"default enable bit");
    verify(user,true,true,false,true);
    static_cast<char*>(data.getData())[0]^=1;
    check(file.replaceWithData(data.getData(),data.getSize()) && !d20::startup::read(file,user).valid,"default checksum");
    std::cout<<"PASS: D-20 historical states, memory, media, defaults, routing and recovery.\n";
}
}
