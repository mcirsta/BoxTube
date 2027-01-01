; BoxTube's Windows installer (64-bit), for Inno Setup 6.3 or later. Build it with
; scripts/package-windows.ps1, which stages the files and passes:
;   /DAppVersion=0.1.0     the version in app/desktop/CMakeLists.txt
;   /DFileVersion=0.1.0.0  the numeric version and the build number
;   /DStageDir=<path>      boxtube.exe, Qt, the scripts, the runtime DLLs, licenses
;   /DOutputDir=<path>     where the installer is written
; It asks first whether to install for this user (%LOCALAPPDATA%\Programs\BoxTube,
; no administrator) or for everyone (Program Files); a newer version goes where the
; older one is, without asking. Uninstalling leaves the user's data and settings (%LOCALAPPDATA%\BoxTube).

#ifndef AppVersion
  #error Build with scripts/package-windows.ps1, which defines AppVersion
#endif
#ifndef FileVersion
  #error Build with scripts/package-windows.ps1, which defines FileVersion
#endif
#ifndef StageDir
  #error Build with scripts/package-windows.ps1, which defines StageDir
#endif
#ifndef OutputDir
  #error Build with scripts/package-windows.ps1, which defines OutputDir
#endif

[Setup]
; The uninstall key is HKCU (for everyone: HKLM)\Software\Microsoft\Windows\CurrentVersion\Uninstall\BoxTube_is1.
AppId=BoxTube
AppName=BoxTube
AppVersion={#AppVersion}
AppPublisher=BoxTube
VersionInfoVersion={#FileVersion}
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
DefaultDirName={autopf}\BoxTube
; As in AsProp Viewer's: one page with the shortcut's box, then the installation.
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
; Setup and the uninstaller refuse to run while this mutex exists. BoxTube
; holds it while it runs (app/desktop/src/main.cpp).
AppMutex=BoxTube.running
SetupIconFile=..\..\app\icons\boxtube.ico
UninstallDisplayName=BoxTube
UninstallDisplayIcon={app}\boxtube.exe
OutputDir={#OutputDir}
OutputBaseFilename=BoxTube-{#AppVersion}-windows-x64-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs

[InstallDelete]
; Files of an older version that the new one no longer has.
Type: filesandordirs; Name: "{app}\qml"
Type: filesandordirs; Name: "{app}\core"
Type: filesandordirs; Name: "{app}\harness"
Type: filesandordirs; Name: "{app}\licenses"
Type: files; Name: "{app}\mpv-2.dll"

[Icons]
Name: "{autoprograms}\BoxTube"; Filename: "{app}\boxtube.exe"

Name: "{autodesktop}\BoxTube"; Filename: "{app}\boxtube.exe"; Tasks: desktopicon

[Tasks]
Name: "desktopicon"; Description: "Add a shortcut to the desktop"

[Run]
Filename: "{app}\boxtube.exe"; Description: "Open BoxTube"; Flags: nowait postinstall skipifsilent
