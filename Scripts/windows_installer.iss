; Windows installer (116.5), compiled by Scripts\windows.ps1 package with Inno Setup 6.3 or newer:
;   ISCC.exe /DAppVer=1.5 /DSourceDir=C:\Wattlands\Dist\Windows /DOutDir=C:\Wattlands\Dist Scripts\windows_installer.iss
; Installs for the current user only, so there is no administrator prompt. Profile, rides and content packs live in
; %LOCALAPPDATA%\Wattlands\Saved and never in the program folder.
; ponytail: not signed, SmartScreen warns; SignTool= goes here once there is a certificate

[Setup]
; Never change AppId: Windows recognises the installed version by it, a new one would install a second copy
AppId={{6C0B1B52-7E0F-4C0B-9A53-2D1E7F4A9C15}
AppName=Wattlands
AppVersion={#AppVer}
AppVerName=Wattlands {#AppVer}
AppPublisher=Wattlands
AppPublisherURL=https://wattlands.fun
VersionInfoVersion={#AppVer}
PrivilegesRequired=lowest
; The game holds this mutex (Wattlands.cpp): install and uninstall ask to close it first instead of leaving locked files
AppMutex=WattlandsRunning
DefaultDirName={localappdata}\Programs\Wattlands
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
UninstallDisplayIcon={app}\Wattlands.exe
OutputDir={#OutDir}
OutputBaseFilename=wattlands-{#AppVer}-win64-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "de"; MessagesFile: "compiler:Languages\German.isl"

[CustomMessages]
en.DeleteData=Also delete your profile, your rides and the downloaded worlds?%n%nChoose No to keep them for a later installation.
de.DeleteData=Auch dein Profil, deine Fahrten und die geladenen Welten löschen?%n%nMit Nein bleiben sie für eine spätere Installation erhalten.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"

[InstallDelete]
; An update must not leave paks of the old version beside the new ones: the engine mounts every pak it finds there
Type: filesandordirs; Name: "{app}\Wattlands\Content\Paks"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion

[Icons]
Name: "{autoprograms}\Wattlands"; Filename: "{app}\Wattlands.exe"
Name: "{autodesktop}\Wattlands"; Filename: "{app}\Wattlands.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Wattlands.exe"; Description: "{cm:LaunchProgram,Wattlands}"; Flags: nowait postinstall skipifsilent

[Code]
procedure CurUninstallStepChanged(Step: TUninstallStep);
var
  Data: String;
begin
  Data := ExpandConstant('{localappdata}\Wattlands');
  if (Step = usPostUninstall) and not UninstallSilent and DirExists(Data + '\Saved') then
    if MsgBox(CustomMessage('DeleteData'), mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
    begin
      DelTree(Data + '\Saved', True, True, True);
      RemoveDir(Data);
    end;
end;
