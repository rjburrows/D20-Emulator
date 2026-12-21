// Synthetic CPU receiver records actual serial bytes; it is an adapter oracle,
// not a substitute for the separate original-ROM SysEx acceptance tests.
void sysexInputHost(){
    auto images=std::make_shared<d20::Firmware>();images->main[0x2080]=0x27;images->main[0x2081]=0xfe;
    const unsigned char receiver[]{0xf3,0x3e,0x18,0xed,0x39,0x38,0x3e,0x88,0xed,0x39,0x3a,0x21,0,0x80,0x3e,0x40,0xed,0x39,0,
        0xed,0x38,4,0xe6,0x80,0xca,19,0,0xed,0x38,8,0x77,0x23,0xc3,19,0};
    std::copy(std::begin(receiver),std::end(receiver),images->sequencer.begin());
    d20::HostSession host({},[](const auto&){return std::make_unique<RampRenderer>();});
    check(host.submit(d20::HostSession::Action::Load,images),"serial receiver load rejected");finished(host,1);
    const auto generation=host.audioGeneration();auto stream=host.startStream();unsigned sample=0,ticket=0;
    const auto audio=[&](unsigned count,bool note=false,bool recover=false){d20::AudioBlock block;block.generation=generation;block.stream=stream;block.ticket=++ticket;block.sampleRate=48000;block.samples=count;block.sampleStart=sample;block.start=std::uint64_t(sample)*250;block.end=block.start+count*250;
        if(note){block.count=1;block.events[0].size=3;block.events[0].tick=block.start;block.events[0].data={0x90,60,100};}
        if (recover) {
            const d20::Byte off[]{0x80,60,0}, pedal[]{0xb0,64,0};
            block.releases.remember(off,3);
            block.releases.remember(pedal,3);
        }
        check(host.enqueueAudio(block)&&host.awaitOfflineAudio(ticket,generation),"SysEx burst changed audio generation or stalled playback");
        std::vector<float> left(count),right(count);host.readAudio(left.data(),right.data(),count,sample,generation,stream,0);sample+=count;
    };
    audio(48); // Anchor the audio timeline before direct-port callbacks arrive.
    std::vector<d20::Byte> expected;
    for(unsigned n=0;n<40;++n){const d20::Byte bytes[]{0xf0,0x7d,d20::Byte(n),0xf7};check(host.receiveSysex(bytes,4),"selected-port burst hit old eight-file limit");expected.insert(expected.end(),std::begin(bytes),std::end(bytes));}
    for(unsigned n=0;n<100;++n)audio(n%3==0?1024:n%3==1?96:480);
    auto memory=host.toolsSnapshot().get();check(std::equal(expected.begin(),expected.end(),memory->sequencer.begin()),"serial bytes reordered or lost across varying audio blocks");
    auto view=host.view();check(view.sysexInput.sent==40&&!view.sysexInput.queuedFrames&&!view.sysexInput.stopped&&view.machine.midiRxOverruns==0,"burst did not drain cleanly");
    // A >256-byte frame must remain contiguous when host notes arrive.
    std::vector<d20::Byte> large(600,1);large.front()=0xf0;large[1]=0x7d;large.back()=0xf7;
    check(host.receiveSysex(large.data(),unsigned(large.size())),"large selected-port frame rejected");
    audio(480);audio(480,true);for(unsigned n=0;n<30;++n)audio(480);
    memory=host.toolsSnapshot().get();auto tail=memory->sequencer.begin()+expected.size();
    check(std::equal(large.begin(),large.end(),tail)&&std::equal(tail+large.size(),tail+large.size()+3,std::array<d20::Byte,3>{0x90,60,100}.begin()),"host notes were inserted inside SysEx");
    audio(480,false,true);
    audio(480);
    memory = host.toolsSnapshot().get();
    const std::array<d20::Byte,6> recovered{0x80,60,0,0xb0,64,0};
    check(std::equal(recovered.begin(), recovered.end(),
                     memory->sequencer.begin()+expected.size()+large.size()+3),
          "lost release events did not reach the firmware serial input");
    const auto before=host.view().machine.midiRxBytes;
    std::vector<d20::Byte> write{0xf0,0x41,0x10,0x16,0x12,3,1,0x10,60,48,0xf7};
    check(host.receiveSysex(write.data(),unsigned(write.size()))&&host.receiveSysex(write.data(),unsigned(write.size())),"safe playback packets rejected");
    for(unsigned n=0;n<5;++n)audio(480);
    check(host.view().machine.midiRxBytes==before+write.size(),"safe DT1 gap did not hold the next packet");
    for(unsigned n=0;n<20;++n)audio(480);
    check(host.view().machine.midiRxBytes==before+2*write.size(),"safe DT1 packets failed to finish");
    write[8]^=1;check(!host.receiveSysex(write.data(),unsigned(write.size()))&&host.view().sysexInput.checksumErrors==1,"callback checksum failure not exposed");
    write[8]^=1;check(!host.receiveSysex(write.data(),unsigned(write.size())),"later packet accepted after transfer damage");
    host.resetSysexInput();check(host.receiveSysex(write.data(),unsigned(write.size())),"input reset did not recover callback admission");
    for(unsigned n=0;n<20;++n)audio(480);
    check(host.audioGeneration()==generation&&!host.view().sysexInput.stopped,"SysEx diagnostic/recovery rebooted or muted audio");
    auto file=std::make_shared<std::vector<d20::Byte>>();for(unsigned n=0;n<20;++n)file->insert(file->end(),write.begin(),write.end());
    check(host.importSysex(file),"file cancellation fixture rejected");audio(480);
    host.resetSysexInput();check(host.receiveSysex(write.data(),unsigned(write.size())),"new stream rejected during explicit reset");
    for(unsigned n=0;n<30;++n)audio(480);
    check(!host.view().queuedSysexFiles&&!host.view().sysexInput.queuedFrames&&!host.view().sysexInput.stopped,"input reset did not cancel old file imports before admitting the new stream");
    check(host.receiveSysex(write.data(),unsigned(write.size())),"port-change fixture rejected");host.sysexSourceChanged();
    check(host.view().sysexInput.stopped&&host.view().sysexInput.error.find("port changed")!=std::string::npos,"source change did not flag interrupted input");host.resetSysexInput();
    // A queued import may run between prepareToPlay and the first callback.
    host.startStream(false);
    stream=host.startStream();
    sample=0;
    check(host.importSysex(std::make_shared<const std::vector<d20::Byte>>(write)),
          "restart import rejected");
    host.toolsSnapshot().get(); // FIFO barrier, no timing assumption.
    check(host.audioGeneration()==generation,"import retired the newly prepared audio generation");
    for (unsigned n=0; n<40; ++n) audio(480);
    check(!host.view().droppedBlocks && !host.view().sysexInput.stopped,"first audio lost after restart");
    // Finish the independent half-second panel settling interval after file import.
    for (unsigned n=0; n<30; ++n) audio(480);
    host.startStream(false);
    host.partialSysex(42);
    host.sysexAssemblyError("interrupted test transfer");
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const auto stopped = host.view();
    check(stopped.sysexInput.stopped && stopped.sysexInput.partialBytes==42, "lost incomplete input diagnostic");
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    check(host.view().machine.ticks==stopped.machine.ticks, "faulted input kept suspended CPU running");
    host.resetSysexInput();
    check(host.receiveSysex(write.data(),unsigned(write.size())), "reset did not resume input");
    const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(3);
    while (host.view().machine.midiRxBytes == stopped.machine.midiRxBytes &&
           std::chrono::steady_clock::now()<deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    check(host.view().machine.midiRxBytes > stopped.machine.midiRxBytes, "idle input failed to resume");
    std::cout<<"PASS: selected-port FIFO bursts at varying block sizes, >256-byte atomic frames beside host notes, safe DT1 gaps, persistent checksum diagnostics and explicit recovery.\n";
}
