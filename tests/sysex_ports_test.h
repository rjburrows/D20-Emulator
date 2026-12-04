inline void sysexPortsTest(const std::shared_ptr<const d20::Firmware>& images){
#if JUCE_MAC
    MIDIClientRef probe{};const auto connection=MIDIClientCreate(CFSTR("D20 SysEx test availability"),nullptr,nullptr,&probe);
    if(connection==kMIDINoConnection){std::cout<<"SKIP: CoreMIDI server unavailable in this execution environment; direct-port routing requires local-host acceptance.\n";return;}
    check(connection==noErr,"CoreMIDI availability probe failed");MIDIClientDispose(probe);
#endif
    struct Receiver final:juce::MidiInputCallback{
        std::mutex mutex;std::vector<std::vector<d20::Byte>> packets;
        void handleIncomingMidiMessage(juce::MidiInput*,const juce::MidiMessage& message) override{
            if(message.isSysEx()){std::lock_guard<std::mutex> lock(mutex);packets.emplace_back(message.getRawData(),message.getRawData()+message.getRawDataSize());}
        }
    } receiver;
    const juce::String suffix=juce::Uuid().toString().substring(0,8);
    const auto inName="D20 Test Input "+suffix,outName="D20 Test Output "+suffix;
    auto virtualDestination=juce::MidiInput::createNewDevice(outName,&receiver);
    auto virtualSource=juce::MidiOutput::createNewDevice(inName);
    check(bool(virtualDestination)&&bool(virtualSource),"could not create CoreMIDI loopback endpoints");virtualDestination->start();
    juce::String inId,outId;
    for(const auto& d:juce::MidiInput::getAvailableDevices())if(d.name==inName)inId=d.identifier;
    for(const auto& d:juce::MidiOutput::getAvailableDevices())if(d.name==outName)outId=d.identifier;
    check(inId.isNotEmpty()&&outId.isNotEmpty(),"virtual CoreMIDI endpoints missing from selectors");
    D20Processor p;check(p.session.submit(d20::HostSession::Action::Load,images),"port fixture rejected");done(p,1);
    check(p.setSysexMidiInput(inId)&&p.setSysexMidiOutput(outId),"could not open selected SysEx ports");
    const auto write=sysexPacket(0x12,{3,1,0x10,61,7,1,0}),query=sysexPacket(0x11,{3,1,0x10,0,0,4});
    virtualSource->sendMessageNow(juce::MidiMessage(write.data(),int(write.size())));
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    virtualSource->sendMessageNow(juce::MidiMessage(query.data(),int(query.size())));
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);bool received=false;
    while(std::chrono::steady_clock::now()<deadline){
        {std::lock_guard<std::mutex> lock(receiver.mutex);if(!receiver.packets.empty()){check(receiver.packets==std::vector<std::vector<d20::Byte>>{write},"CoreMIDI round trip payload differs");received=true;break;}}
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(received&&p.session.view().machine.midiRxOverruns==0,"direct ports failed with host audio stopped");
    check(p.setSysexMidiInput({})&&p.setSysexMidiOutput({}),"port disconnect failed");
    std::cout<<"PASS: actual CoreMIDI virtual-source -> selected input -> ROM -> selected output -> virtual-destination round trip, without host audio.\n";
}
