#include "uart_echo.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "DefaultWriter.h"
#include "HostMidiBuffer.h"
#include "RomLoader.h"
#include "PendingRomLoads.h"
#include "StateCodec.h"
#include "BoundedFile.h"
#include "CliProcess.h"
#include "FrontPanel.h"
#include "SettingsOverlay.h"
#include "ToolsOverlay.h"
#include <chrono>
#include <future>
#include <filesystem>
#if JUCE_MAC
#include <CoreMIDI/CoreMIDI.h>
#include <mach/mach.h>
#include <ctime>
#endif
#include <iostream>
#include <stdexcept>

namespace { void check(bool,const char*); }
struct D20DialogTest {
    static void startup(D20Editor& editor) {
        editor.showSettings(0);
        check(editor.firmware.isVisible() && editor.presets.isVisible() && editor.copyDiagnostics.isVisible(),
              "startup hid Config controls");
        check(editor.configPaths.getText().contains("Loading ROMs")==editor.current.romLoading,
              "stale discovery indication");
        const auto report=editor.diagnosticReport();
        check(report.contains("Git ") && report.contains("SysEx input") && report.contains("Session:")
              && !report.contains("PRIVATE_SENTINEL") && !report.contains(juce::File::getSpecialLocation(
                  juce::File::userHomeDirectory).getFullPathName()),"diagnostic privacy/fields");
        editor.settings->close();
        editor.showSettings(2);
        check(editor.floppyDrive.isVisible(),"startup hid floppy drive");
        editor.settings->close();
    }
    static bool insertShortcut(D20Editor& editor) {return editor.driveAction()==D20Editor::DriveAction::insert;}
    static bool disabledShortcut(D20Editor& editor) {return editor.driveAction()==D20Editor::DriveAction::none;}
    static auto ejectShortcut(D20Editor& editor) {
        if (editor.driveAction()!=D20Editor::DriveAction::eject) throw std::runtime_error("wrong eject action");
        return editor.ejectResponse(*editor.d20Processor.session.savedState()->floppy);
    }
    static auto response(D20Editor& editor,d20::startup::Action action) {
        return editor.defaultResponse(action,true);
    }
};
struct D20MidiInputTest {
    static void notify(D20Processor& p) { p.timerCallback(); }
    static void select(D20Processor& p) { p.selectSysexSource("simulated IAC"); }
    static juce::MidiInputCallback& receiver(D20Processor& p) { return p; }
    static const d20::AudioBlock& block(const D20Processor& p) { return p.block; }
};

namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
d20::HostSession::View done(D20Processor& processor, unsigned count) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < deadline) {
        auto view = processor.session.view();
        if (view.completed >= count) { check(view.machine.fault.empty(), view.status.c_str()); return view; }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    throw std::runtime_error("processor worker timeout");
}
struct TemporaryFolder {
    juce::File folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("d20-loader-test-" + juce::Uuid().toString());
    TemporaryFolder() { check(folder.createDirectory().wasOk(), "cannot create loader fixture"); }
    ~TemporaryFolder() { folder.deleteRecursively(); }
};
juce::File copyCliFixture(const juce::File& folder, const char* name) {
    const juce::File fixture(D20_CLI_FIXTURE);
    const auto destination = folder.getChildFile(name).withFileExtension(fixture.getFileExtension());
    check(fixture.copyFileTo(destination), "could not copy CLI fixture");
#if !JUCE_WINDOWS
    check(destination.setExecutePermission(true), "could not make CLI fixture executable");
#endif
    return destination;
}
#include "sysex_processor_test.h"
#include "keyboard_feedback_test.h"
#include "sysex_input_processor_test.h"
#include "au_sysex_test.h"
#include "sysex_ports_test.h"
#include "floppy_processor_test.h"
#include "multi_instance_processor_test.h"
void display(const d20::HostSession::View& view, bool performance) {
    check(view.machine.lcd.row(0) == (performance ? "I-A11 SPLIT C4  " : "Part1      CH 01") &&
          view.machine.lcd.row(1) == (performance ? "<Initial Patch> " : "I-A11:AcouPiano1"), "processor LCD mismatch");
}
#include "rom_locations_test.h"
#include "user_default_test.h"
#include "project_regressions.h"
#include "tools_manager_test.h"
#include "native_all_test.h"
#include "off_restore_processor_test.h"
void rejectsRoms() {
    TemporaryFolder temporary;
    const auto rejects = [&](const char* expected) {
        try { (void)d20::loadFirmware(temporary.folder, temporary.folder); }
        catch (const std::exception& e) { check(std::string(e.what()).find(expected) != std::string::npos, "unexpected loader error"); return; }
        throw std::runtime_error("bad ROM accepted");
    };
    const auto reverbDir=temporary.folder.getChildFile("presets");
    check(reverbDir.createDirectory().wasOk(),"cannot create optional ROM fixture");
    check(!d20::loadReverbROM(reverbDir),"missing optional BOSS ROM blocked dry mode");
    const auto boss=reverbDir.getChildFile("r15179879.ic6.bin");
    check(boss.replaceWithText("bad"),"cannot write short reverb fixture");
    const auto rejectsBoss=[&](const char* expected){
        try{(void)d20::loadReverbROM(reverbDir);}
        catch(const std::exception&e){check(std::string(e.what()).find(expected)!=std::string::npos,"wrong BOSS error");return;}
        throw std::runtime_error("invalid BOSS ROM accepted");
    };
    rejectsBoss("size");
    juce::MemoryBlock invalidBoss(32768,true);check(boss.replaceWithData(invalidBoss.getData(),invalidBoss.getSize()),"cannot write corrupt reverb fixture");
    rejectsBoss("checksum");
    check(boss.deleteFile(),"cannot remove corrupt optional fixture");
    const auto sibling=temporary.folder.getChildFile("D10roms");
    check(sibling.createDirectory().wasOk(),"cannot create sibling ROM fixture");
    check(sibling.getChildFile("r15179879-hn623257pz20.ic33").replaceWithText("bad"),"cannot write sibling fixture");
    check(!d20::loadReverbROM(reverbDir),"loader searched outside the selected presets folder");
    rejects("missing ROM or incorrect size");
    juce::MemoryBlock corrupt(32768, true);
    check(temporary.folder.getChildFile("D-20 A 1.12 27C256.BIN").replaceWithData(corrupt.getData(), corrupt.getSize()), "cannot write loader fixture");
    rejects("SHA-256 mismatch"); // Same length as a supported A ROM.
}
void renamedRoms(const d20::Firmware& original) {
    TemporaryFolder firmware, presets;
    const auto write=[](const juce::File& folder,const char* name,const auto* data,size_t size) {
        check(folder.getChildFile(name).replaceWithData(data,size),"cannot write renamed ROM fixture");
    };
    std::array<d20::Byte,32768> a{},b{};
    for(size_t i=0;i<a.size();++i) {
        a[i]=original.main[2*i+1];
        b[i]=original.main[2*i];
    }
    // Cross the old names for both same-size pairs to verify content determines order.
    write(firmware.folder,"D-20 B 1.12 27C256.BIN",a.data(),a.size());
    write(firmware.folder,"D-20 A 1.12 27C256.BIN",b.data(),b.size());
    write(firmware.folder,"sequencer arbitrary extension.dat",original.sequencer.data(),original.sequencer.size());
    write(presets.folder,"factory",original.presets.data(),original.presets.size());
    write(presets.folder,"r15179880-3.BIN",original.pcm->data(),524288);
    write(presets.folder,"r15179878-3.BIN",original.pcm->data()+524288,524288);
    const auto sequencerRom = firmware.folder.getChildFile("sequencer arbitrary extension.dat");
    const auto expectMissingSequencer = [&] {
        check(sequencerRom.deleteFile(), "could not remove sequencer ROM for retry test");
        try {
            (void)d20::loadFirmware(firmware.folder, presets.folder, true);
            throw std::logic_error("shared verification accepted a missing sequencer ROM");
        } catch (const std::runtime_error& error) {
            check(std::string(error.what()).find("D-20 C 1.11 27C512.BIN: missing ROM") != std::string::npos,
                  "missing sequencer ROM reported the wrong error");
        }
        write(firmware.folder, "sequencer arbitrary extension.dat", original.sequencer.data(), original.sequencer.size());
    };
    expectMissingSequencer();
    {
        const auto retried = d20::loadFirmware(firmware.folder, presets.folder, true);
        check(retried.main == original.main && *retried.pcm == *original.pcm,
              "shared verification did not recover after restoring the ROM");
    }
    expectMissingSequencer();
    std::cout << "PASS: failed shared ROM verification can retry and a finished result is not cached.\n";
    const auto dry=d20::loadFirmware(firmware.folder,presets.folder);
    check(!dry.reverb,"absent reverb did not load dry");
    if(original.reverb)
        write(presets.folder,"reverb renamed",original.reverb->data(),original.reverb->size());
    const auto renamed=d20::loadFirmware(firmware.folder,presets.folder);
    check(renamed.main==original.main&&renamed.sequencer==original.sequencer&&renamed.presets==original.presets
          &&*renamed.pcm==*original.pcm&&bool(renamed.reverb)==bool(original.reverb)
          &&(!original.reverb||*renamed.reverb==*original.reverb),"ROMs did not resolve by hash");
    const juce::File config(juce::SystemStats::getEnvironmentVariable("D20_TEST_ROM_LOCATIONS",{}));
    struct RestoreConfig {
        juce::File file;
        juce::MemoryBlock bytes;
        bool existed;
        ~RestoreConfig() {
            if(existed)file.replaceWithData(bytes.getData(),bytes.getSize());
            else file.deleteFile();
        }
    } restore{config,{},config.existsAsFile()};
    if(restore.existed)check(config.loadFileAsData(restore.bytes),"cannot back up ROM test preferences");
    D20Processor p;
    check(p.loadFolders(firmware.folder,presets.folder),"renamed ROM folder load rejected");
    const auto boot=done(p,1);
    check(boot.loaded&&boot.romLoadError.empty(),"processor did not boot from renamed ROMs");
    std::cout<<"PASS: original and renamed ROMs, swapped same-size dump names, optional reverb and processor boot.\n";
}
void standaloneSaveTimestamp() {
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    D20Processor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    juce::MemoryBlock bytes;
    const auto before=juce::Time::currentTimeMillis();
    processor.getStateInformation(bytes);
    const auto state=d20::decodeState(bytes.getData(),int(bytes.getSize()));
    check(state.savedAtMs>=before && state.savedAtMs<=juce::Time::currentTimeMillis(),
          "standalone state was saved without its timestamp");
}
void stateCodec() {
    d20::SessionState original;
    original.firmwareFolder = "/tmp/D20 firmware & <one>";
    original.presetFolder = "/tmp/presets";
    original.masterVolume=345;
    original.savedAtMs=1796234491000;
    auto battery=std::make_shared<d20::BatteryRam>();
    for (size_t i = 0; i < battery->size(); ++i) (*battery)[i] = static_cast<d20::Byte>(i);
    original.battery=battery;
    auto edits=std::make_shared<d20::SoundEdits>();
    edits->bytes.front()=2;
    edits->bytes.back()=31;
    original.edits=edits;
    const auto encoded = d20::encodeState(original);
    const auto decoded = d20::decodeState(encoded.getData(), static_cast<int>(encoded.getSize()));
    check(decoded.firmwareFolder == original.firmwareFolder && decoded.presetFolder == original.presetFolder
          && decoded.edits && decoded.edits->bytes==edits->bytes
          && decoded.battery && *decoded.battery == *original.battery && decoded.masterVolume==345
          && decoded.savedAtMs == original.savedAtMs, "state codec lost paths, RAM, or timestamp");
    const auto rejects = [](const juce::MemoryBlock& bytes) {
        try { (void)d20::decodeState(bytes.getData(), static_cast<int>(bytes.getSize())); }
        catch (const std::exception&) { return; }
        throw std::runtime_error("malformed state accepted");
    };
    rejects({});
    const auto rejectText = [&](const juce::String& text) {
        rejects({text.toRawUTF8(),text.getNumBytesAsUTF8()});
    };
    rejectText("<!DOCTYPE D20Session><D20Session version='1' profile='AB1.12-C1.11'/>");
    rejectText("<D20Session version='1' profile='AB1.12-C1.11'><child/></D20Session>");
    rejectText("<D20Session version='1' profile='AB1.12-C1.11' firmwareFolder='&unknown;'/>");
    rejectText("<D20Session version='1' profile='AB1.12-C1.11' firmwareFolder='&#0;'/>");
    rejectText("<D20Session version='1' profile='AB1.12-C1.11'/><trailing/>");
    const juce::String flatXml="<D20Session version='1' profile='AB1.12-C1.11' firmwareFolder='a&amp;b' > </D20Session>";
    check(d20::decodeState(flatXml.toRawUTF8(),int(flatXml.getNumBytesAsUTF8())).firmwareFolder=="a&b",
          "flat legacy XML lost standard escaping");

    rejects(juce::MemoryBlock(encoded.getData(), encoded.getSize()/2));
    auto xml = juce::XmlDocument::parse(juce::String::fromUTF8(static_cast<const char*>(encoded.getData()), static_cast<int>(encoded.getSize())));
    const auto badXml = [&] { const auto text = xml->toString(); rejects({text.toRawUTF8(), text.getNumBytesAsUTF8()}); };
    xml->setAttribute("soundEditsSHA256","bad");
    badXml();
    xml->removeAttribute("soundEditsSHA256");
    xml->removeAttribute("soundEdits");
    const auto legacyXml=xml->toString();
    const auto legacyState=d20::decodeState(legacyXml.toRawUTF8(),int(legacyXml.getNumBytesAsUTF8()));
    check(!legacyState.edits && legacyState.battery && *legacyState.battery==*battery,"legacy battery lost");
    const auto badEncoding=[](const d20::SessionState& state){
        try{(void)d20::encodeState(state);throw std::logic_error("invalid outgoing state accepted");}
        catch(const std::runtime_error&){}
    };
    auto invalidState=original;invalidState.masterVolume=1024;badEncoding(invalidState);
    invalidState=original;invalidState.firmwareFolder=std::string(4097,'X');badEncoding(invalidState);
    xml->setAttribute("firmwareFolder",juce::String::repeatedString("X",4097));badXml();xml->setAttribute("firmwareFolder",juce::String(original.firmwareFolder));
    invalidState=original;invalidState.presetFolder=std::string("/tmp/invalid\0path",17);badEncoding(invalidState);
    invalidState=original;invalidState.floppy=d20::FloppyState{};badEncoding(invalidState);
    invalidState.floppy->image=std::make_shared<const std::vector<d20::Byte>>(256);badEncoding(invalidState);
    invalidState.floppy->image=std::make_shared<const std::vector<d20::Byte>>(d20::FloppyController::imageSize);
    invalidState.floppy->path=std::string(4097,'X');badEncoding(invalidState);
    invalidState.floppy->path=std::string("bad\0path",8);badEncoding(invalidState);
    xml->setAttribute("version", 2); badXml(); xml->setAttribute("version", 1);
    xml->setAttribute("profile", "different firmware"); badXml(); xml->setAttribute("profile", "AB1.12-C1.11");
    for(const char* invalid:{"-1","1024","9999999999","1.5","wrong",""}) {xml->setAttribute("masterVolume",invalid);badXml();}
    xml->removeAttribute("masterVolume");
    const auto legacyText=xml->toString();
    check(d20::decodeState(legacyText.toRawUTF8(),int(legacyText.getNumBytesAsUTF8())).masterVolume==1023,"old state lost unity output");
    xml->setAttribute("batterySHA256", "wrong hash"); badXml();
    xml->removeAttribute("batterySHA256"); badXml();
    xml->setAttribute("battery", juce::MemoryBlock(8, true).toBase64Encoding()); badXml();
    for(const char* declaration:{"2147483647.","-1.","999999999999999999999999.","32768.","032768."}){
        xml->setAttribute("battery",declaration);badXml();
    }
    auto encodedRam=juce::MemoryBlock(original.battery->data(),original.battery->size()).toBase64Encoding();
    xml->setAttribute("battery",encodedRam.dropLastCharacters(1));badXml();
    xml->setAttribute("battery",encodedRam.dropLastCharacters(1)+"!");badXml();
    rejects(juce::MemoryBlock(512*1024+1, true));
    check(!decoded.floppy,"legacy state invented a floppy");
    std::vector<d20::Byte> floppy(d20::FloppyController::imageSize);
    for(size_t i=0;i<floppy.size();++i)floppy[i]=d20::Byte(i*13);
    original.floppy=d20::FloppyState{std::make_shared<const std::vector<d20::Byte>>(floppy),"/tmp/Floppy Library/Test & One.img",true,true};
    const auto mounted=d20::encodeState(original);
    const auto restored=d20::decodeState(mounted.getData(),int(mounted.getSize()));
    check(restored.floppy&&*restored.floppy->image==floppy&&restored.floppy->path==original.floppy->path&&restored.floppy->writeProtected&&!restored.floppy->externalLinked,"floppy state lost snapshot/protection or relinked external image");
    xml=juce::XmlDocument::parse(juce::String::fromUTF8(static_cast<const char*>(mounted.getData()),int(mounted.getSize())));
    xml->setAttribute("floppySHA256","bad");badXml();
    xml->setAttribute("floppySHA256",juce::SHA256(floppy.data(),floppy.size()).toHexString());
    xml->setAttribute("floppyWriteProtected","2");badXml();
    xml->setAttribute("floppyWriteProtected","0");xml->setAttribute("floppy",juce::MemoryBlock(256,true).toBase64Encoding());badXml();
    for(const char* declaration:{"2147483647.","-1.","239616.","0239616."}){xml->setAttribute("floppy",declaration);badXml();}
    std::cout << "PASS: versioned state paths/RAM round-trip, XML escaping, size limits, unknown version/profile and corrupt RAM rejection.\n";
}
void boundedFiles() {
    TemporaryFolder folder;const auto file=folder.folder.getChildFile("bounded.bin");
    juce::MemoryBlock input(65,true);
    check(file.replaceWithData(input.getData(),64),"bounded read fixture failed");
    check(d20::readBoundedFile(file,64).getSize()==64,"bounded read rejected exact limit");
    check(file.replaceWithData(input.getData(),65),"oversize read fixture failed");
    try{(void)d20::readBoundedFile(file,64);throw std::logic_error("oversize bounded read accepted");}
    catch(const std::runtime_error& error){check(std::string(error.what()).find("limit")!=std::string::npos,"wrong bounded read error");}
    check(file.deleteFile(),"bounded fixture cleanup failed");
    try{(void)d20::readBoundedFile(file,64);throw std::logic_error("missing bounded file accepted");}
    catch(const std::runtime_error& error){check(std::string(error.what()).find("open")!=std::string::npos,"wrong missing bounded file error");}
    d20::HostSession host;FloppyManager floppies(host);floppies.stop();
    d20::FloppyState media;media.path=file.getFullPathName().toStdString();
    try{floppies.persist(media);throw std::logic_error("stopped external save silently accepted");}
    catch(const std::runtime_error& error){check(std::string(error.what()).find("snapshot retained")!=std::string::npos,"rejected save hid recovery information");}
    media.image = std::make_shared<const std::vector<d20::Byte>>(d20::FloppyController::imageSize, 42);
    media.link = std::make_shared<d20::FloppyLink>();
    media.link->physicalDrive = 0;
    floppies.persist(media);
    const auto failed = floppies.view();
    check(failed.recoveryPending && failed.saveError.contains("Save Recovery Image"),
          "failed physical submission lost the recovery option");
    std::cout<<"PASS: bounded reads accept exact limits and reject excess/missing input.\n";
}
void cliProcess() {
    const auto command=[](const char* mode){return juce::StringArray{D20_CLI_FIXTURE,mode};};
    const auto start=std::chrono::steady_clock::now();
    check(d20::runCli(command("large"),5000)==juce::String::repeatedString("X",131072),"CLI pipe filled or output truncated");
    const auto rejects=[&](const char* mode,const char* expected,int timeout){
        try{(void)d20::runCli(command(mode),timeout);throw std::logic_error("bad CLI accepted");}
        catch(const std::runtime_error& e){check(std::string(e.what()).find(expected)!=std::string::npos,"wrong CLI failure");}
    };
    rejects("excess","limit",5000);rejects("error","controlled CLI failure",5000);rejects("wait","timed out",100);
    check(std::chrono::steady_clock::now()-start<std::chrono::seconds(8),"CLI watchdog did not bound read");
    for(d20::Byte scenario:{1,2,3}) {
        std::vector<d20::Byte> image(d20::FloppyController::imageSize,scenario);
        try{FloppyManager::inspectFiles(juce::File(D20_CLI_FIXTURE),image);throw std::logic_error("invalid listing accepted");}
        catch(const std::runtime_error& error){
            check(juce::String(error.what()).contains(scenario==2?"capacity":"directory count"),"invalid listing reached extraction");
        }
    }
    const juce::String literal="spaces ; $(touch should-not-exist) `echo nope` & < >";
    auto echo=command("echo");echo.add(literal);check(d20::runCli(echo,5000)==literal,"CLI arguments interpreted or changed");
    std::cout<<"PASS: CLI output larger than pipe capacity, bounded output/deadline, nonzero exit and literal argument handling.\n";
}
void explicitFluxEngineSelection() {
    d20::HostSession session;
    FloppyManager manager(session);
    const auto settle=[&] {
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(8);
        while(std::chrono::steady_clock::now()<deadline) {
            auto view=manager.view();
            if(!view.busy)return view;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        throw std::runtime_error("FluxEngine setup timed out");
    };
    const auto initial = settle();
    check(!initial.ready && initial.executable.isEmpty() && initial.completed == 0
          && initial.status == "Native File Operations Disabled",
          "FluxEngine was offered or started without explicit selection");
    TemporaryFolder temporary;
    const auto image = temporary.folder.getChildFile("Blank.img");
    check(manager.create(image), "creation without FluxEngine or mounted media was rejected");
    auto created = waitForMediaJob(manager, 1);
    juce::MemoryBlock contents;
    check(created.status.startsWith("Floppy created") && image.loadFileAsData(contents)
          && contents.getSize() == d20::FloppyController::imageSize
          && juce::SHA256(contents).toHexString() == "e41cd816b9c089ee7a27953900a8481db3cda7bc1224dbeb4d398e34991c3cfc",
          "created image differs from the reference empty D-20 floppy");
    check(!session.savedState()->floppy, "creating an image unexpectedly mounted media");
    check(manager.create(image), "duplicate creation did not reach worker");
    auto duplicate = waitForMediaJob(manager, 2);
    juce::MemoryBlock after;
    check(duplicate.status.contains("already exists") && image.loadFileAsData(after) && after == contents,
          "duplicate creation overwrote or failed to retain the original image");

    check(manager.refresh(image), "refresh request did not reach the worker");
    const auto blocked = waitForMediaJob(manager, 3);
    check(blocked.status.contains("Configure FluxEngine") && !session.savedState()->floppy,
          "unconfigured refresh went past the FluxEngine guard");

    const juce::File fixture(D20_CLI_FIXTURE);
    check(manager.locate(fixture,false),"explicit FluxEngine selection rejected");
    const auto selected=settle();
    check(selected.ready && selected.executable==fixture.getFullPathName() && selected.completed==4,
          "explicit FluxEngine selection did not run the probe");

    const auto closeImage = temporary.folder.getChildFile("Create and close.img");
    check(manager.create(closeImage), "could not queue creation before close");
    manager.stop();
    check(closeImage.getSize() == d20::FloppyController::imageSize
          && manager.view().completed == 5, "shutdown discarded a queued image write");
}
#include "release_regressions_test.h"
void physicalFloppyPanelTest(const juce::File& firmware, const juce::File& presets) {
    TemporaryFolder temporary;
    const auto folder = temporary.folder;
    const auto executable = copyCliFixture(folder, "physical-cli");
    const auto disk = folder.getChildFile("physical-drive.img");
    const auto virtualImage = folder.getChildFile("virtual.img");
    const auto commands = folder.getChildFile("physical-commands.txt");
    D20Processor processor(folder.getChildFile("Recovery"));
    check(processor.loadFolders(firmware, presets), "physical test ROM load rejected");
    done(processor, 1);
    processor.setNonRealtime(true);
    processor.prepareToPlay(48000, 2048);
    juce::AudioBuffer<float> audio(2, 2048);
    juce::MidiBuffer midi;
    const auto pump = [&] { processor.processBlock(audio, midi); };
    auto& manager = *processor.floppies;
    unsigned job = 0;
    const auto next = [&] {
        ++job;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(45);
        do {
            const auto view = manager.view();
            if (!view.busy && view.completed >= job) return view;
            pump();
        } while (std::chrono::steady_clock::now() < deadline);
        throw std::runtime_error("Physical fixture worker timeout at job " + std::to_string(job));
    };
    const auto finishInput = [&](std::uint64_t count) {
        for (unsigned i = 0; i < 128; ++i) {
            if (processor.session.view().completed >= count) return;
            pump();
        }
        throw std::runtime_error("Physical fixture panel input timeout");
    };
    check(manager.create(disk), "physical disk fixture rejected");
    next();
    check(disk.copyFileTo(virtualImage) && manager.insert(virtualImage), "virtual image fixture rejected");
    next();
    check(manager.locate(executable, false) && next().ready, "physical CLI fixture probe failed");
    check(manager.selectDrive(1) && next().physicalDrive == 1 && !processor.session.savedState()->floppy,
          "physical selection did not park the virtual floppy");
    check(!commands.exists(), "selecting physical mode accessed hardware before a disk command");

    const auto page = [&](const char* name) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
        while (std::chrono::steady_clock::now() < deadline) {
            const auto machine = processor.session.view().machine;
            if (!machine.fault.empty()) throw std::runtime_error(machine.fault);
            if (machine.lcd.row(0).find(name) == 0) return;
            pump();
        }
        throw std::runtime_error(std::string("Expected disk page ") + name + ", saw " +
                                 processor.session.view().machine.lcd.row(0));
    };
    const auto tap = [&](unsigned row, unsigned column) {
        const auto count = processor.session.view().completed;
        check(processor.session.tapPanel(row, column), "native disk panel tap rejected");
        finishInput(count + 1);
    };
    const auto choose = [&](unsigned column) {
        const auto count = processor.session.view().completed;
        check(FloppyManager::isDiskSelection(processor.session.view().machine, 4, column)
              && manager.capturePhysicalForPanel(column), "physical capture rejected");
        const auto captured = next();
        check(captured.status.startsWith("Physical floppy captured"), captured.status.toRawUTF8());
        finishInput(count + 2); // Image mount, then the delayed panel tap.
        const auto media = processor.session.savedState()->floppy;
        check(media && media->link && media->link->physicalDrive == 1
              && juce::String(media->link->physicalCaptureName).endsWith(".img"),
              "physical capture did not retain its image filename for display");
    };
    const auto play = [&] {
        for (unsigned i = 0; i < 6 && processor.session.view().machine.lcd.row(0).find("Part1") != 0; ++i)
            tap(0, 0);
        page("Part1");
    };
    const auto save = [&] {
        tap(0, 6);
        choose(6);
        tap(4, 6);
        tap(4, 5);
        tap(0, 7);
        page("Disk Save  Sure?");
    };
    const auto verified = [&] {
        try {
            const auto result = next();
            check(result.status.startsWith("Physical floppy write verified"), result.status.toRawUTF8());
        } catch (...) {
            const auto state = processor.session.view();
            std::cerr << "Physical fixture LCD: " << state.machine.lcd.row(0)
                      << " | " << state.machine.lcd.row(1) << ", writes=" << state.machine.floppyWrites
                      << ", ticks=" << state.machine.ticks << ", busy=" << state.machine.floppyBusy
                      << ", status=" << state.floppyMessage << ", commands=" << commands.loadFileAsString() << '\n';
            throw;
        }
    };
    tap(0, 6);
    check(folder.getChildFile("bad-sector").replaceWithText("reject"), "bad-sector fixture setup failed");
    check(manager.capturePhysicalForPanel(7), "bad-sector read request rejected");
    check(next().status.contains("did not verify all D-20 sectors")
          && !processor.session.savedState()->floppy, "incomplete read reached the firmware");
    check(folder.getChildFile("bad-sector").deleteFile() && commands.deleteFile(), "fixture reset failed");
    play();

    save();
    tap(0, 7);
    verified();
    check(commands.loadFileAsString().removeCharacters("\r") == "read\nread\nwrite\nread\n",
          "Save did not capture, compare, write and read back");
    play();

    tap(0, 6);
    choose(7);
    page("Disk Load Sure?");
    tap(0, 7);
    tap(0, 5);
    tap(0, 7);
    page("Complete");
    check(commands.loadFileAsString().removeCharacters("\r") == "read\nread\nwrite\nread\nread\n",
          "Load touched the physical write path");
    play();

    tap(0, 6);
    tap(3, 7);
    choose(7);
    page("DiskDelete Sure?");
    tap(0, 7);
    verified();
    play();

    tap(0, 6);
    tap(3, 7);
    choose(6);
    page("DiskFormat Sure?");
    tap(0, 7);
    verified();
    play();

    save();
    check(folder.getChildFile("reject-write").replaceWithText("reject"), "could not arm physical write failure");
    tap(0, 7);
    const auto failedWrite = next();
    check(failedWrite.recoveryPending && failedWrite.status.contains("Physical floppy is write-protected"),
          "write protection was not surfaced or the working image was lost");
    const auto automatic = manager.recoveryFolder().getChildFile(failedWrite.recoveryFilename);
    const auto working = processor.session.savedState()->floppy;
    juce::MemoryBlock automaticBytes;
    check(working && working->image && failedWrite.recoveryFilename.isNotEmpty()
          && failedWrite.status.contains(failedWrite.recoveryFilename)
          && automatic.loadFileAsData(automaticBytes)
          && automaticBytes == juce::MemoryBlock(working->image->data(), working->image->size()),
          "failed physical write did not preserve the working image immediately");
    const auto recovered = folder.getChildFile("Recovered.img");
    check(manager.saveAs(recovered) && !next().recoveryPending
          && recovered.getSize() == d20::FloppyController::imageSize, "recovery image not exported");
    check(manager.selectDrive(-1) && next().physicalDrive == -1 && processor.session.savedState()->floppy
          && processor.session.savedState()->floppy->path == virtualImage.getFullPathName().toStdString(),
          "switching back did not restore the parked virtual floppy");
    std::cout << "PASS: physical Drive 1 routing for Save, Load, Delete and Format, verified writes and recovery.\n";
}

void floppyStatusAcrossWrappers() {
    using Wrapper = juce::AudioProcessor;
    for (auto wrapper : {Wrapper::wrapperType_Standalone, Wrapper::wrapperType_AudioUnit,
                         Wrapper::wrapperType_VST3}) {
        TemporaryFolder temporary;
        Wrapper::setTypeOfNextNewPlugin(wrapper);
        D20Processor processor;
        Wrapper::setTypeOfNextNewPlugin(Wrapper::wrapperType_Undefined);
        check(processor.wrapperType == wrapper, "incorrect floppy editor test wrapper");
        auto images = std::make_shared<d20::Firmware>();
        images->main[0x2080] = 0x27;
        images->main[0x2081] = 0xfe;
        images->sequencer[0] = 0x18;
        images->sequencer[1] = 0xfe;
        check(processor.session.submit(d20::HostSession::Action::Load, images), "floppy editor fixture load rejected");
        done(processor, 1);
        auto& manager = *processor.floppies;
        const auto image = temporary.folder.getChildFile("Tray test.img");
        check(manager.create(image) && waitForMediaJob(manager, 1).status.startsWith("Floppy created"),
              "could not create editor floppy fixture");
        check(manager.insert(image) && waitForMediaJob(manager, 2).status.startsWith("Floppy inserted"),
              "could not insert editor floppy fixture");

        std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
        auto* menu = dynamic_cast<juce::TextButton*>(editor->findChildWithID("menu.floppy"));
        auto* dialog = dynamic_cast<SettingsOverlay*>(editor->findChildWithID("settings.dialog"));
        auto* frontStatus = dynamic_cast<juce::Label*>(editor->findChildWithID("floppy.status"));
        check(menu && dialog && frontStatus, "floppy status controls missing");
        auto* message = dynamic_cast<juce::Label*>(dialog->findChildWithID("settings.message"));
        check(message, "floppy page message label missing");
        const auto show = [&] {
            if (dialog->isVisible()) dialog->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
            menu->onClick();
        };
        show();
        check(frontStatus->getText() == "Floppy Inserted : Tray test.img", "front panel appended mount history");
        auto* eject = dynamic_cast<juce::TextButton*>(dialog->page(2).findChildWithID("floppy.eject"));
        check(eject && eject->isEnabled(), "mounted floppy cannot be ejected in the editor");
        auto& ui=dynamic_cast<D20Editor&>(*editor);
        D20DialogTest::ejectShortcut(ui)(0);
        check(processor.session.savedState()->floppy.has_value(),"cancel ejected floppy");
        auto stale=D20DialogTest::ejectShortcut(ui);
        D20DialogTest::ejectShortcut(ui)(1);
        check(waitForMediaJob(manager, 3).status.isEmpty(), "eject retained a previous worker message");
        check(D20DialogTest::insertShortcut(ui),"empty drive did not offer insert");
        stale(1);
        check(!manager.view().busy,"stale eject queued");
        show();
        check(frontStatus->getText() == "No Floppy Inserted" && message->getText().isEmpty() && !eject->isEnabled(),
              "ejected floppy retained its previous filename, footer or active controls");

        auto bytes = std::make_shared<const std::vector<d20::Byte>>(d20::FloppyController::imageSize);
        for (int drive : {0, 1}) {
            const auto name = "drive:" + juce::String(drive);
            auto link = std::make_shared<d20::FloppyLink>(d20::FloppyLink{"", drive, "physical-capture.img"});
            std::future<std::string> mounted;
            check(processor.session.insertFloppy({bytes, name.toStdString(), true, true, link}, nullptr, &mounted)
                  && mounted.wait_for(std::chrono::seconds(5)) == std::future_status::ready && mounted.get().empty(),
                  "physical floppy status fixture mount failed");
            check(D20DialogTest::disabledShortcut(ui),"physical disk offered virtual shortcut");
            show();
            check(frontStatus->getText() == "Floppy Inserted : " + name + " via physical-capture.img",
                  "incorrect physical capture status");
        }
    }
}
void floppyContextGesture() {
    FrontPanel panel;
    unsigned opened = 0, shortcuts = 0;
    panel.onFloppyButton=[&]{++shortcuts;};
    panel.onFloppyContextMenu = [&](auto) { ++opened; };
    const auto click = [&](juce::Point<float> position, int modifier) {
        const auto now = juce::Time::getCurrentTime();
        panel.mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
            position, juce::ModifierKeys(modifier), 1, 0, 0, 0, 0,
            &panel, &panel, now, position, now, 1, false));
    };
    for (bool keyboardVisible : {true, false}) {
        panel.setSize(1260, keyboardVisible ? 420 : 280);
        panel.setKeyboardVisible(keyboardVisible);
        const auto before = opened;
        const auto prior = shortcuts;
        click({133,252},juce::ModifierKeys::leftButtonModifier);
        click({42,251},juce::ModifierKeys::leftButtonModifier);
        click({90,150},juce::ModifierKeys::leftButtonModifier);
        check(shortcuts==prior+1,"eject button hit area incorrect");
        click({34,238},juce::ModifierKeys::leftButtonModifier);
        click({90,245},juce::ModifierKeys::leftButtonModifier);
        click({150,246},juce::ModifierKeys::leftButtonModifier);
        check(shortcuts==prior+4,"slot shortcut missed an edge or center");
        click({175, 150}, juce::ModifierKeys::rightButtonModifier);
        check(opened == before, "context menu opened outside a drive right-click");
        click({90, 245}, juce::ModifierKeys::rightButtonModifier);
        click({90, 150}, juce::ModifierKeys::rightButtonModifier);
        click({28, 12}, juce::ModifierKeys::rightButtonModifier);
        click({133,252},juce::ModifierKeys::rightButtonModifier);
        check(shortcuts==prior+4,"right-click also triggered eject");
        check(opened == before + 4, "tray and drive right-click failed with keyboard visible or collapsed");
    }
}
void holdGestures() {
    FrontPanel panel;panel.setSize(1260,420);panel.update(d20::MachineSnapshot{},true);
    unsigned taps=0;
    std::vector<int> holds;
    bool acceptTap=true;
    panel.onKey=[&](unsigned,unsigned,const d20::PanelBinding* release){
        if(!acceptTap)return false;
        ++taps;
        if(release)holds.push_back(-int(release->column));
        return true;
    };
    panel.onHold=[&](unsigned row,unsigned column,bool down){
        check((row==4 && (column==1 || column==3)) || (row==0 && column==7),"unexpected held button");
        holds.push_back(down ? int(column) : -int(column));
        return true;
    };
    const auto now=juce::Time::getCurrentTime();
    const auto source=juce::Desktop::getInstance().getMainMouseSource();
    const auto click=[&](const char* id,int mods){
        auto* cap=panel.findChildWithID(id);
        check(cap,"missing panel cap");
        juce::MouseEvent event(source,{20,10},juce::ModifierKeys(mods|juce::ModifierKeys::leftButtonModifier),
                               1,0,0,0,0,cap,cap,now,{20,10},now,1,false);
        cap->mouseDown(event);
        cap->mouseUp(event);
    };
    const auto cmd=juce::ModifierKeys::commandModifier;
    click("panel.tempo",cmd);
    click("panel.cursorLeft",0);
    check(holds==std::vector<int>{3} && taps==1,"level selection released Tempo early");
    acceptTap=false;
    click("panel.start",cmd);
    check(holds==std::vector<int>{3} && taps==1,"rejected Start released Tempo");
    acceptTap=true;
    click("panel.start",cmd);
    check(holds==std::vector<int>{3,-3} && taps==2,"metronome chord did not release Tempo");
    click("panel.tempo",cmd);
    click("panel.stop",cmd);
    check(holds==std::vector<int>{3,-3,3,-3,1},"Stop did not replace the Tempo hold in order");
    click("panel.start",0);
    check(holds.back()==-1 && taps==3,"Reset Start did not release Stop");
    click("panel.stop",0);
    check(taps==4,"normal Stop click did not tap after release");
    click("panel.tempo",juce::ModifierKeys::ctrlModifier);
    panel.releaseHeldButtons();
    check(holds==std::vector<int>{3,-3,3,-3,1,-1,3,-3},"editor cleanup retained held Tempo");
    click("panel.enter",cmd);
    click("panel.sequencer",cmd);
    check(holds==std::vector<int>{3,-3,3,-3,1,-1,3,-3,7,-7} && taps==5,
          "ROM Play did not release Enter");

    auto* tempo = panel.findChildWithID("panel.tempo");
    const juce::MouseEvent down(source, {20,10}, juce::ModifierKeys(cmd | juce::ModifierKeys::leftButtonModifier),
                                1,0,0,0,0,tempo,tempo,now,{20,10},now,1,false);
    panel.setVisible(true);
    tempo->mouseDown(down);
    panel.setVisible(false);
    panel.setVisible(true);
    tempo->mouseUp(down);
    tempo->mouseDown(down);
    tempo->setEnabled(false);
    tempo->setEnabled(true);
    tempo->mouseUp(down);
    tempo->mouseDown(down);
    click("panel.stop",0);
    tempo->mouseUp(down);
    check(taps == 6 && holds.size() == 10, "interrupted press fired a stale click");
    click("panel.tempo",cmd);
    panel.setVisible(false);
    check(holds.size() == 12 && holds.back() == -3, "hidden panel retained a completed hold");
}

void suspendedEditorClicks() {
    D20Processor processor;
    auto firmware = std::make_shared<d20::Firmware>();
    firmware->main[0x2080] = 0x27;
    firmware->main[0x2081] = 0xfe;
    firmware->sequencer[0] = 0x18;
    firmware->sequencer[1] = 0xfe;
    check(processor.session.submit(d20::HostSession::Action::Load, firmware), "panel load rejected");
    done(processor, 1);
    processor.prepareToPlay(48000, 256);
    processor.suspendProcessing(true);
    unsigned completed = 1;
    for (int pass = 0; pass < 2; ++pass) {
        std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
        editor->setVisible(true);
        auto* panel = editor->findChildWithID("frontPanel");
        check(panel != nullptr, "missing hosted front panel");
        auto* cap = panel->findChildWithID("panel.tempo");
        check(cap && cap->isEnabled(), "suspended editor disabled its panel");
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent press(juce::Desktop::getInstance().getMainMouseSource(), {20,10},
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier),
            1,0,0,0,0,cap,cap,now,{20,10},now,1,false);
        cap->mouseDown(press);
        cap->mouseUp(press);
        done(processor, ++completed);
        if (pass == 0) editor->setVisible(false);
        editor.reset();
        check(done(processor, ++completed).audioBlocks == 0, "suspended gesture required audio");
    }
    processor.suspendProcessing(false);
    processor.releaseResources();
}
void versionFooter() {
    D20Processor processor;
    for(const bool keyboard:{true,false}) {
        processor.showKeyboard=keyboard;
        std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
        const auto* label=dynamic_cast<const juce::Label*>(editor->findChildWithID("panel.version"));
        check(label&&label->isVisible()&&label->getText()==JucePlugin_VersionString,
              "build version is missing from the front-panel footer");
        check(editor->getLocalBounds().contains(label->getBounds())
              &&label->getRight()==editor->getWidth()-20&&label->getBottom()==editor->getHeight()-8,
              "version label is out of position in the front-panel footer");
    }
}
void editorLifecycle(D20Processor& processor, const juce::File& screenshot = {}) {
    const auto before = processor.session.view().machine;
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
        check(editor && editor->getWidth() == 1280 && editor->getHeight() == 590, "editor did not create at expected size");
        const auto* panel = editor->findChildWithID("frontPanel");
        check(panel && panel->getNumChildComponents() == 41, "front-panel control inventory incomplete");
        unsigned buttons=0,enabled=0;
        for(int i=0;i<panel->getNumChildComponents();++i) {
            const auto* component=panel->getChildComponent(i);
            if(const auto* button=dynamic_cast<const juce::TextButton*>(component)) {
                ++buttons;check(button->getWidth()==50&&button->getHeight()==24,"button dimensions must match Bank/Number");
                const bool wired=d20::panelBinding(button->getComponentID().substring(6).toStdString())!=nullptr;
                check(button->isEnabled()==(wired&&processor.session.view().loaded&&!processor.session.view().busy),"panel capability state mismatch");
                if(button->isEnabled())++enabled;
            }
        }
        check(buttons==39,"physical button inventory changed");
        check(enabled==(processor.session.view().loaded&&!processor.session.view().busy?39u:0u),"connected button count mismatch");
        check(dynamic_cast<juce::Slider*>(panel->findChildWithID("panel.valueSlider"))!=nullptr,"Value slider missing");
        juce::Image image(juce::Image::RGB, editor->getWidth(), editor->getHeight(), true);
        juce::Graphics graphics(image);
        editor->paintEntireComponent(graphics, true);
        if (screenshot != juce::File{}) {
            auto stream = screenshot.createOutputStream();
            check(stream && stream->setPosition(0) && stream->truncate().wasOk(), "cannot create editor screenshot");
            check(juce::PNGImageFormat().writeImageToStream(image, *stream), "cannot encode editor screenshot");
        }
    }
    const auto after = processor.session.view().machine;
    check(before.ticks == after.ticks && before.lcd.row(0) == after.lcd.row(0), "editor lifecycle changed machine");
}
void settingsNavigation(D20Processor& processor,const juce::File& screenshot={}){
    waitForMediaJob(*processor.floppies, 0);
    const auto before=processor.session.view().machine;
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
    auto* dialog=dynamic_cast<SettingsOverlay*>(editor->findChildWithID("settings.dialog"));
    check(dialog&&!dialog->isVisible(),"settings dialog visible before opening");
    unsigned topButtons=0;for(int i=0;i<editor->getNumChildComponents();++i)if(dynamic_cast<juce::TextButton*>(editor->getChildComponent(i)))++topButtons;
    check(topButtons==4,"main toolbar must contain four menu buttons");
    D20Processor otherProcessor;std::unique_ptr<juce::AudioProcessorEditor> otherEditor(otherProcessor.createEditor());
    auto* otherPanel=otherEditor->findChildWithID("frontPanel");
    check(!dialog->page(0).findChildWithID("floppy.locate") &&
          !dialog->page(0).findChildWithID("floppy.fluxStatus") &&
          dialog->page(2).findChildWithID("floppy.locate") &&
          dialog->page(2).findChildWithID("floppy.fluxStatus"),
          "FluxEngine setup belongs on the Floppy page");
    check(dialog->page(0).findChildWithID("config.extraBlock"),"missing stability preference");
    const char* ids[]={"menu.config","menu.sysex","menu.floppy"};
    for(unsigned i=0;i<3;++i){
        auto* button=dynamic_cast<juce::TextButton*>(editor->findChildWithID(ids[i]));check(button&&button->onClick,"missing settings menu");button->onClick();
        check(dialog->isVisible()&&dialog->selectedPage()==i&&dialog->isCurrentlyModal(),"settings menu did not open selected modal page");
        check(editor->findChildWithID("frontPanel")->isCurrentlyBlockedByAnotherModalComponent(),"settings did not block their own front panel");
        check(!otherPanel->isCurrentlyBlockedByAnotherModalComponent(),"settings blocked another plug-in instance");
        for(unsigned n=0;n<3;++n)check(dialog->page(n).isVisible()==(n==i),"unrelated settings page is visible");
        for(int n=0;n<dialog->page(i).getNumChildComponents();++n){auto* control=dialog->page(i).getChildComponent(n);check(dialog->page(i).getLocalBounds().contains(control->getBounds()),"settings control extends outside page");}
        for(int a=0;a<dialog->page(i).getNumChildComponents();++a)for(int b=a+1;b<dialog->page(i).getNumChildComponents();++b)
            check(!dialog->page(i).getChildComponent(a)->getBounds().intersects(dialog->page(i).getChildComponent(b)->getBounds()),"Settings controls overlap");
        if(i==1){auto* pacing=dynamic_cast<juce::ToggleButton*>(dialog->page(1).findChildWithID("sysex.safePacing"));auto* reset=dynamic_cast<juce::TextButton*>(dialog->page(1).findChildWithID("sysex.resetInput"));
            check(pacing&&reset&&pacing->getToggleState(),"safe SysEx controls missing or unsafe default");pacing->setToggleState(false,juce::dontSendNotification);pacing->onClick();check(!processor.session.view().sysexInput.safePacing&&otherProcessor.session.view().sysexInput.safePacing,"SysEx pacing choice affected another instance");pacing->setToggleState(true,juce::dontSendNotification);pacing->onClick();reset->onClick();check(!processor.session.view().sysexInput.stopped,"Reset input did not clear the adapter error");}
        if (i == 2) {
            auto& floppyPage = dialog->page(2);
            const auto* locate = floppyPage.findChildWithID("floppy.locate");
            const auto* location = dynamic_cast<juce::Label*>(floppyPage.findChildWithID("floppy.fluxStatus"));
            check(locate && location, "FluxEngine setup control missing");
            const auto* recoveryFolder = floppyPage.findChildWithID("floppy.openRecovery");
            check(recoveryFolder && recoveryFolder->isEnabled()==processor.floppies->view().recoveryFolderAvailable
                  && recoveryFolder->getY()<locate->getY(), "recovery folder must be available without FluxEngine");
            if (!processor.floppies->view().ready)
                check(location->getText() == "Native File Operations Disabled", "unconfigured location inferred");
            for (const auto* id : {"floppy.refresh", "floppy.getFiles", "floppy.putFile", "floppy.showFiles"}) {
                const auto* action = floppyPage.findChildWithID(id);
                check(action && action->getY() >= location->getBottom(),
                      "Native file action appears before FluxEngine configuration");
            }
        }
        if (i == 2 && !processor.session.savedState()->floppy) {
            const auto controlEnabled = [&](const char* id) {
                auto* control = dialog->page(i).findChildWithID(id);
                check(control, id);
                return control->isEnabled();
            };
            if (processor.floppies->view().activitySerial == 0) {
                auto* status = dynamic_cast<juce::Label*>(editor->findChildWithID("floppy.status"));
                check(status && status->getText() == "No Floppy Inserted", "empty drive showed a startup action prompt");
            }
            check(controlEnabled("floppy.create"), "empty drive prevented creating an image");
            check(controlEnabled("floppy.insert") == processor.session.view().loaded,
                  "Insert Floppy did not follow ROM availability");
            for (const auto* id : {"floppy.eject", "floppy.refresh", "floppy.saveAs",
                                   "floppy.getFiles", "floppy.putFile", "floppy.showFiles"})
                check(!controlEnabled(id), id);
        }
        if(screenshot!=juce::File{}){juce::Image image(juce::Image::RGB,editor->getWidth(),editor->getHeight(),true);juce::Graphics graphics(image);editor->paintEntireComponent(graphics,true);auto file=screenshot.getSiblingFile("settings-"+juce::String(i)+".png");auto stream=file.createOutputStream();check(stream&&juce::PNGImageFormat().writeImageToStream(image,*stream),"settings screenshot failed");}
        check(dialog->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)),"Escape did not close dialog");check(!dialog->isVisible()&&!dialog->isCurrentlyModal(),"settings modal state remained after close");
    }
    auto* tools=dynamic_cast<ToolsOverlay*>(editor->findChildWithID("tools.dialog"));
    check(tools&&editor->findChildWithID("menu.tools")&&!tools->isVisible(),"Tools menu/dialog missing");tools->show(1);
    check(tools->isCurrentlyModal()&&!otherPanel->isCurrentlyBlockedByAnotherModalComponent(),"Tools modal blocked another instance");
    for(int i=0;i<tools->getNumChildComponents();++i)check(tools->getLocalBounds().contains(tools->getChildComponent(i)->getBounds()),"Tools control outside overlay");
    if(screenshot!=juce::File{}){juce::Image image(juce::Image::RGB,editor->getWidth(),editor->getHeight(),true);juce::Graphics graphics(image);editor->paintEntireComponent(graphics,true);auto stream=screenshot.getSiblingFile("tools.png").createOutputStream();check(stream&&juce::PNGImageFormat().writeImageToStream(image,*stream),"Tools screenshot failed");}
    check(tools->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey))&&!tools->isVisible()&&!tools->isCurrentlyModal(),"Tools Escape cleanup failed");
    dynamic_cast<juce::TextButton*>(editor->findChildWithID("menu.config"))->onClick();
    juce::Component::SafePointer<SettingsOverlay> closing(dialog);editor.reset();
    check(!closing&&!otherPanel->isCurrentlyBlockedByAnotherModalComponent(),"editor destruction retained a modal dialog");
    check(processor.session.view().machine.ticks==before.ticks,"settings navigation changed firmware state");
    std::cout<<"PASS: four-button toolbar, asynchronous modal Config/SysEx/Floppy/Tools pages, bounded layouts and Escape cleanup without firmware changes.\n";
}
void callback(D20Processor& processor) {
    check(d20::audioPipelineLatency(44100, 256, true)==441
          && d20::audioPipelineLatency(48000, 256, true)==480
          && d20::audioPipelineLatency(48000, 480, true)==720
          && d20::audioPipelineLatency(48000, 512, true)==768
          && d20::audioPipelineLatency(48000, 2048, true)==3072
          && d20::audioPipelineLatency(192000, 256, true)==1920
          && d20::audioPipelineLatency(48000, 256, false)==2048,
          "audio pipeline latency budget changed");
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        processor.prepareToPlay(rate, 256);
#if JUCE_WINDOWS
        check(processor.getLatencySamples()==int(rate)/100, "Windows processor reports incorrect small-buffer latency");
#else
        check(processor.getLatencySamples()==2048, "processor reports incorrect small-buffer latency");
#endif
        processor.prepareToPlay(rate, 1024);
        for (const int size : {1, 64, 511, 1024}) {
            juce::AudioBuffer<float> audio(2, size);
            for (int channel = 0; channel < 2; ++channel)
                juce::FloatVectorOperations::fill(audio.getWritePointer(channel), 1.0f, size);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage(0xFE), 0);
            processor.processBlock(audio, midi);
            check(audio.getMagnitude(0, size) == 0.0f && midi.isEmpty(), "diagnostic callback did not clear audio/MIDI");
        }
        processor.releaseResources();
    }
}
}
#include "panel_perf_test.h"
#include "state_compatibility.h"
#include "callback_timing_test.h"
#include "release_matrix.h"
#include "processor_stress_test.h"
#if JUCE_MAC
void checkHostedClick();
#endif
int main(int argc, char** argv) {
    try {
        juce::ScopedJuceInitialiser_GUI initialise;
        if(juce::SystemStats::getEnvironmentVariable("D20_TEST_PAINT_BENCH",{}).isNotEmpty()){panelPaintBenchmark();return 0;}
        TemporaryFolder locations;
        const auto settingsFile=locations.folder.getChildFile("rom-locations.xml").getFullPathName();
#if JUCE_WINDOWS
        _putenv_s("D20_TEST_ROM_LOCATIONS",settingsFile.toRawUTF8());
#else
        setenv("D20_TEST_ROM_LOCATIONS",settingsFile.toRawUTF8(),1);
#endif
        if (argc==3 && std::string_view(argv[1])=="--compatibility") {
            compatibility::run(juce::File(juce::String::fromUTF8(argv[2])));
            return 0;
        }
#if JUCE_MAC
        if (argc==4 && std::string_view(argv[1])=="--release-matrix") {
            releaseMatrix(juce::File(argv[2]),juce::File(argv[3]));
            return 0;
        }
#endif
        if (argc==4 && std::string_view(argv[1])=="--callback-timing") {
            callbackMatrix(juce::File(argv[2]),juce::File(argv[3]));
            return 0;
        }
        if (argc==4 && std::string_view(argv[1])=="--endurance") {
            processorEndurance(juce::File(argv[2]),juce::File(argv[3]));
            return 0;
        }
        if (argc == 4 && std::string_view(argv[1]) == "--stress") {
            processorStress(juce::File(argv[2]), juce::File(argv[3]));
            return 0;
        }
#if JUCE_MAC
        if (argc == 2 && std::string_view(argv[1]) == "--hosted-click") {
            checkHostedClick();
            holdGestures();
            suspendedEditorClicks();
            return 0;
        }
#endif
#if JUCE_MAC
        if (juce::SystemStats::getEnvironmentVariable("D20_TEST_IDLE_BENCH", {}).isNotEmpty()) {
            std::vector<std::unique_ptr<D20Processor>> processors;
            for (unsigned count : {1u, 8u, 16u}) {
                while (processors.size() < count) processors.push_back(std::make_unique<D20Processor>());
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
                for (auto& processor : processors) {
                    while (processor->session.view().busy) {
                        check(std::chrono::steady_clock::now() < deadline, "idle benchmark startup stalled");
                        std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    }
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                const auto start = std::clock();
                std::this_thread::sleep_for(std::chrono::seconds(2));
                const auto cpuMs = 1000.0 * (std::clock() - start) / CLOCKS_PER_SEC;
                mach_task_basic_info_data_t info{};
                mach_msg_type_number_t size = MACH_TASK_BASIC_INFO_COUNT;
                check(task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                                reinterpret_cast<task_info_t>(&info), &size) == KERN_SUCCESS,
                      "cannot measure resident memory");
                std::cout << count << " idle processors, CPU ms over 2 s: " << cpuMs
                          << ", process RSS MiB: " << double(info.resident_size) / 1048576 << "\n";
            }
            return 0;
        }
#endif
        if (argc == 5 && std::string_view(argv[1]) == "--au-recording") {
            recordedAuSysex(juce::File(argv[2]), juce::File(argv[3]), juce::File(argv[4]));
            return 0;
        }
        if (argc==2 && std::string_view(argv[1])=="--project-regressions") {
            defaultTests::regressions();
            return 0;
        }
        stabilityPreferenceTest();
        defaultTests::storage();
        if (argc==4 && std::string_view(argv[1])=="--user-default") {
            defaultTests::native(juce::File(argv[2]),juce::File(argv[3]));
            return 0;
        }
        auSysexIsolation();
        if (argc == 2 && std::string_view(argv[1]) == "--au-sysex") return 0;
        rejectsRoms(); stateCodec();standaloneSaveTimestamp();boundedFiles();cliProcess();toolsManagerTest();toolsFailureCases();toolsExportCases();toolsWriteFailureCases();toolsUiSections();toolsActivityBounds();
        D20Processor first, second;
        check(first.getName() == "D-20 Emulator" && first.hasEditor(), "incorrect product identity/editor flag");
        check(first.getTotalNumInputChannels() == 0 && first.getTotalNumOutputChannels() == 2, "unexpected processor buses");
        callback(first); callback(second);
        explicitFluxEngineSelection();boundedHostMidiOutput();hostMidiOutputAcrossCallbacks();pendingRomLoads();floppyShutdownWrites();virtualMediaRecovery();physicalFloppyShutdownPhases();backgroundMidiImportCancellation();floppyStatusAcrossWrappers();floppyContextGesture();holdGestures();keyboardFeedback();panelRepaintCases();
        versionFooter();editorLifecycle(first); editorLifecycle(second);const auto toolsScreenshot=juce::SystemStats::getEnvironmentVariable("D20_TEST_TOOLS_SCREENSHOT",{});settingsNavigation(first,toolsScreenshot.isEmpty()?juce::File{}:juce::File(toolsScreenshot));
        juce::MemoryBlock empty;
        first.getStateInformation(empty);
        {
            D20Processor restored;
            restored.setStateInformation(empty.getData(), static_cast<int>(empty.getSize()));
            juce::MemoryBlock immediate; restored.getStateInformation(immediate);
            check(immediate == empty, "immediate save lost queued state");
            check(!done(restored, 1).loaded, "empty state unexpectedly loaded firmware");
            constexpr char legacy[] = "D20-SHELL-1";
            restored.setStateInformation(legacy, sizeof(legacy));
            check(restored.session.view().completed == 1, "legacy marker reset current session");
        }
        std::cout << "PASS: JUCE processor lifecycle/buses, silent callback at three rates/four block sizes, editor lifecycle and ROM rejection.\n";
        if (argc == 3 || argc == 4) {
            if (juce::SystemStats::getEnvironmentVariable("D20_TEST_PHYSICAL_ONLY", {}).isNotEmpty()) {
                physicalFloppyPanelTest(juce::File(argv[1]), juce::File(argv[2]));
                return 0;
            }
            auto images = std::make_shared<const d20::Firmware>(d20::loadFirmware(juce::File(argv[1]), juce::File(argv[2])));
            renamedRoms(*images);
            if(juce::SystemStats::getEnvironmentVariable("D20_TEST_SYSEX_INPUT_ONLY",{}).isNotEmpty()){sysexInputProcessor(images);sysexProcessorTest(images);sysexPortsTest(images);return 0;}
            if(juce::SystemStats::getEnvironmentVariable("D20_TEST_LOCAL_KEYS_ONLY",{}).isNotEmpty()){localKeyboardProcessor(images);return 0;}
            if(juce::SystemStats::getEnvironmentVariable("D20_TEST_RHYTHM_FILES_ONLY",{}).isNotEmpty()){toolsLiveRomTest(images);return 0;}
            offRestoreProcessor(images,juce::File(argv[1]),juce::File(argv[2]));
            if(juce::SystemStats::getEnvironmentVariable("D20_TEST_OFF_RESTORE_ONLY",{}).isNotEmpty())return 0;
            const auto allCli=juce::SystemStats::getEnvironmentVariable("D20_TEST_FLUXENGINE",{});nativeAllRoundTrip(images,allCli.isEmpty()?juce::File{}:juce::File(allCli));if(juce::SystemStats::getEnvironmentVariable("D20_TEST_ALL_ONLY",{}).isNotEmpty())return 0;
            {
                D20Processor relink;check(relink.loadFolders(juce::File(argv[1]),juce::File(argv[2])),"ROM relink fixture failed");done(relink,1);
                const auto prior=relink.session.savedState();
                check(relink.loadFolders(juce::File("/missing/d20/firmware"),juce::File(argv[2])),"invalid folder change not queued");
                const auto failed=done(relink,2);check(failed.loaded&&!failed.romLoadError.empty()&&relink.session.savedState()->battery==prior->battery&&relink.session.savedState()->firmwareFolder==prior->firmwareFolder,"bad folder change discarded working sounds/paths");
                check(relink.loadFolders(juce::File(argv[1]),juce::File(argv[2])),"ROM retry rejected");check(done(relink,3).romLoadError.empty(),"successful retry retained old error");
                std::cout<<"PASS: actual processor invalid ROM folder retains working sounds and paths; successful retry clears error.\n";
            }
            romLocationsTest(juce::File(argv[1]),juce::File(argv[2]));if(juce::SystemStats::getEnvironmentVariable("D20_TEST_ROM_DEFAULTS_ONLY",{}).isNotEmpty())return 0;
            physicalFloppyPanelTest(juce::File(argv[1]), juce::File(argv[2]));
            multiInstanceProcessorTest(juce::File(argv[1]),juce::File(argv[2]));toolsLiveRomTest(images);floppyProcessorTest(images,juce::File(argv[1]),juce::File(argv[2]));sysexProcessorTest(images);sysexPortsTest(images);
            const auto digest = juce::SHA256(images->main.data(), images->main.size()).toHexString();
            check(digest == "283cda5527d3b21cc39093cdcb0f982f0399466585b871b9fa77ac3ae855f2ca", "JUCE loader A/B lane assembly mismatch");
            check(first.loadFolders(juce::File(argv[1]), juce::File(argv[2])), "first load rejected");
            check(second.loadFolders(juce::File(argv[1]), juce::File(argv[2])), "second load rejected");
            const auto loaded=done(first,1);
            check(loaded.reverbReady==bool(images->reverb),"worker lost loaded reverb capability");
            display(loaded, false); display(done(second, 1), false);
            editorLifecycle(first, argc == 4 ? juce::File(argv[3]) : juce::File{});settingsNavigation(first,argc==4?juce::File(argv[3]):juce::File{});
            for (unsigned i = 0; i < 3; ++i) {
                check(first.session.submit(d20::HostSession::Action::MultiPerf), "mode command rejected");
                const auto view = done(first, i+2); display(view, i % 2 == 0);
                check(view.machine.factoryInitializations == 1, "mode command rebooted machine");
            }
            display(second.session.view(), false);
            editorLifecycle(first); // Reopening the editor keeps Performance mode.
            display(first.session.view(), true);
            callback(first); // Callback must leave an already-booted machine paused.
            check(first.session.submit(d20::HostSession::Action::WarmReset), "warm reset rejected");
            auto warm = done(first, 5); display(warm, true);
            check(warm.machine.factoryInitializations == 0, "warm reset lost RAM");
            juce::MemoryBlock performanceState, multiState;
            first.getStateInformation(performanceState); second.getStateInformation(multiState);
            auto edited = d20::decodeState(performanceState.getData(), static_cast<int>(performanceState.getSize()));
            check(edited.firmwareFolder == argv[1] && edited.presetFolder == argv[2] && bool(edited.battery), "state omitted ROM paths/RAM");
            auto editedBattery=std::make_shared<d20::BatteryRam>(*edited.battery);
            (*editedBattery)[0x80+200] ^= 1;
            edited.battery=editedBattery; // Valid retained tone parameter, independent of mode/name.
            performanceState = d20::encodeState(edited);
            D20Processor restoredPerformance, restoredMulti;
            restoredPerformance.setStateInformation(performanceState.getData(), static_cast<int>(performanceState.getSize()));
            restoredMulti.setStateInformation(multiState.getData(), static_cast<int>(multiState.getSize()));
            juce::MemoryBlock pending; restoredPerformance.getStateInformation(pending);
            check(pending == performanceState, "saving while restore pending discarded requested RAM");
            const auto perf = done(restoredPerformance, 1), multi = done(restoredMulti, 1);
            display(perf, true); display(multi, false);
            check(perf.machine.factoryInitializations == 0 && multi.machine.factoryInitializations == 0, "state restore ran factory init");
            const auto restoredRam = restoredPerformance.session.savedState()->battery;
            check(restoredRam && std::equal(edited.battery->begin()+0x80, edited.battery->begin()+0x80+246, restoredRam->begin()+0x80), "restored tone edit lost");
            editorLifecycle(restoredPerformance); display(restoredPerformance.session.view(), true);
            juce::MemoryBlock beforeBad; restoredPerformance.getStateInformation(beforeBad);
            const char bad[] = "broken state";
            restoredPerformance.setStateInformation(bad, sizeof(bad));
            juce::MemoryBlock afterBad; restoredPerformance.getStateInformation(afterBad);
            check(beforeBad == afterBad, "invalid state replaced working state"); display(restoredPerformance.session.view(), true);
            edited.firmwareFolder = "/missing/d20/firmware";
            const auto missing = d20::encodeState(edited);
            restoredPerformance.setStateInformation(missing.getData(), static_cast<int>(missing.getSize()));
            check(!done(restoredPerformance, 2).loaded, "missing ROM restored as running");
            juce::MemoryBlock preserved; restoredPerformance.getStateInformation(preserved);
            check(preserved == missing, "missing-ROM save discarded pending RAM/paths");
            check(restoredPerformance.loadFolders(juce::File(argv[1]), juce::File(argv[2])), "ROM relink failed");
            display(done(restoredPerformance, 3), true);
            check(restoredPerformance.session.savedState()->battery->at(0x80+200) == edited.battery->at(0x80+200), "ROM relink lost edited tone");
            display(restoredMulti.session.view(), false);
            std::cout << "PASS: two fresh processors restore independent modes/edited tones, immediate re-save, invalid-state retention, missing-ROM retention and relink recovery.\n";
            D20Processor panelInput;
            check(panelInput.loadFolders(juce::File(argv[1]), juce::File(argv[2])), "panel fixture load rejected"); done(panelInput, 1);
            {
                std::unique_ptr<juce::AudioProcessorEditor> editor(panelInput.createEditor());
                auto* panel = editor->findChildWithID("frontPanel");
                auto* mode = dynamic_cast<juce::TextButton*>(panel->findChildWithID("panel.mode"));
                check(mode && mode->isEnabled() && bool(mode->onClick), "wired mode click handler missing");
                for (int i=0; i<panel->getNumChildComponents(); ++i) {
                    auto* button = dynamic_cast<juce::TextButton*>(panel->getChildComponent(i));
                    if(button) {
                        const bool wired=d20::panelBinding(button->getComponentID().substring(6).toStdString())!=nullptr;
                        check(bool(button->onClick)==wired,"panel click capability mismatch");
                    } else check(dynamic_cast<juce::Slider*>(panel->getChildComponent(i))!=nullptr,"unknown panel control");
                }
                mode->onClick(); display(done(panelInput, 2), true);
                mode->onClick(); display(done(panelInput, 3), false);
                auto* number=dynamic_cast<juce::TextButton*>(panel->findChildWithID("panel.number2"));
                check(number&&number->isEnabled()&&bool(number->onClick),"Number click handler missing");
                number->onClick();check(done(panelInput,4).machine.lcd.row(1).find("AcouPiano2")!=std::string::npos,"editor Number click did not reach firmware");
                auto* value=dynamic_cast<juce::Slider*>(panel->findChildWithID("panel.valueSlider"));
                check(value&&value->isEnabled(),"Value slider disabled");
                value->setValue(64,juce::sendNotificationSync);
                check(done(panelInput,5).machine.valueSlider==64,"editor Value motion did not reach ADC");
                auto* rhythm=dynamic_cast<juce::TextButton*>(panel->findChildWithID("panel.rhythm"));
                check(rhythm&&rhythm->isEnabled()&&bool(rhythm->onClick),"Rhythm click missing");rhythm->onClick();check(done(panelInput,6).machine.lcd.row(0).find("Pattern Play")!=std::string::npos,"Rhythm click did not reach firmware");
                auto* synth=dynamic_cast<juce::TextButton*>(panel->findChildWithID("panel.synth"));synth->onClick();check(done(panelInput,7).machine.lcd.row(0).find("Part1")!=std::string::npos,"Synth return failed");
                auto* volume=dynamic_cast<juce::Slider*>(panel->findChildWithID("panel.volumeSlider"));
                check(volume&&volume->isEnabled(),"Volume slider disabled");volume->setValue(512,juce::sendNotificationSync);
                check(done(panelInput,8).masterVolume==512&&panelInput.session.savedState()->masterVolume==512,"editor Volume not applied/saved");
                auto* midi=dynamic_cast<juce::TextButton*>(panel->findChildWithID("panel.midi"));check(midi&&midi->isEnabled(),"MIDI button disabled");
                midi->onClick();check(done(panelInput,9).machine.lcd.row(0).find("MIDI Part1 CH")!=std::string::npos,"MIDI menu not connected");
                juce::MemoryBlock volumeState;panelInput.getStateInformation(volumeState);D20Processor restoredVolume;
                restoredVolume.setStateInformation(volumeState.getData(),int(volumeState.getSize()));check(done(restoredVolume,1).masterVolume==512,"Volume lost across processor restore");

            }
            std::cout << "PASS: front panel has 39 buttons / Value and Volume sliders, only mapped controls enabled, and mode toggles both ways.\n";
            for(const unsigned rate:{48000u,96000u}) {
                D20Processor rhythmTransport;check(rhythmTransport.loadFolders(juce::File(argv[1]),juce::File(argv[2])),"transport load rejected");done(rhythmTransport,1);
                rhythmTransport.setNonRealtime(true);const unsigned frames=rate/100;rhythmTransport.prepareToPlay(rate,int(frames));
                const auto generation=rhythmTransport.session.audioGeneration();double patternEnergy=0;unsigned afterStop=0;
                for(unsigned block=0;block<600;++block) {
                    if(block==2)check(rhythmTransport.session.tapPanel(3,3),"Rhythm tap rejected");
                    if(block==40)check(rhythmTransport.session.tapPanel(4,2),"Start tap rejected");
                    if(block==240)check(rhythmTransport.session.tapPanel(4,1),"Stop tap rejected");
                    juce::AudioBuffer<float> audio(2,int(frames));juce::MidiBuffer midi;rhythmTransport.processBlock(audio,midi);
                    if(block>=100&&block<220)for(int c=0;c<2;++c)for(unsigned i=0;i<frames;++i){const double v=audio.getSample(c,int(i));check(std::isfinite(v),"pattern host output nonfinite");patternEnergy+=v*v;}
                    if(block==550)afterStop=rhythmTransport.session.view().machine.noteOns;
                }
                const auto v=rhythmTransport.session.view();check(patternEnergy>1&&afterStop>10&&v.machine.noteOns==afterStop,"host pattern audio/start/stop failed");
                check(v.machine.fault.empty()&&v.underrunFrames==0&&v.droppedBlocks==0&&v.droppedMidi==0&&rhythmTransport.session.audioGeneration()==generation,"transport buttons interrupted host stream");
                rhythmTransport.releaseResources();std::cout<<"PASS: original pattern Start/Stop through host sample clock at "<<rate<<" Hz, without host MIDI, underruns or generation resets.\n";
            }
            for(const unsigned rate:{48000u,96000u}) {
                D20Processor master;check(master.loadFolders(juce::File(argv[1]),juce::File(argv[2])),"master controls load rejected");done(master,1);
                master.setNonRealtime(true);master.prepareToPlay(rate,int(rate/100));const auto generation=master.session.audioGeneration();
                double loud=0,muted=0,resumed=0;
                for(unsigned block=0;block<180;++block) {
                    const int frames=int(rate/100);juce::AudioBuffer<float> audio(2,frames);juce::MidiBuffer midi;
                    if(block==0)midi.addEvent(juce::MidiMessage::programChange(1,10),0);
                    if(block==5)midi.addEvent(juce::MidiMessage::noteOn(1,60,juce::uint8(100)),13);
                    if(block==70)check(master.session.setMasterVolume(0),"live master mute rejected");
                    if(block==120)check(master.session.setMasterVolume(1023),"live master recovery rejected");
                    if(block==160)midi.addEvent(juce::MidiMessage::noteOff(1,60),0);
                    master.processBlock(audio,midi);
                    for(int ch=0;ch<2;++ch)for(int n=0;n<frames;++n) {
                        const double v=audio.getSample(ch,n);check(std::isfinite(v),"invalid master output");
                        if(block>=40&&block<60)loud+=v*v;if(block>=95&&block<115)muted+=v*v;if(block>=135&&block<155)resumed+=v*v;
                    }
                }
                const auto v=master.session.view();
                check(loud>0.01&&muted==0&&resumed>loud*0.25,"host master volume failed to mute/recover including reverb");
                check(v.machine.noteOns==1&&v.underrunFrames==0&&v.droppedBlocks==0&&master.session.audioGeneration()==generation,"master pot reset/retriggered/dropped host audio");
                master.releaseResources();std::cout<<"PASS: master output mute/recovery including reverb at "<<rate<<" Hz, no retrigger/underrun/generation reset.\n";
            }
            for(const unsigned rate:{48000u,96000u})for(const unsigned song:{2u,3u,7u}) {
                D20Processor demo;check(demo.loadFolders(juce::File(argv[1]),juce::File(argv[2])),"demo load rejected");done(demo,1);
                check(demo.session.holdPanel(0,7,true),"Enter hold rejected");done(demo,2);
                check(demo.session.tapPanel(3,4,d20::panelBinding("enter")),"ROM Play entry rejected");done(demo,3);
                check(demo.session.tapPanel(2,song-1),"demo selection rejected");done(demo,4);
                check(demo.session.view().machine.lcd.row(0).find("ROM Play")!=std::string::npos,"demo mode not entered");
                demo.setNonRealtime(true);demo.prepareToPlay(rate,int(rate/100));const auto generation=demo.session.audioGeneration();
                check(demo.session.tapPanel(4,2),"demo Start rejected");double energy=0;
                for(unsigned block=0;block<(song==7?2800u:1300u);++block) {
                    if(block==(song==7?2500u:1000u))check(demo.session.tapPanel(4,1),"demo Stop rejected");
                    const int frames=int(rate/100);juce::AudioBuffer<float> audio(2,frames);juce::MidiBuffer midi;
                    demo.processBlock(audio,midi);for(int ch=0;ch<2;++ch)for(int i=0;i<frames;++i){const double v=audio.getSample(ch,i);check(std::isfinite(v),"demo audio not finite");energy+=v*v;}
                }
                const auto v=demo.session.view();const auto d=v.voices;
                std::cout << "Demo queue peaks (" << rate << " Hz) input=" << v.peakAudioQueue
                          << " rendered=" << v.peakRenderedQueue << " MIDI bytes=" << v.peakMidiQueue << '\n';
                check(energy>1&&d.requested>100&&d.starts+d.muted+d.cancelled==d.requested&&d.pending==0&&d.expired==0,"host demo lost a dispatched note");
                check(d.peakPartials<=32&&v.underrunFrames==0&&v.droppedBlocks==0&&demo.session.audioGeneration()==generation,"host demo exceeded pool or interrupted audio");
                if(song==7)check(v.machine.naturalLa32Acks>100,"host ROM demo missing natural completion IRQs");
                demo.releaseResources();std::cout<<"PASS: ROM demo "<<song<<" at "<<rate<<" Hz, requested="<<d.requested<<" started="<<d.starts<<" deferred="<<d.deferred<<" maxDelayMs="<<1000.0*d.maxDelayFrames/rate<<" no lost starts or underruns.\n";
            }
            D20Processor expressive;
            check(expressive.loadFolders(juce::File(argv[1]),juce::File(argv[2])),"controller fixture load rejected");done(expressive,1);
            expressive.setNonRealtime(true);expressive.prepareToPlay(32000,320);
            double sounding=0,muted=0,resumed=0;
            for(unsigned block=0;block<180;++block) {
                juce::AudioBuffer<float> audio(2,320);juce::MidiBuffer midi;
                if(block==0)midi.addEvent(juce::MidiMessage::programChange(1,10),0);
                if(block==5)midi.addEvent(juce::MidiMessage::noteOn(1,60,juce::uint8(100)),13);
                if(block==70)midi.addEvent(juce::MidiMessage::controllerEvent(1,7,0),101);
                if(block==120)midi.addEvent(juce::MidiMessage::controllerEvent(1,7,127),53);
                if(block==160)midi.addEvent(juce::MidiMessage::noteOff(1,60),0);
                expressive.processBlock(audio,midi);
                for(int ch=0;ch<2;++ch)for(int n=0;n<320;++n){const double v=audio.getSample(ch,n);check(std::isfinite(v),"invalid controller audio");if(block>=40&&block<60)sounding+=v*v;if(block>=95&&block<115)muted+=v*v;if(block>=135&&block<155)resumed+=v*v;}
            }
            std::cout<<"live volume energy="<<sounding<<" muted="<<muted<<" resumed="<<resumed<<" status="<<expressive.session.view().status<<"\n";
            check(sounding>0.01&&muted<sounding*0.01&&resumed>sounding*0.25,"host live volume did not reach firmware/renderer");
            const auto controllerView=expressive.session.view();check(controllerView.machine.fault.empty()&&controllerView.machine.noteOns==1&&controllerView.droppedBlocks==0&&controllerView.underrunFrames==0,"controller integration fault/drop");expressive.releaseResources();
            std::cout<<"PASS: host CC7 updates a sustaining firmware-selected organ without retriggering or dropping audio.\n";
            D20Processor rhythmAudio;check(rhythmAudio.loadFolders(juce::File(argv[1]),juce::File(argv[2])),"rhythm load rejected");done(rhythmAudio,1);rhythmAudio.setNonRealtime(true);rhythmAudio.prepareToPlay(48000,480);double drumEnergy=0;
            for(unsigned block=0;block<140;++block){juce::AudioBuffer<float> audio(2,480);juce::MidiBuffer midi;
                if(block==2)midi.addEvent(juce::MidiMessage::noteOn(10,36,juce::uint8(100)),17);
                if(block==10)midi.addEvent(juce::MidiMessage::noteOn(10,38,juce::uint8(100)),31);
                if(block==15)midi.addEvent(juce::MidiMessage::noteOn(10,46,juce::uint8(100)),67);
                if(block==25)midi.addEvent(juce::MidiMessage::noteOn(10,42,juce::uint8(100)),90);
                rhythmAudio.processBlock(audio,midi);for(int ch=0;ch<2;++ch)for(int i=0;i<480;++i){double v=audio.getSample(ch,i);check(std::isfinite(v),"invalid host rhythm audio");drumEnergy+=v*v;}
            }
            check(drumEnergy>1&&rhythmAudio.session.view().machine.noteOns==4,"host channel-10 drums missing");rhythmAudio.releaseResources();rhythmAudio.prepareToPlay(48000,480);
            for(unsigned block=0;block<30;++block){juce::AudioBuffer<float> audio(2,480);juce::MidiBuffer midi;rhythmAudio.processBlock(audio,midi);check(audio.getMagnitude(0,480)<1e-9f,"drum leaked after host restart");}
            const auto drumsView=rhythmAudio.session.view();check(drumsView.machine.fault.empty()&&drumsView.droppedBlocks==0&&drumsView.underrunFrames==0,"rhythm host fault/underrun");rhythmAudio.releaseResources();
            std::cout<<"PASS: host channel-10 drums, hat choke and restart isolation without underruns.\n";
            D20Processor timed;
            check(timed.loadFolders(juce::File(argv[1]), juce::File(argv[2])), "timed load rejected");
            done(timed, 1); timed.prepareToPlay(48000, 480);
            double dryEnergy = 0;
            for (unsigned index = 0; index < 40; ++index) {
                juce::AudioBuffer<float> audio(2, 480); juce::MidiBuffer midi;
                if (index == 0) midi.addEvent(juce::MidiMessage::programChange(1, 1), 240);
                if (index == 5) midi.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 10);
                if (index == 15) midi.addEvent(juce::MidiMessage::noteOff(1, 60), 470);
                timed.processBlock(audio, midi);
                const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(5);
                while (timed.session.view().audioBlocks < index+1 && std::chrono::steady_clock::now()<deadline)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                const auto view = timed.session.view();
                check(view.audioBlocks == index+1 && view.machine.fault.empty(), view.status.c_str());
                for(auto event:midi)check(event.numBytes==1&&(event.data[0]==0xf8||event.data[0]==0xfe),"host input was echoed rather than firmware MIDI OUT");
                for(int ch=0;ch<2;++ch) for(int n=0;n<480;++n) {
                    const auto value=audio.getSample(ch,n);
                    check(std::isfinite(value) && std::abs(value)<1.0f,"nonfinite or excessive audio");
                    dryEnergy+=double(value)*value;
                }
            }
            check(dryEnergy>1.0,"firmware note did not produce plugin audio");
            const auto timedView = timed.session.view();
            check(timedView.transportTicks == 4'800'000 && timedView.machine.midiRxReads == 8
                  && timedView.machine.midiRxOverruns == 0 && timedView.droppedBlocks == 0,
                  "host sample clock/MIDI byte delivery mismatch");
            check(timedView.machine.lcd.row(1) == "I-A12:AcouPiano2" && timedView.machine.voiceWrites > 92,
                  "host MIDI did not drive original tone/note paths");
            timed.releaseResources();
            // Faster-than-real-time host callbacks wait only in explicit offline mode.
            timed.setNonRealtime(true);
            for(const double rate : {44100.0,96000.0}) {
                timed.prepareToPlay(rate,512);
                double energy=0,tail=0;
                for(unsigned block=0;block<400;++block) {
                    juce::AudioBuffer<float> audio(2,512);juce::MidiBuffer midi;
                    if(block==2)midi.addEvent(juce::MidiMessage::noteOn(1,64,juce::uint8(90)),17);
                    if(block==20)midi.addEvent(juce::MidiMessage::noteOff(1,64),300);
                    timed.processBlock(audio,midi);
                    for(int ch=0;ch<2;++ch)for(int n=0;n<512;++n) {
                        const double v=audio.getSample(ch,n);check(std::isfinite(v)&&std::abs(v)<1,"offline render invalid");
                        energy+=v*v;if(block>=380)tail+=v*v;
                    }
                }
                std::cout<<"rate="<<rate<<" energy="<<energy<<" tail="<<tail<<" status="<<timed.session.view().status<<" underruns="<<timed.session.view().underrunFrames<<" ons="<<timed.session.view().machine.noteOns<<" offs="<<timed.session.view().machine.noteOffs<<" pc="<<std::hex<<timed.session.view().machine.mainPc<<std::dec<<" acks="<<timed.session.view().machine.la32Acks<<" rx="<<timed.session.view().machine.midiRxReads<<"\n";
                check(energy>1 && tail<energy*0.0001,"resampled audio missing or stuck after release");
                const auto v=timed.session.view();
                check(v.machine.fault.empty()&&v.droppedBlocks==0&&v.underrunFrames==0,v.status.c_str());
                timed.releaseResources();
            }
            timed.prepareToPlay(48000,512);
            double heldEnergy=0;
            for(unsigned block=0;block<24;++block) {
                juce::AudioBuffer<float> audio(2,512);juce::MidiBuffer midi;
                if(block==2)midi.addEvent(juce::MidiMessage::noteOn(1,67,juce::uint8(100)),0);
                timed.processBlock(audio,midi);heldEnergy+=audio.getRMSLevel(0,0,512);
            }
            check(heldEnergy>0.01,"held-note fixture silent");timed.releaseResources();
            timed.prepareToPlay(48000,512);
            for(unsigned block=0;block<24;++block) {
                juce::AudioBuffer<float> audio(2,512);juce::MidiBuffer midi;timed.processBlock(audio,midi);
                check(audio.getMagnitude(0,512)<1.0e-9f,"held note leaked across stream restart");
            }
            timed.releaseResources();
            std::cout<<"PASS: 44.1/96 kHz offline audio, release to silence, held-note stop/restart isolation and zero underruns.\n";
            editorLifecycle(timed, argc == 4 ? juce::File(argv[3]) : juce::File{});
            std::cout << "PASS: host callbacks advance 400 ms exactly, deliver firmware MIDI and produce finite dry audio through the worker queue.\n";
            std::cout << "PASS: JUCE hash-checked ROM loader, two processor instances, firmware boot, three mode presses and warm reset.\n";
        } else check(argc == 1, "usage: D20ShellTest [FIRMWARE_DIRECTORY PRESET_DIRECTORY [SCREENSHOT.png]]");
    } catch (const std::exception& error) { std::cerr << "FAIL: " << error.what() << '\n'; return 1; }
}
