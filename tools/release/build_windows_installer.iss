; FormantForge Windows x64 installer (Inno Setup 6)
;
; Build the plugin first (from the repository root, on Windows):
;   npm --prefix packages/web-ui run build
;   cmake --preset plugin-windows [-DFORMANT_REQUIRE_LICENSE=ON]
;   cmake --build --preset plugin-windows --parallel
; Then:
;   iscc /DMyAppVersion=2.1.0 tools\release\build_windows_installer.iss
;
; Paths below are relative to this file. The artefact layout is JUCE's:
;   build\plugin-windows\packages\plugin-juce\<target>_artefacts\Release\{VST3,Standalone}\
; Output goes to dist-installer-windows\ (dist-installer\ belongs to the macOS release script).

#ifndef MyAppVersion
  #define MyAppVersion "2.1.0"
#endif

#ifndef BuildDir
  #define BuildDir "..\..\build\plugin-windows"
#endif

#ifndef OutputDirPath
  #define OutputDirPath "..\..\dist-installer-windows"
#endif

#define MyAppName "FormantForge"
#define MyAppPublisher "Altview Audio"
#define MyAppURL "https://formantforge.ormant-orge.workers.dev/"
#define MyAppExeName "FormantForge.exe"
#define ArtefactDir BuildDir + "\packages\plugin-juce"

[Setup]
; Keep this AppId forever: upgrades and the uninstaller find earlier installs by it.
AppId={{8C9E4F71-5A2B-4E1C-9D3A-7F1B2C4E8A90}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
AppUpdatesURL={#MyAppURL}
DefaultDirName={autopf}\{#MyAppPublisher}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
; VST3 plug-ins go to C:\Program Files\Common Files\VST3, which needs admin rights.
PrivilegesRequired=admin
#if VER >= 0x06030000
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
#else
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
#endif
OutputDir={#OutputDirPath}
OutputBaseFilename=FormantForge-{#MyAppVersion}-Windows-x64-Setup
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\{#MyAppExeName}
UninstallDisplayName={#MyAppName} {#MyAppVersion}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Types]
Name: "full"; Description: "Full installation (recommended)"
Name: "custom"; Description: "Custom installation"; Flags: iscustom

[Components]
Name: "vst3"; Description: "FormantForge instrument (VST3, 64-bit)"; Types: full custom
Name: "fx_vst3"; Description: "FormantForge FX effect (VST3, 64-bit)"; Types: full custom
Name: "standalone"; Description: "FormantForge standalone app"; Types: full custom

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Components: standalone; Flags: unchecked

[Files]
; Instrument VST3 bundle -> C:\Program Files\Common Files\VST3\FormantForge.vst3
Source: "{#ArtefactDir}\FormantForgePlugin_artefacts\Release\VST3\FormantForge.vst3\*"; DestDir: "{commoncf64}\VST3\FormantForge.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
; FX VST3 bundle -> C:\Program Files\Common Files\VST3\FormantForge FX.vst3
Source: "{#ArtefactDir}\FormantForgeFX_artefacts\Release\VST3\FormantForge FX.vst3\*"; DestDir: "{commoncf64}\VST3\FormantForge FX.vst3"; Components: fx_vst3; Flags: ignoreversion recursesubdirs createallsubdirs
; Standalone app -> C:\Program Files\Altview Audio\FormantForge\FormantForge.exe
Source: "{#ArtefactDir}\FormantForgePlugin_artefacts\Release\Standalone\{#MyAppExeName}"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Components: standalone
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Components: standalone; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Components: standalone; Flags: nowait postinstall skipifsilent

[Code]
// The UI runs in Microsoft Edge WebView2. Windows 11 and current Windows 10 ship the runtime;
// older systems may not, so say where to get it instead of failing silently at first launch.
function IsWebView2Installed(): Boolean;
var
  pv: String;
begin
  Result :=
    (RegQueryStringValue(HKLM, 'SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}', 'pv', pv) and (pv <> '') and (pv <> '0.0.0.0')) or
    (RegQueryStringValue(HKLM, 'SOFTWARE\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}', 'pv', pv) and (pv <> '') and (pv <> '0.0.0.0')) or
    (RegQueryStringValue(HKCU, 'Software\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}', 'pv', pv) and (pv <> '') and (pv <> '0.0.0.0'));
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if (CurStep = ssPostInstall) and (not IsWebView2Installed()) and (not WizardSilent()) then
    MsgBox('Microsoft Edge WebView2 Runtime was not found on this PC.'#13#10 +
           'FormantForge needs it to show its window.'#13#10 +
           'Install it from https://developer.microsoft.com/microsoft-edge/webview2/',
           mbInformation, MB_OK);
end;
