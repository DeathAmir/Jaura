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
#ifdef Update
OutputBaseFilename=Jaura-Update-{#Arch}
#elif defined(Online)
OutputBaseFilename=Jaura-Setup-Online-{#Arch}
#else
OutputBaseFilename=Jaura-Setup-{#Arch}
#endif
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
#ifdef Update
Source: "{#Stage}\Jaura.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\Jaura.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\Vazirmatn-Bold.ttf"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\Vazirmatn-OFL.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\Lucide-LICENSE.txt"; DestDir: "{app}"; Flags: ignoreversion
#elif defined(Online)
Source: "{#Stage}\Jaura.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\Jaura.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\Vazirmatn-Bold.ttf"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\*.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "{tmp}\{#CefFolder}\Release\*.dll"; DestDir: "{app}"; Flags: external ignoreversion; ExternalSize: 0
Source: "{tmp}\{#CefFolder}\Release\*.bin"; DestDir: "{app}"; Flags: external ignoreversion; ExternalSize: 0
Source: "{tmp}\{#CefFolder}\Release\*.json"; DestDir: "{app}"; Flags: external ignoreversion; ExternalSize: 0
Source: "{tmp}\{#CefFolder}\Resources\*"; DestDir: "{app}"; Flags: external ignoreversion recursesubdirs createallsubdirs; ExternalSize: 0
#else
Source: "{#Stage}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
#endif
[Icons]
Name: "{autoprograms}\Jaura"; Filename: "{app}\Jaura.exe"
[Run]
Filename: "{sys}\icacls.exe"; Parameters: """{app}"" /grant ""*S-1-15-2-2:(OI)(CI)(RX)"" /T"; Flags: runhidden waituntilterminated
Filename: "{app}\Jaura.exe"; Description: "Launch Jaura (choose your language and optionally sign in with Google)"; Flags: nowait postinstall skipifsilent

#ifdef Update
[Code]
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  VersionText: AnsiString;
  Root: String;
begin
  Root := ExpandConstant('{app}');
  Result := 'Install the matching full Jaura version first. This update does not include CEF.';
  if not FileExists(Root + '\Jaura.exe') then Exit;
  if not FileExists(Root + '\libcef.dll') then Exit;
  if not LoadStringFromFile(Root + '\cef-version.txt', VersionText) then Exit;
  if Trim(String(VersionText)) <> '{#CefVersion}' then Exit;
  if (CompareText(GetSHA256OfFile(Root + '\Jaura.exe'), '{#BootstrapHash}') <> 0) and
     (CompareText(GetSHA256OfFile(Root + '\Jaura.exe'), '{#LegacyBootstrapHash}') <> 0) then Exit;
  Result := '';
end;
#elif defined(Online)
[Code]
var
  DownloadPage: TDownloadWizardPage;

procedure InitializeWizard;
begin
  DownloadPage := CreateDownloadPage('Download Chromium engine',
    'Jaura requires the Chromium runtime. It is verified before extraction.', nil);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  TarPath, ArchivePath, TempDir: String;
  ExitCode: Integer;
begin
  Result := '';
  TempDir := ExpandConstant('{tmp}');
  ArchivePath := TempDir + '\{#CefFile}';
  TarPath := ExpandConstant('{sys}\tar.exe');
  if (not FileExists(TarPath)) and IsWin64 then
    TarPath := ExpandConstant('{win}\Sysnative\tar.exe');
  if not FileExists(TarPath) then begin
    Result := 'Windows tar.exe is required for the online installer. Use the offline installer instead.';
    Exit;
  end;
  DownloadPage.Clear;
  DownloadPage.Add('{#CefUrl}', '{#CefFile}', '{#CefSha256}');
  DownloadPage.Show;
  try
    try
      DownloadPage.Download;
      if not Exec(TarPath, '-xjf "' + ArchivePath + '" -C "' + TempDir + '"',
        TempDir, SW_HIDE, ewWaitUntilTerminated, ExitCode) then
        RaiseException('Could not start archive extraction.');
      if ExitCode <> 0 then RaiseException('CEF archive extraction failed.');
      if not FileExists(TempDir + '\{#CefFolder}\Release\libcef.dll') then
        RaiseException('The verified archive does not contain libcef.dll.');
    except
      Result := GetExceptionMessage;
    end;
  finally
    DownloadPage.Hide;
  end;
end;
#endif

