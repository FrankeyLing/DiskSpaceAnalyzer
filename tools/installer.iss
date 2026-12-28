; Build the Windows executable with build.cmd before compiling this script.
#define AppName "Disk Space Analyzer"
#define AppExe "DiskSpaceAnalyzer.exe"
#define AppFile "..\build\" + AppExe
#define AppVersion GetStringFileInfo(AppFile, "ProductVersion")
#define AppKey "io.github.FrankeyLing.DiskSpaceAnalyzer"
#if AppVersion == ""
  #error Missing product version. Run build.cmd first.
#endif

[Setup]
AppId={#AppKey}
AppMutex=Local\{#AppKey}.Installed
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=FrankeyLing
AppPublisherURL=https://github.com/FrankeyLing/DiskSpaceAnalyzer
AppSupportURL=https://github.com/FrankeyLing/DiskSpaceAnalyzer/issues
AppUpdatesURL=https://github.com/FrankeyLing/DiskSpaceAnalyzer/releases
VersionInfoVersion={#AppVersion}.0
VersionInfoProductVersion={#AppVersion}.0
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
DefaultDirName={localappdata}\Programs\DiskSpaceAnalyzer
DisableProgramGroupPage=yes
ChangesAssociations=yes
UninstallDisplayIcon={app}\{#AppExe}
SetupIconFile=..\data\DiskSpaceAnalyzer.ico
WizardStyle=modern
Compression=lzma2
SolidCompression=yes
OutputDir=..\build
OutputBaseFilename=DiskSpaceAnalyzer-{#AppVersion}-Setup-x64
CloseApplications=yes
RestartApplications=no

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "explorer"; Description: "Add ""Analyze disk space"" to the File Explorer menu for folders and drives"; GroupDescription: "File Explorer"; Flags: unchecked

[Files]
Source: "{#AppFile}"; DestDir: "{app}"
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{userprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"
Name: "{userdesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\App Paths\{#AppExe}"; ValueType: string; ValueData: "{app}\{#AppExe}"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\FrankeyLing"; Flags: uninsdeletekeyifempty
Root: HKCU; Subkey: "Software\FrankeyLing\DiskSpaceAnalyzer"; ValueType: dword; ValueName: "MinimizeToTray"; ValueData: "1"; Flags: createvalueifdoesntexist uninsdeletevalue uninsdeletekeyifempty

; Each command is private to this application. Remove it if deselected on upgrade.
Root: HKCU; Subkey: "Software\Classes\Directory\shell\{#AppKey}"; Flags: deletekey; Tasks: not explorer
Root: HKCU; Subkey: "Software\Classes\Directory\shell\{#AppKey}"; ValueType: string; ValueData: "Analyze disk space"; Flags: uninsdeletekey; Tasks: explorer
Root: HKCU; Subkey: "Software\Classes\Directory\shell\{#AppKey}"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\{#AppExe}"",0"; Tasks: explorer
Root: HKCU; Subkey: "Software\Classes\Directory\shell\{#AppKey}\command"; ValueType: string; ValueData: """{app}\{#AppExe}"" ""%1"""; Tasks: explorer

Root: HKCU; Subkey: "Software\Classes\Drive\shell\{#AppKey}"; Flags: deletekey; Tasks: not explorer
Root: HKCU; Subkey: "Software\Classes\Drive\shell\{#AppKey}"; ValueType: string; ValueData: "Analyze disk space"; Flags: uninsdeletekey; Tasks: explorer
Root: HKCU; Subkey: "Software\Classes\Drive\shell\{#AppKey}"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\{#AppExe}"",0"; Tasks: explorer
Root: HKCU; Subkey: "Software\Classes\Drive\shell\{#AppKey}\command"; ValueType: string; ValueData: """{app}\{#AppExe}"" ""%1"""; Tasks: explorer

Root: HKCU; Subkey: "Software\Classes\Directory\Background\shell\{#AppKey}"; Flags: deletekey; Tasks: not explorer
Root: HKCU; Subkey: "Software\Classes\Directory\Background\shell\{#AppKey}"; ValueType: string; ValueData: "Analyze disk space"; Flags: uninsdeletekey; Tasks: explorer
Root: HKCU; Subkey: "Software\Classes\Directory\Background\shell\{#AppKey}"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\{#AppExe}"",0"; Tasks: explorer
Root: HKCU; Subkey: "Software\Classes\Directory\Background\shell\{#AppKey}\command"; ValueType: string; ValueData: """{app}\{#AppExe}"" ""%V"""; Tasks: explorer

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent

[Code]
function InitializeSetup(): Boolean;
var
  PreviousDir: String;
  InstalledVersion, SetupVersion: Int64;
begin
  Result := True;
  if RegQueryStringValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{#AppKey}_is1',
      'InstallLocation', PreviousDir) and
     GetPackedVersion(AddBackslash(PreviousDir) + '{#AppExe}', InstalledVersion) and
     StrToVersion('{#AppVersion}.0', SetupVersion) and
     (ComparePackedVersion(InstalledVersion, SetupVersion) > 0) then
  begin
    SuppressibleMsgBox('A newer version of {#AppName} is already installed.', mbError, MB_OK, IDOK);
    Result := False;
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Shortcut: String;
  Shell, Link: Variant;
begin
  if (CurStep <> ssPostInstall) or WizardIsTaskSelected('desktopicon') then Exit;
  Shortcut := ExpandConstant('{userdesktop}\{#AppName}.lnk');
  if not FileExists(Shortcut) then Exit;
  try
    Shell := CreateOleObject('WScript.Shell');
    Link := Shell.CreateShortcut(Shortcut);
    if CompareText(Link.TargetPath, ExpandConstant('{app}\{#AppExe}')) = 0 then
      DeleteFile(Shortcut);
  except
    Log('Could not check the existing desktop shortcut: ' + GetExceptionMessage);
  end;
end;
