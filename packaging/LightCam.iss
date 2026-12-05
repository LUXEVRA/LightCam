; LightCam Windows Installer Script (Inno Setup 6)
; Version: 1.0.0-rc2
; Policy: Never silently installs, modifies, or replaces Android OEM USB drivers.

#define MyAppName "LightCam"
#define MyAppVersion "1.0.0-rc2"
#define MyAppPublisher "LightCam"
#define MyAppExeName "LightCamDesktop.exe"
#define MyDiagExeName "lightcam_diagnostics.exe"

[Setup]
AppId={{8E5F2A71-4C93-4B2E-9D1A-7F3E2C1B8A04}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
VersionInfoVersion=1.0.0.2
VersionInfoTextVersion={#MyAppVersion}
VersionInfoProductName={#MyAppName}
VersionInfoProductVersion=1.0.0.2
VersionInfoProductTextVersion={#MyAppVersion}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
AllowNoIcons=yes
OutputDir=..\dist
OutputBaseFilename=LightCam-Setup-x64
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
UninstallDisplayName={#MyAppName} {#MyAppVersion}
UninstallDisplayIcon={app}\{#MyAppExeName}
WizardStyle=modern
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Additional shortcuts:"

[Files]
; Required executables — strictly required so installer build FAILS if missing.
Source: "..\dist\deploy\LightCamDesktop.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\deploy\lightcam_diagnostics.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\deploy\Qt6Core.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\deploy\Qt6Gui.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\deploy\Qt6Widgets.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\deploy\platforms\qwindows.dll"; DestDir: "{app}\platforms"; Flags: ignoreversion
Source: "..\dist\deploy\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\deploy\docs\USER_GUIDE.md"; DestDir: "{app}\docs"; Flags: ignoreversion
Source: "..\dist\deploy\docs\TROUBLESHOOTING.md"; DestDir: "{app}\docs"; Flags: ignoreversion
; Complete Qt deployment directory (remaining DLLs, imageformats, styles, TLS/platform plugins, MSVC runtime)
Source: "..\dist\deploy\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\{#MyAppName} Hardware Diagnostics"; Filename: "{app}\{#MyDiagExeName}"
Name: "{group}\Uninstall {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Launch {#MyAppName}"; Flags: nowait postinstall skipifsilent
