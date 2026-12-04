// Private original-ROM All save/extract/load regression. No decoder is the oracle.
inline void nativeAllRoundTrip(const std::shared_ptr<const d20::Firmware>& firmware,const juce::File& cli) {
    if(cli==juce::File{}){std::cout<<"SKIP: native All round trip requires D20_TEST_FLUXENGINE.\n";return;}
    TemporaryFolder files;
    struct NativeFixture {
        d20::Machine m;
        explicit NativeFixture(const d20::Firmware& f):m(f){run(6000);}
        void run(unsigned ms){m.runUntil(m.ticks()+12000ull*ms);check(m.snapshot().fault.empty(),m.snapshot().fault.c_str());}
        void tap(const char* name){auto* b=d20::panelBinding(name);check(b,"missing native test binding");m.runUntil(m.tapPanelSwitch(b->row,b->column)+1200000);check(m.snapshot().fault.empty(),m.snapshot().fault.c_str());}
        void hold(const char* name,bool down){auto* b=d20::panelBinding(name);m.runUntil(m.holdPanelSwitch(b->row,b->column,down)+1200000);check(m.snapshot().fault.empty(),m.snapshot().fault.c_str());}
        void midi(const std::vector<d20::Byte>& b){check(m.queueMidi(m.ticks(),b.data(),unsigned(b.size())),"native fixture MIDI rejected");run(200);}
        void page(const char* text){for(unsigned i=0;i<900;++i){if(m.snapshot().lcd.row(0).find(text)!=std::string::npos)return;run(200);}std::cerr<<m.snapshot().lcd.row(0)<<" / "<<m.snapshot().lcd.row(1)<<"\n";throw std::runtime_error("native All page timeout");}
        void playPage(){for(unsigned i=0;i<8&&m.snapshot().lcd.row(0).find("Part1")==std::string::npos;++i)tap("exit");}
    };
    for(unsigned extraNotes:{0u,2u,1600u}) {
        const bool recorded=extraNotes!=0;
        const auto image=files.folder.getChildFile(juce::String(extraNotes)+".img");
        d20::runCli({cli.getFullPathName(),"format","-c","rolandd20","-i",image.getFullPathName()},10000);
        auto blank=d20::readBoundedFile(image,d20::FloppyController::imageSize);
        const auto* p=static_cast<const d20::Byte*>(blank.getData());std::vector<d20::Byte> bytes(p,p+blank.getSize());
        NativeFixture source(*firmware);
        std::vector<unsigned> name{8,0,0};for(char c:std::string("ALL SAVE  "))name.push_back(unsigned(c));
        source.midi(sysexPacket(0x12,name));source.midi(sysexPacket(0x12,{9,0,0,0,77,2,1}));
        if(recorded){
            source.tap("sequencer");source.tap("edit");for(unsigned i=0;i<4;++i)source.tap("displayUp");
            source.tap("enter");source.tap("enter");source.tap("cursorRight");source.tap("start");source.run(2200);
            source.midi({0x90,65,100,0x91,69,90});source.run(250);source.midi({0x80,65,64,0x81,69,64});source.run(500);
            if(extraNotes>2)for(unsigned batch=0;batch<32;++batch){std::vector<d20::Byte> notes;for(unsigned i=0;i<50;++i){const auto key=d20::Byte(48+i%12);notes.insert(notes.end(),{0x90,key,100,0x80,key,64});}source.midi(notes);}
            source.tap("stop");source.run(2500);source.tap("exit");
        }
        const auto before=source.m.toolsMemory();
        const auto pointers=[](const d20::ToolsMemory& memory){const auto p=[&](unsigned at){return unsigned(memory.sequencer[at])|(unsigned(memory.sequencer[at+1])<<8)|(unsigned(memory.sequencer[at+2])<<16);};std::cout<<"live pointers source="<<std::hex<<p(0)<<" count="<<p(0x13)<<" base="<<p(0x3451)<<" tail="<<p(0x34db)<<" gap="<<p(0x34cc)<<std::dec<<"\n";};pointers(*before);
        check(std::string(before->battery.begin()+0x80,before->battery.begin()+0x8a)=="ALL SAVE  ","firmware did not store All tone marker");
        source.m.insertFloppy(bytes,false);source.tap("dataTransfer");source.tap("cursorLeft");source.tap("cursorLeft");source.tap("valueUp");source.tap("enter");source.page("Disk Save  Sure?");source.tap("enter");source.page("Complete");
        const auto savedImage=source.m.floppyBytes();auto native=FloppyManager::inspectFiles(cli,savedImage);
        check(native.count("A.111")==1,"firmware All save not extracted as A.111");const auto& saved=native.at("A.111");
        const auto savedFile=files.folder.getChildFile(juce::String(extraNotes)+".111");check(savedFile.replaceWithData(saved.data(),saved.size()),"cannot write private All evidence");
        std::cout<<"All saved: "<<saved.size()<<" event bytes="<<(unsigned(saved[0x13])|(unsigned(saved[0x14])<<8)|(unsigned(saved[0x15])<<16))<<"\n";
        const auto document=d20::tools::inspect(saved,"firmware All");const auto expected=d20::tools::liveDocument(*before);
        for(unsigned area:{5u,7u,8u,9u,10u,11u,12u})check(document.areas.at(area).data==expected.areas.at(area).data,"Tools All sections differ from original pre-save RAM");
        d20::tools::Midi exported;
        if(recorded){d20::tools::Options options;options.rhythm=false;exported=d20::tools::exportMidi(document,options);unsigned on=0;for(const auto& track:exported.tracks)for(const auto& event:track.events)if((event.bytes[0]&0xf0)==0x90&&event.bytes.size()==3&&event.bytes[2])++on;check(on==(extraNotes>2?1602u:2u),"Tools native All export lost recorded note-ons");
            const auto live=d20::tools::exportMidi(expected,options);check(live.tracks.size()==exported.tracks.size(),"live/native All track count differs");for(unsigned i=1;i<live.tracks.size();++i){check(live.tracks[i].events.size()==exported.tracks[i].events.size(),"live capture lost long native All events");for(unsigned j=0;j<live.tracks[i].events.size();++j)check(live.tracks[i].events[j].tick==exported.tracks[i].events[j].tick&&live.tracks[i].events[j].bytes==exported.tracks[i].events[j].bytes,"live/native All note timing differs");}
        }
        if(extraNotes>2)check(saved.size()>49152,"long native All did not exceed old extraction cap");
        struct WireNote {std::uint64_t tick;std::vector<d20::Byte> bytes;};std::vector<WireNote> originalPlayback;
        if(recorded){
            source.playPage();source.tap("sequencer");source.tap("number1");source.tap("number2");d20::MidiStream parser;
            source.m.setMidiOutputHandler([&](std::uint64_t tick,d20::Byte byte){parser.byte(byte,[&](const auto& message){if((message.data[0]&0xf0)==0x90)originalPlayback.push_back({tick,{message.data.begin(),message.data.begin()+message.size}});});});
            source.hold("stop",true);source.tap("start");source.hold("stop",false);source.run(extraNotes>2?14000:5500);source.tap("stop");source.run(2500);source.m.setMidiOutputHandler({});
        }
        NativeFixture restored(*firmware);restored.m.insertFloppy(savedImage,false);
        restored.tap("dataTransfer");restored.tap("cursorRight");restored.page("Disk Load Sure?");
        check(restored.m.snapshot().lcd.row(1).find("A")!=std::string::npos,"All filename not selected");
        restored.tap("enter");restored.tap("write");restored.tap("enter");restored.page("Complete");restored.playPage();
        const auto after=restored.m.toolsMemory();pointers(*after);
        check(restored.m.floppyBytes()==savedImage&&restored.m.snapshot().floppyWrites==0,"native All load modified the source floppy");
        if(recorded){d20::tools::Options o;o.rhythm=false;const auto live=d20::tools::exportMidi(d20::tools::liveDocument(*after),o);check(live.tracks.size()==exported.tracks.size(),"loaded live All track count differs");for(unsigned i=1;i<live.tracks.size();++i){check(live.tracks[i].events.size()==exported.tracks[i].events.size(),"loaded live All event count differs");for(unsigned j=0;j<live.tracks[i].events.size();++j)check(live.tracks[i].events[j].tick==exported.tracks[i].events[j].tick&&live.tracks[i].events[j].bytes==exported.tracks[i].events[j].bytes,"loaded live/native All note data differs");}}

        for(auto span:std::vector<std::pair<unsigned,unsigned>>{{0x80,64*246},{0x4000,1024},{0x4400,4864},{0x5740,9408},{0x7c00,502},{0x7e00,340}}){
            check(std::equal(before->battery.begin()+span.first,before->battery.begin()+span.first+span.second,after->battery.begin()+span.first),"native All reload changed Sound/Rhythm records");
        }
        if(recorded){
            std::vector<d20::VoiceEvent> voices;restored.m.setVoiceHandler([&](const auto& e){voices.push_back(e);});
            restored.tap("sequencer");restored.hold("stop",true);restored.tap("start");restored.hold("stop",false);restored.run(extraNotes>2?14000:5500);restored.tap("stop");restored.run(2500);
            for(unsigned part=0;part<2;++part){auto note=std::find_if(voices.begin(),voices.end(),[&](const auto& e){return e.on&&e.part==part&&e.key==(part?69:65);});check(note!=voices.end(),"native All reload lost recorded Song lane");}
            restored.tap("number1");restored.tap("number2");
            struct Played {std::uint64_t tick;std::vector<d20::Byte> bytes;};std::vector<Played> played;d20::MidiStream parser;
            restored.m.setMidiOutputHandler([&](std::uint64_t tick,d20::Byte byte){parser.byte(byte,[&](const auto& message){if((message.data[0]&0xf0)==0x90)played.push_back({tick,{message.data.begin(),message.data.begin()+message.size}});});});
            restored.hold("stop",true);restored.tap("start");restored.hold("stop",false);restored.run(extraNotes>2?14000:5500);restored.tap("stop");restored.run(2500);restored.m.setMidiOutputHandler({});
            std::vector<d20::tools::Event> wanted;for(unsigned i=1;i<exported.tracks.size();++i)for(const auto& event:exported.tracks[i].events)if((event.bytes[0]&0xf0)==0x90)wanted.push_back(event);
            std::stable_sort(wanted.begin(),wanted.end(),[](const auto& a,const auto& b){return a.tick<b.tick;});
            check(played.size()==wanted.size(),"native All export differs from original MIDI OUT count");
            check(originalPlayback.size()==played.size(),"native All reload changed original MIDI OUT count");
            const auto tempo=40+2*saved[0x36];double maxScoreDifference=0,maxRoundTripDifference=0;
            for(unsigned i=0;i<wanted.size();++i){check(played[i].bytes==wanted[i].bytes&&played[i].bytes==originalPlayback[i].bytes,"native All export/reload differs from original MIDI OUT notes/order");const double actual=double(played[i].tick-played[0].tick)/12000,expectedMs=double(wanted[i].tick-wanted[0].tick)*60000/(96*tempo),beforeMs=double(originalPlayback[i].tick-originalPlayback[0].tick)/12000;maxScoreDifference=std::max(maxScoreDifference,std::abs(actual-expectedMs));maxRoundTripDifference=std::max(maxRoundTripDifference,std::abs(actual-beforeMs));}
            std::cout<<"All MIDI timing: score delta="<<maxScoreDifference<<" ms, save/load delta="<<maxRoundTripDifference<<" ms\n";
            check(maxRoundTripDifference<10,"native All reload changed original MIDI OUT timing");
            if(extraNotes<=2)check(maxScoreDifference<10,"native All export differs from original MIDI OUT timing");
        }
        std::cout<<"PASS: Tools parity and original firmware All save/extract/load preserves all Sound/Rhythm records"<<(recorded?" and recorded Song playback":"")<<".\n";
    }
}
