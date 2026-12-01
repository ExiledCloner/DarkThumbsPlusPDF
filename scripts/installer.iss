#define AppName "DarkThumbsPlusPDF"
#define AppVersion "1.9"
#ifndef AppArch
  #error AppArch must be set to x86 or x64
#endif

[Setup]
AppId={{D4D8A3C7-9E18-4D43-AB2A-1C5A7B2E9F61}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=DarkThumbs
DefaultDirName={autopf}\DarkThumbs
DefaultGroupName=DarkThumbs
DisableProgramGroupPage=yes
OutputDir=..\dist
OutputBaseFilename=DarkThumbsPlusPDF-Setup-{#AppArch}
Compression=lzma2
SolidCompression=yes
PrivilegesRequired=admin
Uninstallable=yes
ArchitecturesAllowed={#if AppArch == "x64"}x64os{#else}x86 x64os{#endif}
ArchitecturesInstallIn64BitMode={#if AppArch == "x64"}x64os{#else}none{#endif}
WizardStyle=modern
CloseApplications=yes
RestartApplications=no

[Files]
Source: "..\dist\{#AppArch}\CBXShell.dll"; DestDir: "{app}"; Flags: ignoreversion regserver
Source: "..\dist\{#AppArch}\CBXManager.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\{#AppArch}\pdfium.dll"; DestDir: "{app}"; Flags: ignoreversion
#if AppArch == "x64"
Source: "..\dist\x64\UnRAR64.dll"; DestDir: "{app}"; Flags: ignoreversion
#else
Source: "..\dist\x86\UnRAR.dll"; DestDir: "{app}"; Flags: ignoreversion
#endif

[Icons]
Name: "{group}\DarkThumbs Manager"; Filename: "{app}\CBXManager.exe"
Name: "{autodesktop}\DarkThumbs Manager"; Filename: "{app}\CBXManager.exe"; Tasks: desktopicon

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional shortcuts:"

[Run]
Filename: "{app}\CBXManager.exe"; Description: "Configure DarkThumbs thumbnail formats"; Flags: postinstall nowait skipifsilent

[UninstallRun]
Filename: "{sys}\regsvr32.exe"; Parameters: "/s /u ""{app}\CBXShell.dll"""; Flags: runhidden

[UninstallDelete]
Type: files; Name: "{app}\pdfium.dll"
Type: files; Name: "{app}\UnRAR.dll"
Type: files; Name: "{app}\UnRAR64.dll"
Type: files; Name: "{app}\CBXManager.exe"
Type: files; Name: "{app}\CBXShell.dll"
