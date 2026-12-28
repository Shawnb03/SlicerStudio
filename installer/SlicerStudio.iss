; SlicerStudio installer script for Inno Setup 6
; Build after the portable folder exists:
;   ISCC.exe installer\SlicerStudio.iss
; User configuration (processes, printer profiles) is stored in %APPDATA%\SlicerStudio.
; This folder is not part of the install, so an upgrade or uninstall keeps it.
; Expects dist\SlicerStudio-win64-portable\ (assembly is done by scripts\build-windows.ps1 -Package
; or the GitHub Actions workflow, both of which build the C++ app with CMake + Qt 6 and deploy it with:
;   windeployqt --release dist\SlicerStudio-win64-portable\SlicerStudio.exe).

#define AppName "SlicerStudio"
#define AppVersion "0.2.0"
#define AppPublisher "SlicerStudio"
#define AppExe "SlicerStudio.exe"
#define PortableDir "..\dist\SlicerStudio-win64-portable"

[Setup]
AppId={{6C7B1E0A-3B7E-4D2B-9C2A-5E1D8F3A7C41}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=SlicerStudio-{#AppVersion}-win64-setup
SetupIconFile=..\resources\slicerstudio.ico
UninstallDisplayIcon={app}\{#AppExe}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#PortableDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent
