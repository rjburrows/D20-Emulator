// Included by juce_shell_test.cpp after the fixture helpers.

void boundedHostMidiOutput() {
    juce::MidiBuffer host,reserve;
    host.ensureSize(12);
    reserve.ensureSize(d20::HostMidiBuffer::storageBytes);
    const auto* storage=reserve.data.getRawDataPointer();
    const d20::Byte note[] {0x90, 60, 100};
    {
        d20::HostMidiBuffer output(host,reserve,true);
        check(host.data.getRawDataPointer()==storage,"small host buffer did not receive prepared storage");
        for (int i=0;i<128;++i) check(output.append(note,sizeof(note),i),"prepared output rejected MIDI");
        int offset=0;
        for (const auto event : host)
            check(event.samplePosition==offset++ && event.numBytes==3,"MIDI output changed order or timing");
        check(offset==128 && host.data.getRawDataPointer()==storage,"prepared MIDI buffer grew or lost messages");
    }
    // Simulate a host that replaces its callback buffer and retains the reserve.
    juce::MidiBuffer replacement;
    replacement.ensureSize(40);
    const auto* replacementStorage=replacement.data.getRawDataPointer();
    const auto capacity=replacement.data.getStorageCapacity();
    d20::HostMidiBuffer output(replacement,reserve,true);
    const auto events=unsigned(capacity)/(sizeof(note)+d20::HostMidiBuffer::headerBytes);
    for (unsigned i=0;i<events;++i) check(output.append(note,sizeof(note),int(i)),"usable host space was skipped");
    check(!output.append(note,sizeof(note),int(events))
          && replacement.data.getRawDataPointer()==replacementStorage
          && replacement.data.getStorageCapacity()==capacity,"undersized host buffer allocated or accepted a partial event");
    std::cout<<"PASS: live MIDI output uses prepared or host storage and preserves complete timestamped events.\n";
}

void hostMidiOutputAcrossCallbacks() {
    juce::MidiBuffer reserve;
    reserve.ensureSize(d20::HostMidiBuffer::storageBytes);
    const d20::Byte note[]{0x90,60,100};
    const d20::Byte release[]{0x80,60,0};
    std::array<d20::Byte,4096> sysex{};
    sysex.front()=0xf0;
    sysex[1]=0x7d;
    sysex.back()=0xf7;
    unsigned rejected=0;
    for (unsigned callback=0;callback<4;++callback) {
        juce::MidiBuffer host;
        const bool cramped=callback==1 || callback==2;
        host.ensureSize(cramped || callback==0 ? 40 : d20::HostMidiBuffer::storageBytes);
        const auto* supplied=host.data.getRawDataPointer();
        d20::HostMidiBuffer output(host,reserve,true);
        rejected+=!output.append(note,sizeof(note),3);
        rejected+=!output.append(sysex.data(),unsigned(sysex.size()),29);
        rejected+=!output.append(release,sizeof(release),61);
        unsigned count=0;
        const std::array<int,3> times{3,29,61};
        const std::array<int,3> lengths{3,int(sysex.size()),3};
        const std::array<const d20::Byte*,3> expected{note,sysex.data(),release};
        for (const auto event : host) {
            check(count<expected.size() && event.samplePosition==times[count] && event.numBytes==lengths[count]
                  && std::equal(event.data,event.data+event.numBytes,expected[count]),"callback altered a complete MIDI event");
            ++count;
        }
        check(count==(cramped?1u:3u),"buffer exhaustion lost a usable event or failed to recover");
        if (cramped) check(host.data.getRawDataPointer()==supplied,"a fresh short host buffer grew");
    }
    check(rejected==4,"consecutive callback exhaustion did not report all rejected events");
    std::cout<<"PASS: consecutive short host MIDI buffers reject complete events and recover when capacity returns.\n";
}

void floppyShutdownWrites() {
    TemporaryFolder temporary;
    const auto recovery = temporary.folder.getChildFile("Recovery");
    const auto image = temporary.folder.getChildFile("Mounted.img");
    std::vector<d20::Byte> original(d20::FloppyController::imageSize, 0x11);
    check(image.replaceWithData(original.data(), original.size()), "could not create original floppy");
    auto edited = std::make_shared<std::vector<d20::Byte>>(original);
    (*edited)[1234] = 0x42;
    const auto hash = juce::SHA256(original.data(), original.size()).toHexString().toStdString();

    D20Processor processor;
    auto firmware = std::make_shared<d20::Firmware>();
    firmware->main[0x2080] = 0x27;
    firmware->main[0x2081] = 0xfe;
    firmware->sequencer[0] = 0x18;
    firmware->sequencer[1] = 0xfe;
    auto& session = processor.session;
    check(session.submit(d20::HostSession::Action::Load, firmware), "floppy shutdown fixture load rejected");
    done(processor, 1);
    FloppyManager virtualDrive(session, recovery);
    check(virtualDrive.insert(image), "shutdown floppy mount was rejected");
    check(waitForMediaJob(virtualDrive, 1).status.startsWith("Floppy inserted"), "shutdown floppy mount failed");
    auto mounted = session.savedState()->floppy;
    check(mounted && mounted->path == image.getFullPathName().toStdString(), "shutdown fixture did not mount");
    auto media = *mounted;
    media.image = edited;
    virtualDrive.persist(media);
    virtualDrive.stop();
    juce::MemoryBlock written;
    const juce::MemoryBlock expected(edited->data(), edited->size());
    check(image.loadFileAsData(written) && written == expected, "shutdown lost a queued floppy edit");

    const d20::FloppyState physical{edited, "drive:1", false, true,
                                    std::make_shared<d20::FloppyLink>(d20::FloppyLink{hash, 1, "capture.img"})};
    // An unconfigured controller cannot start a real hardware write.
    FloppyManager physicalDrive(session, recovery);
    physicalDrive.persist(physical);
    auto later = physical;
    later.image = std::make_shared<const std::vector<d20::Byte>>(edited->size(), 99);
    bool refused = false;
    try { physicalDrive.persist(later); }
    catch (const std::runtime_error&) { refused = true; }
    check(refused, "second write admitted before physical recovery");
    physicalDrive.stop();
    const auto recovered = recovery.findChildFiles(juce::File::findFiles, false, "*.img");
    written.reset();
    check(recovered.size() == 1 && recovered[0].loadFileAsData(written) && written == expected
          && physicalDrive.view().recoveryFilename == recovered[0].getFileName()
          && physicalDrive.view().recoveryFolderAvailable,
          "shutdown did not preserve the physical working image");

    const auto blocked = temporary.folder.getChildFile("BlockedRecovery");
    check(blocked.replaceWithText("existing file"), "could not block recovery folder creation");
    FloppyManager failedRecovery(session, blocked);
    failedRecovery.persist(physical);
    failedRecovery.stop();
    const auto failure = failedRecovery.view();
    written.reset();
    check(failure.recoveryPending && failure.status.startsWith("Could not save physical write recovery")
          && blocked.loadFileAsString() == "existing file" && image.loadFileAsData(written) && written == expected,
          "failed recovery was hidden or altered an existing file");
    std::cout << "PASS: floppy shutdown drains edited images and reports exact physical recovery or its failure.\n";
}

void virtualMediaRecovery() {
    TemporaryFolder temp;
    const auto dir=temp.folder;
    D20Processor p;
    auto firmware=std::make_shared<d20::Firmware>();
    firmware->main[0x2080]=0x27; firmware->main[0x2081]=0xfe;
    firmware->sequencer[0]=0x18; firmware->sequencer[1]=0xfe;
    check(p.session.submit(d20::HostSession::Action::Load,firmware),"disk setup");
    done(p,1);
    FloppyManager manager(p.session,dir.getChildFile("Recovery"));
    unsigned job=0;
    const auto finish=[&](bool accepted) {
        check(accepted,"media job rejected");
        return waitForMediaJob(manager,++job);
    };
    const auto source=dir.getChildFile("Source.img");
    const auto copy=dir.getChildFile("Copy.img");
    const auto cli=copyCliFixture(dir,"native-fixture");
    finish(manager.create(source));
    check(finish(manager.locate(cli,false)).ready,"native fixture unavailable");
    check(finish(manager.insert(source)).status.startsWith("Floppy inserted"),"native extraction");
    const auto folder=dir.getChildFile("Source.img.files");
    const auto native=folder.getChildFile("ONE.333");
    const auto archive=dir.getChildFile("archive");
    check(native.loadFileAsString()=="A" && folder.moveFileTo(archive),"rename companion");
    check(finish(manager.refresh(source)).status.contains("refreshed") &&
          native.loadFileAsString()=="A" && archive.getChildFile("ONE.333").loadFileAsString()=="A",
          "missing companion not recreated independently");
    const auto original=p.session.savedState()->floppy->image;
    const auto renamed=folder.getChildFile("TWO.333");
    check(native.moveFileTo(renamed) && renamed.replaceWithText("B"),"external edit");
    check(finish(manager.refresh(source,true)).status.contains("write-protected"),"protected refresh accepted");
    check(p.session.savedState()->floppy->image==original && renamed.loadFileAsString()=="B","protected edit lost");
    auto changed=*original;
    changed[501]^=1;
    check(source.replaceWithData(changed.data(),changed.size()),"external disk change");
    check(finish(manager.refresh(source)).status.contains("Both the floppy image") &&
          renamed.loadFileAsString()=="B" && p.session.savedState()->floppy->image==original,
          "conflicting edits not preserved");
    check(source.replaceWithData(original->data(),original->size()),"restore image");
    check(finish(manager.refresh(source)).status.contains("refreshed") && renamed.loadFileAsString()=="B"
          && !native.exists() && p.session.savedState()->floppy->image->at(501)==42,"rename not imported");
    const auto mounted=p.session.savedState()->floppy;
    const auto protectedFile=dir.getChildFile("locked.img");
    check(protectedFile.replaceWithText("retain") && protectedFile.setReadOnly(true),"read-only target");
    const auto locked=finish(manager.saveAs(protectedFile));
    protectedFile.setReadOnly(false);
    check(locked.saveError.isNotEmpty() && protectedFile.loadFileAsString()=="retain","overwrote protected file");
    check(finish(manager.saveAs(protectedFile.getChildFile("invalid.img"))).saveError.isNotEmpty()
          && p.session.savedState()->floppy->link==mounted->link,"invalid destination changed mount");
#if !JUCE_WINDOWS
    const auto denied=dir.getChildFile("denied");
    check(denied.createDirectory().wasOk() && denied.setReadOnly(true),"restrict directory");
    const auto target=denied.getChildFile("image.img");
    if (!denied.hasWriteAccess())
        check(finish(manager.saveAs(target)).saveError.isNotEmpty() && !target.exists(),"permission failure lost");
    denied.setReadOnly(false);
#endif
    const auto stop=dir.getChildFile("disconnect-export");
    check(stop.replaceWithText("fail"),"arm disconnect");
    const auto failed=finish(manager.saveAs(copy));
    juce::MemoryBlock bytes;
    check(failed.saveError.isNotEmpty() && copy.loadFileAsData(bytes) &&
          bytes==juce::MemoryBlock(mounted->image->data(),mounted->image->size())
          && p.session.savedState()->floppy->path==copy.getFullPathName().toStdString()
          && !dir.getChildFile("Copy.img.files/.floppy-index.xml").exists(),
          "interrupted companion export lost image or published a false index");
    check(stop.deleteFile() && finish(manager.refresh(copy)).saveError.isEmpty()
          && dir.getChildFile("Copy.img.files/TWO.333").loadFileAsString()=="B","retry failed");
    const auto final=dir.getChildFile("Final.img");
    check(manager.saveAs(final),"shutdown Save As rejected");
    manager.stop();
    juce::MemoryBlock closed;
    check(final.loadFileAsData(closed) && closed==bytes && manager.view().completed==job+1
          && manager.view().saveError.isEmpty(),"shutdown did not drain Save As");
}

void physicalFloppyShutdownPhases() {
    for (const auto* phase : {"preflight","write","verify","partial","offline-preflight","offline-write","offline-verify"}) {
        TemporaryFolder temporary;
        const auto folder = temporary.folder;
        D20Processor processor;
        auto firmware = std::make_shared<d20::Firmware>();
        firmware->main[0x2080] = 0x27;
        firmware->main[0x2081] = 0xfe;
        firmware->sequencer[0] = 0x18;
        firmware->sequencer[1] = 0xfe;
        auto& session = processor.session;
        check(session.submit(d20::HostSession::Action::Load, firmware), "shutdown phase fixture load rejected");
        done(processor, 1);

        const auto cli = copyCliFixture(folder, "test-cli");
        const auto disk=folder.getChildFile("physical-drive.img");
        const auto commands=folder.getChildFile("physical-commands.txt");
        const auto recovery=folder.getChildFile(juce::String::fromUTF8(u8"R\u00e9cup\u00e9ration \u97f3"));
        FloppyManager manager(session,recovery);
        check(manager.create(disk),"physical phase disk creation rejected");
        waitForMediaJob(manager,1);
        check(manager.locate(cli,false) && waitForMediaJob(manager,2).ready,"shutdown CLI fixture probe failed");
        check(manager.selectDrive(1) && waitForMediaJob(manager,3).physicalDrive==1,"physical selection rejected");
        juce::MemoryBlock original;
        check(disk.loadFileAsData(original),"could not read original disk");
        const auto* begin=static_cast<const d20::Byte*>(original.getData());
        auto edited=std::make_shared<std::vector<d20::Byte>>(begin,begin+original.getSize());
        (*edited)[500]=0x42;
        (*edited)[1500]=0x86;
        const auto hash=juce::SHA256(original).toHexString().toStdString();
        d20::FloppyState media{edited,"drive:1",false,true,
            std::make_shared<d20::FloppyLink>(d20::FloppyLink{hash,1,"capture.img"})};
        const auto mountCaptured=[&] {
            std::future<std::string> mounted;
            check(session.insertFloppy(media,nullptr,&mounted)
                  && mounted.wait_for(std::chrono::seconds(5))==std::future_status::ready && mounted.get().empty(),
                  "could not mount captured working image");
        };
        mountCaptured();
        if (juce::String(phase).startsWith("offline-")) {
            check(folder.getChildFile(phase).replaceWithText("disconnect"),"disconnect fixture");
            manager.persist(media);
            const auto failed=waitForMediaJob(manager,4);
            juce::MemoryBlock retained,external;
            check(failed.recoveryPending && failed.recoveryFilename.isNotEmpty()
                  && recovery.getChildFile(failed.recoveryFilename).loadFileAsData(retained)
                  && retained==juce::MemoryBlock(edited->data(),edited->size()),"disconnect lost recovery bytes");
            check(disk.loadFileAsData(external) && external==(juce::String(phase)=="offline-verify"?retained:original),
                  "disconnect altered unexpected disk bytes");
            continue;
        }
        check(folder.getChildFile("block-"+juce::String(phase)).replaceWithText("pause"),"could not block CLI phase");
        manager.persist(media);
        const juce::String job(phase);
        const auto expected=job=="preflight" ? "read\n" : (job=="write" || job=="partial") ? "read\nwrite\n" : "read\nwrite\nread\n";
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(8);
        while (commands.loadFileAsString().removeCharacters("\r")!=expected && std::chrono::steady_clock::now()<deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        check(commands.loadFileAsString().removeCharacters("\r")==expected,"CLI did not reach blocked phase");
        const auto beforeClose=std::chrono::steady_clock::now();
        manager.stop();
        const auto result=manager.view();
        check(std::chrono::steady_clock::now()-beforeClose<std::chrono::seconds(5),"physical I/O stalled shutdown");
        juce::MemoryBlock recovered;
        check(result.recoveryPending && result.recoveryFilename.isNotEmpty()
              && recovery.getChildFile(result.recoveryFilename).loadFileAsData(recovered)
              && recovered==juce::MemoryBlock(edited->data(),edited->size()),"shutdown lost physical working image");
        if (job=="partial") {
            check(result.status.contains("Physical disk is unverified"),"partial write was reported as verified");
            std::vector<d20::Byte> partial(begin,begin+original.getSize());
            std::copy_n(edited->begin(),512,partial.begin());
            const juce::MemoryBlock expectedDisk(partial.data(),partial.size());
            juce::MemoryBlock after;
            check(disk.loadFileAsData(after) && after==expectedDisk && after!=original && after!=recovered,
                  "fixture did not produce a partial disk write");

            FloppyManager retry(session,recovery);
            check(retry.locate(cli,false) && waitForMediaJob(retry,1).ready,"could not configure retry");
            check(retry.selectDrive(1) && waitForMediaJob(retry,2).physicalDrive==1,"retry drive selection rejected");
            mountCaptured();
            retry.persist(media);
            const auto rejected=waitForMediaJob(retry,3);
            check(rejected.status.contains("Physical disk changed since capture; no write performed")
                  && commands.loadFileAsString().removeCharacters("\r")=="read\nwrite\nread\n",
                  "retry wrote a partially changed disk");
            juce::MemoryBlock unchanged;
            check(disk.loadFileAsData(unchanged) && unchanged==expectedDisk,"rejected retry modified the disk");
        } else if (job!="verify") {
            juce::MemoryBlock after;
            check(disk.loadFileAsData(after) && after==original,"interrupted fixture overwrote original disk");
        }
    }
    std::cout<<"PASS: physical preflight, write and verification shut down with recoverable bytes in a Unicode path.\n";
}

void backgroundMidiImportCancellation() {
    TemporaryFolder temporary;
    d20::HostSession session;
    auto images = std::make_shared<d20::Firmware>();
    images->main[0x2080] = 0x27;
    images->main[0x2081] = 0xfe;
    images->sequencer[0] = 0x18;
    images->sequencer[1] = 0xfe;
    check(session.submit(d20::HostSession::Action::Load, images), "MIDI cancellation fixture load rejected");
    const auto waitFor = [](auto predicate, const char* message) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!predicate()) {
            check(std::chrono::steady_clock::now() < deadline, message);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    };
    waitFor([&] { return session.view().completed >= 1; }, "MIDI cancellation fixture did not load");
    const d20::tools::Bytes midi{'M','T','h','d',0,0,0,6,0,0,0,1,0,96,
                                'M','T','r','k',0,0,0,10,0,0xf0,3,0x7d,1,0xf7,0,0xff,0x2f,0};
    struct Gate {
        std::promise<void> started;
        std::promise<void> released;
        std::shared_future<void> resume = released.get_future().share();
    };
    auto cancelled = std::make_shared<Gate>();
    auto reset = std::make_shared<Gate>();
    ToolsManager tools(session, 10000, {}, [cancelled, reset, midi](const juce::File& file) {
        if (file.hasFileExtension("midi")) {
            const auto& gate = file.getFileNameWithoutExtension() == "cancel" ? cancelled : reset;
            gate->started.set_value();
            check(gate->resume.wait_for(std::chrono::seconds(10)) == std::future_status::ready,
                  "test did not release the MIDI reader");
        }
        return midi;
    });
    const auto complete = [&](std::uint64_t count, const char* message) {
        waitFor([&] { return tools.sysexFileView().completed >= count; }, message);
        return tools.sysexFileView();
    };
    const auto cancelStarted = cancelled->started.get_future();
    check(tools.importSysexFile(temporary.folder.getChildFile("cancel.midi")), "could not queue MIDI for cancellation");
    check(cancelStarted.wait_for(std::chrono::seconds(5)) == std::future_status::ready, "MIDI reader did not start");
    tools.cancelSysexFile();
    const auto result = complete(1, "cancellation waited for the blocked reader");
    cancelled->released.set_value();
    check(!result.accepted && result.status.contains("cancelled") && session.view().queuedSysexFiles == 0,
          "cancelled MIDI import reached the host queue");

    const auto resetStarted = reset->started.get_future();
    check(tools.importSysexFile(temporary.folder.getChildFile("reset.midi")), "could not queue MIDI for reset");
    check(resetStarted.wait_for(std::chrono::seconds(5)) == std::future_status::ready, "second MIDI read did not start");
    const auto oldGeneration = session.audioGeneration();
    check(session.submit(d20::HostSession::Action::ColdReset), "cold reset rejected during MIDI read");
    waitFor([&] { return session.view().completed >= 2; }, "reset did not complete during MIDI read");
    reset->released.set_value();
    check(session.audioGeneration() != oldGeneration
          && !complete(2, "stale MIDI import did not finish").accepted && session.view().queuedSysexFiles == 0,
          "MIDI from the old generation reached the host queue");

    check(tools.importSysexFile(temporary.folder.getChildFile("retry.mid"))
          && complete(3, "new MIDI import did not finish").accepted,
          "valid MIDI import could not retry after cancel/reset");
    std::cout << "PASS: blocked MIDI import cancels promptly, rejects pre-reset data, and retries.\n";
}

void pendingRomLoads() {
    d20::PendingRomLoads reads;
    const d20::PendingRomLoads::Key shared{"firmware", "presets"};
    const d20::PendingRomLoads::Key different{"firmware", "other presets"};
    auto first = reads.begin(shared);
    auto caller = std::async(std::launch::async, [&] { return reads.begin(shared); });
    auto follower = caller.get();
    auto unrelated = reads.begin(different);
    check(first.owner && !follower.owner && unrelated.owner
          && follower.result.wait_for(std::chrono::seconds(0)) == std::future_status::timeout,
          "duplicate or unrelated ROM verification was scheduled incorrectly");

    first.owner->set_exception(std::make_exception_ptr(std::runtime_error("bad ROM")));
    reads.finish(shared);
    for (const auto* request : {&first, &follower}) {
        try {
            (void)request->result.get();
            throw std::logic_error("failed verification result was hidden");
        } catch (const std::runtime_error& error) {
            check(std::string(error.what()) == "bad ROM", "shared verification lost its error");
        }
    }

    auto retry = reads.begin(shared);
    auto retryFollower = reads.begin(shared);
    check(retry.owner && !retryFollower.owner, "failed verification was retained or retry did not coalesce");
    auto images = std::make_shared<const d20::Firmware>();
    retry.owner->set_value(images);
    reads.finish(shared);
    check(retry.result.get() == images && retryFollower.result.get() == images,
          "concurrent callers did not receive the same verified firmware");
    check(reads.begin(shared).owner.has_value(), "finished verification was cached");
    std::cout << "PASS: same-folder ROM requests share a single verifier and can retry after failure.\n";
}
