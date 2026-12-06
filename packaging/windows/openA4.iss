; OpenA4 Windows installer (Inno Setup 7, ADR 0018). Built by packaging/windows/build-installer.ps1 from the release
; layout of `cmake --install` (cmake/OpenA4Install.cmake). It installs the programs, the licences and the
; third-party notices, never any game data: the game imports the player's own copy on its first start.
;
; Unattended: OpenA4-<version>-setup-x64.exe /VERYSILENT /SUPPRESSMSGBOXES [/CURRENTUSER] [/DIR="..."]
;             [/TASKS="portable"] [/LOG="setup.log"]; then openA4.exe --import <image|folder> for the game data.

#ifndef AppVersion
  #error Define AppVersion (/DAppVersion=x.y.z); build-installer.ps1 takes it from openA4.exe --version
#endif
#ifndef StageDir
  #error Define StageDir (/DStageDir=<cmake --install prefix>)
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif
#ifndef IconFile
  #error Define IconFile (/DIconFile=<openA4.ico>)
#endif

[Setup]
AppId={{055A7764-E6C9-4FDC-864C-0EAFE3229C44}
AppName=OpenA4
AppVersion={#AppVersion}
AppVerName=OpenA4 {#AppVersion}
AppPublisher=open-atrain4 project
AppPublisherURL=https://github.com/kejoat/open-atrain4
AppSupportURL=https://github.com/kejoat/open-atrain4
AppComments=Open-source remake of A IV Network$ (A-Train IV). Needs your own copy of the original game.
VersionInfoVersion={#AppVersion}
DefaultDirName={autopf}\OpenA4
DefaultGroupName=OpenA4
DisableProgramGroupPage=yes
LicenseFile={#StageDir}\share\doc\OpenA4\LICENSE
OutputDir={#OutputDir}
OutputBaseFilename=OpenA4-{#AppVersion}-setup-x64
SetupIconFile={#IconFile}
UninstallDisplayIcon={app}\openA4.exe
UninstallDisplayName=OpenA4 {#AppVersion}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
; 64-bit setup and 64-bit install mode on x64 Windows 10/11 (ADR 0005)
SetupArchitecture=x64
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
; Per-user install by default (no administrator rights); the dialog offers "all users"
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog commandline
; Portable mode is a self-contained folder: no uninstaller entry, no Start-menu shortcut
Uninstallable=not WizardIsTaskSelected('portable')
CreateUninstallRegKey=not WizardIsTaskSelected('portable')

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "de"; MessagesFile: "compiler:Languages\German.isl"

[CustomMessages]
en.PortableTask=Portable mode: keep saves, settings and the imported game in the program folder (for a USB stick; choose a folder you can write to)
de.PortableTask=Portabler Modus: Spielstände, Einstellungen und das importierte Spiel im Programmordner (für einen USB-Stick; einen beschreibbaren Ordner wählen)
en.DesktopTask=Create desktop shortcuts (OpenA4 and OpenA4 Classic)
de.DesktopTask=Verknüpfungen auf dem Desktop anlegen (OpenA4 und OpenA4 Classic)
en.LaunchGame=Start OpenA4 (on the first start it imports your own copy of the original game)
de.LaunchGame=OpenA4 starten (beim ersten Start wird die eigene Kopie des Originalspiels importiert)
en.PortableNotWritable=Portable mode needs a folder you can write to without administrator rights, e.g. on a USB stick or in your user folder. Please go back and choose another folder.
de.PortableNotWritable=Der portable Modus braucht einen Ordner, in den ohne Administratorrechte geschrieben werden kann, z. B. auf einem USB-Stick oder im Benutzerordner. Bitte zurückgehen und einen anderen Ordner wählen.

[Tasks]
Name: "desktopicon"; Description: "{cm:DesktopTask}"; Flags: unchecked
Name: "portable"; Description: "{cm:PortableTask}"; Flags: unchecked

[Files]
Source: "{#StageDir}\bin\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs
Source: "{#StageDir}\share\doc\OpenA4\*"; DestDir: "{app}\docs"; Flags: ignoreversion recursesubdirs
Source: "{#IconFile}"; DestDir: "{app}"; DestName: "openA4.ico"; Flags: ignoreversion
Source: "portable.txt"; DestDir: "{app}"; Tasks: portable; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\OpenA4"; Filename: "{app}\openA4.exe"; IconFilename: "{app}\openA4.ico"; Check: not WizardIsTaskSelected('portable')
Name: "{autodesktop}\OpenA4"; Filename: "{app}\openA4.exe"; IconFilename: "{app}\openA4.ico"; Tasks: desktopicon
; Classic (the original's 640x480 picture) is chosen per launch (issue #47): its own shortcuts, no setting
Name: "{autoprograms}\OpenA4 Classic"; Filename: "{app}\openA4.exe"; Parameters: "--classic"; IconFilename: "{app}\openA4.ico"; Check: not WizardIsTaskSelected('portable')
Name: "{autodesktop}\OpenA4 Classic"; Filename: "{app}\openA4.exe"; Parameters: "--classic"; IconFilename: "{app}\openA4.ico"; Tasks: desktopicon

[Run]
Filename: "{app}\openA4.exe"; Description: "{cm:LaunchGame}"; Flags: nowait postinstall skipifsilent

; Saves, settings and the imported game live in %APPDATA%\OpenA4 (or <app>\userdata in portable mode) and are
; never removed by the uninstaller: a reinstall or an update keeps them (ADR 0004, 0012).

[Code]
function IsUnder(const Dir, Root: String): Boolean;
begin
  Result := (Root <> '') and (Pos(Lowercase(AddBackslash(Root)), Lowercase(AddBackslash(Dir))) = 1);
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Dir: String;
begin
  Result := True;
  if (CurPageID = wpSelectTasks) and WizardIsTaskSelected('portable') then
  begin
    Dir := WizardDirValue;
    if IsUnder(Dir, ExpandConstant('{commonpf64}')) or IsUnder(Dir, ExpandConstant('{commonpf32}')) or
       IsUnder(Dir, ExpandConstant('{win}')) then
    begin
      MsgBox(CustomMessage('PortableNotWritable'), mbError, MB_OK);
      Result := False;
    end;
  end;
end;
