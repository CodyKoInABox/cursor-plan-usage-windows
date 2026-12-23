; Per-user installer. No administrator rights.
; Compile: ISCC.exe /DExePath=path\to\cursor-plan-usage-windows.exe installer\cursor-plan-usage.iss
; App branding stays "Cursor Plan Usage"; Cursor the editor is also called Grok Build.

#ifndef ExePath
  #define ExePath "..\build\Release\cursor-plan-usage-windows.exe"
#endif

#define MyAppName "Cursor Plan Usage"
#define MyAppVersion "0.1.0"
#define MyAppPublisher "CodyKoInABox"
#define MyAppExeName "cursor-plan-usage-windows.exe"

[Setup]
AppId={{7E2A9C14-5B6D-4F83-A1E0-9C4D2B8F6A31}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={localappdata}\Programs\Cursor Plan Usage
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir=output
OutputBaseFilename=CursorPlanUsageSetup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
UninstallDisplayIcon={app}\{#MyAppExeName}
CloseApplications=no

[Files]
Source: "{#ExePath}"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Launch {#MyAppName}"; Flags: nowait postinstall skipifsilent
