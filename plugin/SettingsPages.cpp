#include "PluginEditor.h"
#include "D20Revision.h"

// Allowlist only fixed labels and counters. Paths, LCD text and backend errors
// may contain private project, device or user information.
juce::String D20Editor::diagnosticReport() const {
    const auto v=d20Processor.session.view();
    const auto disk=d20Processor.floppies->view();
    const auto& input=v.sysexInput;
    const auto file=d20Processor.tools->sysexFileView();
    static const juce::String host=juce::PluginHostType().getHostDescription();
    juce::String report;
    report << "D-20 Emulator " << JucePlugin_VersionString << " | Git " << D20_REVISION
           << "\n" << juce::SystemStats::getOperatingSystemName()
#if JUCE_ARM
           << " ARM"
#else
           << " x86"
#endif
           << int(sizeof(void*)*8)
           << " | " << host << " | " << juce::AudioProcessor::getWrapperTypeDescription(d20Processor.wrapperType)
           << "\nFirmware A/B 1.12, C 1.11: "
           << (v.romLoading ? "loading" : !v.loaded ? "unavailable - select both ROM folders in Config"
               : !v.machine.fault.empty() ? "fault - restart in Config" : "loaded")
           << " | BOSS reverb: " << (v.reverbReady ? "available" : "unavailable")
           << "\n" << audioDiagnostics(v)
           << "\nAudio errors: " << int(!v.lastAudioError.empty()) << " | MIDI output errors: " << juce::String(v.midiOutputErrors)
           << " | Wire rejects: " << juce::String(v.droppedMidi)
           << "\nSysEx input: " << (d20Processor.sysexInputId.isEmpty() ? "no direct port" : "direct selected")
           << " | safe pacing=" << int(input.safePacing) << " received=" << juce::String(input.received)
           << " UART=" << juce::String(input.sent) << " rejected=" << juce::String(input.rejected)
           << " queued=" << juce::String(input.queuedFrames) << " files=" << juce::String(v.queuedSysexFiles)
           << " partial=" << juce::String(input.partialBytes) << " in flight=" << int(input.inFlight)
           << " bytes=" << juce::String(input.queuedBytes) << " peak=" << juce::String(input.highWaterBytes)
           << " checksum=" << juce::String(input.checksumErrors) << " framing=" << juce::String(input.framingErrors)
           << " overflow=" << juce::String(input.overflowErrors) << " receiver=" << juce::String(input.firmwareErrors)
           << "\nFile imports accepted=" << juce::String(file.acceptedCount)
           << " reading=" << int(file.busy) << " | Direct output interrupted=" << int(v.directInterrupted)
           << "\nSysEx output: " << (d20Processor.sysexOutputId.isEmpty() ? "no direct port" : "direct selected")
           << " | captured bytes=" << juce::String(v.capturedSysexBytes) << " incomplete=" << int(v.captureIncomplete)
           << "\nFloppy: " << (disk.physicalDrive>=0 ? "physical" : "virtual")
           << (v.machine.floppyPresent ? " inserted" : " empty")
           << (disk.ready ? " | FluxEngine ready" : " | FluxEngine unavailable")
           << (disk.recoveryPending ? " - save recovery image" : !v.floppyError.empty() ? " - check drive or reinsert image" : "")
           << "\nSession: " << (d20Processor.unresolvedState() ? "unresolved - relink ROMs or reopen in original version" : "resolved");
    if (input.stopped || v.directInterrupted || v.captureIncomplete)
        report << "\nTransfer interrupted - stop sender, reset affected input or capture and repeat the full transfer.";
    return report;
}

void D20Editor::refreshConfig(const FloppyManager::View& floppy) {
    const bool pending=d20Processor.stabilityActive()!=d20Processor.stabilityRequested();
    extraBlock.setButtonText(pending ? "Extra stability buffer (+1 block) — restart audio to apply"
                                     : "Extra stability buffer (+1 block)");
    if (!defaultsVisible) refreshDefaults();
    const bool available=!confirming && !current.busy && !pickerActive;
    const bool protectedState=d20Processor.unresolvedState()!=0;
    discardRecovery.setVisible(protectedState && !current.busy);
    discardRecovery.setEnabled(available);
    const bool ready=available && !protectedState && current.loaded && d20Processor.defaultReady(current)
                     && !floppy.busy && !current.machine.floppyBusy && !current.physicalFloppyWrite;
    startupMode.setEnabled(available && defaultState.valid);
    saveDefault.setEnabled(ready);
    restoreDefault.setEnabled(ready && defaultState.valid);
    clearDefault.setEnabled(available && defaultState.exists);
    standaloneMode.setEnabled(available);
    for (auto* button : {&boot, &warm}) button->setEnabled(current.loaded && !current.busy);
    firmware.setEnabled(!current.busy&&!anyPickerActive.load()); presets.setEnabled(!current.busy&&!anyPickerActive.load());
    cancelRom.setEnabled(current.romLoading);
    configPaths.setText(juce::String(current.romLoading ? "Loading ROMs… " : "")+"Firmware ROM folder: "+firmwareFolder.getFullPathName()+"\nPresets/Reverb ROM folder: "+presetFolder.getFullPathName(),juce::dontSendNotification);
    configPaths.setTooltip(configPaths.getText());
    diagnostics.setText(juce::String("Build ")+JucePlugin_VersionString+" "+D20_REVISION+"   MIDI: "+juce::String(current.machine.midiRxReads)+"   Lost blocks: "+juce::String(current.droppedBlocks)+"   Underrun frames: "+juce::String(current.underrunFrames)+"\nRejected MIDI: "+juce::String(d20Processor.rejectedMidiCount())+"   Wire rejects: "+juce::String(current.droppedMidi)+"   MIDI output errors: "+juce::String(current.midiOutputErrors),juce::dontSendNotification);
    diagnostics.setTooltip(diagnostics.getText()+"\n"+audioDiagnostics(current));
    if (protectedState && !current.busy)
        settings->setMessage(status.getText()+" | Restore unresolved. Relink ROMs or open the original version.");
    else if (current.restoringState || current.romLoading)
        settings->setMessage(status.getText() + " Cancel stops waiting for ROM files.");
    else
        settings->setMessage(current.romDefaultsMessage.empty() || !current.romLoadError.empty()
            ? status.getText() : juce::String(current.romDefaultsMessage));
}

void D20Editor::refreshSysex() {
    const auto sysexFile = d20Processor.tools->sysexFileView();
    importSysex.setEnabled(current.loaded&&!current.busy&&!sysexFile.busy);clearCapture.setEnabled(current.loaded);exportSysex.setEnabled(current.capturedSysexBytes>0);
    const auto remaining = d20::maxSysexFileBytes - current.capturedSysexBytes;
    captureStatus.setText(current.captureIncomplete
        ? juce::String("Capture incomplete — buffer limit reached. Clear and resend.")
        : "Captured: " + juce::String(current.capturedSysexBytes) + " bytes    Free: "
            + juce::String(remaining) + " bytes    Queued imports: " + juce::String(current.queuedSysexFiles),
        juce::dontSendNotification);
    captureStatus.setTooltip(captureStatus.getText());
    const auto& incoming=current.sysexInput;
    sysexInputStatus.setText(juce::String(incoming.stopped?"INPUT STOPPED | ":incoming.inFlight?"Receiving | ":"Input | ")+"Queued: "+juce::String(incoming.queuedFrames)+" / "+juce::String(incoming.queuedBytes)+" bytes (~"+juce::String(incoming.queuedMilliseconds)+" ms) | UART packets: "+juce::String(incoming.sent)+" | Rejected: "+juce::String(incoming.rejected),juce::dontSendNotification);
    sysexInputStatus.setTooltip((incoming.stopped?juce::String(incoming.error):"UART delivery does not confirm firmware acceptance.")+"\nPartial frame: "+juce::String(incoming.partialBytes)+" bytes. Queue peak: "+juce::String(incoming.highWaterBytes)+" bytes.\nChecksum errors: "+juce::String(incoming.checksumErrors)+" | Framing errors: "+juce::String(incoming.framingErrors)+" | Queue overflows: "+juce::String(incoming.overflowErrors)+" | Receiver errors: "+juce::String(incoming.firmwareErrors)+"\nLast Roland header (hex): device="+juce::String::toHexString(int(incoming.lastDevice))+" model="+juce::String::toHexString(int(incoming.lastModel))+" command="+juce::String::toHexString(int(incoming.lastCommand))+" (80 = unavailable). Match device ID to the D-20 MIDI Exclu Unit# setting.");
    resetSysexInput.setEnabled(sysexFile.busy||incoming.stopped||incoming.queuedFrames||incoming.partialBytes||incoming.inFlight);
    settings->setMessage(current.directInterrupted ? "Output stopped. Select None and reselect the output port, then resend the complete dump." : loadError.isNotEmpty()?loadError:incoming.stopped?juce::String(incoming.error):sysexFile.status.isNotEmpty()?sysexFile.status:"For bulk receive, select the matching original DATA TRANSFER Load mode and confirm memory protection before sending.");
}

void D20Editor::refreshFloppyPage(const FloppyManager::View& floppy) {
    fluxStatus.setText(floppy.ready ? floppy.executable : "Native File Operations Disabled",
        juce::dontSendNotification);
    fluxStatus.setTooltip(floppy.ready ? fluxStatus.getText()
        : "Select a compatible FluxEngine CLI to enable native file operations. " + floppy.status);
    floppyDetails.setText(floppyStatus.getText(), juce::dontSendNotification);
    floppyDetails.setTooltip(floppyDetails.getText());
    juce::String message;
    if (!current.floppyError.empty()) message = juce::String(current.floppyError);
    else if (floppy.saveError.isNotEmpty()) message = floppy.saveError;
    else if (current.machine.floppyBusy) message = "Floppy active";
    else if (floppy.completed || floppy.floppyActive || floppy.recoveryPending) message = floppy.status;
    if (floppy.recoveryPending && floppy.recoveryFilename.isNotEmpty()
        && !message.contains(floppy.recoveryFilename))
        message += (message.isEmpty() ? juce::String{} : juce::String("\n"))
            + "Recovery image saved: " + floppy.recoveryFilename;
    else if (floppy.recoveryPending && message.isEmpty())
        message = "Save the recovery image before retrying.";
    settings->setMessage(message);
}
