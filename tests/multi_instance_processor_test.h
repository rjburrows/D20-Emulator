#include <future>
inline void multiInstanceProcessorTest(const juce::File& firmware,const juce::File& presets) {
    // Exercise first-use renderer/ROM tables before any source warms them.
    std::vector<std::unique_ptr<D20Processor>> fresh;
    for(unsigned i=0;i<8;++i){auto p=std::make_unique<D20Processor>();check(p->loadFolders(firmware,presets),"parallel cold instance rejected");fresh.push_back(std::move(p));}
    for(auto& p:fresh){const auto v=done(*p,1);check(v.loaded&&v.audioReady&&v.machine.fault.empty(),"parallel first-use initialization failed");}
    fresh.clear();
    D20Processor source;check(source.loadFolders(firmware,presets),"duplicate source load rejected");done(source,1);
    source.setNonRealtime(true);source.prepareToPlay(48000,480);
    const auto write=sysexPacket(0x12,{8,0,0,'H','I','S','T','O','R','I','C',' ','1'});
    const auto query=sysexPacket(0x11,{8,0,0,0,0,10});
    auto process=[&](D20Processor& p,unsigned blocks,bool queryTone){std::vector<d20::Byte> reply;double energy=0;
        for(unsigned n=0;n<blocks;++n){juce::AudioBuffer<float> audio(2,480);juce::MidiBuffer midi;
            if(n==0&&queryTone)midi.addEvent(query.data(),int(query.size()),0);
            if(n==5)midi.addEvent(juce::MidiMessage::noteOn(1,60,juce::uint8(100)),0);
            if(n==80)midi.addEvent(juce::MidiMessage::noteOff(1,60),0);
            p.processBlock(audio,midi);for(auto event:midi)if(event.data[0]==0xf0)reply.assign(event.data,event.data+event.numBytes);
            for(int i=0;i<audio.getNumSamples();++i){const double x=audio.getSample(0,i);check(std::isfinite(x),"nonfinite concurrent output");energy+=x*x;}
        }return std::make_pair(reply,energy);
    };
    check(source.session.importSysex(std::make_shared<const std::vector<d20::Byte>>(write),false),"historic tone import rejected");
    process(source,150,false);check(process(source,100,true).first==write,"source stored-tone SysEx write failed");
    juce::MemoryBlock state;source.getStateInformation(state);source.releaseResources();
    std::vector<std::unique_ptr<D20Processor>> clones;
    for(unsigned i=0;i<8;++i){auto p=std::make_unique<D20Processor>();p->prepareToPlay(48000,480);p->setStateInformation(state.getData(),int(state.getSize()));juce::MemoryBlock immediate;p->getStateInformation(immediate);check(immediate==state,"duplicate lost pending state");clones.push_back(std::move(p));}
    for(auto& p:clones){auto v=done(*p,1);check(v.loaded&&v.audioReady&&v.machine.factoryInitializations==0&&v.machine.fault.empty(),"concurrent duplicate did not warm restore");p->setNonRealtime(true);}
    std::vector<std::future<std::pair<std::vector<d20::Byte>,double>>> tasks;
    for(auto& p:clones)tasks.push_back(std::async(std::launch::async,[&,p=p.get()]{return process(*p,160,true);}));
    for(unsigned i=0;i<tasks.size();++i){auto result=tasks[i].get();const auto v=clones[i]->session.view();check(result.first==write&&result.second>0.01,"duplicate lost imported tone or concurrent playback");check(v.machine.fault.empty()&&v.droppedBlocks==0&&v.midiOutputErrors==0,"concurrent instance fault or queue collision");}
    auto changed=write;changed[8]='X';unsigned sum=0;for(size_t i=5;i+2<changed.size();++i)sum+=changed[i];changed[changed.size()-2]=d20::Byte((-sum)&127);
    check(clones[0]->session.importSysex(std::make_shared<const std::vector<d20::Byte>>(changed),false),"clone edit rejected");process(*clones[0],100,false);
    check(process(*clones[0],100,true).first==changed&&process(*clones[1],100,true).first==write,"SysEx data leaked between duplicated instances");
    for(auto& p:clones)p->releaseResources();
    std::cout<<"PASS: eight simultaneous track duplicates preserve imported historic tone RAM, immediate state re-save, independent playback and isolated subsequent SysEx edits.\n";
}
