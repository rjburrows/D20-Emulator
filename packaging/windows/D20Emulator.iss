; Inno Setup 6.3 or later. Paths/version come from tools/package_release.py.
; Optional /DWindowsMinVersion=... for maintainers testing another baseline.
#ifndef PayloadDir
  #error Run tools/package_release.py instead of compiling this file directly.
#endif
#ifndef WindowsMinVersion
  #define WindowsMinVersion "10.0.14393"
#endif

[Setup]
SetupIconFile={#AppIcon}
UninstallDisplayIcon={uninstallexe}
AppId={{33B4413A-A090-495D-B6F5-D204E6F6CB22}
AppName=D-20 Emulator
AppPublisher=MIDI Vintage
AppVersion={#ReleaseVersion}
DefaultDirName={autopf}\D-20 Emulator
DefaultGroupName=D-20 Emulator
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion={#WindowsMinVersion}
OutputDir={#OutputDir}
OutputBaseFilename={#OutputName}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
LicenseFile={#PayloadDir}\Documentation\Licenses\D20-LICENSE.txt
InfoBeforeFile={#PayloadDir}\README.txt
UninstallDisplayName=D-20 Emulator
CloseApplications=yes
RestartApplications=no
SetupLogging=yes

[Types]
Name: full; Description: Standalone and VST3
Name: custom; Description: Custom installation; Flags: iscustom

[Components]
Name: standalone; Description: Standalone application; Types: full
Name: vst3; Description: VST3 instrument; Types: full
Name: documentation; Description: Instructions, licenses and matching source; Types: full custom; Flags: fixed

[Files]
Source: "{#PayloadDir}\Standalone\D-20 Emulator.exe"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion
; Preserve the VST3 directory structure; never flatten a modern VST3 bundle.
Source: "{#PayloadDir}\VST3\D-20 Emulator.vst3\*"; DestDir: "{code:Vst3Path}\D-20 Emulator.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#PayloadDir}\Documentation\*"; DestDir: "{app}\Documentation"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#PayloadDir}\README.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PayloadDir}\SHA256SUMS.txt"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\D-20 Emulator"; Filename: "{app}\D-20 Emulator.exe"; Components: standalone
Name: "{group}\Installation instructions"; Filename: "{app}\Documentation\Installation.md"
Name: "{group}\Uninstall D-20 Emulator"; Filename: "{uninstallexe}"

[Code]
var
  Vst3Page: TInputDirWizardPage;

procedure InitializeWizard;
begin
  Vst3Page := CreateInputDirPage(wpSelectComponents,
    'VST3 installation folder', 'Choose the folder scanned by your DAW.',
    'The default is the standard shared 64-bit VST3 location. Change it only if your host uses another folder.',
    False, '');
  Vst3Page.Add('VST3 folder:');
  Vst3Page.Values[0] := GetPreviousData('Vst3Path', ExpandConstant('{commoncf64}\VST3'));
end;

function Vst3Path(Param: String): String;
begin
  Result := Vst3Page.Values[0];
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = Vst3Page.ID) and not WizardIsComponentSelected('vst3');
end;

procedure RegisterPreviousData(PreviousDataKey: Integer);
begin
  SetPreviousData(PreviousDataKey, 'Vst3Path', Vst3Page.Values[0]);
end;
