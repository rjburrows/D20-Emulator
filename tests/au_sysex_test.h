// Simulate the post-assembly direct input without requiring a CoreMIDI server.
void auSysexIsolation() {
    using Host = juce::AudioProcessor;
    for (auto wrapper : {Host::wrapperType_AudioUnit, Host::wrapperType_Standalone, Host::wrapperType_VST3}) {
        Host::setTypeOfNextNewPlugin(wrapper);
        D20Processor p;
        Host::setTypeOfNextNewPlugin(Host::wrapperType_Undefined);
        auto images = std::make_shared<d20::Firmware>();
        images->main[0x2080] = 0x27;
        images->main[0x2081] = 0xfe;
        images->sequencer[0] = 0x18;
        images->sequencer[1] = 0xfe;
        check(p.session.submit(d20::HostSession::Action::Load, images), "AU test load rejected");
        done(p, 1);
        p.setNonRealtime(true);
        p.prepareToPlay(48000, 480);
        juce::AudioBuffer<float> audio(2,480);
        juce::MidiBuffer midi;
        p.processBlock(audio,midi);
        D20MidiInputTest::select(p);
        const auto frame = sysexPacket(0x12,{3,0,64,1,2,3,4});
        check(p.session.receiveSysex(frame.data(),unsigned(frame.size())), "direct packet rejected");
        midi.clear();
        midi.addEvent(frame.data(),3,0);
        midi.addEvent(frame.data(),int(frame.size()),1);
        if (wrapper == Host::wrapperType_AudioUnit) {
            // More echoes than both the event and byte budgets of a host block.
            std::vector<juce::uint8> oversized(4097, 1);
            oversized.front() = 0xf0;
            oversized.back() = 0xf7;
            midi.addEvent(oversized.data(), int(oversized.size()), 2);
            for (int i = 0; i < 140; ++i) midi.addEvent(frame.data(),int(frame.size()),3);
            midi.addEvent(juce::MidiMessage::noteOn(5,60,juce::uint8(100)),4);
            midi.addEvent(juce::MidiMessage::controllerEvent(5,64,127),5);
            midi.addEvent(juce::MidiMessage::programChange(5,9),6);
            midi.addEvent(juce::MidiMessage::pitchWheel(5,8000),7);
            midi.addEvent(juce::MidiMessage::noteOff(5,60),8);
        }
        p.processBlock(audio,midi);
        auto view = p.session.view();
        std::cout << "wrapper=" << int(wrapper) << " rejected=" << p.rejectedMidiCount()
                  << " direct fault=" << view.sysexInput.error << "\n";
        if (wrapper == Host::wrapperType_AudioUnit) {
            check(!view.sysexInput.stopped && !p.rejectedMidiCount(), "AU host echo contaminated direct input");
            const auto& block = D20MidiInputTest::block(p);
            check(block.count == 5 && block.byteCount == 0, "AU echo took a host MIDI slot");
            const unsigned statuses[] = {0x94,0xb4,0xc4,0xe4,0x84};
            for (unsigned i = 0; i < block.count; ++i)
                check(block.events[i].data[0] == statuses[i], "AU channel event lost or reordered");
            for (int i = 0; i < 30; ++i) {
                midi.clear();
                p.processBlock(audio,midi);
            }
            check(p.setSysexMidiInput({}), "AU deselection failed");
            midi.clear();
            midi.addEvent(frame.data(),int(frame.size()),0);
            p.processBlock(audio,midi);
            check(block.count == 1 && block.byteCount == frame.size() && !p.session.view().sysexInput.stopped,
                  "None did not restore host SysEx");
            D20MidiInputTest::select(p);
            auto corrupt = frame;
            corrupt[corrupt.size()-2] ^= 1;
            check(!p.session.receiveSysex(corrupt.data(),unsigned(corrupt.size()))
                  && p.session.view().sysexInput.checksumErrors == 1,
                  "direct AU checksum enforcement lost");
        } else {
            check(view.sysexInput.stopped && p.rejectedMidiCount()==1, "non-AU route policy changed");
            check(p.midiRejections().invalid.load()==1, "malformed frame not classified");
            midi.clear();
            for (int i=0; i<130; ++i)
                midi.addEvent(juce::MidiMessage::controllerEvent(5,1,64),0);
            p.processBlock(audio,midi);
            check(p.midiRejections().capacity.load()==2 && p.rejectedMidiCount()==3,
                  "event capacity rejects not classified");
            midi.clear();
            for (int i=0;i<128;++i) midi.addEvent(juce::MidiMessage::controllerEvent(5,1,64),0);
            midi.addEvent(juce::MidiMessage::noteOff(5,61),1);
            midi.addEvent(juce::MidiMessage::controllerEvent(5,64,0),2);
            p.processBlock(audio,midi);
            check(p.session.view().recoveredReleases==2,"overflow lost note-off or pedal-up");
        }
        p.releaseResources();
    }
}

// Optional local recording. Only the named D-20 track goes to the emulated UART.
void recordedAuSysex(const juce::File& firmware, const juce::File& presets, const juce::File& file) {
    juce::FileInputStream stream(file);
    juce::MidiFile recording;
    check(stream.openedOk() && recording.readFrom(stream), "MIDI recording could not be read");
    std::vector<d20::tools::Bytes> packets;
    for (int i = 0; i < recording.getNumTracks(); ++i) {
        const auto& track = *recording.getTrack(i);
        bool selected = false;
        for (auto* event : track)
            if (event->message.isTrackNameEvent() && event->message.getTextFromTextMetaEvent() == "Roland D-20-Bulk")
                selected = true;
        if (!selected) continue;
        for (auto* event : track) {
            const auto& msg = event->message;
            if (!msg.isSysEx()) continue;
            const auto* b = msg.getRawData();
            check(msg.getRawDataSize() >= 11 && b[1] == 0x41 && b[3] == 0x16 && b[4] == 0x12,
                  "unexpected recording model or command");
            packets.emplace_back(b, b + msg.getRawDataSize());
        }
    }
    check(packets.size() == 6, "expected six D-20 packets");
    for (bool safe : {true, false}) {
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_AudioUnit);
        D20Processor p;
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
        check(p.loadFolders(firmware, presets), "recording ROM load rejected");
        done(p,1);
        p.setNonRealtime(true);
        p.prepareToPlay(48000,480);
        juce::AudioBuffer<float> audio(2,480);
        juce::MidiBuffer midi;
        auto render = [&](int blocks) {
            while (blocks-- > 0) {
                p.processBlock(audio,midi);
                midi.clear();
            }
        };
        render(20);
        struct Listener final : juce::AudioProcessorListener {
            int changes=0;
            void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
            void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
                if (details.nonParameterStateChanged) ++changes;
            }
        } listener;
        p.addListener(&listener);
        D20MidiInputTest::select(p);
        p.session.setSafeSysexPacing(safe);
        juce::MidiDataConcatenator assembly(4096);
        auto& receiver = D20MidiInputTest::receiver(p);
        for (auto& bytes : packets) {
            auto* data = bytes.data();
            const int size = int(bytes.size());
            assembly.pushMidiData(data, 7, 0.0, (juce::MidiInput*)nullptr, receiver);
            midi.addEvent(data, 3, 0);
            midi.addEvent(data, size, 1);
            midi.addEvent(data, size, 2);
            render(1);
            assembly.pushMidiData(data+7, size-7, 0.0, (juce::MidiInput*)nullptr, receiver);
        }
        render(200);
        const auto view = p.session.view();
        const auto& input = view.sysexInput;
        std::cout << "safe=" << safe << " received=" << input.received << " sent=" << input.sent
                  << " overruns=" << view.machine.midiRxOverruns << " fault=" << input.error << "\n";
        check(input.received == packets.size() && input.sent == packets.size() && !input.stopped
              && !input.queuedFrames && !input.inFlight && !input.partialBytes && !input.rejected
              && !p.rejectedMidiCount() && !view.machine.midiRxOverruns && !view.droppedMidi,
              "recorded transfer did not drain cleanly");
        check(p.setSysexMidiInput({}), "could not deselect direct input");
        auto expectChange = [&] {
            const auto until=juce::Time::getMillisecondCounterHiRes()+1500;
            while (!listener.changes && juce::Time::getMillisecondCounterHiRes()<until) {
                juce::Thread::sleep(10);
                juce::Timer::callPendingTimersSynchronously();
            }
            check(listener.changes>0,"host missed sound change");
            listener.changes=0;
        };
        expectChange();
        const auto patch = sysexPacket(0x12,{7,0,21,'L','O','G','I','C'});
        midi.addEvent(patch.data(),int(patch.size()),0);
        render(100);
        expectChange();
        p.removeListener(&listener);
        const auto stored = sysexPacket(0x12,{8,0,0,'P','R','O','J','E','C','T',' ','0','1'});
        midi.addEvent(stored.data(),int(stored.size()),0);
        render(100);
        juce::MemoryBlock project;
        p.getStateInformation(project);
        p.releaseResources();
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_AudioUnit);
        D20Processor restored;
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
        restored.setNonRealtime(true);
        restored.setStateInformation(project.getData(), int(project.getSize()));
        check(done(restored,1).loaded, "project did not reload");
        restored.prepareToPlay(48000,480);
        auto play = [&](int blocks) {
            while (blocks-- > 0) {
                restored.processBlock(audio,midi);
                midi.clear();
            }
        };
        play(20);
        auto expected = packets;
        expected.insert(expected.begin(),stored);
        expected.insert(expected.begin(),patch);
        for (const auto& bytes : expected) {
            restored.session.clearSysexCapture();
            const unsigned n = unsigned(bytes.size()) - 10;
            const auto query = sysexPacket(0x11, {bytes[5],bytes[6],bytes[7],0,n/128,n%128}, bytes[2]);
            midi.addEvent(query.data(),int(query.size()),0);
            play(60);
            const auto reply = restored.session.capturedSysex();
            std::cout << "address " << int(bytes[5]) << "/" << int(bytes[6]) << "/" << int(bytes[7])
                      << " response=" << reply.size() << " exact=" << (reply == bytes) << "\n";
            check(reply == bytes, "recorded DT1 differs from original firmware RQ1 readback");
        }
        restored.releaseResources();
    }
}
