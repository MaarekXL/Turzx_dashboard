#ifndef StageDir
  #error Pass /DStageDir with the absolute path to the staged CMake installation.
#endif
#ifndef OutputFolder
  #error Pass /DOutputFolder with the absolute path for the installer.
#endif
#ifndef AppVersion
  #error Pass /DAppVersion with the CMake project version.
#endif

[Setup]
AppId={{365089C7-946D-4B84-9242-17FCC27C608E}
AppName=TURZX Dashboard
AppVersion={#AppVersion}
AppPublisher=MaarekXL
AppPublisherURL=https://github.com/MaarekXL/Turzx_dashboard
AppSupportURL=https://github.com/MaarekXL/Turzx_dashboard/issues
AppUpdatesURL=https://github.com/MaarekXL/Turzx_dashboard/actions/workflows/desktop.yml
VersionInfoVersion={#AppVersion}
DefaultDirName={localappdata}\Programs\TURZX Dashboard
DefaultGroupName=TURZX Dashboard
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
ShowLanguageDialog=yes
UninstallDisplayIcon={app}\bin\turzx-dashboard.exe
SetupIconFile=..\assets\turzx.ico
OutputDir={#OutputFolder}
OutputBaseFilename=TURZX-Dashboard-Setup-x64
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "fr"; MessagesFile: "compiler:Languages\French.isl"

[CustomMessages]
en.LaunchApp=Open TURZX Dashboard
fr.LaunchApp=Ouvrir TURZX Dashboard
en.HardwareSensors=CPU sensors
fr.HardwareSensors=Capteurs du processeur
en.AdminLaunch=Run TURZX with administrator privileges (recommended)
fr.AdminLaunch=Lancer TURZX avec les droits administrateur (recommandé)

[Tasks]
Name: "adminlaunch"; Description: "{cm:AdminLaunch}"; GroupDescription: "{cm:HardwareSensors}"
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[INI]
Filename: "{app}\bin\setup-language.ini"; Section: "General"; Key: "language"; String: "{language}"
Filename: "{app}\bin\setup-language.ini"; Section: "General"; Key: "adminLaunch"; String: "{code:AdminLaunchSetting}"

[Icons]
Name: "{autoprograms}\TURZX Dashboard"; Filename: "{app}\bin\turzx-dashboard.exe"
Name: "{autodesktop}\TURZX Dashboard"; Filename: "{app}\bin\turzx-dashboard.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\bin\turzx-dashboard.exe"; Description: "{cm:LaunchApp}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: files; Name: "{app}\bin\setup-language.ini"

[Code]
function AdminLaunchSetting(Param: String): String;
begin
  if WizardIsTaskSelected('adminlaunch') then
    Result := '1'
  else
    Result := '0';
end;
