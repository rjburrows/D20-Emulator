inline void romLocationsTest(const juce::File& firmware,const juce::File& presets){
    const juce::File config(juce::SystemStats::getEnvironmentVariable("D20_TEST_ROM_LOCATIONS",{}));
    juce::MemoryBlock backup;const bool existed=config.existsAsFile();if(existed)check(config.loadFileAsData(backup),"cannot back up test preferences");
    struct Restore{juce::File file;juce::MemoryBlock bytes;bool existed;~Restore(){if(existed)file.replaceWithData(bytes.getData(),bytes.getSize());else file.deleteFile();}} restore{config,backup,existed};
    d20::SessionState paths;paths.firmwareFolder=firmware.getFullPathName().toStdString();paths.presetFolder=presets.getFullPathName().toStdString();d20::saveRomLocations(paths);
    const auto defaults=d20::loadRomLocations();check(defaults.firmwareFolder==paths.firmwareFolder&&defaults.presetFolder==paths.presetFolder&&!defaults.battery&&!defaults.floppy,"shared config contains more than locations");
    const auto automatic=[](D20Processor& p,bool success){const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(20);while(std::chrono::steady_clock::now()<deadline){const auto v=p.session.view();if(!v.busy&&((success&&v.loaded)||(!success&&!v.romLoadError.empty())))return v;std::this_thread::sleep_for(std::chrono::milliseconds(2));}throw std::runtime_error("automatic ROM defaults timed out");};
    D20Processor first;check(automatic(first,true).machine.factoryInitializations==1,"fresh defaults did not initialize independent sound RAM");
    const auto original=first.session.savedState();check(original->firmwareFolder==paths.firmwareFolder,"new instance did not use shared locations");
    check(first.loadFolders(juce::File("/missing/d20/firmware"),presets),"bad folder not queued");done(first,1);
    check(d20::loadRomLocations().firmwareFolder==paths.firmwareFolder,"failed folder change overwrote defaults");
    TemporaryFolder alternate;
    for(const auto* name:{"D-20 A 1.12 27C256.BIN","D-20 B 1.12 27C256.BIN","D-20 C 1.11 27C512.BIN"})check(firmware.getChildFile(name).copyFileTo(alternate.folder.getChildFile(name)),"cannot prepare alternate ROM fixture");
    auto project=*original;project.firmwareFolder=alternate.folder.getFullPathName().toStdString();project.masterVolume=345;auto editedBattery=std::make_shared<d20::BatteryRam>(*project.battery);(*editedBattery)[0x80+200]^=1;project.battery=editedBattery;
    project.savedAtMs=1796234491000;
    const auto state=d20::encodeState(project);D20Processor restored;restored.setStateInformation(state.getData(),int(state.getSize()));
    const auto restoredView=done(restored,1);
    check(restoredView.loaded && restoredView.romLoadError.empty() && restoredView.previousStateTime==project.savedAtMs,
          "saved state did not supersede defaults cleanly");
    restored.setNonRealtime(true);
    restored.prepareToPlay(48000,256);
    juce::AudioBuffer<float> audio(2,256);
    juce::MidiBuffer midi;
    restored.processBlock(audio,midi);
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(restored.createEditor());
        const auto* label=dynamic_cast<const juce::Label*>(editor->findChildWithID("panel.status"));
        const auto expectedDate=juce::Time(project.savedAtMs).formatted("%d %b %Y %H:%M:%S");
        const juce::String expectedAudio=restoredView.reverbReady ? "LA32 + BOSS Reverb Running" : "Dry LA32 Running";
        check(label && label->getText() == "D20 Ready | " + expectedAudio + " | Loaded Previous state from " + expectedDate, "front-panel restore timestamp or audio status missing");
    }
    auto legacyProject=project;
    legacyProject.savedAtMs=0;
    const auto legacyBytes=d20::encodeState(legacyProject);
    const auto legacyFile=alternate.folder.getChildFile("Live Set & Sounds.d20state");
    check(legacyFile.replaceWithData(legacyBytes.getData(),legacyBytes.getSize()),"could not write saved state fixture");
    juce::MemoryBlock fileBytes;
    check(legacyFile.loadFileAsData(fileBytes),"could not read saved state fixture");
    d20::loadStandaloneStateFile(restored,fileBytes,legacyFile);
    const auto fromFile=done(restored,2);
    check(fromFile.previousStateFile=="Live Set & Sounds.d20state" && fromFile.previousStateTime==0,
          "legacy standalone state lost its source filename");
    restored.processBlock(audio,midi);
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(restored.createEditor());
        const auto* label=dynamic_cast<const juce::Label*>(editor->findChildWithID("panel.status"));
        const juce::String expectedAudio=fromFile.reverbReady ? "LA32 + BOSS Reverb Running" : "Dry LA32 Running";
        check(label && label->getText() == "D20 Ready | " + expectedAudio + " | Loaded Previous state from Live Set & Sounds.d20state",
              "file restore status lost its basename or audio status");
    }
    juce::MemoryBlock resaved;
    restored.getStateInformation(resaved);
    check(d20::decodeState(resaved.getData(),int(resaved.getSize())).loadedFileName.empty(),
          "source filename leaked into saved state");
    check(restored.session.savedState()->firmwareFolder==project.firmwareFolder&&restored.session.savedState()->masterVolume==345&&restored.session.savedState()->battery->at(0x80+200)==project.battery->at(0x80+200),"defaults replaced explicit project paths or RAM");
    check(d20::loadRomLocations().firmwareFolder==paths.firmwareFolder,"project restore replaced configured defaults");
    check(restored.loadFolders(alternate.folder,presets),"new validated default not queued");done(restored,3);
    check(d20::loadRomLocations().firmwareFolder==project.firmwareFolder&&first.session.savedState()->firmwareFolder==paths.firmwareFolder,"shared locations changed an existing instance");
    D20Processor second;automatic(second,true);check(second.session.savedState()->firmwareFolder==project.firmwareFolder,"later instance did not see new defaults");
    check(config.deleteFile(),"cannot remove test preferences");D20Processor seeded;seeded.setStateInformation(state.getData(),int(state.getSize()));done(seeded,1);
    check(d20::loadRomLocations().firmwareFolder==project.firmwareFolder,"validated project did not seed missing defaults");
    check(config.replaceWithText("corrupt"),"cannot prepare corrupt config");D20Processor bad;automatic(bad,false);
    check(!bad.session.view().loaded,"corrupt settings booted a machine");check(bad.loadFolders(firmware,presets),"config recovery not queued");done(bad,1);
    check(bad.session.view().loaded&&bad.session.view().romLoadError.empty()&&d20::loadRomLocations().firmwareFolder==paths.firmwareFolder,"corrupt defaults could not be repaired");
    check(config.deleteFile()&&config.createDirectory().wasOk(),"cannot prepare settings write failure");
    check(bad.loadFolders(firmware,presets),"nonwritable settings load rejected");done(bad,2);
    check(bad.session.view().loaded&&!bad.session.view().romDefaultsMessage.empty(),"settings write failure broke ROM loading or was hidden");
    check(config.deleteRecursively(),"cannot remove test settings directory");
    std::cout<<"PASS: shared validated ROM locations, automatic fresh-instance boot, explicit project precedence, independent RAM, non-invasive updates, first-project seeding and corrupt-config recovery.\n";
}
