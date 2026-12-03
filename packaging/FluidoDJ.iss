; Inno Setup script. Build with:
;   ISCC /DAppVersion=1.0.0 /DSourceDir=path\with\exe-and-dll /DOutputDir=dist packaging\FluidoDJ.iss
; SourceDir holds FluidoDJ.exe and libmp3lame.dll.

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\build\FluidoDJ_artefacts\Release"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif

[Setup]
; Its own AppId: FluidoDJ installs side by side with BatidoMix and BatiFondo.
AppId={{48D4E59D-CEFA-43BA-8CE8-D474E69BB92B}
AppName=FluidoDJ
AppVersion={#AppVersion}
AppVerName=FluidoDJ {#AppVersion}
AppPublisher=Mariano Liceaga
AppSupportURL=mailto:support@ideapixel.com.ar
AppCopyright=Copyright (C) 2026 Mariano Liceaga
DefaultDirName={autopf}\FluidoDJ
DefaultGroupName=FluidoDJ
DisableProgramGroupPage=yes
LicenseFile=..\EULA.md
OutputDir={#OutputDir}
OutputBaseFilename=FluidoDJ-{#AppVersion}-Setup
SetupIconFile=..\resources\icon\FluidoDJ.ico
UninstallDisplayIcon={app}\FluidoDJ.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#SourceDir}\FluidoDJ.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\libmp3lame.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\EULA.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\THIRD-PARTY-NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\FluidoDJ"; Filename: "{app}\FluidoDJ.exe"
Name: "{autodesktop}\FluidoDJ"; Filename: "{app}\FluidoDJ.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\FluidoDJ.exe"; Description: "{cm:LaunchProgram,FluidoDJ}"; Flags: nowait postinstall skipifsilent
