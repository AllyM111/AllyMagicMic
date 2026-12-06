
; Ally Magic Mic - Windows 10/11 x64
; Offline Piper/Sherpa-ONNX speech engine + eSpeak NG.
; Packaged directly from ThirdParty to avoid duplicate staging copies.

#ifndef AppVersion
  #define AppVersion "0.2.0"
#endif

#ifndef StageDir
  #error StageDir must point to the staged release files.
#endif

#ifndef OutputDir
  #define OutputDir "."
#endif

#define AppName "Ally Magic Mic"
#define AppExe "Ally Magic Mic.exe"
#define Publisher "AllyCyberDev"

[Setup]
; Keep this GUID unchanged for future upgrades.
AppId={{CCCB7789-A45E-4C32-B515-8A759A8E228F}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#Publisher}

DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes

OutputDir={#OutputDir}
OutputBaseFilename=AllyMagicMic-{#AppVersion}-Setup

ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0

Compression=lzma2
SolidCompression=yes
WizardStyle=modern

UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\{#AppExe}

LicenseFile={#StageDir}\EULA.txt
InfoBeforeFile={#StageDir}\THIRD-PARTY-NOTICES.txt

PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog

CloseApplications=yes
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Shortcuts:"; Flags: unchecked

[Files]
; Main application.
Source: "{#StageDir}\{#AppExe}"; DestDir: "{app}"; Flags: ignoreversion

; Piper / Sherpa-ONNX runtime, DLLs, voice models and tokens.
; Source path is relative to Installer\AllyMagicMic.iss.
Source: "..\ThirdParty\piper\*"; DestDir: "{app}\piper"; Flags: ignoreversion recursesubdirs createallsubdirs

; eSpeak NG fallback engine and phonemization data.
Source: "..\ThirdParty\espeak-ng\*"; DestDir: "{app}\espeak-ng"; Flags: ignoreversion recursesubdirs createallsubdirs

; Optional LAME MP3 encoder.
Source: "{#StageDir}\lame\*"; DestDir: "{app}\lame"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist

; Third-party notices.
Source: "{#StageDir}\THIRD-PARTY-NOTICES.txt"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExe}"; Description: "Start {#AppName}"; Flags: nowait postinstall skipifsilent

[Code]
; Preserve user data unless the user explicitly chooses to remove it.
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  DataDir: String;
  Answer: Integer;
begin
  if CurUninstallStep = usPostUninstall then
  begin
    DataDir := ExpandConstant('{userappdata}\AllyCyberDev\AllyMagicMic');

    if DirExists(DataDir) and not UninstallSilent then
    begin
      Answer := MsgBox(
        'Also delete the settings, voice library and project list in' +
        #13#10 + DataDir +
        ' ?' + #13#10#13#10 +
        'Your recordings and project folders in Documents are NOT deleted either way.',
        mbConfirmation,
        MB_YESNO or MB_DEFBUTTON2
      );

      if Answer = IDYES then
        DelTree(DataDir, True, True, True);
    end;
  end;
end;
