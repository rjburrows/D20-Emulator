void sysexInputProcessor(const std::shared_ptr<const d20::Firmware>& images){
    D20Processor p;check(p.session.submit(d20::HostSession::Action::Load,images),"port playback ROM fixture rejected");done(p,1);
    p.setNonRealtime(true);p.prepareToPlay(48000,1024);
    std::vector<std::vector<d20::Byte>> expected;
    const auto query=sysexPacket(0x11,{3,1,0x10,0,0,4});
    // All packets can arrive in one tempo-compressed callback burst. Each RQ1
    // observes its preceding write, proving firmware-visible order, not just FIFO.
    for(unsigned value=0;value<64;++value){const auto write=sysexPacket(0x12,{3,1,0x10,value,7,1,0});expected.push_back(write);
        check(p.session.receiveSysex(write.data(),unsigned(write.size()))&&p.session.receiveSysex(query.data(),unsigned(query.size())),"compressed replay burst rejected below the adapter limit");}
    for(unsigned block=0;block<1300;++block){const int count=block%3==0?1024:block%3==1?96:480;juce::AudioBuffer<float> audio(2,count);juce::MidiBuffer midi;p.processBlock(audio,midi);}
    std::vector<std::vector<d20::Byte>> actual;d20::MidiStream parser;
    for(auto b:p.session.capturedSysex())parser.byte(b,[&](const auto& message){if(message.data[0]==0xf0)actual.emplace_back(message.data.begin(),message.data.begin()+message.size);});
    const auto view=p.session.view();check(actual==expected,"original firmware did not observe every write/query in burst order");
    check(view.sysexInput.sent==128&&!view.sysexInput.queuedFrames&&!view.sysexInput.stopped&&view.machine.midiRxOverruns==0,"original receiver did not drain safe playback without an input error");
    // Rapid host notes can share the adapter, while a duplicate SysEx route is
    // rejected explicitly instead of combining two independently timed streams.
    const auto write=sysexPacket(0x12,{3,1,0x10,80,7,1,0});check(p.session.receiveSysex(write.data(),unsigned(write.size())),"route conflict fixture rejected");
    juce::AudioBuffer<float> audio(2,480);juce::MidiBuffer duplicate;duplicate.addEvent(query.data(),int(query.size()),0);p.processBlock(audio,duplicate);
    check(p.session.view().sysexInput.stopped&&p.session.view().sysexInput.error.find("overlaps")!=std::string::npos,"duplicate SysEx route was not diagnosed");
    p.session.resetSysexInput();p.releaseResources();
    std::cout<<"PASS: original D-20 firmware/actual processor accepts 64 compressed write-query pairs in exact order across changing block sizes, with zero UART overruns; duplicate routes stop with diagnostics.\n";
}
