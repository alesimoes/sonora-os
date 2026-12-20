; Sonora Setup for Windows (Inno Setup 6.3 or newer; ADR-0342).
; Built by tools/package-windows-setup.ps1, which passes every /D value:
;   AppVersion   the version text (git tag vX.Y.Z, else 0.0.0-N-gSHA, as package.sh)
;   VersionNum   four numeric fields for the file version (X.Y.Z.0)
;   StageDir     folder with vst3\*.vst3 (from package-plugins.ps1 -StageDir)
;   RepoDir      the source checkout (for tools\ and LICENSE)
;   OutDir       where the .exe goes
;   SignToolCmd  optional, only when the CI secret exists; never in the repo
#ifndef AppVersion
  #error AppVersion is not defined; run tools\package-windows-setup.ps1
#endif

[Setup]
; Fixed identity: never change it, an upgrade finds the old install by it.
AppId={{4C614FFE-B1EC-47A2-A4DD-01861C12E2AC}
AppName=Sonora
AppVersion={#AppVersion}
AppPublisher=Sonora
VersionInfoVersion={#VersionNum}
DefaultDirName={autopf}\Sonora
DefaultGroupName=Sonora
UninstallDisplayName=Sonora
UninstallDisplayIcon={app}\sonora.ico
SetupIconFile=sonora.ico
LicenseFile={#RepoDir}\LICENSE
InfoBeforeFile=THIRD-PARTY-NOTICES.txt
WizardImageFile=wizard-large.bmp
WizardSmallImageFile=wizard-small.bmp
OutputDir={#OutDir}
OutputBaseFilename=sonora-setup-{#AppVersion}-windows-x64
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Per machine by default (VST3's standard path is under Program Files); the
; dialog offers a per-user install.
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
Compression=lzma2
SolidCompression=yes
DisableProgramGroupPage=yes
; Registers the .sonora file type (see [Registry]); Explorer is told on exit.
ChangesAssociations=yes
; Upgrade in place: same AppId, same folder, no prompt to close anything.
UsePreviousAppDir=yes
CloseApplications=no
RestartApplications=no
#ifdef SignToolCmd
SignTool=sonorasign
SignedUninstaller=yes
#endif

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "associate"; Description: "Open .sonora session files with Sonora"; GroupDescription: "File type:"

[Types]
Name: "full"; Description: "Plugins and Stick Writer"
Name: "compact"; Description: "Plugins only"
Name: "custom"; Description: "Custom"; Flags: iscustom

[Components]
Name: "plugins"; Description: "Sonora plugins (VST3)"; Types: full compact custom; Flags: fixed
Name: "stickwriter"; Description: "Sonora Stick Writer (write the Sonora image to a USB stick)"; Types: full custom
Name: "wsl"; Description: "Sonora on WSL (preview: audio interface over USB/IP does not stream yet)"

[Files]
; {commoncf64} is %CommonProgramFiles% per machine and
; %LOCALAPPDATA%\Programs\Common per user, so the VST3 path follows the choice.
Source: "{#StageDir}\vst3\*"; DestDir: "{commoncf64}\VST3\Sonora"; Components: plugins; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#RepoDir}\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "THIRD-PARTY-NOTICES.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "sonora.ico"; DestDir: "{app}"; Flags: ignoreversion
Source: "sonora-open.ps1"; DestDir: "{app}"; Flags: ignoreversion
Source: "stick-writer.ps1"; DestDir: "{app}"; Components: stickwriter; Flags: ignoreversion
Source: "{#RepoDir}\tools\write-usb.ps1"; DestDir: "{app}\tools"; Components: stickwriter; Flags: ignoreversion
Source: "wsl-preview.ps1"; DestDir: "{app}"; Components: wsl; Flags: ignoreversion
Source: "{#RepoDir}\tools\dev-wsl.ps1"; DestDir: "{app}\tools"; Components: wsl; Flags: ignoreversion
Source: "{#RepoDir}\tools\dev-wsl.sh"; DestDir: "{app}\tools"; Components: wsl; Flags: ignoreversion
Source: "{#RepoDir}\tools\umc-wsl.ps1"; DestDir: "{app}\tools"; Components: wsl; Flags: ignoreversion

[Icons]
Name: "{group}\Sonora Stick Writer"; Filename: "{sys}\WindowsPowerShell\v1.0\powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{app}\stick-writer.ps1"""; IconFilename: "{app}\sonora.ico"; Components: stickwriter
Name: "{group}\Sonora on WSL (preview)"; Filename: "{sys}\WindowsPowerShell\v1.0\powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -NoExit -File ""{app}\wsl-preview.ps1"""; IconFilename: "{app}\sonora.ico"; Components: wsl
Name: "{group}\Sonora licences"; Filename: "{app}\THIRD-PARTY-NOTICES.txt"
Name: "{group}\Uninstall Sonora"; Filename: "{uninstallexe}"

; The .sonora file type (system.install.file_association). HKA is HKLM for a
; per-machine install and HKCU for a per-user one. The ProgID Sonora.Session is
; ours; uninsdeletekey removes only our own keys, never a user's own choice
; under Explorer\FileExts. The open command goes through sonora-open.ps1: this
; setup ships no Sonora application yet (ADR-0342), so the script says so
; instead of failing silently, and starts sonora-ui.exe with --open once a
; build beside it exists.
[Registry]
Root: HKA; Subkey: "Software\Classes\.sonora"; ValueType: string; ValueName: ""; ValueData: "Sonora.Session"; Flags: uninsdeletevalue; Tasks: associate
Root: HKA; Subkey: "Software\Classes\.sonora"; ValueType: string; ValueName: "Content Type"; ValueData: "application/x-sonora"; Flags: uninsdeletevalue; Tasks: associate
Root: HKA; Subkey: "Software\Classes\Sonora.Session"; ValueType: string; ValueName: ""; ValueData: "Sonora session"; Flags: uninsdeletekey; Tasks: associate
Root: HKA; Subkey: "Software\Classes\Sonora.Session\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\sonora.ico"; Tasks: associate
Root: HKA; Subkey: "Software\Classes\Sonora.Session\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{sys}\WindowsPowerShell\v1.0\powershell.exe"" -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File ""{app}\sonora-open.ps1"" ""%1"""; Tasks: associate

; Uninstall removes only what is listed under [Files] and [Icons]. There is no
; [UninstallDelete] and nothing touches %APPDATA%\Sonora, user sessions or a WSL
; distro: user data is never ours to delete (ADR-0342).
