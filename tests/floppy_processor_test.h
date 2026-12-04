template<class Manager>
auto waitForMediaJob(Manager& manager, std::uint64_t expected) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    auto view = manager.view();
    while (view.busy || view.completed < expected) {
        if (std::chrono::steady_clock::now() >= deadline)
            throw std::runtime_error("Media job timed out waiting for completion " +
                                     std::to_string(expected) + ", observed " +
                                     std::to_string(view.completed) + ": " + view.status.toStdString());
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        view = manager.view();
    }
    return view;
}

// Private integration: real host worker, project codec and separately installed CLI.
inline void floppyProcessorTest(const std::shared_ptr<const d20::Firmware>& images,const juce::File& firmware,const juce::File& presets) {
    const auto configured=juce::SystemStats::getEnvironmentVariable("D20_TEST_FLUXENGINE",{});
    if(configured.isEmpty()){std::cout<<"SKIP: CLI floppy integration (set D20_TEST_FLUXENGINE).\n";return;}
    const auto folder=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("d20-floppy-test","",false);
    check(folder.createDirectory().wasOk(),"could not create floppy fixture folder");
    struct Cleanup {juce::File folder;~Cleanup(){folder.deleteRecursively();}} cleanup{folder};
    D20Processor p;check(p.loadFolders(firmware,presets),"floppy fixture load failed");done(p,1);
    auto& manager=*p.floppies;
    check(manager.locate(juce::File(configured),false),"test CLI selection rejected");
    auto v=waitForMediaJob(manager, 1);check(v.ready&&v.executable==configured,"explicitly selected CLI unavailable");
    const auto image=folder.getChildFile("Library Floppy.img");
    check(manager.create(image),"Create Floppy rejected");v=waitForMediaJob(manager, v.completed+1);
    check(image.getSize()==d20::FloppyController::imageSize,v.status.toRawUTF8());
    juce::MemoryBlock original;check(image.loadFileAsData(original),"could not read created floppy");
    check(manager.create(image),"duplicate create not queued");v=waitForMediaJob(manager, v.completed+1);
    juce::MemoryBlock after;after.reset();image.loadFileAsData(after);check(after==original&&v.status.contains("exists"),"Create Floppy overwrote existing image");
    const auto generation=p.session.audioGeneration();
    check(manager.insert(image),"Insert Floppy rejected");v=waitForMediaJob(manager, v.completed+1);
    check(p.session.view().machine.floppyPresent&&p.session.audioGeneration()==generation,"insertion absent or reset audio");
    // Refresh must reject unsafe metadata before mounting or importing files.
    const auto nativeFolder=image.getSiblingFile(image.getFileName()+".files");
    const auto index=nativeFolder.getChildFile(".floppy-index.xml");
    const auto indexText=index.loadFileAsString();const auto mountedBefore=p.session.savedState()->floppy->image;
    const auto unsafeRefresh=[&](const char* expected){
        check(manager.refresh(image),"unsafe refresh not queued");v=waitForMediaJob(manager, v.completed+1);
        check(v.status.contains(expected)&&p.session.savedState()->floppy->image==mountedBefore,"unsafe refresh altered mounted snapshot");
        juce::MemoryBlock preserved;check(image.loadFileAsData(preserved)&&preserved==original,"unsafe refresh modified external image");
    };
    check(index.replaceWithText("<broken>"),"invalid index fixture failed");unsafeRefresh("Invalid");
    check(index.replaceWithData(juce::MemoryBlock(65537,true).getData(),65537),"large index fixture failed");unsafeRefresh("limit");
    const auto digest=juce::String::repeatedString("0",64);
    const auto root="<D20NativeFiles imageSHA256=\""+digest+"\">";
    const auto entry="<file name=\"TEST.333\" sha256=\""+digest+"\"/>";
    for(const auto& invalid:juce::StringArray{
        "<!DOCTYPE D20NativeFiles>"+root+"</D20NativeFiles>",root+entry+entry+"</D20NativeFiles>",
        root+"<other/></D20NativeFiles>",root+"<file>"+entry+"</file></D20NativeFiles>",
        root+entry.replace(digest,"&custom;")+"</D20NativeFiles>",root+entry.replace(digest,"123")+"</D20NativeFiles>"}) {
        check(index.replaceWithText(invalid),"malformed index fixture failed");
        unsafeRefresh("Invalid");
    }
    check(index.replaceWithText(indexText),"restore index fixture failed");
#if !JUCE_WINDOWS
    const auto indexTarget=folder.getChildFile("real-index.xml");check(index.moveFileTo(indexTarget),"move index fixture failed");
    std::filesystem::create_symlink(indexTarget.getFullPathName().toStdString(),index.getFullPathName().toStdString());
    unsafeRefresh("symbolic link");check(index.deleteFile()&&indexTarget.moveFileTo(index),"restore linked index failed");
    const auto folderTarget=folder.getChildFile("real-files");check(nativeFolder.moveFileTo(folderTarget),"move native folder fixture failed");
    std::filesystem::create_directory_symlink(folderTarget.getFullPathName().toStdString(),nativeFolder.getFullPathName().toStdString());
    unsafeRefresh("symbolic link");check(nativeFolder.deleteFile()&&folderTarget.moveFileTo(nativeFolder),"restore linked native folder failed");
#endif
    std::cout<<"PASS: Refresh rejects malformed/oversize indexes and linked metadata before changing mounted/external media.\n";
    const auto native=folder.getChildFile("TESTSND.333");juce::MemoryBlock sound(24576,true);sound.fillWith(0x37);
    check(native.replaceWithData(sound.getData(),sound.getSize()),"native fixture write failed");
    check(manager.putFile(native),"Put native file rejected");v=waitForMediaJob(manager, v.completed+1);check(v.status.contains("saved"),v.status.toRawUTF8());
    const auto output=folder.getChildFile("Native Files");check(manager.exportFiles(output),"Get native files rejected");v=waitForMediaJob(manager, v.completed+1);
    juce::MemoryBlock exported;check(output.getChildFile("TESTSND.333").loadFileAsData(exported)&&exported==sound,"FluxEngine putfile/getfile changed native bytes");
    check(manager.exportFiles(output),"repeat export rejected");v=waitForMediaJob(manager, v.completed+1);check(v.status.contains("exists"),"export silently overwrote accessible native file");
    // Tools extracts an immutable mounted-image copy, including private snapshots.
    const auto valid=folder.getChildFile("VALID.333");juce::MemoryBlock validSound(24576,true);static_cast<d20::Byte*>(validSound.getData())[0]=3;
    check(valid.replaceWithData(validSound.getData(),validSound.getSize())&&manager.putFile(valid),"valid Tools floppy fixture rejected");v=waitForMediaJob(manager, v.completed+1);
    // Force the second publication to fail after TESTSND.333 has been installed.
    const auto duplicate=folder.getChildFile("Rollback.img");
    check(image.copyFileTo(duplicate),"rollback fixture image copy failed");
    const auto duplicateMirror=folder.getChildFile("Rollback.img.files");
    check(duplicateMirror.getChildFile("VALID.333").createDirectory().wasOk(),"rollback fixture setup failed");
    const auto previousFile=duplicateMirror.getChildFile("TESTSND.333");
    const auto previousIndex=duplicateMirror.getChildFile(".floppy-index.xml");
    const juce::String previousText="preserve my previous sound";
    check(previousFile.replaceWithText(previousText),"rollback original file setup failed");
    const auto previousManifest=root+entry.replace("TEST.333","TESTSND.333").replace(digest,juce::SHA256(previousFile).toHexString())+"</D20NativeFiles>";
    check(previousIndex.replaceWithText(previousManifest),"rollback original index setup failed");
    check(manager.insert(duplicate),"rollback fixture insertion failed");v=waitForMediaJob(manager, v.completed+1);
    check(v.status.contains("Invalid native floppy destination")
          && previousFile.loadFileAsString()==previousText
          && duplicateMirror.getChildFile("VALID.333").isDirectory()
          && previousIndex.loadFileAsString()==previousManifest,"partial mirror publication survived rollback");
    check(manager.insert(image),"original floppy reinsertion failed");v=waitForMediaJob(manager, v.completed+1);
    const auto immutable=p.session.savedState()->floppy->image;const auto fileBefore=image.loadFileAsString();
    auto& tools=*p.tools;check(tools.mounted(juce::File(configured),*p.session.savedState()->floppy),"mounted Tools inspection rejected");
    auto inspected=waitForMediaJob(tools, 1);check(inspected.mountedNames.size()==2,"mounted Tools inventory omitted native files");
    check(tools.selectMounted("VALID.333"),"mounted native-file selection rejected");inspected=waitForMediaJob(tools, 2);check(inspected.document&&inspected.document->kind=="SOUND","mounted native file not inspected");
    check(p.session.savedState()->floppy->image==immutable&&image.loadFileAsString()==fileBefore&&p.session.audioGeneration()==generation,"Tools extraction changed floppy or transport");
    std::cout<<"PASS: Tools mounted-image native extraction/selection, invalid first-file recovery and source/transport preservation.\n";
    const auto accessible=image.getSiblingFile(image.getFileName()+".files").getChildFile("TESTSND.333");
    juce::MemoryBlock mirrored;check(accessible.loadFileAsData(mirrored)&&mirrored==sound,"native files not accessible beside image");
    static_cast<d20::Byte*>(sound.getData())[0]=0x42;check(accessible.replaceWithData(sound.getData(),sound.getSize()),"native folder edit failed");
    const auto beforeRefresh=*p.session.savedState()->floppy->image;
#if !JUCE_WINDOWS
    const auto externalEdit=folder.getChildFile("External edit.img");
    const auto wrapper=folder.getChildFile("fluxengine-refresh-fixture");
    auto altered=beforeRefresh;
    altered.back()^=0xff;
    check(externalEdit.replaceWithData(altered.data(),altered.size()),"external edit fixture setup failed");
    const auto parameters=configured+"\n"+externalEdit.getFullPathName()+"\n"+image.getFullPathName()+"\n";
    check(folder.getChildFile("refresh-fixture.txt").replaceWithText(parameters,false,false,"\n")
          && juce::File(D20_CLI_FIXTURE).copyFileTo(wrapper) && wrapper.setExecutePermission(true),"refresh CLI fixture setup failed");
    check(manager.locate(wrapper,false),"refresh CLI fixture selection failed");v=waitForMediaJob(manager, v.completed+1);
    check(v.ready,v.status.toRawUTF8());
    check(manager.refresh(image),"concurrent refresh fixture rejected");v=waitForMediaJob(manager, v.completed+1);
    juce::MemoryBlock preserved;
    check(v.status.contains("changed during refresh")&&image.loadFileAsData(preserved)
          && preserved==juce::MemoryBlock(altered.data(),altered.size())
          && *p.session.savedState()->floppy->image==beforeRefresh,"refresh overwrote an image edit during FluxEngine preparation");
    check(image.replaceWithData(beforeRefresh.data(),beforeRefresh.size()),"restore concurrent refresh fixture failed");
    check(manager.locate(juce::File(configured),false),"real CLI reselection failed");v=waitForMediaJob(manager, v.completed+1);
    std::cout<<"PASS: Floppy refresh preserves a concurrent external image edit.\n";
#endif
    check(manager.refresh(image),"Refresh Floppy rejected");v=waitForMediaJob(manager, v.completed+1);check(v.status.contains("refreshed"),v.status.toRawUTF8());
    check(*p.session.savedState()->floppy->image!=beforeRefresh,"Refresh Floppy did not import edited native file");
    const auto refreshedOutput=folder.getChildFile("Refreshed Files");check(manager.exportFiles(refreshedOutput),"refreshed export rejected");v=waitForMediaJob(manager, v.completed+1);
    exported.reset();check(refreshedOutput.getChildFile("TESTSND.333").loadFileAsData(exported)&&exported==sound,"refreshed file bytes differ");
    juce::MemoryBlock state;p.getStateInformation(state);auto decoded=d20::decodeState(state.getData(),int(state.getSize()));
    check(decoded.floppy&&!decoded.floppy->externalLinked,"saved project automatically relinked external floppy");
    auto snapshot=decoded;auto external=*decoded.floppy->image;external.back()^=1;check(image.replaceWithData(external.data(),external.size()),"external edit failed");
    manager.persist(*p.session.savedState()->floppy);v=waitForMediaJob(manager, v.completed+1);
    after.reset();image.loadFileAsData(after);check(v.status.contains("External floppy changed")&&std::equal(external.begin(),external.end(),static_cast<const d20::Byte*>(after.getData())),"external conflict overwrote edited floppy");
    D20Processor restored;check(restored.session.submit(d20::HostSession::Action::Restore,images,std::make_shared<const d20::SessionState>(snapshot)),"snapshot restore rejected");done(restored,1);
    check(restored.session.view().machine.floppyPresent&&*restored.session.savedState()->floppy->image==*snapshot.floppy->image,"project snapshot not mounted independently");
    after.reset();image.loadFileAsData(after);check(std::equal(external.begin(),external.end(),static_cast<const d20::Byte*>(after.getData())),"restore overwrote external image");
    const auto copy=folder.getChildFile("Recovered.img");check(manager.saveAs(copy),"Save Floppy As rejected");v=waitForMediaJob(manager, v.completed+1);check(copy.getSize()==d20::FloppyController::imageSize&&p.session.savedState()->floppy->path==copy.getFullPathName().toStdString(),"Save Floppy As did not relink copy");
    auto& other=*restored.floppies;
    check(other.locate(juce::File(configured),false),"second instance CLI selection rejected");
    auto otherView=waitForMediaJob(other, 1);check(other.insert(copy),"second instance shared image insertion rejected");otherView=waitForMediaJob(other, otherView.completed+1);
    auto a=*p.session.savedState()->floppy,b=*restored.session.savedState()->floppy;
    auto aBytes=*a.image,bBytes=*b.image;aBytes.back()^=2;bBytes.back()^=4;
    a.image=std::make_shared<const std::vector<d20::Byte>>(aBytes);b.image=std::make_shared<const std::vector<d20::Byte>>(bBytes);
    manager.persist(a);other.persist(b);v=waitForMediaJob(manager, v.completed+1);otherView=waitForMediaJob(other, otherView.completed+1);
    const bool aSaved=v.status.startsWith("Floppy saved:"),bSaved=otherView.status.startsWith("Floppy saved:");
    check(aSaved!=bSaved,"two instances both overwrote a shared external floppy");
    juce::MemoryBlock concurrent;check(copy.loadFileAsData(concurrent),"shared image disappeared");const auto& winning=aSaved?aBytes:bBytes;
    check(concurrent.getSize()==winning.size()&&std::equal(winning.begin(),winning.end(),static_cast<const d20::Byte*>(concurrent.getData())),"shared image contained mixed concurrent writes");
    auto count=p.session.view().completed;check(p.session.ejectFloppy(),"Eject Floppy rejected");done(p,unsigned(count+1));
    check(!p.session.view().machine.floppyPresent&&!p.session.savedState()->floppy&&restored.session.view().machine.floppyPresent,"eject failed or affected another instance");
    check(manager.locate(folder.getChildFile("missing-cli")),"missing CLI probe rejected");v=waitForMediaJob(manager, v.completed+1);check(!v.ready&&v.status.contains("SysEx"),"missing CLI did not provide help");
    check(manager.insert(copy),"existing image requires CLI");v=waitForMediaJob(manager, v.completed+1);check(p.session.view().machine.floppyPresent,"missing CLI prevented existing-image insertion");
    // A save already holding the old disk must keep its baseline across a queued switch.
    auto pending=*p.session.savedState()->floppy;
    auto pendingBytes=*pending.image;
    pendingBytes.back()^=8;
    pending.image=std::make_shared<const std::vector<d20::Byte>>(pendingBytes);
    const auto nextCompletion=v.completed+2;
    check(manager.insert(image),"queued disk switch rejected");
    manager.persist(pending);
    v=waitForMediaJob(manager, nextCompletion);
    juce::MemoryBlock savedPending;
    check(v.status.startsWith("Floppy saved:")&&copy.loadFileAsData(savedPending)
          &&savedPending==juce::MemoryBlock(pendingBytes.data(),pendingBytes.size())
          &&p.session.savedState()->floppy->path==image.getFullPathName().toStdString(),
          "pending save lost its baseline or altered the newly mounted floppy");
    std::cout<<"PASS: A queued save retained its original floppy after switching images.\n";
    std::cout<<"PASS: real FluxEngine create/put/get, non-overwrite, host insert/eject without audio reset, folder refresh, conflict retention, shared-image locking, independent project snapshot and no-CLI insertion.\n";
}
