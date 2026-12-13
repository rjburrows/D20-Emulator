inline void toolsManagerTest(){
    TemporaryFolder tmp;D20Processor p;auto& manager=*p.tools;
    const auto source=tmp.folder.getChildFile("source.syx");std::vector<unsigned> body{8,0,0};body.resize(259,0);const auto data=sysexPacket(0x12,body);check(source.replaceWithData(data.data(),data.size()),"source fixture write failed");
    const auto finish=[&](std::uint64_t count){const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(20);while(std::chrono::steady_clock::now()<deadline){auto v=manager.view();if(v.completed>=count&&!v.busy)return v;std::this_thread::sleep_for(std::chrono::milliseconds(2));}throw std::runtime_error("Tools job timeout");};
    check(manager.load(source),"source load rejected");auto v=finish(1);check(v.document&&v.preview&&v.document->areas.at(8).coverage()==256,"source summary not published");const auto previous=v.document;
    check(manager.load(tmp.folder.getChildFile("missing.222")),"missing file request rejected early");v=finish(v.completed+1);check(v.document==previous&&!v.busy&&!v.status.startsWith("Ready"),"failed load replaced source");
    check(manager.live(),"live request rejected early");v=finish(v.completed+1);check(v.status.contains("unavailable")&&v.document==previous,"unloaded source not handled");
    auto output=tmp.folder.getChildFile("invalid.mid");check(manager.exportMidi(output,{}),"MIDI validation request rejected");v=finish(v.completed+1);check(!output.exists()&&v.document==previous,"MIDI export invented native data");
    check(manager.load(source),"cancel request fixture rejected");manager.cancel();v=finish(v.completed+1);check(v.document==previous&&!v.busy,"cancelled source replaced previous document");
    juce::MemoryBlock actual;check(source.loadFileAsData(actual)&&actual.getSize()==data.size()&&std::equal(data.begin(),data.end(),static_cast<const d20::Byte*>(actual.getData())),"Tools altered input");
    std::cout<<"PASS: background source inspection/summaries, source protection, missing/unavailable source, export validation and cancellation.\n";
}
inline ToolsManager::View toolsDone(ToolsManager& manager,std::uint64_t completed){
    const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(10);
    while(std::chrono::steady_clock::now()<end){auto v=manager.view();if(!v.busy&&v.completed>=completed)return v;std::this_thread::sleep_for(std::chrono::milliseconds(1));}
    throw std::runtime_error("Tools controlled job timeout");
}
inline void toolsFailureCases(){
    TemporaryFolder tmp;d20::HostSession session;
    std::vector<unsigned> body{8,0,0};body.resize(259,0);const auto bytes=sysexPacket(0x12,body);
    struct Gate {std::atomic<unsigned> started{0},returned{0};std::atomic<bool> release{false};};
    struct Release {std::shared_ptr<Gate> gate;~Release(){gate->release=true;}};
    const auto waitFor=[](const std::function<bool()>& predicate){const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(3);while(!predicate()&&std::chrono::steady_clock::now()<end)std::this_thread::sleep_for(std::chrono::milliseconds(1));check(predicate(),"controlled Tools reader never reached expected state");};
    const auto reader=[bytes](const std::shared_ptr<Gate>& gate){return ToolsManager::Reader{[gate,bytes](const juce::File& file){
        if(file.getFileName().startsWith("blocked")){++gate->started;while(!gate->release)std::this_thread::sleep_for(std::chrono::milliseconds(1));++gate->returned;}
        if(file.getFileName()=="unexpected")throw 17;
        return bytes;
    }};};
    {
        auto gate=std::make_shared<Gate>();Release release{gate};ToolsManager manager(session,250,reader(gate));
        check(manager.load(tmp.folder.getChildFile("good")),"controlled good load rejected");auto v=toolsDone(manager,1);check(bool(v.document),"controlled reader did not parse source");auto old=v.document;
        check(manager.load(tmp.folder.getChildFile("blocked")),"controlled timeout request rejected");waitFor([&]{return gate->started.load()==1;});check(!manager.load(tmp.folder.getChildFile("busy")),"busy Tools manager accepted another job");v=toolsDone(manager,2);check(v.status.contains("timed out")&&v.document==old,"read timeout changed previous document");
        check(manager.load(tmp.folder.getChildFile("newer")),"retry after timeout rejected");v=toolsDone(manager,3);check(v.document&&v.document->name=="newer","retry after blocked read failed");auto newer=v.document;gate->release=true;waitFor([&]{return gate->returned.load()==1;});std::this_thread::sleep_for(std::chrono::milliseconds(20));check(manager.view().document==newer,"late reader applied over a newer result");
        check(manager.load(tmp.folder.getChildFile("unexpected")),"unexpected-exception fixture rejected");v=toolsDone(manager,4);check(v.status.contains("Unexpected Tools error")&&v.document==newer,"nonstandard reader exception escaped or replaced source");
        check(manager.load(tmp.folder.getChildFile("retry")),"retry after unexpected exception rejected");check(toolsDone(manager,5).document->name=="retry","unexpected exception stopped Tools worker");manager.stop();check(!manager.live(),"stopped Tools manager accepted a new job");
    }
    {
        auto gate=std::make_shared<Gate>();Release release{gate};ToolsManager manager(session,5000,reader(gate));
        check(manager.load(tmp.folder.getChildFile("blocked-cancel")),"controlled cancel request rejected");waitFor([&]{return gate->started.load()==1;});const auto progress=manager.view();check(progress.busy&&progress.completed==0&&progress.activitySerial>0&&progress.preview&&progress.preview->find("Opening source:")!=std::string::npos,"progress is not published before job completion");manager.cancel();auto v=toolsDone(manager,1);check(v.preview&&v.preview->find("Operation cancelled:")!=std::string::npos,"cancellation not logged");check(v.status.contains("cancelled")&&!v.document,"cancelled first reader published a document");
        check(manager.load(tmp.folder.getChildFile("after-cancel")),"retry after cancellation rejected");v=toolsDone(manager,2);auto newer=v.document;gate->release=true;waitFor([&]{return gate->returned.load()==1;});std::this_thread::sleep_for(std::chrono::milliseconds(20));check(manager.view().document==newer,"cancelled reader published after retry");
    }
    {
        auto gate=std::make_shared<Gate>();Release release{gate};auto manager=std::make_unique<ToolsManager>(session,5000,reader(gate));check(manager->load(tmp.folder.getChildFile("blocked-destroy")),"controlled shutdown request rejected");waitFor([&]{return gate->started.load()==1;});
        const auto start=std::chrono::steady_clock::now();manager.reset();check(std::chrono::steady_clock::now()-start<std::chrono::seconds(1),"Tools destruction waited on blocked source");gate->release=true;waitFor([&]{return gate->returned.load()==1;});
    }
    {
        auto gate=std::make_shared<Gate>();Release release{gate};ToolsManager manager(session,80,reader(gate));
        for(unsigned i=0;i<4;++i){check(manager.load(tmp.folder.getChildFile("blocked-"+juce::String(i))),"reader quota fixture rejected");auto v=toolsDone(manager,i+1);check(v.status.contains("timed out"),"blocked reader did not time out");}
        check(manager.load(tmp.folder.getChildFile("quota")),"reader quota check rejected before execution");auto v=toolsDone(manager,5);check(v.status.contains("readers are blocked")&&gate->started==4,"Tools reader quota failed to bound outstanding reads");gate->release=true;waitFor([&]{return gate->returned.load()==4;});
        check(manager.load(tmp.folder.getChildFile("released")),"retry after reader quota release rejected");check(bool(toolsDone(manager,6).document),"reader capacity was not released");
    }
    std::cout<<"PASS: Tools read timeout/retry, busy/stopped rejection, cancellation, stale results, prompt destruction, four-reader quota and unexpected-exception recovery.\n";
}
inline void toolsExportCases(){
    TemporaryFolder tmp;d20::HostSession session;ToolsManager manager(session);auto v=manager.view();
    check(manager.selectMounted("absent.333"),"missing mounted request rejected early");v=toolsDone(manager,1);check(v.status.contains("unavailable"),"missing mounted source not handled");
    check(manager.mounted({},{}),"empty floppy request rejected early");v=toolsDone(manager,2);check(v.status.contains("No floppy"),"missing media not handled");
    std::vector<d20::Byte> raw(12288);raw[0]=4;for(unsigned id=0;id<32;++id){unsigned start=0x100+294*id;raw[start]=3;for(unsigned at=3;at<294;at+=3){raw[start+at]=255;raw[start+at+1]=128;}}raw[0x101]=1;raw[0x103]=0;raw[0x104]=36;raw[0x105]=100;raw[0x2600]=1;raw[0x2602]=32;std::copy_n(raw.begin()+0x1e00,0x600,raw.begin()+0x2a00);
    const auto source=tmp.folder.getChildFile("pattern.444");check(source.replaceWithData(raw.data(),raw.size()),"native pattern fixture failed");check(manager.load(source),"pattern load rejected");v=toolsDone(manager,3);check(v.document&&v.document->kind=="RHYTHM","pattern source not loaded");const auto document=v.document;
    d20::tools::Options options;options.mode=d20::tools::Options::Mode::Pattern;options.pattern=32;options.gate=17;options.channel=15;
    check(manager.exportMidi(tmp.folder.getChildFile("missing/report.mid"),options),"bad destination job rejected early");v=toolsDone(manager,v.completed+1);check(v.status.contains("folder does not exist")&&v.document==document,"bad destination changed source");
    auto output=tmp.folder.getChildFile("pattern.mid");check(manager.exportMidi(output,options),"MIDI job rejected");v=toolsDone(manager,v.completed+1);check(v.status.startsWith("Saved:")&&output.existsAsFile(),"MIDI export failed");auto input=output.createInputStream();juce::MidiFile midi;check(input&&midi.readFrom(*input)&&midi.getTimeFormat()==96&&midi.getNumTracks()==2,"export is not a valid SMF");bool found=false;for(int i=0;i<midi.getTrack(1)->getNumEvents();++i){auto message=midi.getTrack(1)->getEventPointer(i)->message;if(message.isNoteOn()){check(message.getChannel()==16&&message.getNoteNumber()==36&&message.getVelocity()==100,"MIDI values changed");found=true;}}check(found,"MIDI notes missing");
    check(v.preview&&v.preview->find("Notes: 1")!=std::string::npos&&v.preview->find("Tempo: 120 BPM")!=std::string::npos&&v.preview->find("Rhythm channel: 16")!=std::string::npos&&v.preview->find("Rhythm gate: 17 ticks")!=std::string::npos&&v.preview->find(output.getFullPathName().toStdString())!=std::string::npos,"MIDI export metrics or saved destination missing");
    const auto before=output.loadFileAsString();check(manager.exportMidi(output,options),"overwrite fixture rejected early");v=toolsDone(manager,v.completed+1);check(v.status.contains("exists")&&output.loadFileAsString()==before,"MIDI output overwritten");check(v.preview&&v.preview->find("Operation failed:")!=std::string::npos&&v.preview->find("Pattern P-51 MIDI saved")!=std::string::npos,"export failure lost activity history or was not logged");
    auto wrong=tmp.folder.getChildFile("wrong-ROM.bin");juce::MemoryBlock invalid(131072,true);check(wrong.replaceWithData(invalid.getData(),invalid.getSize()),"bad factory fixture failed");auto bad=tmp.folder.getChildFile("bad.mid");check(manager.exportMidi(bad,options,wrong),"factory job rejected early");v=toolsDone(manager,v.completed+1);check(v.status.contains("SHA-256")&&!bad.exists(),"bad ROM produced MIDI");
    options.mode=d20::tools::Options::Mode::AllPatterns;options.userPatternsOnly=true;options.includeChain=true;
    check(manager.exportMidi(tmp.folder,options),"user pattern batch request rejected");v=toolsDone(manager,v.completed+1);const auto batch=tmp.folder.getChildFile("D20-Rhythm");check(v.status.startsWith("Saved:")&&batch.isDirectory()&&batch.getNumberOfChildFiles(juce::File::findFiles)==33,"user batch missing files");
    for(unsigned id=32;id<64;++id){auto f=batch.getChildFile("P-"+juce::String(id/8+1)+juce::String(id%8+1)+".mid");auto stream=f.createInputStream();juce::MidiFile song;check(stream&&song.readFrom(*stream)&&song.getNumTracks()==2&&song.getTimeFormat()==96,"per-pattern output invalid");}
    auto chainStream=batch.getChildFile("Rhythm-Chain.mid").createInputStream();juce::MidiFile chain;check(chainStream&&chain.readFrom(*chainStream)&&chain.getNumTracks()==2,"chain is not a separate single file");check(v.preview&&v.preview->find("33 files")!=std::string::npos&&v.preview->find("User patterns P-51..P-88")!=std::string::npos,"batch metrics missing");
    options.includeChain=false;check(manager.exportMidi(tmp.folder,options),"second batch rejected");v=toolsDone(manager,v.completed+1);check(tmp.folder.getChildFile("D20-Rhythm-1").getNumberOfChildFiles(juce::File::findFiles)==32&&batch.getNumberOfChildFiles(juce::File::findFiles)==33,"new batch overwrites previous output or includes unrequested chain");
    options.userPatternsOnly=false;check(manager.exportMidi(tmp.folder,options),"missing ROM batch request rejected");v=toolsDone(manager,v.completed+1);check(v.status.contains("preset ROM")&&!tmp.folder.getChildFile("D20-Rhythm-2").exists(),"all patterns silently omitted ROM slots or published partial batch");
    raw[0x100+31*294]=8;check(source.replaceWithData(raw.data(),raw.size())&&manager.load(source),"late-invalid user fixture failed");v=toolsDone(manager,v.completed+1);options.userPatternsOnly=true;check(manager.exportMidi(tmp.folder,options),"late-invalid batch not queued");v=toolsDone(manager,v.completed+1);check(v.status.contains("Invalid pattern header")&&!tmp.folder.getChildFile("D20-Rhythm-2").exists(),"late validation error left a partial batch");
    std::cout<<"PASS: native MIDI values, missing sources/folders, factory hash validation and output overwrite protection.\n";
}

inline void toolsWriteFailureCases(){
    {
        TemporaryFolder temp;
        const auto target = temp.folder.getChildFile("export.mid");
        for (bool cancel : {true, false}) {
            bool failed = false;
            try {
                d20::tools::publishExport(target, {1,2,3}, [&] {
                    if (!cancel) check(target.replaceWithText("competitor"), "could not simulate competing export");
                    return cancel;
                });
            } catch (const std::runtime_error&) { failed = true; }
            check(failed && (cancel ? !target.exists() : target.loadFileAsString() == "competitor"),
                  "interrupted export left output or replaced a competing file");
            check(temp.folder.getNumberOfChildFiles(juce::File::findFiles) == (cancel ? 0 : 1),
                  "export left temporary data");
        }
    }
#if !JUCE_WINDOWS
    TemporaryFolder tmp;d20::HostSession session;ToolsManager manager(session);
    std::vector<unsigned> body{8,0,0};body.resize(259,0);const auto bytes=sysexPacket(0x12,body);const auto source=tmp.folder.getChildFile("permission.syx");check(source.replaceWithData(bytes.data(),bytes.size()),"permission fixture failed");
    check(manager.load(source),"permission source load rejected");auto view=toolsDone(manager,1);const auto previous=view.document;
    struct RestorePermissions {std::filesystem::path path;~RestorePermissions(){std::error_code error;std::filesystem::permissions(path,std::filesystem::perms::owner_all,error);}};
    {
        const auto path=std::filesystem::u8path(source.getFullPathName().toStdString());RestorePermissions restore{path};std::error_code error;std::filesystem::permissions(path,std::filesystem::perms::none,error);
        juce::FileInputStream probe(source);
        if(!error&&!probe.openedOk()){check(manager.load(source),"permission-denied load rejected before validation");view=toolsDone(manager,2);check(view.status.contains("Could not open source")&&view.document==previous,"permission-denied read replaced previous result");}
        else std::cout<<"SKIP: filesystem does not enforce read-denial permissions for this user.\n";
    }
    std::cout<<"PASS: read-permission failures preserve the previous source where enforced.\n";
#endif
}
inline void toolsLiveRomTest(const std::shared_ptr<const d20::Firmware>& images){
    TemporaryFolder tmp;D20Processor p;check(p.session.submit(d20::HostSession::Action::Load,images),"live Tools ROM fixture rejected");done(p,1);
    const auto before=p.session.savedState();const auto generation=p.session.audioGeneration(),ticks=p.session.view().machine.ticks;auto& manager=*p.tools;
    check(manager.live(),"owned-ROM live Tools capture rejected");auto v=toolsDone(manager,1);check(v.document&&v.document->name=="Current instance","owned-ROM live Tools capture failed");
    d20::tools::Options options;options.mode=d20::tools::Options::Mode::AllPatterns;
    check(manager.exportMidi(tmp.folder,options),"owned-ROM background pattern export rejected");v=toolsDone(manager,2);check(v.status.startsWith("Saved:"),v.status.toRawUTF8());const auto batch=tmp.folder.getChildFile("D20-Rhythm");check(batch.getNumberOfChildFiles(juce::File::findFiles)==64,"loaded-ROM export did not produce all 64 pattern files");for(unsigned id=0;id<64;++id){auto input=batch.getChildFile("P-"+juce::String(id/8+1)+juce::String(id%8+1)+".mid").createInputStream();juce::MidiFile midi;check(input&&midi.readFrom(*input)&&midi.getNumTracks()==2&&midi.getTimeFormat()==96,"ROM/user pattern is not a separate valid SMF");}
    check(p.session.savedState()->battery==before->battery&&p.session.audioGeneration()==generation&&p.session.view().machine.ticks==ticks,"live Tools export changed RAM, transport or advanced firmware");
    const auto captured=v.document;unsigned completed=p.session.view().completed;
    check(p.session.tapPanel(3,3),"rhythm page rejected");done(p,++completed);check(p.session.holdPanel(4,3,true),"tempo hold rejected");done(p,++completed);check(p.session.setValueSlider(1023),"tempo slider rejected");done(p,++completed);check(p.session.holdPanel(4,3,false),"tempo release rejected");done(p,++completed);
    const auto settings=p.session.toolsSnapshot().get();check(settings->sequencer[0x34d0]==105,"firmware tempo did not change to 250");check(p.session.view().machine.tempoBpm==250,"published system tempo differs from firmware");
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
        auto* ui=dynamic_cast<ToolsOverlay*>(editor->findChildWithID("tools.dialog"));
        check(ui&&!ui->isVisible(),"Tools overlay started open");
        ui->show(1);
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(1);
        while(ui->currentTempo.getText()!="D-20 tempo: 250 BPM"&&std::chrono::steady_clock::now()<deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            juce::Timer::callPendingTimersSynchronously();
        }
        check(ui->currentTempo.getText()=="D-20 tempo: 250 BPM","opening Tools did not show live system tempo");
        ui->close();
    }
    const auto exportedTempo=[&](const juce::File& file){auto input=file.createInputStream();juce::MidiFile midi;check(input&&midi.readFrom(*input),"tempo output invalid");for(int i=0;i<midi.getTrack(0)->getNumEvents();++i){auto message=midi.getTrack(0)->getEventPointer(i)->message;if(message.isTempoMetaEvent())return message.getTempoSecondsPerQuarterNote();}throw std::runtime_error("tempo meta event missing");};
    options.mode=d20::tools::Options::Mode::Pattern;options.pattern=32;const auto currentFile=tmp.folder.getChildFile("current-tempo.mid");check(manager.exportMidi(currentFile,options),"current tempo export rejected");v=toolsDone(manager,v.completed+1);check(std::abs(exportedTempo(currentFile)-0.24)<0.000001&&v.document==captured&&v.preview->find("Using current D-20 tempo: 250 BPM")!=std::string::npos,"export used stale captured tempo or changed source");
    options.tempo=80;const auto overrideFile=tmp.folder.getChildFile("override-tempo.mid");check(manager.exportMidi(overrideFile,options),"override export rejected");v=toolsDone(manager,v.completed+1);check(std::abs(exportedTempo(overrideFile)-0.75)<0.000001,"system tempo replaced explicit override");
    std::cout<<"PASS: actual Tools live capture/background export uses the owned instance ROM, decodes all 64 factory/user patterns and leaves firmware RAM/ticks/transport unchanged.\n";
}

inline void toolsUiSections(){
    {ToolsOverlay ui([]{});check(ui.tempo.getText().isEmpty()&&ui.options().tempo==0,"UI does not default to D-20 tempo");ui.setSystemTempo(140);check(ui.currentTempo.getText()=="D-20 tempo: 140 BPM"&&ui.options().tempo==0,"current tempo display changed auto mode");ui.tempo.setText("80");ui.setSystemTempo(150);check(ui.currentTempo.getText().contains("150 BPM")&&ui.options().tempo==80,"live tempo did not refresh or replaced override");ui.setSystemTempo(0);check(ui.currentTempo.getText().contains("unavailable"),"missing system displays stale BPM");check(ui.options().tempo==80,"manual tempo override lost");ui.tempo.clear();ui.patterns.setSelectedId(4,juce::sendNotificationSync);check(ui.options().userPatternsOnly&&ui.options().mode==d20::tools::Options::Mode::AllPatterns,"user-only UI selection missing");ui.patterns.setSelectedId(2,juce::sendNotificationSync);check(!ui.options().userPatternsOnly&&ui.options().allPatternSlots,"all patterns UI selection excludes slots");check(ui.pattern.getItemText(0).contains("ROM")&&ui.pattern.getItemText(32).contains("User"),"pattern source labels missing");}

    TemporaryFolder tmp;D20Processor processor;auto images=std::make_shared<d20::Firmware>();images->main[0x2080]=0x27;images->main[0x2081]=0xfe;images->sequencer[0]=0x18;images->sequencer[1]=0xfe;check(processor.session.submit(d20::HostSession::Action::Load,images),"UI source fixture failed");done(processor,1);const auto generation=processor.session.audioGeneration();
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());editor->setVisible(true);auto* tools=dynamic_cast<ToolsOverlay*>(editor->findChildWithID("tools.dialog"));check(tools&&tools->onOpen,"Tools missing");tools->show(1);auto v=toolsDone(*processor.tools,1);tools->update(v,true,false);check(v.document&&v.document->name=="Current instance","Tools initial capture failed");
    tools->show(2);check(tools->options().mode==d20::tools::Options::Mode::Song&&tools->trackMask()==511,"Song track selection missing");tools->none.onClick();check(!tools->midi.isEnabled()&&tools->trackMask()==0,"empty Song selection enabled");tools->tracks[4].setToggleState(true,juce::dontSendNotification);tools->tracks[4].onClick();check(tools->options().songTracks==16&&tools->midi.isEnabled(),"single Song track not selected");tools->all.onClick();check(tools->channel.getText()=="Rhythm channel 10","rhythm channel label is ambiguous");
    const auto completed=v.completed;auto progress=v;progress.activitySerial+=1;progress.preview=std::make_shared<const std::string>("Export progress visible before completion");tools->update(progress,true,false);check(tools->preview.getText().contains("before completion")&&progress.completed==completed,"UI did not refresh in-progress activity independently of completion");tools->update(v,true,false);
    tools->show(3);tools->none.onClick();check(!tools->d110.isEnabled(),"empty D-110 selection enabled");tools->all.onClick();auto options=tools->d110Options();check(options.blocks==15&&options.midi,"D-110 category/format selection missing");
    for(unsigned batch=0;batch<2;++batch){check(processor.tools->exportD110(tmp.folder,options),"D-110 batch not queued");v=toolsDone(*processor.tools,v.completed+1);check(v.status.startsWith("Saved D-110"),v.status.toRawUTF8());check(v.preview&&v.preview->find("64 Tones, 128 Timbres, 85 Rhythm Setup keys, 128 Performance Patches")!=std::string::npos&&v.preview->find("64 patches, 32 SysEx messages")!=std::string::npos&&v.preview->find("D-110 export complete: 5 files")!=std::string::npos&&v.preview->find("generation")==std::string::npos,"D-110 activity metrics missing or contain debug state");const auto folder=tmp.folder.getChildFile(batch?"D20-D110-1":"D20-D110");check(folder.getNumberOfChildFiles(juce::File::findFiles)==5,"D-110 batch missing categories/banks");for(const auto& file:folder.findChildFiles(juce::File::findFiles,false,"*.mid")){auto input=file.createInputStream();juce::MidiFile midi;check(input&&midi.readFrom(*input)&&midi.getNumTracks()==2,"D-110 output is not a valid Standard MIDI file");bool sysex=false;for(int i=0;i<midi.getTrack(1)->getNumEvents();++i)sysex|=midi.getTrack(1)->getEventPointer(i)->message.isSysEx();check(sysex,"D-110 MIDI file lacks SysEx");}}
    auto invalid=options;invalid.blocks=0;check(processor.tools->exportD110(tmp.folder,invalid),"empty-category job rejected early");v=toolsDone(*processor.tools,v.completed+1);check(v.status.contains("select at least one")&&!tmp.folder.getChildFile("D20-D110-2").exists(),"failed export published partial folder");tools->update(v,true,false);
    for(int percent=75;percent<=250;percent+=25){processor.editorZoom=unsigned(percent);const float scale=float(percent)/100;editor->setScaleFactor(1.25f);editor->setSize(juce::roundToInt(1280*scale),juce::roundToInt(590*scale));editor->resized();for(unsigned operation=1;operation<=3;++operation){tools->show(operation);check(!tools->findChildWithID("tools.refresh")&&!tools->findChildWithID("tools.save"),"Report controls remain in build");for(int i=0;i<tools->getNumChildComponents();++i){auto* control=tools->getChildComponent(i);if(!control->isVisible())continue;check(tools->getLocalBounds().contains(control->getBounds()),"Tools control outside dialog");if(!dynamic_cast<juce::Button*>(control)&&!dynamic_cast<juce::ComboBox*>(control)&&!dynamic_cast<juce::TextEditor*>(control))continue;for(int y=1;y<control->getHeight()-1;y+=5)for(int x=1;x<control->getWidth()-1;x+=5){auto point=editor->getLocalPoint(control,juce::Point<float>(float(x),float(y)));auto* target=editor->getComponentAt(point);check(target&&(target==control||control->isParentOf(target)),"Tools control hit target obscured");}}
        const auto path=juce::SystemStats::getEnvironmentVariable("D20_TEST_TOOLS_SCREENSHOT",{});if(path.isNotEmpty()&&percent==100){juce::Image image(juce::Image::RGB,editor->getWidth(),editor->getHeight(),true);juce::Graphics g(image);editor->paintEntireComponent(g,true);auto stream=juce::File(path+"-page-"+juce::String(operation)+".png").createOutputStream();check(stream&&juce::PNGImageFormat().writeImageToStream(image,*stream),"Tools render failed");}
    }}tools->close();check(processor.session.audioGeneration()==generation,"Tools exports changed source generation");std::cout<<"PASS: Rhythm/Song/selected tracks, D-110 categories/multiple MIDI files, fresh capture, unique batch folders, empty-selection rejection and scaled hit targets.\n";
}

inline void toolsActivityBounds(){
    TemporaryFolder tmp;d20::HostSession session;ToolsManager manager(session);
    for(unsigned i=0;i<55;++i){check(manager.exportMidi(tmp.folder.getChildFile("job-"+juce::String(i)+".mid"),{}),"activity retention fixture not queued");auto v=toolsDone(manager,i+1);check(v.preview&&v.preview->size()<=32000,"activity log grows without bound");}
    const auto v=manager.view();check(v.completed==55&&v.activitySerial>=110&&v.preview->find("job-54.mid")!=std::string::npos&&v.preview->find("job-0.mid")==std::string::npos,"activity retention lost newest events or changed completion semantics");
    std::cout<<"PASS: bounded activity history retains latest failures without advancing job completion for progress updates.\n";
}
