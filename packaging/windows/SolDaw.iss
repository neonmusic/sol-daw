; L'installer di Sol DAW per Windows (niente firma digitale).
; Per la famiglia lo crea build-windows.bat dopo la compilazione: dentro il programma, l'icona e le voci di Sol Voice.
; Per tutti lo crea GitHub (.github/workflows/windows.yml): solo il programma e l'icona (la cartella payload non c'è).
#define AppName "Sol DAW"
#ifndef AppVersion
  #define AppVersion "0.0.1"
#endif
#define Root "..\.."

[Setup]
AppId={{6F4B2C1E-5A3D-4E8B-9C7F-50D1A2B3C4D5}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=Neon
AppPublisherURL=https://neonmusic.github.io/sol-daw/
DefaultDirName={autopf}\Sol DAW
DefaultGroupName=Sol DAW
OutputDir={#Root}\installer
OutputBaseFilename=Sol DAW Setup
SetupIconFile={#Root}\assets\icon\sol-daw.ico
UninstallDisplayIcon={app}\Sol DAW.exe
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
DisableProgramGroupPage=yes

[Languages]
Name: "italian"; MessagesFile: "compiler:Languages\Italian.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#Root}\build-windows\SolDaw_artefacts\Release\Sol DAW.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Root}\packaging\windows\payload\voices\*"; DestDir: "{app}\voices"; Flags: ignoreversion skipifsourcedoesntexist
Source: "{#Root}\packaging\windows\payload\tools\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist

[Icons]
Name: "{group}\Sol DAW"; Filename: "{app}\Sol DAW.exe"
Name: "{autodesktop}\Sol DAW"; Filename: "{app}\Sol DAW.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Sol DAW.exe"; Description: "{cm:LaunchProgram,Sol DAW}"; Flags: nowait postinstall skipifsilent
