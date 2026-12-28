; Build the Windows executable with build.cmd before compiling this script.
#define AppName "Disk Space Analyzer"
#define AppExe "DiskSpaceAnalyzer.exe"
#define AppFile "..\build\" + AppExe
#define AppVersion GetStringFileInfo(AppFile, "ProductVersion")
#if AppVersion == ""
  #error Missing product version. Run build.cmd first.
#endif

[Setup]
AppId=io.github.FrankeyLing.DiskSpaceAnalyzer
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

[Files]
Source: "{#AppFile}"; DestDir: "{app}"
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{userprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"
Name: "{userdesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent
