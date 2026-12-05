; LightCam Windows Installer Script (Inno Setup 6)
; Never silently installs or replaces OEM USB drivers.
[Setup]
AppName=LightCam
AppVersion=1.0.0-rc1
DefaultDirName={autopf}\LightCam
DefaultGroupName=LightCam
OutputDir=dist
OutputBaseFilename=LightCam-Setup-x64
Compression=lzma2
SolidCompression=yes
ArchitecturesInstallIn64BitMode=x64compatible
UninstallDisplayIcon={app}\LightCamDesktop.exe

[Files]
Source: "..\build\Release\LightCamDesktop.exe"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
Source: "..\build\Release\lightcam_diagnostics.exe"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
Source: "..\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\docs\USER_GUIDE.md"; DestDir: "{app}\docs"; Flags: ignoreversion
Source: "..\docs\TROUBLESHOOTING.md"; DestDir: "{app}\docs"; Flags: ignoreversion

[Icons]
Name: "{group}\LightCam"; Filename: "{app}\LightCamDesktop.exe"
Name: "{group}\LightCam Hardware Diagnostics"; Filename: "{app}\lightcam_diagnostics.exe"
