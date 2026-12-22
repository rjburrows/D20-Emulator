#include "PluginEditor.h"

namespace {
juce::String previousStateDescription(const d20::HostSession::View& view) {
    if (!view.previousStateFile.empty())
        return "Previous state from " + juce::String::fromUTF8(view.previousStateFile.c_str());
    if (*view.previousStateTime <= 0) return "Previous state";
    return "Previous state from " + juce::Time(*view.previousStateTime).formatted("%d %b %Y %H:%M:%S");
}

juce::String panelStatus(const d20::HostSession::View& view, const juce::String& localError) {
    if (localError.isNotEmpty()) return localError;
    if (view.restoringState) return "Restoring saved session...";
    if (!view.romLoadError.empty()) return juce::String(view.romLoadError);
    if (view.sysexInput.stopped) return juce::String(view.sysexInput.error);
    if (view.romLoading) return "Reading and verifying ROM files...";
    if (view.busy) return "Running firmware...";
    const juce::String state(view.status);
    if (view.loaded && view.machine.fault.empty() && view.audioStatus != d20::HostSession::AudioStatus::Unavailable) {
        const juce::String renderer = view.reverbReady ? "LA32 + BOSS Reverb" : "Dry LA32";
        auto text = "D20 Ready | " + renderer +
            (view.audioStatus == d20::HostSession::AudioStatus::Running ? " Running" : " preview ready");
        if (view.previousStateTime) return text + " | Loaded " + previousStateDescription(view);
        if (view.startup==d20::SessionState::Startup::user) return text + " | Loaded User Default";
        if (view.startup==d20::SessionState::Startup::invalid) return text + " | Initialised Memory (invalid user default)";
        return text + " | Initialised Memory";
    }
    return state;
}
}

D20Editor::D20Editor(D20Processor& p) : AudioProcessorEditor(p), d20Processor(p) {
    versionLabel.setComponentID("panel.version");
    versionLabel.setText(JucePlugin_VersionString,juce::dontSendNotification);
    versionLabel.setColour(juce::Label::textColourId,juce::Colours::lightgrey);
    versionLabel.setFont(juce::FontOptions(12.0f));
    versionLabel.setJustificationType(juce::Justification::centredRight);
    versionLabel.setBorderSize(juce::BorderSize<int>{});
    versionLabel.setInterceptsMouseClicks(false,false);
    addAndMakeVisible(versionLabel);
    settings=std::make_unique<SettingsOverlay>([this]{closeSettings();});addChildComponent(*settings);
    toolsDialog=std::make_unique<ToolsOverlay>([this]{if(!pickerActive){toolsDialog->close();updateEditorSize();grabKeyboardFocus();}});addChildComponent(*toolsDialog);
    toolsDialog->file.onClick=[this]{toolsFile(0);};toolsDialog->midi.onClick=[this]{toolsFile(2);};toolsDialog->factory.onClick=[this]{toolsFile(3);};
    toolsDialog->onOpen = [this] {
        // A host can open the overlay before attaching the editor to a window.
        refreshEditor();
        const auto view = d20Processor.tools->view();
        if (!view.document && !view.busy && current.loaded) d20Processor.tools->live();
    };
    toolsDialog->d110.onClick=[this]{toolsFile(4);};toolsDialog->live.onClick=[this]{d20Processor.tools->live();};toolsDialog->cancel.onClick=[this]{d20Processor.tools->cancel();};
    toolsDialog->mounted.onClick=[this]{auto media=d20Processor.session.savedState()->floppy;const auto state=d20Processor.floppies->view();if(media&&state.ready)d20Processor.tools->mounted(juce::File(state.executable),*media);};
    toolsDialog->files.onChange=[this]{if(toolsDialog->files.getSelectedId()>0)d20Processor.tools->selectMounted(toolsDialog->files.getText().toStdString());};
    for(auto* button:{&firmware,&presets,&boot,&warm})settings->page(0).addAndMakeVisible(button);
    for(auto* button:{&importSysex,&clearCapture,&exportSysex,&resetSysexInput})settings->page(1).addAndMakeVisible(button);
    settings->page(1).addAndMakeVisible(safeSysexPacing);settings->page(1).addAndMakeVisible(sysexInputStatus);
    safeSysexPacing.setComponentID("sysex.safePacing");resetSysexInput.setComponentID("sysex.resetInput");sysexInputStatus.setComponentID("sysex.inputStatus");
    safeSysexPacing.setToggleState(p.session.view().sysexInput.safePacing,juce::dontSendNotification);
    safeSysexPacing.onClick=[this]{d20Processor.session.setSafeSysexPacing(safeSysexPacing.getToggleState());};
    safeSysexPacing.setTooltip("Selected MIDI port: keep a 120 ms processing gap after each D-20 DT1 packet. Faster playback is buffered in arrival order and may lag. Handshake replies keep their protocol timing. Turn off only for a sender that already provides safe gaps.");
    resetSysexInput.setTooltip("Discard queued input packets/file imports and clear the input error. The current complete packet finishes. Stop the sender first, then replay the complete transfer.");
    resetSysexInput.onClick=[this]{d20Processor.tools->cancelSysexFile();d20Processor.resetIncomingSysex();loadError={};};
    sysexInputStatus.setColour(juce::Label::textColourId,juce::Colours::lightgrey);sysexInputStatus.setFont(juce::FontOptions(12.0f));sysexInputStatus.setMinimumHorizontalScale(1.0f);
    for(auto* button:{&configMenu,&sysexMenu,&floppyMenu,&toolsMenu})addAndMakeVisible(button);
    configMenu.setComponentID("menu.config");sysexMenu.setComponentID("menu.sysex");floppyMenu.setComponentID("menu.floppy");
    toolsMenu.setComponentID("menu.tools");toolsMenu.onClick=[this]{juce::PopupMenu menu;menu.addItem(1,"Export Rhythm...");menu.addItem(2,"Export Song...");menu.addItem(3,"D-110 Export...");juce::Component::SafePointer<D20Editor> safe(this);menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&toolsMenu),[safe](int choice){if(safe&&choice)safe->showTools(unsigned(choice));});};
    firmware.setComponentID("rom.firmware");presets.setComponentID("rom.presets");
    configMenu.onClick=[this]{showSettings(0);};sysexMenu.onClick=[this]{showSettings(1);};floppyMenu.onClick=[this]{showSettings(2);};
    settings->page(0).addAndMakeVisible(showKeyboard);
    showKeyboard.setComponentID("view.keyboard");
    showKeyboard.setToggleState(p.showKeyboard,juce::dontSendNotification);
    showKeyboard.onClick=[this]{d20Processor.showKeyboard=showKeyboard.getToggleState();updateEditorSize();};
    showKeyboard.setTooltip("Hide the keybed and bender; keep the panel and floppy drive. Applies to this instance while open.");
    settings->page(0).addAndMakeVisible(zoom);settings->page(0).addAndMakeVisible(zoomLabel);
    bindDefaults();
    zoom.setEditableText(false);
    zoom.setComponentID("view.zoom");zoomLabel.setText("Zoom",juce::dontSendNotification);
    for(int percent=75;percent<=250;percent+=25)zoom.addItem(juce::String(percent)+"%",percent);
    zoom.setSelectedId(int(p.editorZoom),juce::dontSendNotification);
    zoom.onChange=[this]{d20Processor.editorZoom=unsigned(zoom.getSelectedId());updateEditorSize();};
    zoom.setTooltip("Scale the complete interface. All levels remain available on any display.");
    const char* headings[]={"ROM locations","Display","Power and diagnostics","Direct MIDI ports","Files and capture","Mounted floppy","Native file access","FluxEngine CLI"};
    for(unsigned i=0;i<sectionLabels.size();++i){auto& label=sectionLabels[i];settings->page(i<3?0:i<5?1:2).addAndMakeVisible(label);label.setInterceptsMouseClicks(false,false);label.setText(headings[i],juce::dontSendNotification);label.setColour(juce::Label::textColourId,juce::Colour(0xff9ccfc2));}
    for(auto* label:{&configPaths,&diagnostics})settings->page(0).addAndMakeVisible(label);
    for(auto* label:{&sysexHelp,&captureStatus})settings->page(1).addAndMakeVisible(label);
    for(auto* label:{&floppyDetails,&floppyHelp,&fluxStatus})settings->page(2).addAndMakeVisible(label);
    for(auto* label:{&configPaths,&fluxStatus,&diagnostics,&sysexHelp,&captureStatus,&floppyDetails,&floppyHelp}){label->setColour(juce::Label::textColourId,juce::Colours::lightgrey);label->setFont(juce::FontOptions(13.0f));label->setJustificationType(juce::Justification::topLeft);label->setMinimumHorizontalScale(1.0f);}
    diagnostics.setFont(juce::FontOptions(12.0f));
    sysexHelp.setText(p.wrapperType == juce::AudioProcessor::wrapperType_AudioUnit
        ? "A selected port takes priority over AU host SysEx. Choose None for host SysEx. Notes and controllers still come from the host."
        : "Use one SysEx route at a time. Safe pacing may delay faster playback. An input error stops queued packets until Reset input; replay the complete transfer.",juce::dontSendNotification);
    floppyHelp.setText("FluxEngine creates the .img.files companion folder and lets Refresh Floppy import edits from it.",juce::dontSendNotification);
    firmware.setTooltip("Validated ROM locations are remembered for new instances. Saved projects keep their own locations.");presets.setTooltip(firmware.getTooltip());
    boot.setTooltip("Cold boot initializes factory sound RAM. Save your sounds before using it.");warm.setTooltip("Restart firmware while retaining sound RAM.");
    importSysex.onClick=[this]{sysexFile(false);};exportSysex.onClick=[this]{sysexFile(true);};
    clearCapture.onClick=[this]{d20Processor.session.clearSysexCapture();loadError={};};
    settings->page(1).addAndMakeVisible(sysexIn);settings->page(1).addAndMakeVisible(sysexOut);
    sysexIn.addItem("SysEx MIDI In: None",1);sysexOut.addItem("SysEx MIDI Out: None",1);
    midiInputs=juce::MidiInput::getAvailableDevices();midiOutputs=juce::MidiOutput::getAvailableDevices();
    for(int i=0;i<midiInputs.size();++i)sysexIn.addItem(midiInputs[i].name,i+2);
    for(int i=0;i<midiOutputs.size();++i)sysexOut.addItem(midiOutputs[i].name,i+2);
    sysexIn.setSelectedId(1,juce::dontSendNotification);sysexOut.setSelectedId(1,juce::dontSendNotification);
    for(int i=0;i<midiInputs.size();++i)if(midiInputs[i].identifier==p.sysexInputId)sysexIn.setSelectedId(i+2,juce::dontSendNotification);
    for(int i=0;i<midiOutputs.size();++i)if(midiOutputs[i].identifier==p.sysexOutputId)sysexOut.setSelectedId(i+2,juce::dontSendNotification);
    const bool au = p.wrapperType == juce::AudioProcessor::wrapperType_AudioUnit;
    sysexIn.setTooltip(au
        ? "Select an IAC bus or MIDI port to receive SysEx only from that port. Select None for AU host SysEx. Notes, controllers, program changes and pitch bend still come from the host."
        : "Optional direct SysEx input. Ordinary notes continue through the host MIDI input.");
    sysexOut.setTooltip("Optional direct SysEx output, independent of host routing. Ports stay selected until this instance closes.");
    sysexIn.onChange=[this]{const int i=sysexIn.getSelectedId()-2;loadError=d20Processor.setSysexMidiInput(i>=0?midiInputs[i].identifier:juce::String{})?juce::String{}:"Could not open SysEx MIDI input";};
    sysexOut.onChange=[this]{const int i=sysexOut.getSelectedId()-2;loadError=d20Processor.setSysexMidiOutput(i>=0?midiOutputs[i].identifier:juce::String{})?juce::String{}:"Could not open SysEx MIDI output";};
    settings->page(2).addAndMakeVisible(floppyDrive);
    floppyDrive.setComponentID("floppy.drive");
    floppyDrive.addItem("Use Virtual Floppy", 1);
    floppyDrive.addItem("Use Physical Floppy drive:0", 2);
    floppyDrive.addItem("Use Physical Floppy drive:1", 3);
    floppyDrive.onChange = [this] {
        const auto selected = floppyDrive.getSelectedId() - 2;
        auto& manager = *d20Processor.floppies;
        if (!manager.selectDrive(selected))
            floppyDrive.setSelectedId(manager.view().physicalDrive + 2, juce::dontSendNotification);
    };
    for (auto* button : floppyControls()) settings->page(2).addAndMakeVisible(button);
    fluxStatus.setComponentID("floppy.fluxStatus");
    openRecovery.setComponentID("floppy.openRecovery");
    openRecovery.onClick=[this] {
        if (!d20Processor.floppies->recoveryFolder().startAsProcess())
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                "Floppy Recovery", "Could not open the floppy recovery folder.");
    };
    locateFlux.setComponentID("floppy.locate");createFloppy.setComponentID("floppy.create");insertFloppy.setComponentID("floppy.insert");ejectFloppy.setComponentID("floppy.eject");refreshFloppy.setComponentID("floppy.refresh");saveFloppy.setComponentID("floppy.saveAs");
    createFloppy.setTooltip("Create a blank, formatted D-20 .img");
    locateFlux.onClick=[this]{floppyFile(0);};createFloppy.onClick=[this]{floppyFile(1);};insertFloppy.onClick=[this]{floppyFile(2);};saveFloppy.onClick=[this]{floppyFile(3);};
    ejectFloppy.onClick=[this]{loadError=d20Processor.floppies->eject()?juce::String{}:"Floppy command could not be queued";userChangePending=true;};
    refreshFloppy.onClick=[this]{const auto state=d20Processor.session.savedState();if(!state->floppy||state->floppy->path.empty())return;
        juce::Component::SafePointer<D20Editor> safe(this);
        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon,"Refresh Floppy","Reload the external floppy image and import changes from its .img.files folder? Use Save Floppy As first to preserve the mounted version.","Refresh Floppy","Cancel",settings->isVisible()?static_cast<juce::Component*>(settings.get()):this,juce::ModalCallbackFunction::create([safe](int result){if(safe&&result){auto saved=safe->d20Processor.session.savedState();if(saved->floppy)safe->d20Processor.floppies->refresh(juce::File(juce::String::fromUTF8(saved->floppy->path.c_str())),saved->floppy->writeProtected);}}));
    };
    getFloppyFiles.setComponentID("floppy.getFiles");
    putFloppyFile.setComponentID("floppy.putFile");
    showFloppyFiles.setComponentID("floppy.showFiles");
    getFloppyFiles.onClick=[this]{floppyFile(4);};putFloppyFile.onClick=[this]{floppyFile(5);};
    showFloppyFiles.onClick=[this]{const auto media=d20Processor.session.savedState()->floppy;if(media&&!media->path.empty())juce::File(juce::String::fromUTF8(media->path.c_str())+".files").revealToUser();};
    floppyStatus.setComponentID("floppy.status");
    addAndMakeVisible(floppyStatus);floppyStatus.setColour(juce::Label::textColourId,juce::Colour(0xff87c5b5));
    status.setComponentID("panel.status");
    addAndMakeVisible(status);
    settings->page(0).addChildComponent(discardRecovery);
    discardRecovery.setComponentID("config.discardRecovery");
    discardRecovery.onClick=[this] {
        const auto request=d20Processor.unresolvedState();
        if (!request || confirming) return;
        confirming=true;
        juce::Component::SafePointer<D20Editor> safe(this);
        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon,
            "Discard unresolved state?",
            "Future saves will use the current instrument. Keep a backup of the original project or settings before continuing.",
            "Discard","Cancel",settings.get(),juce::ModalCallbackFunction::create([safe,request](int result) {
                if (!safe) return;
                safe->confirming=false;
                if (result && !safe->d20Processor.discardState(request))
                    safe->loadError="The restore changed or is busy. Check Config again.";
                safe->refreshEditor();
            }));
    };
    settings->page(0).addAndMakeVisible(extraBlock);
    extraBlock.setComponentID("config.extraBlock");
    extraBlock.setTooltip("Adds one host block of latency. Applies on the next audio initialization and to new instances. Restart the app or reload the plug-in.");
    extraBlock.setToggleState(d20Processor.stabilityRequested(),juce::dontSendNotification);
    extraBlock.onClick=[this] {
        if (!d20Processor.requestStabilityBuffer(extraBlock.getToggleState())) {
            extraBlock.setToggleState(d20Processor.stabilityRequested(),juce::dontSendNotification);
            loadError="Could not save audio buffer preference";
        }
    };
    settings->page(0).addAndMakeVisible(copyDiagnostics);copyDiagnostics.onClick=[this]{const auto input=d20Processor.session.view().sysexInput;juce::SystemClipboard::copyTextToClipboard(juce::String("D-20 Emulator ")+JucePlugin_VersionString+"\n"+juce::SystemStats::getOperatingSystemName()+"\n"+diagnostics.getText()+"\n"+audioDiagnostics(d20Processor.session.view())+"\n"+status.getText()+"\n"+juce::String(current.romDefaultsMessage)+"\n"+configPaths.getText()+"\nSysEx input: received="+juce::String(input.received)+" UART="+juce::String(input.sent)+" rejected="+juce::String(input.rejected)+" queued="+juce::String(input.queuedFrames)+" bytes="+juce::String(input.queuedBytes)+" peak="+juce::String(input.highWaterBytes)+" checksum="+juce::String(input.checksumErrors)+" framing="+juce::String(input.framingErrors)+" overflow="+juce::String(input.overflowErrors)+" receiver="+juce::String(input.firmwareErrors)+" safePacing="+juce::String(int(input.safePacing))+"\n"+juce::String(input.error));};
    settings->page(0).addAndMakeVisible(cancelRom);cancelRom.setComponentID("rom.cancel");cancelRom.onClick=[this]{d20Processor.session.cancelRomLoad();};
    addAndMakeVisible(panel);
    status.setColour(juce::Label::textColourId, juce::Colours::whitesmoke);
    firmware.onClick = [this] { choose(false); };
    presets.onClick = [this] { choose(true); };
    const auto send = [this](d20::HostSession::Action action) {
        panel.releaseHeldButtons();
        const bool accepted = d20Processor.session.submit(action);
        userChangePending = accepted;
        loadError = accepted ? juce::String{} : juce::String("Command queue is full");
    };
    boot.onClick = [send] { send(d20::HostSession::Action::ColdReset); };
    warm.onClick = [send] { send(d20::HostSession::Action::WarmReset); };
    panel.onFloppyButton = [this] { clickDriveButton(); };
    panel.onFloppyContextMenu = [this](auto position) { showFloppyContextMenu(position); };
    panel.onKeyboard=[this](unsigned note,bool down){return d20Processor.session.keyboardKey(note,down);};
    panel.onHold=[this](unsigned row,unsigned column,bool down) {
        const bool accepted=d20Processor.session.holdPanel(row,column,down);
        userChangePending=userChangePending||accepted;
        loadError=accepted?juce::String{}:juce::String("Panel hold could not be queued");
        return accepted;
    };
    panel.onKey = [this](unsigned row,unsigned column,const d20::PanelBinding* release) {
        const auto floppy = d20Processor.floppies->view();
        if (floppy.physicalDrive >= 0) {
            if (floppy.busy) return false;
            const auto machine = d20Processor.session.view().machine;
            if (FloppyManager::isDiskSelection(machine, row, column))
                return d20Processor.floppies->capturePhysicalForPanel(column);
            if (row == 0 && column == 7 && machine.lcd.row(0).find("DiskFormat Sure?") == 0) {
                juce::Component::SafePointer<D20Editor> safe(this);
                juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon,
                    "Format Physical Floppy", "Erase the disk in drive:" + juce::String(floppy.physicalDrive) + "?",
                    "Format Disk", "Cancel", this,
                    juce::ModalCallbackFunction::create([safe, drive = floppy.physicalDrive](int result) {
                        if (!safe || !result) return;
                        const auto selected = safe->d20Processor.floppies->view();
                        if (selected.physicalDrive == drive && !selected.busy
                            && safe->d20Processor.session.view().machine.lcd.row(0).find("DiskFormat Sure?") == 0)
                            safe->d20Processor.session.tapPanel(0, 7);
                    }));
                return true;
            }
        }
        const bool accepted=d20Processor.session.tapPanel(row,column,release);
        userChangePending=userChangePending||accepted;
        loadError=accepted?juce::String{}:juce::String("Panel command could not be queued");
        return accepted;
    };
    panel.onVolume = [this](unsigned value) {
        const bool accepted=d20Processor.session.setMasterVolume(value);
        userChangePending=userChangePending||accepted;
        loadError=accepted?juce::String{}:juce::String("Volume change could not be queued");
    };
    panel.onValue = [this](unsigned value) {
        const bool accepted=d20Processor.session.setValueSlider(value);
        userChangePending=userChangePending||accepted;
        loadError=accepted?juce::String{}:juce::String("Value change could not be queued");
    };
    const auto saved = d20Processor.session.savedState();
    if (!saved->firmwareFolder.empty()) firmwareFolder = juce::File(juce::String::fromUTF8(saved->firmwareFolder.c_str()));
    if (!saved->presetFolder.empty()) presetFolder = juce::File(juce::String::fromUTF8(saved->presetFolder.c_str()));
    updateEditorSize();
    (void)d20Processor.consumeIncomingNotes(); // Discard old flashes; retain currently held notes.
    startTimerHz(15);
    refreshEditor();
}
D20Editor::~D20Editor(){
    stopTimer();panel.releaseHeldButtons();chooser.reset();if(toolsDialog)toolsDialog->close();toolsDialog.reset();if(settings)settings->close();settings.reset();
    if(pickerActive)anyPickerActive.store(false,std::memory_order_release);
}
void D20Editor::showSettings(unsigned page){if(pickerActive)return;panel.releaseHeldButtons();defaultsVisible=false;settings->show(page);updateEditorSize();refreshEditor();}
void D20Editor::closeSettings(){if(pickerActive)return;settings->close();updateEditorSize();grabKeyboardFocus();}
void D20Editor::updateEditorSize(){
    panel.setKeyboardVisible(d20Processor.showKeyboard);
    // Existing dialogs keep their full size and host-contained modality. Once
    // closed, the editor shrinks to the panel-only view if requested.
    const bool dialog=settings->isVisible()||toolsDialog->isVisible();
    const float scale=float(d20Processor.editorZoom)/100.0f;
    setSize(juce::roundToInt(1280*scale),juce::roundToInt(((d20Processor.showKeyboard||dialog)?590:450)*scale));
    resized();
    repaint();
}
bool D20Editor::beginPicker(const juce::String& title,const juce::File& initial,const juce::String& filter,bool native){
    if(anyPickerActive.exchange(true,std::memory_order_acq_rel)){loadError="A file browser is already open; close it before opening another";return false;}
    pickerActive=true;++pickerSerial;
    try{chooser=std::make_unique<juce::FileChooser>(title,initial,filter,native,false,toolsDialog->isVisible()?static_cast<juce::Component*>(toolsDialog.get()):settings->isVisible()?static_cast<juce::Component*>(settings.get()):this);return true;}
    catch(const std::exception& error){loadError=juce::String("Could not open file browser: ")+error.what();}
    catch(...){loadError="Could not open file browser";}
    finishPicker();return false;
}
void D20Editor::finishPicker(){
    // The chooser may still be executing its completion callback. Destroy it
    // on the next message turn, never from inside that callback.
    juce::Component::SafePointer<D20Editor> safe(this);const auto serial=pickerSerial;
    juce::MessageManager::callAsync([safe,serial]{if(!safe||!safe->pickerActive||safe->pickerSerial!=serial)return;safe->chooser.reset();safe->pickerActive=false;anyPickerActive.store(false,std::memory_order_release);});
}
void D20Editor::launchPicker(int flags,std::function<void(const juce::File&)> selected){
    juce::Component::SafePointer<D20Editor> safe(this);
    try{chooser->launchAsync(flags,[safe,selected=std::move(selected)](const juce::FileChooser& result){
        if(!safe)return;
        try{const auto file=result.getResult();if(file!=juce::File{})selected(file);}
        catch(const std::exception& error){safe->loadError=juce::String("File selection failed: ")+error.what();}
        catch(...){safe->loadError="File selection failed; previous settings retained";}
        if(safe)safe->finishPicker();
    });}
    catch(const std::exception& error){loadError=juce::String("Could not show file browser: ")+error.what();finishPicker();}
    catch(...){loadError="Could not show file browser";finishPicker();}
}
juce::String D20Editor::audioDiagnostics(const d20::HostSession::View& view) const {
#if JUCE_WINDOWS
    using Scheduling = d20::HostSession::AudioScheduling;
    const juce::String scheduling = view.audioScheduling == Scheduling::WindowsAudio ? "MMCSS Audio"
        : view.audioScheduling == Scheduling::Unavailable ? "MMCSS unavailable (normal scheduling)"
        : "MMCSS not requested";
#elif JUCE_MAC
    const juce::String scheduling=view.audioScheduling==d20::HostSession::AudioScheduling::MacWorkgroupRequested
        ? "macOS host workgroup requested" : "macOS default scheduling";
#else
    const juce::String scheduling;
#endif
    juce::String losses;
    const auto& trace=view.losses;
    const auto count=std::min<unsigned>(trace.count,unsigned(trace.recent.size()));
    for (unsigned i=0;i<count;++i) {
        const auto& loss=trace.recent[(trace.count-count+i)%trace.recent.size()];
        losses << "\nMissing " << int(loss.missing) << " frames at sample " << juce::String(loss.sample);
        if (loss.matched)
            losses << " | available/queue/render/CPU us " << int(loss.budgetUs) << "/"
                   << int(loss.waitUs) << "/" << int(loss.wallUs) << "/" << int(loss.cpuUs);
        else losses << " | render history unavailable";
    }
    const auto& rejects = d20Processor.midiRejections();
    return "Audio: " + juce::String(view.audioSampleRate) + " Hz / " + juce::String(view.audioBlockFrames)
        + " frames | Pipeline: " + juce::String(d20Processor.pipelineLatencySamples())
        + " samples | Peak render: " + juce::String(view.peakRenderMicros)
        + " us | Peak queue wait: " + juce::String(view.peakWaitMicros)
        + " us | Peak input queue: " + juce::String(view.peakAudioQueue) + " blocks"
        + " | Peak rendered queue: " + juce::String(view.peakRenderedQueue) + " frames"
        + " | Peak MIDI queue: " + juce::String(view.peakMidiQueue) + " bytes"
        + "\nDirect SysEx output errors: " + juce::String(view.directSysexErrors)
        + "\nCurrent stream: " + juce::String(view.streamBlocks) + " rendered blocks | "
        + juce::String(view.streamUnderrunFrames) + " underrun frames | "
        + juce::String(view.streamDroppedBlocks) + " dropped blocks | "
        + juce::String(view.streamRecoveries) + " recoveries"
        + "\nRender p95/p99 (us): " + juce::String(view.timings.p95Micros) + "/" + juce::String(view.timings.p99Micros)
        + " | Peak callback jitter (us): " + juce::String(view.timings.peakCallbackJitter)
        + " | Late/short callbacks: " + juce::String(view.timings.lateCallbacks) + "/" + juce::String(view.timings.catchUpCallbacks)
        + " | Trace overflows: " + juce::String(view.traceOverflows)
        + " | Over budget: " + juce::String(view.timings.lateBlocks)
        + (view.timings.workerStalled ? " | Audio worker stalled. Restart audio." : "")
        + "\nRecovered MIDI releases (instance): " + juce::String(view.recoveredReleases)
        + "\nMIDI rejects (instance): invalid " + juce::String(rejects.invalid.load())
        + ", capacity " + juce::String(rejects.capacity.load())
        + ", unavailable " + juce::String(rejects.unavailable.load())
        + ", output " + juce::String(rejects.output.load())
        + ", direct " + juce::String(rejects.direct.load())
        + (view.lastAudioError.empty() ? juce::String{} : "\nLast audio error: " + juce::String(view.lastAudioError))
        + (scheduling.isEmpty() ? juce::String{} : "\nAudio scheduling: " + scheduling)
        + losses;
}
void D20Editor::choose(bool preset) {
    // Avoid native host-sheet interactions while the reported intermittent
    // Logic hang remains unattributed. Start in local home, not a stale mount.
    if(!beginPicker(preset?"Select Presets/Reverb ROM folder":"Select firmware ROM folder",juce::File::getSpecialLocation(juce::File::userHomeDirectory),"*",false))return;
    launchPicker(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectDirectories,[this,preset](const juce::File& file){
        // No isDirectory/exists/read on Logic's UI thread. Worker validates.
        (preset?presetFolder:firmwareFolder)=file;romSelectionDirty=true;loadError={};load();
    });
}
void D20Editor::load() {
    if (firmwareFolder == juce::File{} || presetFolder == juce::File{}) {loadError="Select both firmware ROM and Presets/Reverb ROM folders";return;}
    panel.releaseHeldButtons();
    userChangePending = d20Processor.loadFolders(firmwareFolder, presetFolder);
    loadError = userChangePending ? juce::String{} : juce::String("Command queue is full");
}
void D20Editor::sysexFile(bool save) {
    if(!beginPicker(save?"Save captured firmware SysEx":"Load SysEx into D-20",juce::File{},save?"*.syx":"*.syx;*.mid;*.midi;*.SYX;*.MID;*.MIDI"))return;
    juce::Component::SafePointer<D20Editor> safe(this);
    launchPicker(save?(juce::FileBrowserComponent::saveMode|juce::FileBrowserComponent::canSelectFiles|juce::FileBrowserComponent::warnAboutOverwriting)
        :(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles),[safe,save](const juce::File& file){
        if(!safe)return;
        if (save) safe->saveCapture(file.withFileExtension("syx"));
        else {
            const bool started=safe->d20Processor.importSysexFile(file);
            safe->loadError=started?juce::String{}:"Another file operation is in progress";
        }
    });
}
void D20Editor::saveCapture(const juce::File& file) {
    auto snapshot = d20Processor.session.captureSnapshot();
    if (snapshot.bytes.empty()) {
        loadError = "No SysEx captured yet";
        return;
    }
    // Confirm and save the same immutable prefix even if capture is cleared.
    const juce::Component::SafePointer<D20Editor> safe(this);
    auto write = [safe, file, bytes = std::move(snapshot.bytes), partial = snapshot.incomplete](int confirmed) {
        if (!safe || !confirmed) return;
        if (!file.replaceWithData(bytes.data(), bytes.size()))
            safe->loadError = "Could not save SysEx";
        else
            safe->loadError = partial ? "Incomplete SysEx capture saved" : "SysEx capture saved";
    };
    if (!snapshot.incomplete) {
        write(1);
        return;
    }
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon,
        "Incomplete SysEx capture", "The 1 MiB buffer filled. Only complete messages received before overflow can be saved. Save this partial capture?",
        "Save Partial Capture", "Cancel", settings.get(), juce::ModalCallbackFunction::create(std::move(write)));
}

std::array<juce::TextButton*,10> D20Editor::floppyControls() {
    return {&createFloppy, &insertFloppy, &ejectFloppy, &saveFloppy, &openRecovery, &locateFlux,
            &refreshFloppy, &getFloppyFiles, &putFloppyFile, &showFloppyFiles};
}
void D20Editor::showFloppyContextMenu(juce::Point<int> screenPosition) {
    if (pickerActive || settings->isVisible() || toolsDialog->isVisible()) return;
    panel.releaseHeldButtons();
    refreshEditor();
    juce::PopupMenu menu;
    const juce::Component::SafePointer<D20Editor> safe(this);
    const auto selectedDrive = d20Processor.floppies->view();
    const bool cliReady = selectedDrive.ready;
    juce::PopupMenu modes;
    for (int index = 0; index < floppyDrive.getNumItems(); ++index) {
        const auto drive = index - 1;
        juce::PopupMenu::Item choice(floppyDrive.getItemText(index));
        choice.setEnabled(floppyDrive.isItemEnabled(index + 1)).setTicked(drive == selectedDrive.physicalDrive)
            .setAction([safe, drive] {
                if (!safe || safe->pickerActive) return;
                safe->refreshEditor();
                if (safe->floppyDrive.isEnabled() && safe->floppyDrive.isItemEnabled(drive + 2))
                    safe->d20Processor.floppies->selectDrive(drive);
            });
        modes.addItem(std::move(choice));
    }
    menu.addSubMenu("Floppy Drive", modes, floppyDrive.isEnabled());
    menu.addSeparator();
    for (auto* button : floppyControls()) {
        const bool needsCli = button == &refreshFloppy || button == &getFloppyFiles
            || button == &putFloppyFile || button == &showFloppyFiles;
        if (button == &refreshFloppy || button == &locateFlux) menu.addSeparator();
        auto title = button->getButtonText();
        if (needsCli && !cliReady)
            title = title.trimCharactersAtEnd(".") + " (FluxEngine not configured)";
        juce::PopupMenu::Item item(title);
        item.setEnabled(button->isEnabled()).setAction([safe, button] {
            if (!safe || safe->pickerActive || safe->settings->isVisible() || safe->toolsDialog->isVisible()) return;
            safe->refreshEditor();
            if (button->isEnabled() && button->onClick) button->onClick();
        });
        menu.addItem(std::move(item));
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&panel)
        .withTargetScreenArea({screenPosition.x, screenPosition.y, 1, 1}));
}
D20Editor::DriveAction D20Editor::driveAction() const {
    const auto drive=d20Processor.floppies->view();
    const auto state=d20Processor.session.view();
    if (drive.physicalDrive>=0 || drive.busy || drive.recoveryPending || state.busy
        || state.machine.floppyBusy || state.physicalFloppyWrite) return DriveAction::none;
    const auto media=d20Processor.session.savedState()->floppy;
    if (media) return media->link && media->link->physicalDrive>=0 ? DriveAction::none : DriveAction::eject;
    return state.loaded ? DriveAction::insert : DriveAction::none;
}

std::function<void(int)> D20Editor::ejectResponse(const d20::FloppyState& expected) {
    return [safe=juce::Component::SafePointer<D20Editor>(this),expected](int result) {
        if (!safe) return;
        safe->confirming=false;
        if (!result || safe->driveAction()!=DriveAction::eject) return;
        const auto media=safe->d20Processor.session.savedState()->floppy;
        if (media && media->image==expected.image && media->link==expected.link && media->path==expected.path)
            safe->ejectFloppy.onClick();
    };
}

void D20Editor::clickDriveButton() {
    if (pickerActive || confirming || settings->isVisible() || toolsDialog->isVisible()) return;
    const auto action=driveAction();
    if (action==DriveAction::none) return;
    panel.releaseHeldButtons();
    if (action==DriveAction::insert) {
        floppyFile(2,true);
        return;
    }
    const auto media=d20Processor.session.savedState()->floppy;
    if (!media) return;
    auto name=juce::String::fromUTF8(media->path.c_str()).replaceCharacter('\\','/').fromLastOccurrenceOf("/",false,false);
    if (name.isEmpty()) name="the project snapshot";
    confirming=true;
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon,"Eject Floppy",
        "Eject "+name+"?","Eject","Cancel",this,juce::ModalCallbackFunction::create(ejectResponse(*media)));
}

void D20Editor::floppyFile(unsigned operation,bool emptyOnly){
    const char* titles[]={"Specify FluxEngine CLI executable or installation folder","Create Floppy","Insert Floppy","Save Floppy As","Get native floppy files into folder","Put native file onto floppy"};
    const auto flux=operation==0 ? d20Processor.floppies->view() : FloppyManager::View{};
    const auto hint=flux.executable.isNotEmpty()?flux.executable:flux.rememberedLocation;
    if(!beginPicker(titles[operation],hint.isNotEmpty()?juce::File(hint):juce::File{},operation==0?"*":operation==5?"*.111;*.222;*.333;*.444":"*.img"))return;
    const int flags=operation==1||operation==3?juce::FileBrowserComponent::saveMode|juce::FileBrowserComponent::canSelectFiles:juce::FileBrowserComponent::openMode|(operation==4?juce::FileBrowserComponent::canSelectDirectories:operation==0?juce::FileBrowserComponent::canSelectFiles|juce::FileBrowserComponent::canSelectDirectories:juce::FileBrowserComponent::canSelectFiles);
    juce::Component::SafePointer<D20Editor> safe(this);launchPicker(flags,[safe,operation,emptyOnly](const juce::File& file){
        if(!safe || (emptyOnly && safe->driveAction()!=DriveAction::insert)) return;
        auto& manager=*safe->d20Processor.floppies;bool accepted=false;
        switch(operation){case 0:accepted=manager.locate(file);break;case 1:accepted=manager.create(file.withFileExtension("img"));break;case 2:accepted=manager.insert(file);break;case 3:accepted=manager.saveAs(file.withFileExtension("img"));break;case 4:accepted=manager.exportFiles(file);break;case 5:accepted=manager.putFile(file);break;}
        safe->loadError=accepted?juce::String{}:"Floppy command could not be queued";safe->userChangePending=accepted;
    });
}
void D20Editor::updateRomLocations(const d20::SessionState& state, bool force) {
    if (force || cachedFirmware != state.firmwareFolder) {
        cachedFirmware = state.firmwareFolder;
        firmwareFolder = cachedFirmware.empty() ? juce::File{} : juce::File(juce::String::fromUTF8(cachedFirmware.c_str()));
    }
    if (force || cachedPresets != state.presetFolder) {
        cachedPresets = state.presetFolder;
        presetFolder = cachedPresets.empty() ? juce::File{} : juce::File(juce::String::fromUTF8(cachedPresets.c_str()));
    }
}

void D20Editor::updateMediaLabel(const std::optional<d20::FloppyState>& media) {
    juce::String mediaText = "No Floppy Inserted";
    if (media) {
        if (media->link && media->link->physicalDrive >= 0) {
            mediaText = "Floppy Inserted : drive:" + juce::String(media->link->physicalDrive)
                + " via " + juce::String::fromUTF8(media->link->physicalCaptureName.c_str());
        } else {
            const auto filename = juce::File(juce::String::fromUTF8(media->path.c_str())).getFileName();
            mediaText = "Floppy Inserted : " + (filename.isEmpty() ? juce::String("Project snapshot") : filename);
        }
    }
    floppyStatus.setText(mediaText, juce::dontSendNotification);
}

void D20Editor::updateFloppyControls(const FloppyManager::View& floppy, const std::optional<d20::FloppyState>& media) {
    const bool idle = !floppy.busy && !current.machine.floppyBusy && !current.physicalFloppyWrite;
    const FloppyControls next{floppy.physicalDrive, {idle, floppy.busy, floppy.ready,
        floppy.recoveryPending, floppy.recoveryFolderAvailable, current.loaded && !current.busy,
        media.has_value(), media && !media->path.empty(), media && media->writeProtected,
        media && media->externalLinked}};
    if (lastControls && lastControls->drive == next.drive && lastControls->flags == next.flags
        && floppyDrive.getSelectedId() == next.drive + 2) return;
    lastControls = next;
    const bool virtualDrive = floppy.physicalDrive < 0;
    const bool mounted = media.has_value() && idle && virtualDrive;
    createFloppy.setEnabled(idle && virtualDrive);
    insertFloppy.setEnabled(current.loaded && !current.busy && idle && virtualDrive);
    ejectFloppy.setEnabled(mounted);
    refreshFloppy.setEnabled(mounted && floppy.ready && !media->path.empty());
    saveFloppy.setEnabled(mounted || (idle && floppy.recoveryPending));
    saveFloppy.setButtonText(floppy.recoveryPending ? "Save Recovery Image..." : "Save Floppy As...");
    floppyDrive.setSelectedId(floppy.physicalDrive + 2, juce::dontSendNotification);
    floppyDrive.setEnabled(idle && current.loaded && !current.busy);
    floppyDrive.setItemEnabled(2, floppy.ready);
    floppyDrive.setItemEnabled(3, floppy.ready);
    getFloppyFiles.setEnabled(mounted && floppy.ready);
    putFloppyFile.setEnabled(mounted && floppy.ready && !media->writeProtected);
    showFloppyFiles.setEnabled(mounted && floppy.ready && media->externalLinked && !media->path.empty());
    locateFlux.setEnabled(!floppy.busy);
    openRecovery.setEnabled(floppy.recoveryFolderAvailable);
}

void D20Editor::timerCallback() {
    // Hidden editors still deliver pending project-change notifications.
    if (!isShowing() && (previouslyShown || !isVisible()) && !userChangePending && !pickerActive) {
        if (getTimerInterval() != 250) startTimer(250);
        return;
    }
    refreshEditor();
}

void D20Editor::refreshEditor() {
    const bool showing = isShowing();
    previouslyShown |= showing;
    const int interval = showing ? 1000 / 15 : 250;
    if (getTimerInterval() != interval) startTimer(interval);
    current = d20Processor.session.view();
    const auto floppy=d20Processor.floppies->view();const auto savedState=d20Processor.session.savedState();const auto& media=savedState->floppy;
    if(toolsDialog->isVisible()) {
        toolsDialog->setSystemTempo(current.loaded?current.machine.tempoBpm:0);
        toolsDialog->update(d20Processor.tools->view(),current.loaded&&!current.busy,
                            media.has_value()&&floppy.physicalDrive<0&&floppy.ready&&!floppy.busy&&!current.machine.floppyBusy);
    }
    if (!romSelectionDirty && !current.busy) updateRomLocations(*savedState);
    if (lastMediaState.lock() != savedState) {
        updateMediaLabel(savedState->floppy);
        lastMediaState = savedState;
    }
    if (current.completed != observedCompletion && !current.busy) {
        observedCompletion = current.completed;
        if (!romSelectionDirty || current.romLoadError.empty()) {
            if (!current.romLoading) romSelectionDirty = false;
            updateRomLocations(*savedState, true);
        }
        if (userChangePending) {
            d20Processor.updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
            userChangePending = false;
        }
    }
    panel.setIncomingNotes(d20Processor.consumeIncomingNotes());
    panel.update(current.machine, current.loaded && !current.busy && current.machine.fault.empty(), current.masterVolume,floppy.floppyActive,floppy.activitySerial);
    status.setText(panelStatus(current, loadError), juce::dontSendNotification);
    status.setTooltip(status.getText());
    updateFloppyControls(floppy, media);
    if (!settings->isVisible() || settings->selectedPage()!=0) defaultsVisible=false;
    if(!settings->isVisible())return;
    switch (settings->selectedPage()) {
        case 0: refreshConfig(floppy); break;
        case 1: refreshSysex(); break;
        default: refreshFloppyPage(floppy); break;
    }
}

void D20Editor::paint(juce::Graphics& g) {
    g.fillAll(juce::Colour(0xff11171c));
    g.addTransform(juce::AffineTransform::scale(float(d20Processor.editorZoom)/100.0f));
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff252c32),0,0,juce::Colour(0xff11171c),0,78,false));g.fillRect(0,0,1280,78);
    g.setColour(juce::Colour(0xff657078).withAlpha(0.35f));g.drawHorizontalLine(78,0,1280);
    g.setColour(juce::Colours::whitesmoke);g.setFont(22.0f);g.drawText("D-20 Emulator",20,10,700,30,juce::Justification::centredLeft);
    g.setColour(juce::Colours::lightgrey);g.setFont(12.0f);g.drawText(FrontPanel::holdHint()+" Use native Save for songs and patterns.",20,(d20Processor.showKeyboard||settings->isVisible()||toolsDialog->isVisible())?562:422,1120,20,juce::Justification::centredLeft);
}
void D20Editor::resized() {
    configMenu.setBounds(715,12,125,30);sysexMenu.setBounds(850,12,125,30);floppyMenu.setBounds(985,12,125,30);toolsMenu.setBounds(1120,12,140,30);
    floppyStatus.setBounds(20,46,1240,25);panel.setBounds(10,80,1260,d20Processor.showKeyboard?420:280);status.setBounds(20,panel.getBottom()+10,1240,42);
    // Scale child components rather than the AudioProcessorEditor itself: its
    // transform is owned by the host's independent DPI/content-scale support.
    const auto scale=juce::AffineTransform::scale(float(d20Processor.editorZoom)/100.0f);
    for(int i=0;i<getNumChildComponents();++i)getChildComponent(i)->setTransform(scale);
    const int logicalHeight=(d20Processor.showKeyboard||settings->isVisible()||toolsDialog->isVisible())?590:450;
    versionLabel.setBounds(1160,logicalHeight-28,100,20);
    settings->setBounds(0,0,1280,logicalHeight);
    toolsDialog->setBounds(0,0,1280,logicalHeight);
    // Two equal columns with a 16px gutter; separate view controls from power.
    sectionLabels[0].setBounds(0,0,692,20);
    firmware.setBounds(0,26,338,32);presets.setBounds(354,26,338,32);configPaths.setBounds(0,66,692,32);
    sectionLabels[1].setBounds(0,106,692,20);
    showKeyboard.setBounds(0,132,338,32);zoomLabel.setBounds(354,132,70,32);zoom.setBounds(424,132,268,32);
    sectionLabels[2].setBounds(0,172,692,20);
    boot.setBounds(0,198,161,32);warm.setBounds(177,198,161,32);cancelRom.setBounds(354,198,161,32);copyDiagnostics.setBounds(531,198,161,32);
    diagnostics.setBounds(0,238,692,30);
    discardRecovery.setBounds(452,276,240,32);
    extraBlock.setBounds(0,276,448,32);
    sectionLabels[3].setBounds(0,0,692,20);sysexIn.setBounds(0,26,692,34);sysexOut.setBounds(0,70,692,34);safeSysexPacing.setBounds(0,110,692,30);sysexHelp.setBounds(0,144,692,34);
    sectionLabels[4].setBounds(0,180,692,20);importSysex.setBounds(0,208,180,32);exportSysex.setBounds(192,208,180,32);clearCapture.setBounds(384,208,180,32);resetSysexInput.setBounds(576,208,116,32);captureStatus.setBounds(0,248,692,30);sysexInputStatus.setBounds(0,284,692,34);
    sectionLabels[5].setBounds(0,0,300,20);
    floppyDrive.setBounds(354,0,338,32);
    floppyDetails.setBounds(0,36,692,30);
    createFloppy.setBounds(0,70,210,32);insertFloppy.setBounds(222,70,210,32);ejectFloppy.setBounds(444,70,210,32);
    saveFloppy.setBounds(0,108,210,32);openRecovery.setBounds(222,108,210,32);
    sectionLabels[7].setBounds(0,148,692,20);
    locateFlux.setBounds(0,172,338,32);fluxStatus.setBounds(354,172,338,38);
    sectionLabels[6].setBounds(0,214,692,20);
    refreshFloppy.setBounds(0,238,161,32);getFloppyFiles.setBounds(177,238,161,32);
    putFloppyFile.setBounds(354,238,161,32);showFloppyFiles.setBounds(531,238,161,32);
    floppyHelp.setBounds(0,276,692,38);
}
void D20Editor::showTools(unsigned operation){if(pickerActive)return;panel.releaseHeldButtons();settings->close();toolsDialog->show(operation);updateEditorSize();}
void D20Editor::toolsFile(unsigned operation){
    const auto options=toolsDialog->options();const auto d110Options=toolsDialog->d110Options();
    const bool batch=operation==2&&d20::tools::midiBatch(options);
    const auto title=batch?"Choose rhythm MIDI export destination folder":operation==0?"Open D-20 native file":operation==2?"Export D-20 MIDI":operation==3?"Select owned factory tone ROM":"Choose D-110 export destination folder";
    const auto filter=operation==0?"*.111;*.222;*.333;*.444;*.syx;*.mid;*.midi":operation==2?"*.mid":operation==3?"*.bin;*.BIN":"*";
    if(!beginPicker(title,juce::File::getSpecialLocation(juce::File::userHomeDirectory),filter,false))return;
    const int flags=(operation==4||batch)?(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectDirectories):(operation==2?juce::FileBrowserComponent::saveMode:juce::FileBrowserComponent::openMode)|juce::FileBrowserComponent::canSelectFiles;
    launchPicker(flags,[this,operation,options,d110Options,batch](const juce::File& file){
        if(operation==0)d20Processor.tools->load(file);
        else if(operation==2)d20Processor.tools->exportMidi(batch?file:file.withFileExtension("mid"),options,toolsFactory);
        else if(operation==4)d20Processor.tools->exportD110(file,d110Options);
        else{toolsFactory=file;toolsDialog->factoryLabel.setText(file.getFileName()+" (validated during export)",juce::dontSendNotification);}
    });
}

void D20Editor::bindDefaults() {
    const auto place=[this](juce::Component& control,const char* id,int x,int y,int w,int h) {
        settings->page(0).addAndMakeVisible(control);
        control.setComponentID(id);
        control.setBounds(x,y,w,h);
    };
    place(defaultHeading,"default.heading",718,0,334,20);
    defaultHeading.setText("Startup default",juce::dontSendNotification);
    defaultHeading.setColour(juce::Label::textColourId,juce::Colour(0xff9ccfc2));
    place(startupMode,"default.mode",718,26,334,30);
    place(defaultSummary,"default.summary",718,64,334,43);
    defaultSummary.setFont(juce::FontOptions(14.0f));
    defaultSummary.setColour(juce::Label::textColourId,juce::Colours::lightgrey);
    place(saveDefault,"default.save",718,124,334,32);
    place(restoreDefault,"default.restore",718,166,185,32);
    place(clearDefault,"default.clear",911,166,141,32);
    startupMode.addItem("Initialised Memory (AcouPiano1)",1);
    startupMode.addItem("User Default State",2);
    startupMode.setTooltip("Shared by new AU and VST3 instances and standalone startup. DAW project recall takes priority.");
    saveDefault.setTooltip("Save sound memory and volume for this firmware and enable the default. Floppy images are excluded.");
    restoreDefault.setTooltip("Load the saved default into this instance, even when automatic loading is off.");
    clearDefault.setTooltip("Delete the shared default for this firmware. Existing instances keep their sounds.");
    using Action=d20::startup::Action;
    startupMode.onChange=[this]{defaultAction(startupMode.getSelectedId()==2 ? Action::enable : Action::disable);};
    saveDefault.onClick=[this]{defaultAction(Action::save);};
    restoreDefault.onClick=[this]{defaultAction(Action::restore);};
    clearDefault.onClick=[this]{defaultAction(Action::clear);};
    if (d20Processor.wrapperType==juce::AudioProcessor::wrapperType_Standalone) {
        place(standaloneMode,"default.standalone",718,238,334,30);
        standaloneMode.addItem("On launch: Resume previous session",1);
        standaloneMode.addItem("On launch: Use startup default",2);
        standaloneMode.setTooltip("Choose how standalone starts. You can still load saved states manually.");
        standaloneMode.onChange=[this]{
            if (!d20::startup::setResumeOnLaunch(standaloneMode.getSelectedId()==1)) {
                refreshDefaults();
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                    "Startup default","Could not save the launch preference.","OK",settings.get());
            }
        };
    }
}

void D20Editor::refreshDefaults() {
    defaultsVisible=true;
    d20::SessionState sound;
    defaultState=d20::startup::read(d20::startup::path(),sound);
    startupMode.setSelectedId(defaultState.enabled?2:1,juce::dontSendNotification);
    if (standaloneMode.getParentComponent())
        standaloneMode.setSelectedId(d20::startup::resumeOnLaunch()?1:2,juce::dontSendNotification);
    juce::String text="Firmware 1.12 / 1.11   |   ";
    if (defaultState.valid) text+="Saved "+juce::Time(defaultState.savedAt).formatted("%d %b %Y %H:%M");
    else text+=defaultState.exists?"Invalid user default":"No user default saved";
    defaultSummary.setText(text+"\nShared by AU, VST3 and standalone.",juce::dontSendNotification);
}

std::function<void(int)> D20Editor::defaultResponse(d20::startup::Action action,bool confirmed) {
    juce::Component::SafePointer<D20Editor> safe(this);
    return [safe,action,confirmed](int result) {
        if (!safe) return;
        safe->confirming=false;
        juce::String error;
        if (result) error=safe->d20Processor.changeDefault(action,confirmed);
        safe->refreshDefaults();
        safe->refreshEditor();
        if (error.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                "Startup default",error,"OK",safe->settings.get());
    };
}

void D20Editor::defaultAction(d20::startup::Action action) {
    using Action=d20::startup::Action;
    const auto question=d20::startup::confirmation(action,defaultState.exists);
    const auto apply=defaultResponse(action,question.isNotEmpty());
    if (question.isEmpty()) return apply(1);
    confirming=true;
    refreshEditor();
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon,"Startup default",question,
        action==Action::clear?"Delete":"Replace","Cancel",settings.get(),juce::ModalCallbackFunction::create(apply));
}
