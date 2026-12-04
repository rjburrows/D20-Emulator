// Original-ROM regression: restore an OFF session, keep its editor alive, and
// restart the host audio format without losing sound records or MIDI parts.
void offRestoreProcessor(const std::shared_ptr<const d20::Firmware>& images,const juce::File& firmware,const juce::File& presets){
    d20::Machine source(*images);source.runUntil(72'000'000);
    const auto tap=[&](const char* id){const auto* key=d20::panelBinding(id);check(key,"OFF fixture panel binding missing");source.runUntil(source.tapPanelSwitch(key->row,key->column)+3'600'000);};
    tap("tuneFunction");for(unsigned i=0;i<3;++i)tap("displayUp");for(unsigned i=0;i<5;++i)tap("valueUp");tap("exit");
    check(source.snapshot().fault.empty()&&source.snapshot().reverb.mode==8,"OFF fixture failed");
    d20::SessionState state;state.firmwareFolder=firmware.getFullPathName().toStdString();state.presetFolder=presets.getFullPathName().toStdString();state.battery=std::make_shared<const d20::BatteryRam>(source.batteryRam());
    const auto encoded=d20::encodeState(state);
    D20Processor processor;processor.setStateInformation(encoded.getData(),int(encoded.getSize()));done(processor,1);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditorAndMakeActive());
    juce::Component::SafePointer<juce::AudioProcessorEditor> alive(editor.get());
    processor.setNonRealtime(true);
    const auto play=[&](double rate,int maxBlock){
        processor.prepareToPlay(rate,maxBlock);
        check(alive&&processor.getActiveEditor()==editor.get(),"audio prepare destroyed editor");
        double energy=0;
        const auto starts=processor.session.view().machine.partNoteStarts;
        for(unsigned block=0;block<200;++block){
            juce::AudioBuffer<float> audio(2,512);juce::MidiBuffer midi;
            if(block>=10&&block<190){const unsigned part=(block-10)/20,phase=(block-10)%20;const int channel=part==8?10:int(part+1),key=part==8?36:int(60+part);
                if(phase==0)midi.addEvent(juce::MidiMessage::noteOn(channel,key,juce::uint8(100)),17);
                if(phase==10)midi.addEvent(juce::MidiMessage::noteOff(channel,key),17);
            }
            processor.processBlock(audio,midi);
            for(int ch=0;ch<2;++ch)for(int n=0;n<512;++n){const double value=audio.getSample(ch,n);check(std::isfinite(value),"OFF restore produced invalid audio");energy+=value*value;}
        }
        const auto view=processor.session.view();
        check(view.machine.fault.empty()&&view.machine.reverb.mode==8&&energy>1,"OFF restore/restart silent or lost OFF");
        for(unsigned part=0;part<9;++part)check(view.machine.partNoteStarts[part]>starts[part],"OFF restore/restart lost MIDI part");
        check(view.droppedBlocks==0&&view.droppedMidi==0&&view.underrunFrames==0,"OFF restore/restart dropped audio or MIDI");
        const auto saved=processor.session.savedState();
        check(saved->battery&&std::equal(state.battery->begin()+0x80,state.battery->begin()+0x5700,saved->battery->begin()+0x80),"audio restart changed stored sounds");
        processor.releaseResources();check(alive&&processor.getActiveEditor()==editor.get(),"audio release destroyed editor");
        std::cout<<"OFF restore rate="<<rate<<" maxBlock="<<maxBlock<<" energy="<<energy<<"\n";
    };
    play(44100,512);play(48000,1024);play(96000,4096);
    const auto complete=processor.session.view().completed;check(processor.session.submit(d20::HostSession::Action::WarmReset),"OFF warm reset rejected");done(processor,unsigned(complete+1));play(44100,512);
    std::cout<<"PASS: real processor OFF state restore, nine MIDI parts, 44.1/48/96 kHz, block-size changes, warm boot, intact sound RAM and editor survival.\n";
}
