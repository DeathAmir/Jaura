#ifndef Arch
#define Arch "x64"
#endif
#ifndef Stage
#define Stage "..\dist"
#endif
#ifndef Out
#define Out "..\artifacts"
#endif
[Setup]
AppId={{9217A3CE-8759-4784-9E9B-059686C7D714}
AppName=Jaura
AppVersion=0.1.0
AppPublisher=DeathAmir
AppPublisherURL=https://github.com/DeathAmir/Jaura
AppUpdatesURL=https://github.com/DeathAmir/Jaura/releases
DefaultDirName={localappdata}\Programs\Jaura
DefaultGroupName=Jaura
UninstallDisplayIcon={app}\Jaura.exe
OutputDir={#Out}
OutputBaseFilename=Jaura-Setup-{#Arch}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
PrivilegesRequired=lowest
#if Arch == "x64"
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
#endif
DisableProgramGroupPage=yes
CloseApplications=yes
RestartApplications=no
[Files]
Source: "{#Stage}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
[Icons]
Name: "{autoprograms}\Jaura"; Filename: "{app}\Jaura.exe"
[Run]
Filename: "{sys}\icacls.exe"; Parameters: """{app}"" /grant ""*S-1-15-2-2:(OI)(CI)(RX)"" /T"; Flags: runhidden waituntilterminated
Filename: "{app}\Jaura.exe"; Description: "Launch Jaura"; Flags: nowait postinstall skipifsilent
