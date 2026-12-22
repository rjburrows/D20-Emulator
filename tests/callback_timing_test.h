#pragma once

// Real-time simulation only. Sleep on the test driver, never in processBlock.
inline void timedCallbacks(D20Processor& source,int rate,int size,bool rebase,int pauseUs=0) {
    using Clock=std::chrono::steady_clock;
    using Us=std::chrono::microseconds;
    source.setNonRealtime(false);
    source.prepareToPlay(rate,size);
    juce::AudioBuffer<float> buffer(2,size);
    juce::MidiBuffer midi;
    auto origin=Clock::now();
    unsigned misses=0;
    const auto period=Us(1000000LL*size/rate);
    for (int i=0;i<300;++i) {
        midi.clear();
        if (i==20) midi.addEvent(juce::MidiMessage::noteOn(1,60,juce::uint8(90)),0);
        if (i==180) midi.addEvent(juce::MidiMessage::noteOff(1,60),0);
        if (i==90 && pauseUs) std::this_thread::sleep_for(Us(pauseUs));
        source.processBlock(buffer,midi);
        auto deadline=origin+Us(1000000LL*(i+1)*size/rate);
        const auto now=Clock::now();
        if (now>=deadline) {
            ++misses;
            if (rebase) {
                origin+=now+period-deadline;
                deadline=now+period;
            }
        }
        std::this_thread::sleep_until(deadline);
    }
    // Do not roll a stream with queued callbacks into the next measurement.
    const auto until=Clock::now()+std::chrono::seconds(2);
    auto v=source.session.view();
    while (v.streamBlocks<300 && Clock::now()<until) {
        std::this_thread::sleep_for(Us(1000));
        v=source.session.view();
    }
    std::cout<<rate<<" Hz "<<size<<" frames, "<<(rebase?"rebase":"catch-up")
             <<", latency "<<source.pipelineLatencySamples()<<", pause us "<<pauseUs
             <<", driver misses "<<misses<<", late/short "<<v.timings.lateCallbacks<<"/"<<v.timings.catchUpCallbacks
             <<", p95/p99 us "<<v.timings.p95Micros<<"/"<<v.timings.p99Micros
             <<", underruns "<<v.streamUnderrunFrames<<", recoveries "<<v.streamRecoveries
             <<", dropped "<<v.streamDroppedBlocks<<", trace events "<<v.losses.count<<std::endl;
    for(unsigned i=0;i<std::min<unsigned>(v.losses.count,8);++i) {
        const auto& l=v.losses.recent[i];
        std::cout<<"  lost "<<l.missing<<" at "<<l.sample<<", matched "<<l.matched
                 <<", available/wait/render/CPU us "<<l.budgetUs<<"/"<<l.waitUs<<"/"<<l.wallUs<<"/"<<l.cpuUs<<"\n";
    }
    source.releaseResources();
    check(v.machine.fault.empty() && v.streamBlocks==300 && !v.timings.workerStalled
          && !v.streamDroppedBlocks && !v.streamRecoveries,"callback stream failed to drain");
    if (pauseUs) check(misses>0,"missed callback deadline was not recorded");
}

inline void callbackMatrix(const juce::File& firmware,const juce::File& presets) {
    D20Processor p;
    check(p.loadFolders(firmware,presets),"timing ROM load rejected");
    done(p,1);
    for (bool extra : {false,true}) {
        check(p.requestStabilityBuffer(extra),"test buffer preference failed");
        for (int pause : {0,30000,55000})
            for (bool rebase : {false,true})
                for (int rate : {44100,96000})
                    timedCallbacks(p,rate,rate==44100 ? 512 : 1024,rebase,pause);
    }
}

inline void stabilityPreferenceTest() {
    D20Processor p;
    check(!p.stabilityRequested(),"stability buffer must default off");
#if JUCE_MAC
    p.audioWorkgroupContextChanged({});
#endif
    p.prepareToPlay(96000,1024);
    const auto initial=p.pipelineLatencySamples();
#if JUCE_WINDOWS
    check(initial==1536,"unexpected Windows latency");
#else
    check(initial==2048,"unexpected default latency");
#endif
    check(p.requestStabilityBuffer(true) && p.getLatencySamples()==int(initial) && !p.stabilityActive(),
          "buffer changed while playing");
    {
        D20Processor reopened;
        check(reopened.stabilityRequested(),"buffer preference lost");
    }
    p.releaseResources();
    p.prepareToPlay(96000,1024);
    check(p.stabilityActive() && p.getLatencySamples()==int(initial)+1024
          && p.pipelineLatencySamples()==initial+1024,"host delay compensation mismatch");
    check(p.requestStabilityBuffer(false) && p.stabilityActive(),"buffer removed midstream");
    p.releaseResources();
    p.prepareToPlay(96000,1024);
    check(!p.stabilityActive() && p.pipelineLatencySamples()==initial,"latency did not revert");
    p.releaseResources();
}
