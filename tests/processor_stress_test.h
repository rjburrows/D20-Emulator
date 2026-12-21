#pragma once

inline void reportUsage(const char* name, std::clock_t start) {
    std::cout << name << " CPU seconds " << double(std::clock()-start)/CLOCKS_PER_SEC;
#if JUCE_MAC
    mach_task_basic_info_data_t info{};
    mach_msg_type_number_t size = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                  reinterpret_cast<task_info_t>(&info), &size) == KERN_SUCCESS)
        std::cout << " resident MiB " << double(info.resident_size)/1048576.0;
#endif
    std::cout << std::endl;
}

inline void stressPlayback(D20Processor& p, int rate, int seconds=3) {
    p.setNonRealtime(true);
    p.prepareToPlay(rate,256);
    juce::AudioBuffer<float> audio(2,256);
    juce::MidiBuffer midi;
    double energy = 0;
    for (int i=0, pos=0; pos<rate*seconds; ++i) {
        const int frames = 64 << (i%3);
        audio.setSize(2,frames,false,false,true);
        midi.clear();
        if (i%100 == 0 || i%100 == 75)
            for (int key : {60,64,67})
                midi.addEvent(i%100 == 0 ? juce::MidiMessage::noteOn(1,key,juce::uint8(90))
                                         : juce::MidiMessage::noteOff(1,key),0);
        p.processBlock(audio,midi);
        for (int ch=0; ch<2; ++ch)
            for (int j=0; j<frames; ++j) {
                const double x = audio.getSample(ch,j);
                energy += x*x;
            }
        pos += frames;
    }
    const auto v = p.session.view();
    p.releaseResources();
    check(std::isfinite(energy) && energy>0.01,"stress playback silent or nonfinite");
    if (v.droppedBlocks || v.droppedMidi || v.underrunFrames || !v.machine.fault.empty())
        std::cerr<<"Dropped blocks "<<v.droppedBlocks<<" dropped MIDI "<<v.droppedMidi
                 <<" underrun frames "<<v.underrunFrames<<" fault "<<v.machine.fault
                 <<" last error "<<v.lastAudioError<<std::endl;
    check(v.machine.fault.empty() && !v.droppedBlocks && !v.droppedMidi && !v.underrunFrames,
          "stress playback fault, loss or underrun");
}

inline void processorStress(const juce::File& firmware, const juce::File& presets) {
    D20Processor source;
    check(source.loadFolders(firmware,presets),"stress ROM load rejected");
    done(source,1);
    juce::MemoryBlock state;
    source.getStateInformation(state);
    check(state.getSize()>0,"empty source state");
    auto start = std::clock();
    for (unsigned n=0; n<100; ++n) {
        juce::MemoryBlock copy;
        source.getStateInformation(copy);
        check(copy==state,"cached state changed");
        copy.fillWith(0);
    }
    reportUsage("100 state saves",start);
    std::unique_ptr<juce::AudioProcessorEditor> editor(source.createEditor());
    editor->addToDesktop(juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresKeyPresses);
    for (int mode=0; mode<3; ++mode) {
        if (mode==2) editor.reset();
        else editor->setVisible(mode==0);
        start = std::clock();
        for (int n=0; n<50; ++n) {
            juce::Timer::callPendingTimersSynchronously();
            juce::Thread::sleep(20);
        }
        reportUsage(mode==0 ? "visible" : mode==1 ? "hidden" : "closed",start);
    }
    std::vector<std::unique_ptr<D20Processor>> instances;
    for (int rate : {44100,48000,96000,48000}) {
        while (instances.size() < (rate==44100 ? 8u : 16u)) {
            auto p = std::make_unique<D20Processor>();
            for (unsigned n=1; n<=2; ++n) {
                p->setStateInformation(state.getData(),int(state.getSize()));
                const auto view = done(*p,n);
                check(view.loaded && view.audioReady && view.machine.fault.empty(),"stress restore failed");
            }
            instances.push_back(std::move(p));
        }
        std::cout << instances.size() << " instances at " << rate << " Hz " << std::flush;
        start = std::clock();
        std::vector<std::future<void>> jobs;
        for (auto& p : instances)
            jobs.push_back(std::async(std::launch::async,stressPlayback,std::ref(*p),rate,3));
        for (auto& job : jobs) job.get();
        reportUsage("playback",start);
    }
}

// Opt-in, owned-ROM test. No wall-clock assumptions about the machine running CI.
inline void processorEndurance(const juce::File& firmware,const juce::File& presets) {
    D20Processor source;
    check(source.loadFolders(firmware,presets),"endurance ROM load rejected");
    done(source,1);
    juce::MemoryBlock state;
    source.getStateInformation(state);
    const auto start=std::clock();
    for (int i=0;i<100;++i) {
        D20Processor clone;
        clone.setStateInformation(state.getData(),int(state.getSize()));
        const auto v=done(clone,1);
        check(v.loaded && v.audioReady && v.machine.fault.empty(),"clone failed to restore");
        juce::MemoryBlock restored;
        clone.getStateInformation(restored);
        check(restored==state,"warm restore changed project state");
        if (i%25==24) reportUsage("clone cycle",start);
    }
    const auto packet=sysexPacket(0x12,{8,0,0,'S','T','R','E','S','S',' ',' ',' ','1'});
    auto bulk=std::make_shared<std::vector<d20::Byte>>();
    for (int i=0;i<16;++i) bulk->insert(bulk->end(),packet.begin(),packet.end());
    for (int rate : {44100,48000,96000,48000}) {
        for (int size : {64,128,256,512,1024}) {
            source.setNonRealtime(false);
            source.prepareToPlay(rate,size);
            juce::AudioBuffer<float> buffer(2,size);
            juce::MidiBuffer midi;
            const auto begin=std::chrono::steady_clock::now();
            for (int i=0;i<300;++i) {
                midi.clear();
                if (i==20) midi.addEvent(juce::MidiMessage::noteOn(1,60,juce::uint8(90)),0);
                if (i==180) midi.addEvent(juce::MidiMessage::noteOff(1,60),0);
                source.processBlock(buffer,midi);
                std::this_thread::sleep_until(begin+std::chrono::microseconds(1000000LL*(i+1)*size/rate));
            }
            const auto v=source.session.view();
            std::cout<<rate<<" Hz "<<size<<" frames, p95/p99 us "<<v.timings.p95Micros
                     <<"/"<<v.timings.p99Micros<<", underruns "<<v.streamUnderrunFrames
                     <<", recoveries "<<v.streamRecoveries<<std::endl;
            check(v.machine.fault.empty() && v.streamBlocks && !v.timings.workerStalled,"device restart failed");
            source.releaseResources();
        }
    }
    // Isolate offline counters from scheduler-dependent real-time measurements.
    D20Processor playback;
    playback.setStateInformation(state.getData(),int(state.getSize()));
    done(playback,1);
    for (int minute=1;minute<=30;++minute) {
        if (minute%2==0) {
            check(playback.session.importSysex(bulk,true),"bulk file import rejected");
        } else {
            playback.session.setSafeSysexPacing(false);
            for (unsigned n=0;n<16;++n)
                check(playback.session.receiveSysex(packet.data(),unsigned(packet.size())),
                      "selected-port frame rejected");
        }
        stressPlayback(playback,48000,60);
        const auto v=playback.session.view();
        check(!v.sysexInput.stopped && !v.queuedSysexFiles && !v.sysexInput.queuedFrames && !v.sysexInput.inFlight,"bulk import did not drain");
        juce::MemoryBlock saved;
        playback.getStateInformation(saved);
        check(saved.getSize()>0,"empty project save during endurance test");
        std::cout<<"Simulated minute "<<minute<<" ";
        reportUsage("playback",start);
    }
}
