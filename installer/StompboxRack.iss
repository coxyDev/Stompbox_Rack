; Windows installer, for Inno Setup 6. Built by package.py, which fills the "stage" folder first.
#ifndef AppVersion
  #error Run installer\package.py, which passes the version.
#endif

[Setup]
AppId={{6F2B9C5E-41D7-4E0A-9B7C-2C1E8A5D3F64}
AppName=Stompbox Rack
AppVersion={#AppVersion}
AppPublisher=Stompbox
DefaultDirName={autopf}\Stompbox Rack
DefaultGroupName=Stompbox Rack
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
PrivilegesRequired=admin
OutputDir=..\dist
OutputBaseFilename=StompboxRack-{#AppVersion}-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
InfoBeforeFile=..\build\stage\README.txt
UninstallDisplayIcon={app}\Stompbox Rack.exe

[Types]
Name: "full"; Description: "Standalone app and VST3 plugin"
Name: "custom"; Description: "Choose what to install"; Flags: iscustom

[Components]
Name: "app"; Description: "Standalone app"; Types: full custom
Name: "vst3"; Description: "VST3 plugin, for a DAW"; Types: full custom

[Tasks]
Name: "desktopicon"; Description: "Put a shortcut on the desktop"; Components: app; Flags: unchecked

[Files]
Source: "..\build\stage\Stompbox Rack.exe"; DestDir: "{app}"; Components: app; Flags: ignoreversion
Source: "..\build\stage\Stompbox Rack.vst3\*"; DestDir: "{commoncf64}\VST3\Stompbox Rack.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\build\stage\README.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\stage\LICENSE.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\stage\THIRD-PARTY.txt"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\Stompbox Rack"; Filename: "{app}\Stompbox Rack.exe"; Components: app
Name: "{group}\Read me"; Filename: "{app}\README.txt"
Name: "{autodesktop}\Stompbox Rack"; Filename: "{app}\Stompbox Rack.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Stompbox Rack.exe"; Description: "Start Stompbox Rack"; Components: app; Flags: nowait postinstall skipifsilent runasoriginaluser
