// Synthetic firmware loops and private, per-test settings. No external ROMs.
namespace defaultTests {
State pattern(unsigned seed) {
    State state;
    state.savedAtMs=1796234491000;
    state.masterVolume=seed;
    auto ram=std::make_shared<d20::BatteryRam>();
    auto parts=std::make_shared<d20::SoundEdits>();
    for (size_t n=0;n<ram->size();++n) (*ram)[n]=d20::Byte((n*31+seed+n/127)%256);
    for (size_t n=0;n<parts->bytes.size();++n) parts->bytes[n]=d20::Byte((n*7+seed+n/97)%128);
    state.battery=ram;
    state.edits=parts;
    return state;
}

void sameSounds(const State& expected,const State& actual) {
    check(actual.battery && *expected.battery==*actual.battery,"battery memory differs");
    check(actual.edits && expected.edits->bytes==actual.edits->bytes,"temporary parts differ");
    check(expected.masterVolume==actual.masterVolume,"volume differs");
}

void writerFailures() {
    const auto a=pattern(113), b=pattern(771);
    check(write(path(),a,true).isEmpty(),"initial default write");
    const auto hash=juce::SHA256(path());
    auto other=make(Host::wrapperType_VST3);
    {
        Writer lock;
        check(lock.acquired,"could not claim writer");
        auto competing=std::async(std::launch::async,[&]{
            return other->changeDefault(Action::disable).isNotEmpty() &&
                   other->changeDefault(Action::clear,true).isNotEmpty();
        });
        check(competing.get() && hash==juce::SHA256(path()),"contending writer succeeded");
        State current;
        applyStartup(current);
        sameSounds(a,current);
    }
    change(*other,Action::disable);
    State untouched;
    applyStartup(untouched);
    check(!untouched.battery && path().exists(),"disable removed default or still applied it");
    change(*other,Action::enable);
    // Race independent readers against atomic publication. Each complete
    // snapshot must match exactly one generation, including its gain.
    auto writer=std::async(std::launch::async,[&]{
        for (unsigned i=0;i<12;++i)
            if (write(path(),i%2?a:b,true).isNotEmpty()) return false;
        return true;
    });
    for (int n=0;n<20;++n) {
        State seen;
        check(read(path(),seen).enabled,"reader observed a partial generation");
        sameSounds(seen.masterVolume==113?a:b,seen);
    }
    check(writer.get(),"atomic writer failed");
    auto invalid=b;
    invalid.firmwareFolder="/unexpected";
    check(write(path(),invalid,true).isNotEmpty() && hash==juce::SHA256(path()),"foreign paths replaced default");
    const auto obstruction=folder().getChildFile("regular-file");
    check(obstruction.replaceWithText("blocked") &&
          write(obstruction.getChildFile("inaccessible"),b,true).isNotEmpty(),"invalid directory accepted");
    const auto partial=folder().getChildFile("abandoned.tmp");
    check(partial.replaceWithText("truncated"),"interrupted writer fixture");
    State recovered;
    check(read(path(),recovered).enabled,"recovery failed");
    sameSounds(a,recovered);
}

d20::Firmware synthetic(const State&) {
    d20::Firmware f;
    f.main[0x2080]=0x27; f.main[0x2081]=0xfe;
    f.sequencer[0]=0x18; f.sequencer[1]=0xfe;
    return f;
}

void startupRace() {
    using Session=d20::HostSession;
    using Command=Session::Action;
    std::promise<void> captured,release;
    auto gate=release.get_future();
    Session host(synthetic,{},10000,[]{
        State s; s.firmwareFolder=s.presetFolder="/synthetic";return s;
    },{},nullptr,[&](State& s){
        applyStartup(s);
        captured.set_value();
        gate.wait_for(std::chrono::seconds(5));
    });
    check(host.submit(Command::Defaults),"startup failed");
    check(captured.get_future().wait_for(std::chrono::seconds(5))==std::future_status::ready,"startup stalled");
    auto latest=std::make_shared<State>(pattern(333));
    latest->firmwareFolder=latest->presetFolder="/synthetic";
    auto previous=std::make_shared<State>(*latest);
    previous->masterVolume=17;
    check(host.submit(Command::Restore,{},previous) && host.submit(Command::Restore,{},latest),"restore queue failed");
    check(host.savedState()==latest && !host.soundSnapshot(),"unstable project exposed during startup");
    const auto bytes=d20::encodeState(*host.savedState());
    auto clone=d20::decodeState(bytes.getData(),int(bytes.getSize()));
    sameSounds(*latest,clone);
    check(path().deleteFile(),"clear during startup");
    release.set_value();
    for(int n=0;n<10000 && host.view().busy;++n) juce::Thread::sleep(2);
    const auto v=host.view();
    check(v.loaded && !v.busy && v.previousStateTime==latest->savedAtMs && v.romLoadError.empty(),
          "late startup replaced project");
    sameSounds(*latest,*host.savedState());
}

void configLifecycle() {
    auto p=make(Host::wrapperType_AudioUnit);
    auto other=make(Host::wrapperType_VST3);
    auto editor=std::unique_ptr<juce::AudioProcessorEditor>(p->createEditor());
    auto& ui=dynamic_cast<D20Editor&>(*editor);
    auto* menu=dynamic_cast<juce::TextButton*>(ui.findChildWithID("menu.config"));
    auto* overlay=dynamic_cast<SettingsOverlay*>(ui.findChildWithID("settings.dialog"));
    check(menu && overlay,"config unavailable");
    menu->onClick();
    auto* mode=dynamic_cast<juce::ComboBox*>(overlay->page(0).findChildWithID("default.mode"));
    check(mode && !mode->isEnabled() && !overlay->page(0).findChildWithID("default.standalone"),"empty AU config");
    overlay->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    check(write(path(),pattern(88),true).isEmpty(),"other instance default");
    change(*other,Action::disable);
    menu->onClick();
    check(mode->getSelectedId()==1,"stale mode after reopening");
    change(*other,Action::enable);
    const auto hash=juce::SHA256(path());
    const auto before=p->session.savedState();
    for(auto action:{Action::save,Action::restore,Action::clear}) {
        D20DialogTest::response(ui,action)(0);
        check(hash==juce::SHA256(path()) && p->session.savedState()==before,"cancel changed state");
    }
    check(mode->getSelectedId()==2,"refresh missed change in another instance");
    auto late=D20DialogTest::response(ui,Action::clear);
    editor.reset();
    late(1);
    check(hash==juce::SHA256(path()),"closed editor accepted a late confirmation");
    change(*other,Action::clear,true);
}

void routing() {
    Changes listener;
    auto p=make(Host::wrapperType_AudioUnit);
    auto& session=p->session;
    auto firmware=std::make_shared<d20::Firmware>();
    firmware->main[0x2080]=0x27; firmware->main[0x2081]=0xfe;
    installUartEcho(*firmware);
    check(session.submit(d20::HostSession::Action::Load,firmware),"route fixture");
    done(*p,1);
    p->addListener(&listener);
    // A collected host block survives two route changes. Its channel events
    // remain valid, but its old SysEx must not reappear when None returns.
    auto block=std::make_unique<d20::AudioBlock>();
    block->stream=session.startStream();
    block->generation=session.audioGeneration();
    block->sysexRoute=session.sysexRoute();
    block->ticket=1;
    block->sampleRate=48000;
    block->samples=480;
    block->end=120000;
    const auto packet=sysexPacket(0x12,{3,0,64,1,2,3,4});
    std::copy(packet.begin(),packet.end(),block->bytes.begin());
    block->byteCount=unsigned(packet.size());
    block->events[0].size=std::uint16_t(packet.size());
    block->events[1]={0,3,0,{0x90,60,95}};
    block->count=2;
    D20MidiInputTest::select(*p);
    session.partialSysex(7);
    check(p->setSysexMidiInput({}) && session.view().sysexInput.stopped,"partial switch silently continued");
    check(block->sysexRoute!=session.sysexRoute(),"stale route became current again");
    p->resetIncomingSysex();
    check(session.enqueueAudio(*block) && session.awaitOfflineAudio(1,block->generation),"stale audio failed");
    const auto seen=session.view();
    check(!seen.sysexInput.stopped && seen.machine.midiRxBytes==3 && seen.machine.midiRxReads==3,"stale SysEx leaked or note lost");
    D20MidiInputTest::notify(*p);
    check(!listener.count,"ordinary note marked project dirty");
    D20MidiInputTest::select(*p);
    check(session.receiveSysex(packet.data(),unsigned(packet.size())),"direct restart failed");
    check(p->setSysexMidiInput({}) && session.view().sysexInput.stopped,"queued switch silently continued");
    p->resetIncomingSysex();
    check(!session.view().sysexInput.stopped && !session.view().sysexInput.queuedFrames,"queue reset failed");
    p->removeListener(&listener);
}

void regressions() {
    routing();
    writerFailures();
    startupRace();
    configLifecycle();
    std::cout<<"PASS: writer contention, storage recovery, startup race, complete memory and Config callbacks.\n";
}
}
