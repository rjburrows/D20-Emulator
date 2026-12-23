#pragma once
#include "PluginProcessor.h"
#include "FrontPanel.h"
#include "SettingsOverlay.h"
#include "ToolsOverlay.h"
class D20Editor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit D20Editor(D20Processor&);
    ~D20Editor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override;
    void refreshEditor();
    bool previouslyShown = false;
    void visibilityChanged() override {
        if (!isShowing()) panel.releaseHeldButtons();
        else if (settings && toolsDialog) refreshEditor();
    }
    void showSettings(unsigned);
    void closeSettings();
    void updateEditorSize();
    bool beginPicker(const juce::String&,const juce::File&,const juce::String&,bool native=true);
    void launchPicker(int,std::function<void(const juce::File&)>);
    void finishPicker();
    void choose(bool preset);
    void load();
    void sysexFile(bool save);
    void saveCapture(const juce::File&);
    void refreshConfig(const FloppyManager::View&);
    void refreshSysex();
    void refreshFloppyPage(const FloppyManager::View&);
    enum class DriveAction { none, insert, eject };
    DriveAction driveAction() const;
    void clickDriveButton();
    std::function<void(int)> ejectResponse(const d20::FloppyState&);
    void floppyFile(unsigned operation, bool emptyOnly=false);
    std::array<juce::TextButton*,10> floppyControls();
    void showFloppyContextMenu(juce::Point<int> screenPosition);
    void showTools(unsigned operation);
    void toolsFile(unsigned operation);
    D20Processor& d20Processor;
    void bindDefaults();
    void refreshDefaults();
    friend struct D20DialogTest;
    std::function<void(int)> defaultResponse(d20::startup::Action, bool confirmed);
    void defaultAction(d20::startup::Action);
    juce::ComboBox startupMode, standaloneMode;
    juce::Label defaultHeading, defaultSummary;
    juce::TextButton saveDefault{"Save Current State as Default"};
    juce::TextButton restoreDefault{"Restore User Default"}, clearDefault{"Clear Default"};
    d20::startup::DefaultInfo defaultState;
    bool defaultsVisible=false, confirming=false;
    juce::ComboBox zoom, floppyDrive;
    juce::Label zoomLabel;
    juce::ToggleButton showKeyboard{"Show keyboard and bender"};
    juce::TextButton firmware{"Firmware ROM folder"}, presets{"Presets/Reverb ROM folder"}, boot{"Cold boot"}, warm{"Warm boot"};
    juce::TextButton importSysex{"Load SysEx file"},clearCapture{"Clear capture"},exportSysex{"Save .syx"};
    juce::TextButton resetSysexInput{"Reset input"};
    juce::TextButton discardRecovery{"Discard Unresolved State"};
    juce::ToggleButton extraBlock{"Extra stability buffer (+1 block)"};
    juce::ToggleButton safeSysexPacing{"Safe incoming SysEx pacing (120 ms)"};
    juce::Label sysexInputStatus;
    juce::ComboBox sysexIn,sysexOut;
    juce::Array<juce::MidiDeviceInfo> midiInputs,midiOutputs;
    juce::TextButton locateFlux{"Specify FluxEngine Location..."},createFloppy{"Create Floppy..."},insertFloppy{"Insert Floppy..."},ejectFloppy{"Eject Floppy"},refreshFloppy{"Refresh Floppy"},saveFloppy{"Save Floppy As..."};
    juce::TextButton configMenu{"Config"},sysexMenu{"SysEx"},floppyMenu{"Floppy"},toolsMenu{"Tools"};
    juce::TextButton getFloppyFiles{"Export native files..."},putFloppyFile{"Import native file..."},showFloppyFiles{"Show native-file folder"};
    juce::TextButton openRecovery{"Open Recovery Folder"};
    std::array<juce::Label,8> sectionLabels;
    juce::Label configPaths,fluxStatus,diagnostics,sysexHelp,captureStatus,floppyDetails,floppyHelp;
    std::unique_ptr<SettingsOverlay> settings;
    std::unique_ptr<ToolsOverlay> toolsDialog;
    juce::File toolsFactory;
    juce::Label floppyStatus;
    FrontPanel panel;
    juce::Label status, versionLabel;
    juce::TextButton cancelRom{"Cancel ROM load"},copyDiagnostics{"Copy diagnostics"};
    juce::File firmwareFolder, presetFolder;
    juce::String loadError;
    std::unique_ptr<juce::FileChooser> chooser;
    d20::HostSession::View current;
    std::uint64_t observedCompletion = 0,pickerSerial=0;
    juce::String diagnosticReport() const;
    juce::String audioDiagnostics(const d20::HostSession::View&) const;
    struct FloppyControls {
        int drive;
        std::array<bool, 10> flags;
    };
    std::optional<FloppyControls> lastControls;
    std::string cachedFirmware, cachedPresets;
    std::weak_ptr<const d20::SessionState> lastMediaState;
    void updateRomLocations(const d20::SessionState&, bool force = false);
    void updateMediaLabel(const std::optional<d20::FloppyState>&);
    void updateFloppyControls(const FloppyManager::View&, const std::optional<d20::FloppyState>&);
    bool userChangePending = false,pickerActive=false,romSelectionDirty=false;
    inline static std::atomic<bool> anyPickerActive{false};
};
