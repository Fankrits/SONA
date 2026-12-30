; Per-user installer for SONA, needing no administrator rights.
; package.ps1 passes AppVersion and StageDir, the directory of files to install.

[Setup]
AppId={{5BAA6902-200C-458E-A56D-D4D85A5AF57F}
AppName=SONA
AppVersion={#AppVersion}
AppPublisher=SONA
VersionInfoVersion={#AppVersion}
PrivilegesRequired=lowest
DefaultDirName={autopf}\SONA
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
SetupIconFile=..\..\app\res\sona.ico
UninstallDisplayIcon={app}\SONA.exe
OutputBaseFilename=sona-{#AppVersion}-windows-x64-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{autoprograms}\SONA"; Filename: "{app}\SONA.exe"

[Run]
Filename: "{app}\SONA.exe"; Description: "{cm:LaunchProgram,SONA}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{sys}\taskkill.exe"; Parameters: "/f /im SONA.exe"; Flags: runhidden; RunOnceId: "StopSona"
