; Per-user installer for Blood Island, needing no administrator rights.
; package.ps1 passes AppVersion and StageDir, the directory of files to install.

[Setup]
AppId={{5BAA6902-200C-458E-A56D-D4D85A5AF57F}
AppName=Blood Island
AppVersion={#AppVersion}
AppPublisher=Blood Island
VersionInfoVersion={#AppVersion}
PrivilegesRequired=lowest
DefaultDirName={autopf}\Blood Island
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
SetupIconFile=..\..\app\res\blood-island.ico
UninstallDisplayIcon={app}\BloodIsland.exe
OutputBaseFilename=blood-island-{#AppVersion}-windows-x64-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{autoprograms}\Blood Island"; Filename: "{app}\BloodIsland.exe"

[Run]
Filename: "{app}\BloodIsland.exe"; Description: "{cm:LaunchProgram,Blood Island}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{sys}\taskkill.exe"; Parameters: "/f /im BloodIsland.exe"; Flags: runhidden; RunOnceId: "StopBloodIsland"
