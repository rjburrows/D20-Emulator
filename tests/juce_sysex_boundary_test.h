// Real prepared-JUCE parsers, not a mock of the adapter's complete-frame API.
inline void juceSysexBoundaryTest() {
    namespace ump = juce::universal_midi_packets;
    struct Receiver : juce::MidiInputCallback {
        std::vector<std::vector<juce::uint8>> frames;
        std::vector<juce::String> errors;
        unsigned partials=0,realtime=0,largestPartial=0;
        void handleIncomingMidiMessage(juce::MidiInput*,const juce::MidiMessage& m) override {
            if(m.isSysEx())frames.emplace_back(m.getRawData(),m.getRawData()+m.getRawDataSize());
            else if(m.getRawDataSize()==1&&m.getRawData()[0]>=0xf8)++realtime;
        }
        void handlePartialSysexMessage(juce::MidiInput*,const juce::uint8*,int n,double) override {
            ++partials;largestPartial=std::max(largestPartial,unsigned(n));
            check(n>0&&n<4096,"pre-adapter partial crossed the fixed assembly bound");
        }
        void handleSysexInputError(juce::MidiInput*,const juce::String& reason) override { errors.push_back(reason); }
    };
    const auto frame=[](unsigned n){std::vector<juce::uint8> b(n);for(unsigned i=1;i+1<n;++i)b[i]=juce::uint8((i*17)&127);b.front()=0xf0;b.back()=0xf7;return b;};

    // Exact limits through JUCE's generic byte concatenator; the constructor's
    // initial buffer request must not select an unbounded allocation anymore.
    for(unsigned size:{3u,20u,256u,267u,4096u,4097u,8193u}) {
        Receiver receiver;juce::MidiDataConcatenator input(1<<24);auto bytes=frame(size);
        for(unsigned i=0;i<size;++i) {
            input.pushMidiData(bytes.data()+i,1,0.0,(juce::MidiInput*)nullptr,receiver);
            check(input.getD20PendingSysexBytes()<4096,"byte concatenator retained oversized assembly");
        }
        if(size<=4096)check(receiver.frames==std::vector<std::vector<juce::uint8>>{bytes}&&receiver.errors.empty(),"valid boundary frame changed in JUCE concatenator");
        else check(receiver.frames.empty()&&receiver.errors.size()==1,"oversized JUCE byte stream escaped or lacked diagnostic");
    }
    // The complete legacy-OS -> streaming UMP -> native callback path.
    for(unsigned chunk:{1u,2u,5u,6u,7u,31u,1024u,8192u}) {
        Receiver receiver;ump::BytestreamToUMPDispatcher source(0,ump::PacketProtocol::MIDI_1_0,4096);
        ump::ToBytestreamConverter sink(4096);
        sink.translator.setD20SysexCallbacks(
            [&](const juce::uint8* b,int n,double t){receiver.handlePartialSysexMessage(nullptr,b,n,t);},
            [&](const char* e){receiver.handleSysexInputError(nullptr,e);});
        const auto push=[&](const std::vector<juce::uint8>& data) {
            for(size_t offset=0;offset<data.size();) {
                auto count=std::min(size_t(chunk),data.size()-offset);
                source.dispatch({reinterpret_cast<const std::byte*>(data.data()+offset),count},0.0,
                    [&](const ump::View& packet,double time){sink.convert(packet,time,[&](ump::BytesOnGroup b,double stamp){receiver.handleIncomingMidiMessage(nullptr,juce::MidiMessage(b.bytes.data(),int(b.bytes.size()),stamp));});});
                check(source.getD20PendingSysexBytes()<=6&&sink.translator.getD20PendingSysexBytes()<4096,"native boundary storage exceeded its bound");
                offset+=count;
            }
        };
        const auto good=frame(4096);auto interleaved=good;
        interleaved.insert(interleaved.begin()+33,0xf8);interleaved.insert(interleaved.begin()+89,0xff);
        push(interleaved);
        check(receiver.frames==std::vector<std::vector<juce::uint8>>{good}&&receiver.realtime==2&&receiver.errors.empty()&&receiver.partials>0,"fragmentation/realtime changed native SysEx bytes or hid partial progress");
        receiver.frames.clear();push(frame(262144));
        check(receiver.frames.empty()&&receiver.errors.size()==1,"large native flood reached callback or failed silently");
        sink.reset();receiver.errors.clear();push(frame(11));
        check(receiver.frames==std::vector<std::vector<juce::uint8>>{frame(11)}&&receiver.errors.empty(),"native assembly failed to recover at next F0 after reset");
        receiver.frames.clear();push({0xf0,0x41,1});
        check(receiver.partials>0&&sink.translator.getD20PendingSysexBytes()==3,"unterminated native input did not report progress");
        sink.reset(); // Client reset while shared legacy source still holds F0.
        push(frame(13));
        check(receiver.frames==std::vector<std::vector<juce::uint8>>{frame(13)},"reset/replay reused old shared-source partial bytes");
        receiver.frames.clear();push({0xf0,0x41,1,0x90,60,100});
        check(receiver.frames.empty()&&!receiver.errors.empty(),"channel status interrupted native SysEx without diagnosis");
    }
    // Native UMP backend: deadline uses monotonic receive time, not a sender's
    // timestamp. Malformed packet count/status/data must never enter extraction.
    Receiver receiver;ump::ToBytestreamConverter input(4096);double now=0;
    input.translator.setD20ClockForTesting([&]{return now;});
    input.translator.setD20SysexCallbacks([&](const juce::uint8* b,int n,double t){receiver.handlePartialSysexMessage(nullptr,b,n,t);},[&](const char* e){receiver.handleSysexInputError(nullptr,e);});
    const auto send=[&](const ump::PacketX2& packet){input.convert(ump::View(packet.data()),1e9,[&](ump::BytesOnGroup b,double t){receiver.handleIncomingMidiMessage(nullptr,juce::MidiMessage(b.bytes.data(),int(b.bytes.size()),t));});};
    const std::array<std::byte,2> data{std::byte{0x41},std::byte{1}};
    send(ump::Factory::makeSysExStart(0,data));const auto partialCount=receiver.partials;now=4;
    send(ump::Factory::makeSysExContinue(0,{data.data(),0}));
    check(receiver.partials==partialCount,"empty native packets extended the idle partial deadline");
    now=5;
    send(ump::Factory::makeSysExEnd(0,{data.data(),0}));
    check(receiver.frames.empty()&&receiver.errors.size()==1&&receiver.errors[0].contains("timed out")&&input.translator.getD20PendingSysexBytes()==0,"native UMP timeout ignored monotonic clock or emitted stale data");
    for(const ump::PacketX2 packet:{ump::PacketX2{0x30070000,0},ump::PacketX2{0x30400000,0},ump::PacketX2{0x30018000,0}}) {
        input.reset();receiver.errors.clear();send(packet);
        check(receiver.errors.size()==1&&receiver.errors[0].contains("Malformed")&&receiver.frames.empty(),"malformed UMP length/status/data escaped boundary validation");
    }
    input.reset();receiver.errors.clear();send(ump::Factory::makeSysExContinue(0,data));
    check(receiver.errors.size()==1&&receiver.frames.empty(),"orphan UMP continuation was not diagnosed");
    // Idle progress must reach the real worker, which diagnoses a missing F7
    // without requiring any further OS MIDI callback or an open editor.
    {
        d20::HostSession host;
        auto images=std::make_shared<d20::Firmware>();
        images->main[0x2080]=0x27;images->main[0x2081]=0xfe;
        images->sequencer[0]=0x18;images->sequencer[1]=0xfe;
        check(host.submit(d20::HostSession::Action::Load,images),"boundary idle worker load rejected");
        auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(20);
        while(host.view().completed<1&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(2));
        check(host.view().loaded,"boundary idle worker failed to load synthetic firmware");
        const auto generation=host.audioGeneration();
        ump::ToBytestreamConverter idle(4096);
        idle.translator.setD20SysexCallbacks([&](const juce::uint8*,int n,double){host.partialSysex(unsigned(n));},[&](const char* e){host.sysexAssemblyError(e);});
        const auto begin=ump::Factory::makeSysExStart(0,data);
        idle.convert(ump::View(begin.data()),0.0,[&](ump::BytesOnGroup b,double){host.receiveSysex(reinterpret_cast<const d20::Byte*>(b.bytes.data()),unsigned(b.bytes.size()));});
        check(host.view().sysexInput.partialBytes==3,"native partial did not reach worker diagnostics");
        deadline=std::chrono::steady_clock::now()+std::chrono::seconds(8);
        while(!host.view().sysexInput.stopped&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(10));
        check(host.view().sysexInput.stopped&&host.view().sysexInput.error.find("timed out")!=std::string::npos,"idle missing-F7 stream was not diagnosed without another callback");
        idle.reset();host.resetSysexInput();
        check(!host.view().sysexInput.stopped&&host.view().sysexInput.partialBytes==0&&host.audioGeneration()==generation,"boundary reset altered audio generation or retained stale partial state");
        host.sysexAssemblyError("Native malformed packet fixture");
        const auto status=host.view().sysexInput;
        check(status.stopped&&status.framingErrors>=2&&status.error.find("Native malformed")!=std::string::npos,"native assembly failure was not retained by adapter diagnostics");
        host.resetSysexInput();idle.reset();
        idle.convert(ump::View(begin.data()),0.0,[](ump::BytesOnGroup,double){});
        check(host.submit(d20::HostSession::Action::WarmReset),"partial-input restart fixture rejected");
        deadline=std::chrono::steady_clock::now()+std::chrono::seconds(20);
        while(host.view().completed<2&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(2));
        check(host.view().completed>=2&&host.view().sysexInput.stopped&&host.view().sysexInput.error.find("restart")!=std::string::npos,"restart failed to diagnose an unfinished native frame");
        host.resetSysexInput();idle.reset();
        idle.convert(ump::View(begin.data()),0.0,[](ump::BytesOnGroup,double){});
        auto file=std::make_shared<const std::vector<d20::Byte>>(std::initializer_list<d20::Byte>{0xf0,0x7d,1,0xf7});
        check(!host.importSysex(file)&&host.view().sysexInput.error.find("overlaps")!=std::string::npos,"file import mixed with unfinished native input");
    }
    std::cout<<"PASS: real JUCE byte/UMP boundaries, fixed limits, partial progress, realtime interleave, large flood, monotonic timeout, malformed packets and reset/replay.\n";
}
