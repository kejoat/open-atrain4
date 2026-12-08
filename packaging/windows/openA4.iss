; OpenA4 Windows installer (Inno Setup 7, ADR 0018). Built by packaging/windows/build-installer.ps1 from the release
; layout of `cmake --install` (cmake/OpenA4Install.cmake). It installs the programs, the licences and the
; third-party notices, never any game data. Its wizard (#172) then imports the player's own copy of the original:
; Welcome (+ language) -> License -> Game sources -> Check -> Folder -> Tasks (portable) -> Ready (summary) -> Install
; (+ import) -> Finished. Detection and import are the game's own code, run through `openA4-cli import --probe` and
; `openA4-cli import --json-progress` (one JSON object per output line). Without an import the game asks on its first
; start, as before.
;
; Unattended: OpenA4-<version>-setup-x64.exe /VERYSILENT /SUPPRESSMSGBOXES [/CURRENTUSER] [/DIR="..."]
;             [/TASKS="portable"] [/LOG="setup.log"] [/SOURCES="D:\cd.cue;C:\FLOPPY\A4"]
; /SOURCES imports those sources after installing (all must be usable); a failed import ends with exit code
; 10 + the exit code of `openA4-cli import` (11 error, 12 usage, 13 source not recognised/incomplete).
; /EDITIONS=<dir> passes extra edition manifests to the importer (tests with made-up editions).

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
DisableWelcomePage=no
LicenseFile={#StageDir}\share\doc\OpenA4\LICENSE
OutputDir={#OutputDir}
OutputBaseFilename=OpenA4-{#AppVersion}-setup-x64
SetupIconFile={#IconFile}
UninstallDisplayIcon={app}\openA4.exe
UninstallDisplayName=OpenA4 {#AppVersion}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
; The language follows Windows; the dialog only appears when neither English nor German matches. The welcome page
; can switch it (by restarting setup in the other language).
ShowLanguageDialog=auto
; Always a log (%TEMP%\Setup Log ...); at the end it is copied with the import log to OpenA4-setup-<time>.log
SetupLogging=yes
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
en.LaunchGameReady=Start OpenA4
de.LaunchGameReady=OpenA4 starten
en.PortableNotWritable=Portable mode needs a folder you can write to without administrator rights, e.g. on a USB stick or in your user folder. Please go back and choose another folder.
de.PortableNotWritable=Der portable Modus braucht einen Ordner, in den ohne Administratorrechte geschrieben werden kann, z. B. auf einem USB-Stick oder im Benutzerordner. Bitte zurückgehen und einen anderen Ordner wählen.
; Welcome page
en.WelcomeText=OpenA4 is a free, open-source remake of the railway and business simulation A IV Network$ (A-Train IV, 1995; US title C.E.O.). It runs in a window or full screen on today's Windows, in widescreen or in the original 640x480 picture.%n%nOpenA4 contains no part of the original game. It plays with your own copy: after installing the program, this setup imports the game data from your CD, CD image or floppy version.
de.WelcomeText=OpenA4 ist ein freies Open-Source-Remake der Eisenbahn- und Wirtschaftssimulation A IV Network$ (A-Train IV, 1995). Es läuft im Fenster oder als Vollbild auf aktuellem Windows, im Breitbild oder im originalen 640x480-Bild.%n%nOpenA4 enthält nichts vom Originalspiel. Es spielt mit der eigenen Kopie: Nach dem Programm importiert dieses Setup die Spieldaten von CD, CD-Abbild oder Diskettenversion.
en.WelcomeProject=Project page: <a href="https://github.com/kejoat/open-atrain4">github.com/kejoat/open-atrain4</a>%nMaintained by the OpenA4 project owner (kejoat) and contributors. Free software under the AGPL-3.0.
de.WelcomeProject=Projektseite: <a href="https://github.com/kejoat/open-atrain4">github.com/kejoat/open-atrain4</a>%nBetreut vom Inhaber des OpenA4-Projekts (kejoat) und Mitwirkenden. Freie Software unter der AGPL-3.0.
en.LanguageLabel=Setup language:
de.LanguageLabel=Sprache des Setups:
en.LanguageRestartFailed=Setup could not be restarted in the other language: %1
de.LanguageRestartFailed=Das Setup konnte nicht in der anderen Sprache neu gestartet werden: %1
; Game sources page
en.SourcesCaption=Your copy of the original game
de.SourcesCaption=Ihre Kopie des Originalspiels
en.SourcesDescription=Where should setup import the game data from?
de.SourcesDescription=Woher soll das Setup die Spieldaten importieren?
en.SourcesHelp=Add one or more sources; setup only reads them. Supported: German CD, US CD (C.E.O.), English floppy version.%n- Folder: the installed game (e.g. C:\INFOGRAM\A4 or a DOSBox drive C) or a folder with the files of the floppy version.%n- CD image: .iso, .cue + .bin, .mds + .mdf (Alcohol 120%), .ccd + .img (CloneCD). Only an image gives the CD music.%n- Floppy images: .ima, .img or .vfd; add the disks one by one or select all of them at once; a folder that holds only disk images counts as one disk set.%n- Drive: the CD in a CD/DVD drive or a mounted image.%nSources can be combined, e.g. an installed copy with the CD image, or the CD plus the floppy version for its two extra maps.
de.SourcesHelp=Eine oder mehrere Quellen hinzufügen; das Setup liest sie nur. Unterstützt: deutsche CD, US-CD (C.E.O.), englische Diskettenversion.%n- Ordner: das installierte Spiel (z. B. C:\INFOGRAM\A4 oder ein DOSBox-Laufwerk C) oder ein Ordner mit den Dateien der Diskettenversion.%n- CD-Abbild: .iso, .cue + .bin, .mds + .mdf (Alcohol 120%), .ccd + .img (CloneCD). Nur ein Abbild liefert die CD-Musik.%n- Disketten-Abbilder: .ima, .img oder .vfd; die Disketten einzeln oder alle auf einmal auswählen; ein Ordner, der nur Disketten-Abbilder enthält, gilt als ein Disketten-Satz.%n- Laufwerk: die CD in einem CD-/DVD-Laufwerk oder ein eingebundenes Abbild.%nQuellen lassen sich kombinieren, z. B. eine installierte Kopie mit dem CD-Abbild oder die CD plus die Diskettenversion für ihre zwei zusätzlichen Karten.
en.AddFolder=Add &folder...
de.AddFolder=&Ordner...
en.AddImage=Add &image file...
de.AddImage=&Abbild-Datei...
en.AddDrive=Add &drive
de.AddDrive=&Laufwerk
en.RemoveSource=&Remove
de.RemoveSource=&Entfernen
en.BrowseFolderPrompt=Choose the folder of the installed game or of the floppy version:
de.BrowseFolderPrompt=Den Ordner des installierten Spiels oder der Diskettenversion wählen:
en.ImageFilter=CD and floppy images (*.iso, *.cue, *.bin, *.mds, *.mdf, *.ccd, *.img, *.ima, *.vfd)|*.iso;*.cue;*.bin;*.mds;*.mdf;*.ccd;*.img;*.ima;*.vfd|All files|*.*
de.ImageFilter=CD- und Disketten-Abbilder (*.iso, *.cue, *.bin, *.mds, *.mdf, *.ccd, *.img, *.ima, *.vfd)|*.iso;*.cue;*.bin;*.mds;*.mdf;*.ccd;*.img;*.ima;*.vfd|Alle Dateien|*.*
en.NoDrive=No CD/DVD drive with a disc was found. Insert the CD (or mount the image) and try again, or add an image file or a folder.
de.NoDrive=Kein CD-/DVD-Laufwerk mit eingelegter Disc gefunden. Die CD einlegen (oder das Abbild einbinden) und erneut versuchen, oder eine Abbild-Datei oder einen Ordner hinzufügen.
en.AlreadyImported=A game is already imported in %1. Add sources only to import another edition or to repair the import; the list may stay empty.
de.AlreadyImported=In %1 ist bereits ein Spiel importiert. Quellen nur hinzufügen, um eine weitere Ausgabe zu importieren oder den Import zu reparieren; die Liste darf leer bleiben.
en.SkipImportConfirm=No source was added. Install without importing the game data?%n%nOpenA4 then asks for your copy of the game on its first start.
de.SkipImportConfirm=Es wurde keine Quelle hinzugefügt. Ohne Import der Spieldaten installieren?%n%nOpenA4 fragt dann beim ersten Start nach der eigenen Kopie des Spiels.
; Check
en.ProbeCaption=Checking the game sources
de.ProbeCaption=Spielquellen werden geprüft
en.ProbeDescription=Please wait while setup checks the files of your copy.
de.ProbeDescription=Bitte warten, das Setup prüft die Dateien Ihrer Kopie.
en.ProbeSourceN=Checking source %1 of %2: %3
de.ProbeSourceN=Quelle %1 von %2 wird geprüft: %3
en.CheckCaption=Check result
de.CheckCaption=Ergebnis der Prüfung
en.CheckDescription=What setup found in your sources.
de.CheckDescription=Was das Setup in Ihren Quellen gefunden hat.
en.CheckUsable=Will be imported:
de.CheckUsable=Wird importiert:
en.CheckSkipped=Will be skipped:
de.CheckSkipped=Wird übersprungen:
en.CheckEdition=%1 %2 version: %3
de.CheckEdition=%1 %2-Version: %3
en.CheckExeMatch=recognised by its game program
de.CheckExeMatch=am Spielprogramm erkannt
en.CheckClosest=closest match (the game program is modified or unknown; the other files are checked one by one)
de.CheckClosest=ähnlichste Ausgabe (das Spielprogramm ist verändert oder unbekannt; die übrigen Dateien werden einzeln geprüft)
en.CheckInstalled=installed copy
de.CheckInstalled=installierte Kopie
en.CheckImage=CD image
de.CheckImage=CD-Abbild
en.CheckFloppy=floppy disk set, %1 disk(s)
de.CheckFloppy=Disketten-Satz, %1 Diskette(n)
en.CheckFolder=folder or drive
de.CheckFolder=Ordner oder Laufwerk
en.CheckNotKnown=Not a known edition of the game.
de.CheckNotKnown=Keine bekannte Ausgabe des Spiels.
en.CheckUnreadable=Cannot be read: %1
de.CheckUnreadable=Nicht lesbar: %1
en.CheckExeOnly=This edition is recognised, but OpenA4 cannot import it yet (its file list is not recorded).
de.CheckExeOnly=Diese Ausgabe wird erkannt, OpenA4 kann sie aber noch nicht importieren (ihre Dateiliste fehlt noch).
en.CheckIncomplete=Incomplete: %1 needed file(s) are missing or different in every source (%2). An installed CD version needs the CD or its image as a second source.
de.CheckIncomplete=Unvollständig: %1 benötigte Datei(en) fehlen oder weichen in jeder Quelle ab (%2). Eine installierte CD-Version braucht die CD oder ihr Abbild als zweite Quelle.
en.CheckAudio=CD music: %1 tracks, converted to FLAC (lossless).
de.CheckAudio=CD-Musik: %1 Titel, werden nach FLAC (verlustfrei) umgewandelt.
en.CheckAudioOther=CD music: taken from %1 (same edition).
de.CheckAudioOther=CD-Musik: wird aus %1 übernommen (gleiche Version).
en.CheckNoAudio=CD music: cannot be read from a drive or folder; add the CD image to get it. The game still plays without it.
de.CheckNoAudio=CD-Musik: kann nicht von Laufwerk oder Ordner gelesen werden; dafür das CD-Abbild hinzufügen. Das Spiel läuft auch ohne.
en.CheckSummaryOK=%1 edition(s) will be imported. Sources marked "will be skipped" are left out.
de.CheckSummaryOK=%1 Ausgabe(n) werden importiert. Als "wird übersprungen" markierte Quellen bleiben unberücksichtigt.
en.CheckNothing=Nothing in the list can be imported. Go back and add your copy of the game, or remove every source to install without importing.
de.CheckNothing=Nichts in der Liste kann importiert werden. Zurückgehen und die eigene Kopie des Spiels hinzufügen, oder alle Quellen entfernen, um ohne Import zu installieren.
en.CheckFailed=The check could not run: %1
de.CheckFailed=Die Prüfung konnte nicht laufen: %1
en.LangDe=German
de.LangDe=Deutsche
en.LangEn=English
de.LangEn=Englische
en.LangFr=French
de.LangFr=Französische
en.MediumCd=CD
de.MediumCd=CD
en.MediumFloppy=floppy
de.MediumFloppy=Disketten
; Ready page (summary)
en.ReadyMode=Mode:
de.ReadyMode=Modus:
en.ReadyNormal=Normal installation (Start-menu entries, uninstaller)
de.ReadyNormal=Normale Installation (Startmenü-Einträge, Deinstallation)
en.ReadyPortable=Portable (everything in the program folder, no uninstaller)
de.ReadyPortable=Portabel (alles im Programmordner, ohne Deinstallation)
en.ReadyUserDir=Saves, settings and game data: %1
de.ReadyUserDir=Spielstände, Einstellungen und Spieldaten: %1
en.ReadyGame=Game data:
de.ReadyGame=Spieldaten:
en.ReadyImport=Import %1: %2 files (about %3 MB), %4 map(s)
de.ReadyImport=%1 importieren: %2 Dateien (etwa %3 MB), %4 Karte(n)
en.ReadyFlac=Convert the CD music (%1 tracks) to FLAC (lossless)
de.ReadyFlac=CD-Musik (%1 Titel) nach FLAC (verlustfrei) umwandeln
en.ReadyNoFlac=CD music: not imported (no CD image among the sources)
de.ReadyNoFlac=CD-Musik: wird nicht importiert (kein CD-Abbild unter den Quellen)
en.ReadyFrom=from %1
de.ReadyFrom=aus %1
en.ReadyTarget=Every file is copied and verified into %1
de.ReadyTarget=Jede Datei wird kopiert und geprüft, nach %1
en.ReadyNoImport=No import now: OpenA4 asks for your copy of the game on its first start.
de.ReadyNoImport=Jetzt kein Import: OpenA4 fragt beim ersten Start nach der eigenen Kopie des Spiels.
en.ReadyKeep=Saves, settings and already imported data are kept (also when uninstalling).
de.ReadyKeep=Spielstände, Einstellungen und bereits importierte Daten bleiben erhalten (auch beim Deinstallieren).
; Install
en.StageStart=Importing the game data...
de.StageStart=Spieldaten werden importiert...
en.StageHash=Checking the game files...
de.StageHash=Spieldateien werden geprüft...
en.StageCopy=Copying and verifying the game files...
de.StageCopy=Spieldateien werden kopiert und geprüft...
en.StageAudio=Converting the CD music to FLAC...
de.StageAudio=CD-Musik wird nach FLAC umgewandelt...
en.ImportOK=The game data was imported: %1. %2 maps are available.
de.ImportOK=Die Spieldaten wurden importiert: %1. %2 Karten stehen zur Wahl.
en.ImportFailed=The game data could not be imported: %1%nOpenA4 asks for your copy again on its first start.
de.ImportFailed=Die Spieldaten konnten nicht importiert werden: %1%nOpenA4 fragt beim ersten Start erneut nach der eigenen Kopie.
en.ImportCannotStart=openA4-cli could not be started: %1
de.ImportCannotStart=openA4-cli konnte nicht gestartet werden: %1
en.LogWritten=Setup log: %1
de.LogWritten=Setup-Protokoll: %1

[Tasks]
Name: "desktopicon"; Description: "{cm:DesktopTask}"; Flags: unchecked
Name: "portable"; Description: "{cm:PortableTask}"; Flags: unchecked

[Files]
; First in the list: the check page extracts openA4-cli and its runtime DLLs to {tmp} before installing (solid archive)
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
const
  DRIVE_CDROM = 5;

type
  TProbeSource = record
    Path, Kind, Error, Edition, Name, Language, Medium: String;
    Disks: Integer;
    ExeMatch, Installed, ExeOnly, Audio, Usable, Seen: Boolean;
  end;
  TProbeEdition = record
    Id, Name, Language, Medium, MissingFiles: String;
    Complete, AudioUnavailable: Boolean;
    Files, MB, Maps, AudioTracks, Missing: Integer;
  end;

var
  LangCombo: TNewComboBox;
  Restarting: Boolean;
  SourcesPage, CheckPage: TWizardPage;
  SourceList: TNewListBox;
  CheckMemo: TNewMemo;
  CheckSummary: TNewStaticText;
  ProbePage: TOutputProgressWizardPage;
  ProbeSources: array of TProbeSource;
  ProbeEditions: array of TProbeEdition;
  ProbeIndex, ProbeCount: Integer;
  ProbeStatus, ProbeMessage: String;
  ImportSources: TStringList;
  ImportAttempted: Boolean;
  ImportExitCode, ImportMaps: Integer;
  ImportStatus, ImportMessage, ImportedNow: String;
  CliLogText: AnsiString;
  CombinedLogPath: String;

function GetDriveType(lpRootPathName: String): Cardinal; external 'GetDriveTypeW@kernel32.dll stdcall';

{ ---- helpers ---------------------------------------------------------------------------------------------------- }

function IsUnder(const Dir, Root: String): Boolean;
begin
  Result := (Root <> '') and (Pos(Lowercase(AddBackslash(Root)), Lowercase(AddBackslash(Dir))) = 1);
end;

{ One command-line argument; a trailing backslash is doubled inside quotes so it does not escape the quote. }
function QuoteArg(const S: String): String;
begin
  if (S <> '') and (Pos(' ', S) = 0) and (Pos('"', S) = 0) then
    Result := S
  else if (S <> '') and (S[Length(S)] = '\') then
    Result := '"' + S + '\"'
  else
    Result := '"' + S + '"';
end;

{ The importer's target: <user dir>\data like the game (ADR 0012), <app>\userdata\data in portable mode. }
function DataDir: String;
begin
  if WizardIsTaskSelected('portable') then
    Result := AddBackslash(WizardDirValue) + 'userdata\data'
  else
    Result := ExpandConstant('{userappdata}\OpenA4\data');
end;

{ The value of "key":"..." in one line of `openA4-cli --json-progress` output (flat objects only). }
function JsonString(const Line, Key: String): String;
var
  I: Integer;
  C: String;
begin
  Result := '';
  I := Pos('"' + Key + '":"', Line);
  if I = 0 then
    Exit;
  I := I + Length(Key) + 4;
  while I <= Length(Line) do
  begin
    C := Copy(Line, I, 1);
    if C = '"' then
      Break;
    if (C = '\') and (I < Length(Line)) then
    begin
      I := I + 1;
      C := Copy(Line, I, 1);
      if C = 'n' then C := #10
      else if C = 't' then C := #9
      else if C = 'r' then C := #13
      else if C = 'u' then
      begin
        C := Chr(StrToIntDef('$' + Copy(Line, I + 1, 4), 63));
        I := I + 4;
      end;
    end;
    Result := Result + C;
    I := I + 1;
  end;
end;

function JsonInt64(const Line, Key: String): Int64;
var
  I, J: Integer;
begin
  Result := 0;
  I := Pos('"' + Key + '":', Line);
  if I = 0 then
    Exit;
  I := I + Length(Key) + 3;
  J := I;
  while (J <= Length(Line)) and (Pos(Copy(Line, J, 1), '-0123456789') > 0) do
    J := J + 1;
  Result := StrToInt64Def(Copy(Line, I, J - I), 0);
end;

function JsonInt(const Line, Key: String): Integer;
begin
  Result := Integer(JsonInt64(Line, Key));
end;

function JsonBool(const Line, Key: String): Boolean;
begin
  Result := Pos('"' + Key + '":true', Line) > 0;
end;

function JsonType(const Line: String): String;
begin
  if Copy(Line, 1, 1) = '{' then
    Result := JsonString(Line, 'type')
  else
    Result := '';
end;

function LanguageName(const Code: String): String;
begin
  if Code = 'de' then Result := CustomMessage('LangDe')
  else if Code = 'en' then Result := CustomMessage('LangEn')
  else if Code = 'fr' then Result := CustomMessage('LangFr')
  else Result := Code;
end;

function MediumName(const Medium: String): String;
begin
  if Medium = 'floppy' then Result := CustomMessage('MediumFloppy') else Result := CustomMessage('MediumCd');
end;

function EditionName(const Id: String): String;
var
  I: Integer;
begin
  Result := Id;
  for I := 0 to GetArrayLength(ProbeEditions) - 1 do
    if ProbeEditions[I].Id = Id then
      Result := ProbeEditions[I].Name;
end;

{ Log lines of openA4-cli that are not JSON: warnings and errors go to the setup log (the rest is in its own log). }
procedure LogCliText(const S: String);
begin
  if (Pos('WARN', S) > 0) or (Pos('ERROR', S) > 0) or (Pos('FATAL', S) > 0) or (Pos('usage', S) > 0) then
    Log('openA4-cli: ' + S);
end;

{ Reads a whole file that another writer may still hold open (setup's own log): share mode "deny none". }
function ReadSharedFile(const FileName: String; var Text: AnsiString): Boolean;
var
  Stream: TFileStream;
  Size: Longint;
begin
  Result := False;
  Text := '';
  if (FileName = '') or not FileExists(FileName) then
    Exit;
  try
    Stream := TFileStream.Create(FileName, $0040);  { fmOpenRead or fmShareDenyNone }
    try
      Size := Stream.Size;
      SetLength(Text, Size);
      if Size > 0 then
        Stream.ReadBuffer(Text, Size);
      Result := True;
    finally
      Stream.Free;
    end;
  except
    Log('cannot read ' + FileName + ': ' + GetExceptionMessage);
  end;
end;

procedure AppendCliLog(const Title, FileName: String);
var
  Text: AnsiString;
begin
  if ReadSharedFile(FileName, Text) then
    CliLogText := CliLogText + #13#10 + '==== ' + Title + ' (' + FileName + ') ====' + #13#10 + Text;
end;

{ ---- welcome page: description, project link, language ------------------------------------------------------ }

procedure ProjectLinkClick(Sender: TObject; const Link: String; LinkType: TSysLinkType);
var
  ErrorCode: Integer;
begin
  ShellExecAsOriginalUser('open', Link, '', '', SW_SHOWNORMAL, ewNoWait, ErrorCode);
end;

function IsSetupInternalParam(const P: String): Boolean;
var
  U: String;
begin
  U := Uppercase(P);
  Result := (Pos('/SL5=', U) = 1) or (Pos('/SPAWNWND=', U) = 1) or (Pos('/NOTIFYWND=', U) = 1) or
            (Pos('/DEBUGWND=', U) = 1) or (Pos('/LANG=', U) = 1) or (U = '/ALLUSERS') or (U = '/CURRENTUSER');
end;

{ Inno Setup cannot change the language of a running wizard: start setup again with /LANG and close this one.
  cmd's "start" runs it, because Exec refuses to start setup itself before the installation. }
procedure LanguageChange(Sender: TObject);
var
  Lang, Params: String;
  I, Code: Integer;
begin
  if LangCombo.ItemIndex = 1 then Lang := 'de' else Lang := 'en';
  { the list may report a change more than once (keyboard in an open list): restart only once }
  if Restarting or (Lang = ActiveLanguage) then
    Exit;
  Params := '/LANG=' + Lang;
  if IsAdminInstallMode then Params := Params + ' /ALLUSERS' else Params := Params + ' /CURRENTUSER';
  for I := 1 to ParamCount do
    if not IsSetupInternalParam(ParamStr(I)) then
      Params := Params + ' ' + QuoteArg(ParamStr(I));
  Log('restarting setup in language ' + Lang + ': ' + ExpandConstant('{srcexe}') + ' ' + Params);
  if Exec(ExpandConstant('{cmd}'), '/C start "" ' + QuoteArg(ExpandConstant('{srcexe}')) + ' ' + Params, '',
          SW_HIDE, ewNoWait, Code) then
  begin
    Restarting := True;
    WizardForm.Close;
  end
  else
  begin
    MsgBox(FmtMessage(CustomMessage('LanguageRestartFailed'), [SysErrorMessage(Code)]), mbError, MB_OK);
    if ActiveLanguage = 'de' then LangCombo.ItemIndex := 1 else LangCombo.ItemIndex := 0;
  end;
end;

procedure CreateWelcomeControls;
var
  Page: TNewNotebookPage;
  Link: TNewLinkLabel;
  LangLabel: TNewStaticText;
  Top: Integer;
begin
  Page := WizardForm.WelcomePage;
  WizardForm.WelcomeLabel2.Caption := CustomMessage('WelcomeText');
  WizardForm.AdjustLabelHeight(WizardForm.WelcomeLabel2);
  Top := WizardForm.WelcomeLabel2.Top + WizardForm.WelcomeLabel2.Height + ScaleY(12);

  Link := TNewLinkLabel.Create(WizardForm);
  Link.AutoSize := False;
  Link.Left := WizardForm.WelcomeLabel2.Left;
  Link.Top := Top;
  Link.Width := WizardForm.WelcomeLabel2.Width;
  Link.Caption := CustomMessage('WelcomeProject');
  Link.OnLinkClick := @ProjectLinkClick;
  Link.Parent := Page;
  WizardForm.AdjustLinkLabelHeight(Link);
  Top := Link.Top + Link.Height + ScaleY(16);

  LangLabel := TNewStaticText.Create(WizardForm);
  LangLabel.Left := WizardForm.WelcomeLabel2.Left;
  LangLabel.Top := Top + ScaleY(3);
  LangLabel.Caption := CustomMessage('LanguageLabel');
  LangLabel.Parent := Page;

  LangCombo := TNewComboBox.Create(WizardForm);
  LangCombo.Style := csDropDownList;
  LangCombo.Left := LangLabel.Left + LangLabel.Width + ScaleX(8);
  LangCombo.Top := Top;
  LangCombo.Width := ScaleX(140);
  LangCombo.Parent := Page;
  LangCombo.Items.Add('English');
  LangCombo.Items.Add('Deutsch');
  if ActiveLanguage = 'de' then LangCombo.ItemIndex := 1 else LangCombo.ItemIndex := 0;
  LangCombo.OnChange := @LanguageChange;
end;

{ ---- game sources page ------------------------------------------------------------------------------------------ }

procedure AddSource(const Path: String);
var
  I: Integer;
begin
  if Trim(Path) = '' then
    Exit;
  for I := 0 to SourceList.Items.Count - 1 do
    if CompareText(SourceList.Items[I], Path) = 0 then
      Exit;
  SourceList.Items.Add(Path);
  SourceList.ItemIndex := SourceList.Items.Count - 1;
end;

procedure AddFolderClick(Sender: TObject);
var
  Dir: String;
begin
  Dir := '';
  if BrowseForFolder(CustomMessage('BrowseFolderPrompt'), Dir, False) then
    AddSource(Dir);
end;

procedure AddImageClick(Sender: TObject);
var
  FileName: String;
begin
  FileName := '';
  if GetOpenFileName('', FileName, '', CustomMessage('ImageFilter'), 'iso') then
    AddSource(FileName);
end;

{ Every CD/DVD drive with a readable disc (mounted images are drives too). }
procedure AddDriveClick(Sender: TObject);
var
  C: Integer;
  Root: String;
  Found: Boolean;
begin
  Found := False;
  for C := Ord('C') to Ord('Z') do
  begin
    Root := Chr(C) + ':\';
    if (GetDriveType(Root) = DRIVE_CDROM) and DirExists(Root) then
    begin
      AddSource(Root);
      Found := True;
    end;
  end;
  if not Found then
    MsgBox(CustomMessage('NoDrive'), mbInformation, MB_OK);
end;

procedure RemoveSourceClick(Sender: TObject);
var
  I: Integer;
begin
  I := SourceList.ItemIndex;
  if I < 0 then
    Exit;
  SourceList.Items.Delete(I);
  if I >= SourceList.Items.Count then I := SourceList.Items.Count - 1;
  SourceList.ItemIndex := I;
end;

function MakeButton(const Caption: String; Left, Top: Integer; Click: TNotifyEvent): TNewButton;
begin
  Result := TNewButton.Create(SourcesPage);
  Result.Caption := Caption;
  Result.Left := Left;
  Result.Top := Top;
  Result.Width := ScaleX(118);
  Result.Height := WizardForm.NextButton.Height;
  Result.OnClick := Click;
  Result.Parent := SourcesPage.Surface;
end;

function AlreadyImportedDir: String;
begin
  Result := ExpandConstant('{userappdata}\OpenA4\data');
  if not FileExists(Result + '\import.json') then
    Result := '';
end;

procedure CreateSourcesPage;
var
  Help, Note: TNewStaticText;
  ButtonLeft, Top: Integer;
  Param: String;
  Parts: TStringList;
  I: Integer;
begin
  SourcesPage := CreateCustomPage(wpLicense, CustomMessage('SourcesCaption'), CustomMessage('SourcesDescription'));
  Help := TNewStaticText.Create(SourcesPage);
  Help.AutoSize := False;
  Help.WordWrap := True;
  Help.Width := SourcesPage.SurfaceWidth;
  Help.Caption := CustomMessage('SourcesHelp');
  Help.Parent := SourcesPage.Surface;
  WizardForm.AdjustLabelHeight(Help);
  Top := Help.Top + Help.Height + ScaleY(8);

  ButtonLeft := SourcesPage.SurfaceWidth - ScaleX(118);
  SourceList := TNewListBox.Create(SourcesPage);
  SourceList.Top := Top;
  SourceList.Width := ButtonLeft - ScaleX(8);
  SourceList.Height := SourcesPage.SurfaceHeight - Top - ScaleY(4);
  SourceList.Parent := SourcesPage.Surface;
  MakeButton(CustomMessage('AddFolder'), ButtonLeft, Top, @AddFolderClick);
  MakeButton(CustomMessage('AddImage'), ButtonLeft, Top + ScaleY(30), @AddImageClick);
  MakeButton(CustomMessage('AddDrive'), ButtonLeft, Top + ScaleY(60), @AddDriveClick);
  MakeButton(CustomMessage('RemoveSource'), ButtonLeft, Top + ScaleY(98), @RemoveSourceClick);

  if AlreadyImportedDir <> '' then
  begin
    Note := TNewStaticText.Create(SourcesPage);
    Note.AutoSize := False;
    Note.WordWrap := True;
    Note.Width := SourceList.Width;
    Note.Caption := FmtMessage(CustomMessage('AlreadyImported'), [AlreadyImportedDir]);
    Note.Parent := SourcesPage.Surface;
    WizardForm.AdjustLabelHeight(Note);
    SourceList.Height := SourceList.Height - Note.Height - ScaleY(6);
    Note.Top := SourceList.Top + SourceList.Height + ScaleY(6);
  end;

  { /SOURCES="a;b" fills the list (and is what an unattended setup imports) }
  Param := ExpandConstant('{param:SOURCES|}');
  if Param <> '' then
  begin
    Parts := TStringList.Create;
    try
      Parts.Delimiter := ';';
      Parts.StrictDelimiter := True;
      Parts.DelimitedText := Param;
      for I := 0 to Parts.Count - 1 do
        AddSource(Trim(Parts[I]));
    finally
      Parts.Free;
    end;
  end;
end;

{ ---- check page: `openA4-cli import --probe` -------------------------------------------------------------------- }

procedure ProbeOnLog(const S: String; const Error, FirstLine: Boolean);
var
  T: String;
  I, N: Integer;
begin
  if Error then
  begin
    Log('probe output: ' + S);
    Exit;
  end;
  T := JsonType(S);
  if T = '' then
  begin
    LogCliText(S);
    Exit;
  end;
  if T = 'progress' then
  begin
    if (ProbeIndex >= 0) and (ProbeIndex < ProbeCount) then
      ProbePage.SetText(FmtMessage(CustomMessage('ProbeSourceN'), [IntToStr(ProbeIndex + 1),
                          IntToStr(ProbeCount), SourceList.Items[ProbeIndex]]), JsonString(S, 'item'));
    { one bar over all sources }
    if ProbeIndex >= 0 then
      ProbePage.SetProgress(ProbeIndex * 100 + JsonInt(S, 'percent'), ProbeCount * 100);
    Exit;
  end;
  Log('probe: ' + S);
  if T = 'probe_start' then
  begin
    ProbeIndex := JsonInt(S, 'index');
    ProbePage.SetProgress(ProbeIndex * 100, ProbeCount * 100);
  end
  else if T = 'probe_source' then
  begin
    I := JsonInt(S, 'index');
    if (I >= 0) and (I < GetArrayLength(ProbeSources)) then
    begin
      ProbeSources[I].Seen := True;
      ProbeSources[I].Kind := JsonString(S, 'source_type');
      ProbeSources[I].Disks := JsonInt(S, 'disks');
      ProbeSources[I].Error := JsonString(S, 'error');
      ProbeSources[I].Edition := JsonString(S, 'edition');
      ProbeSources[I].Name := JsonString(S, 'name');
      ProbeSources[I].Language := JsonString(S, 'language');
      ProbeSources[I].Medium := JsonString(S, 'medium');
      ProbeSources[I].ExeMatch := JsonBool(S, 'exe_match');
      ProbeSources[I].Installed := JsonBool(S, 'installed_layout');
      ProbeSources[I].ExeOnly := JsonBool(S, 'exe_only');
      ProbeSources[I].Audio := JsonBool(S, 'audio');
      ProbeSources[I].Usable := JsonBool(S, 'usable');
    end;
  end
  else if T = 'probe_edition' then
  begin
    N := GetArrayLength(ProbeEditions);
    SetArrayLength(ProbeEditions, N + 1);
    ProbeEditions[N].Id := JsonString(S, 'edition');
    ProbeEditions[N].Name := JsonString(S, 'name');
    ProbeEditions[N].Language := JsonString(S, 'language');
    ProbeEditions[N].Medium := JsonString(S, 'medium');
    ProbeEditions[N].Complete := JsonBool(S, 'complete');
    ProbeEditions[N].AudioUnavailable := JsonBool(S, 'audio_unavailable');
    ProbeEditions[N].Files := JsonInt(S, 'files');
    ProbeEditions[N].MB := Integer((JsonInt64(S, 'bytes') + 1048575) div 1048576);  { rounded up: never "0 MB" }
    ProbeEditions[N].Maps := JsonInt(S, 'maps');
    ProbeEditions[N].AudioTracks := JsonInt(S, 'audio_tracks');
    ProbeEditions[N].Missing := JsonInt(S, 'missing');
    ProbeEditions[N].MissingFiles := JsonString(S, 'missing_files');
  end
  else if T = 'result' then
  begin
    ProbeStatus := JsonString(S, 'status');
    ProbeMessage := JsonString(S, 'message');
  end;
end;

function FindEdition(const Id: String): Integer;
var
  I: Integer;
begin
  Result := -1;
  for I := 0 to GetArrayLength(ProbeEditions) - 1 do
    if ProbeEditions[I].Id = Id then
      Result := I;
end;

{ A floppy source after the first one: another disk (or disk folder) of the same set. }
function IsFloppyFollower(Index: Integer): Boolean;
var
  I: Integer;
begin
  Result := False;
  if ProbeSources[Index].Kind <> 'floppy' then Exit;
  for I := 0 to Index - 1 do
    if ProbeSources[I].Kind = 'floppy' then Result := True;
end;

{ The source whose image provides the CD music of an edition. }
function AudioSourceOf(const Edition: String): String;
var
  I: Integer;
begin
  Result := '';
  for I := 0 to GetArrayLength(ProbeSources) - 1 do
    if (ProbeSources[I].Edition = Edition) and ProbeSources[I].Audio then
      Result := ProbeSources[I].Path;
end;

procedure FillCheckPage;
var
  Text, Line: String;
  I, E, Usable: Integer;
begin
  Text := '';
  Usable := 0;
  for I := 0 to GetArrayLength(ProbeSources) - 1 do
  begin
    { the disks of a floppy set are one source: listed once, under the first disk }
    if IsFloppyFollower(I) then Continue;
    if ProbeSources[I].Usable then
    begin
      Text := Text + CustomMessage('CheckUsable') + ' ' + ProbeSources[I].Path + #13#10;
      Usable := Usable + 1;
    end
    else
      Text := Text + CustomMessage('CheckSkipped') + ' ' + ProbeSources[I].Path + #13#10;
    if ProbeSources[I].Error <> '' then
      Line := FmtMessage(CustomMessage('CheckUnreadable'), [ProbeSources[I].Error])
    else if ProbeSources[I].Edition = '' then
      Line := CustomMessage('CheckNotKnown')
    else
    begin
      Line := FmtMessage(CustomMessage('CheckEdition'), [LanguageName(ProbeSources[I].Language),
                         MediumName(ProbeSources[I].Medium), ProbeSources[I].Name]);
      if ProbeSources[I].Kind = 'image' then Line := Line + '; ' + CustomMessage('CheckImage')
      else if ProbeSources[I].Kind = 'floppy' then Line := Line + '; ' + FmtMessage(CustomMessage('CheckFloppy'), [IntToStr(ProbeSources[I].Disks)])
      else if ProbeSources[I].Installed then Line := Line + '; ' + CustomMessage('CheckInstalled')
      else Line := Line + '; ' + CustomMessage('CheckFolder');
      if ProbeSources[I].ExeMatch then Line := Line + '; ' + CustomMessage('CheckExeMatch')
      else Line := Line + '; ' + CustomMessage('CheckClosest');
      if ProbeSources[I].ExeOnly then
        Line := Line + #13#10 + '    ' + CustomMessage('CheckExeOnly')
      else
      begin
        E := FindEdition(ProbeSources[I].Edition);
        if E >= 0 then
        begin
          if not ProbeEditions[E].Complete then
            Line := Line + #13#10 + '    ' + FmtMessage(CustomMessage('CheckIncomplete'), [
                    IntToStr(ProbeEditions[E].Missing), ProbeEditions[E].MissingFiles])
          else if ProbeSources[I].Audio then
            Line := Line + #13#10 + '    ' +
                    FmtMessage(CustomMessage('CheckAudio'), [IntToStr(ProbeEditions[E].AudioTracks)])
          else if (ProbeEditions[E].AudioTracks > 0) and (ProbeSources[I].Kind = 'image') then
            Line := Line + #13#10 + '    ' +
                    FmtMessage(CustomMessage('CheckAudioOther'), [AudioSourceOf(ProbeSources[I].Edition)])
          else if ProbeEditions[E].AudioUnavailable then
            Line := Line + #13#10 + '    ' + CustomMessage('CheckNoAudio');
        end;
      end;
    end;
    Text := Text + '    ' + Line + #13#10#13#10;
  end;
  CheckMemo.Text := Text;
  E := 0;
  for I := 0 to GetArrayLength(ProbeEditions) - 1 do
    if ProbeEditions[I].Complete then
      E := E + 1;
  if ProbeStatus = 'ok' then
    CheckSummary.Caption := FmtMessage(CustomMessage('CheckSummaryOK'), [IntToStr(E)])
  else if (ProbeStatus = '') and (ProbeMessage <> '') then
    CheckSummary.Caption := FmtMessage(CustomMessage('CheckFailed'), [ProbeMessage])
  else
    CheckSummary.Caption := CustomMessage('CheckNothing');
  WizardForm.AdjustLabelHeight(CheckSummary);
end;

{ Runs the probe on the listed sources with openA4-cli extracted from the setup (nothing is installed yet). }
procedure RunProbe;
var
  Cli, Params, LogFile, Editions: String;
  I, ResultCode: Integer;
begin
  ProbeCount := SourceList.Items.Count;
  SetArrayLength(ProbeSources, ProbeCount);
  SetArrayLength(ProbeEditions, 0);
  for I := 0 to ProbeCount - 1 do
  begin
    ProbeSources[I].Path := SourceList.Items[I];
    ProbeSources[I].Seen := False;
    ProbeSources[I].Usable := False;
    ProbeSources[I].Edition := '';
    ProbeSources[I].Error := '';
  end;
  ProbeIndex := -1;
  ProbeStatus := '';
  ProbeMessage := '';
  ProbePage.SetText(CustomMessage('ProbeDescription'), '');
  ProbePage.SetProgress(0, 100);
  ProbePage.Show;
  try
    try
      ExtractTemporaryFiles('{app}\openA4-cli.exe');
      try
        ExtractTemporaryFiles('{app}\*.dll');  { the MSVC runtime (InstallRequiredSystemLibraries) }
      except
        Log('no DLLs next to openA4-cli: ' + GetExceptionMessage);
      end;
      Cli := ExpandConstant('{tmp}') + '\{app}\openA4-cli.exe';
      LogFile := ExpandConstant('{tmp}\openA4-probe.log');
      Params := '--log-file ' + QuoteArg(LogFile) + ' import --probe --json-progress';
      for I := 0 to ProbeCount - 1 do
        Params := Params + ' --source ' + QuoteArg(SourceList.Items[I]);
      Editions := ExpandConstant('{param:EDITIONS|}');
      if Editions <> '' then
        Params := Params + ' --editions ' + QuoteArg(Editions);
      Log('probe: ' + Cli + ' ' + Params);
      if not ExecAndLogOutput(Cli, Params, ExpandConstant('{tmp}'), SW_SHOWNORMAL, ewWaitUntilTerminated,
                              ResultCode, @ProbeOnLog) then
        ProbeMessage := FmtMessage(CustomMessage('ImportCannotStart'), [SysErrorMessage(ResultCode)])
      else
        Log(Format('probe finished with exit code %d: %s %s', [ResultCode, ProbeStatus, ProbeMessage]));
      if (ProbeStatus = '') and (ProbeMessage = '') then
        ProbeMessage := Format('openA4-cli exit code %d', [ResultCode]);
    except
      ProbeStatus := '';
      ProbeMessage := GetExceptionMessage;
      Log('probe failed: ' + ProbeMessage);
    end;
  finally
    ProbePage.Hide;
  end;
  FillCheckPage;
end;

procedure CreateCheckPage;
begin
  CheckPage := CreateCustomPage(SourcesPage.ID, CustomMessage('CheckCaption'), CustomMessage('CheckDescription'));
  CheckSummary := TNewStaticText.Create(CheckPage);
  CheckSummary.AutoSize := False;
  CheckSummary.WordWrap := True;
  CheckSummary.Width := CheckPage.SurfaceWidth;
  CheckSummary.Font.Style := [fsBold];
  CheckSummary.Parent := CheckPage.Surface;
  CheckSummary.Caption := ' ';
  CheckMemo := TNewMemo.Create(CheckPage);
  CheckMemo.Top := ScaleY(40);
  CheckMemo.Width := CheckPage.SurfaceWidth;
  CheckMemo.Height := CheckPage.SurfaceHeight - ScaleY(40);
  CheckMemo.ReadOnly := True;
  CheckMemo.ScrollBars := ssVertical;
  CheckMemo.Parent := CheckPage.Surface;
  ProbePage := CreateOutputProgressPage(CustomMessage('ProbeCaption'), CustomMessage('ProbeDescription'));
end;

{ ---- install: `openA4-cli import --json-progress` ---------------------------------------------------------------- }

procedure ImportOnLog(const S: String; const Error, FirstLine: Boolean);
var
  T, Stage: String;
begin
  if Error then
  begin
    Log('import output: ' + S);
    Exit;
  end;
  T := JsonType(S);
  if T = '' then
  begin
    LogCliText(S);
    Exit;
  end;
  if T = 'progress' then
  begin
    Stage := JsonString(S, 'stage');
    if Stage = 'copy' then WizardForm.StatusLabel.Caption := CustomMessage('StageCopy')
    else if Stage = 'audio' then WizardForm.StatusLabel.Caption := CustomMessage('StageAudio')
    else WizardForm.StatusLabel.Caption := CustomMessage('StageHash');
    WizardForm.FilenameLabel.Caption := JsonString(S, 'item');
    WizardForm.ProgressGauge.Position := JsonInt(S, 'percent');
    Exit;
  end;
  if T = 'file' then
    Exit;  { one line per copied file: in the import log, not needed in the setup log }
  Log('import: ' + S);
  if T = 'result' then
  begin
    ImportStatus := JsonString(S, 'status');
    ImportMessage := JsonString(S, 'message');
    ImportMaps := JsonInt(S, 'maps');
  end
  else if T = 'edition_done' then
  begin
    if ImportedNow <> '' then ImportedNow := ImportedNow + ', ';
    ImportedNow := ImportedNow + EditionName(JsonString(S, 'edition'));
  end;
end;

procedure RunImport;
var
  Cli, Params, LogFile, Editions: String;
  I, ResultCode: Integer;
begin
  ImportAttempted := True;
  ImportStatus := '';
  ImportMessage := '';
  ImportedNow := '';
  WizardForm.StatusLabel.Caption := CustomMessage('StageStart');
  WizardForm.FilenameLabel.Caption := '';
  WizardForm.ProgressGauge.Min := 0;
  WizardForm.ProgressGauge.Max := 100;
  WizardForm.ProgressGauge.Position := 0;
  Cli := ExpandConstant('{app}\openA4-cli.exe');
  LogFile := ExpandConstant('{tmp}\openA4-import.log');
  Params := '--log-file ' + QuoteArg(LogFile) + ' import --json-progress --target ' + QuoteArg(DataDir);
  for I := 0 to ImportSources.Count - 1 do
    Params := Params + ' --source ' + QuoteArg(ImportSources[I]);
  Editions := ExpandConstant('{param:EDITIONS|}');
  if Editions <> '' then
    Params := Params + ' --editions ' + QuoteArg(Editions);
  Log('import: ' + Cli + ' ' + Params);
  try
    if ExecAndLogOutput(Cli, Params, ExpandConstant('{app}'), SW_SHOWNORMAL, ewWaitUntilTerminated, ResultCode,
                        @ImportOnLog) then
      ImportExitCode := ResultCode
    else
    begin
      ImportExitCode := 1;
      ImportMessage := FmtMessage(CustomMessage('ImportCannotStart'), [SysErrorMessage(ResultCode)]);
    end;
  except
    ImportExitCode := 1;
    ImportMessage := GetExceptionMessage;
  end;
  if (ImportExitCode <> 0) and (ImportMessage = '') then
    ImportMessage := Format('openA4-cli exit code %d', [ImportExitCode]);
  Log(Format('import finished with exit code %d: %s %s', [ImportExitCode, ImportStatus, ImportMessage]));
  AppendCliLog('probe log (openA4-cli)', ExpandConstant('{tmp}\openA4-probe.log'));
  AppendCliLog('import log (openA4-cli)', LogFile);
end;

function ImportResultText: String;
begin
  if ImportExitCode = 0 then
    Result := FmtMessage(CustomMessage('ImportOK'), [ImportedNow, IntToStr(ImportMaps)])
  else
    Result := FmtMessage(CustomMessage('ImportFailed'), [ImportMessage]);
end;

{ ---- log: setup log + openA4-cli logs in one file next to the setup, else in %TEMP% -------------------------------- }

function WriteCombinedLog: String;
var
  SetupLog, Text: AnsiString;
  Name: String;
begin
  Text := '';
  if ReadSharedFile(ExpandConstant('{log}'), SetupLog) then
    Text := SetupLog
  else
    Text := 'setup log ' + ExpandConstant('{log}') + ' could not be read' + #13#10;
  Text := Text + CliLogText;
  if CombinedLogPath <> '' then
  begin
    SaveStringToFile(CombinedLogPath, Text, False);
    Result := CombinedLogPath;
    Exit;
  end;
  Name := 'OpenA4-setup-' + GetDateTimeString('yyyy-mm-dd_hhnnss', '-', '-') + '.log';
  Result := AddBackslash(ExpandConstant('{src}')) + Name;
  if not SaveStringToFile(Result, Text, False) then
  begin
    Result := AddBackslash(GetTempDir) + Name;
    if not SaveStringToFile(Result, Text, False) then
      Result := ExpandConstant('{log}');
  end;
  CombinedLogPath := Result;
  Log('combined log: ' + Result);
end;

{ ---- event functions -------------------------------------------------------------------------------------------- }

procedure InitializeWizard;
begin
  ImportSources := TStringList.Create;
  CreateWelcomeControls;
  CreateSourcesPage;
  CreateCheckPage;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = CheckPage.ID) and (SourceList.Items.Count = 0);
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Dir: String;
  I: Integer;
begin
  Result := True;
  { Unattended: no questions, no probe; CurStepChanged imports /SOURCES as given }
  if WizardSilent and ((CurPageID = SourcesPage.ID) or (CurPageID = CheckPage.ID)) then
    Exit;
  if CurPageID = SourcesPage.ID then
  begin
    if SourceList.Items.Count = 0 then
      Result := (AlreadyImportedDir <> '') or
                (MsgBox(CustomMessage('SkipImportConfirm'), mbConfirmation, MB_YESNO) = IDYES)
    else
      RunProbe;
  end
  else if CurPageID = CheckPage.ID then
  begin
    Result := ProbeStatus = 'ok';
    if not Result then
      MsgBox(CheckSummary.Caption, mbError, MB_OK);
  end
  else if (CurPageID = wpSelectTasks) and WizardIsTaskSelected('portable') then
  begin
    Dir := WizardDirValue;
    if IsUnder(Dir, ExpandConstant('{commonpf64}')) or IsUnder(Dir, ExpandConstant('{commonpf32}')) or
       IsUnder(Dir, ExpandConstant('{win}')) then
    begin
      MsgBox(CustomMessage('PortableNotWritable'), mbError, MB_OK);
      Result := False;
    end;
  end;
  if Result and (CurPageID = CheckPage.ID) then
  begin
    ImportSources.Clear;
    for I := 0 to GetArrayLength(ProbeSources) - 1 do
      if ProbeSources[I].Usable then
        ImportSources.Add(ProbeSources[I].Path);
  end;
  if Result and (CurPageID = SourcesPage.ID) and (SourceList.Items.Count = 0) then
    ImportSources.Clear;
end;

procedure CancelButtonClick(CurPageID: Integer; var Cancel, Confirm: Boolean);
begin
  if Restarting then
    Confirm := False;
end;

function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo, MemoComponentsInfo,
  MemoGroupInfo, MemoTasksInfo: String): String;
var
  I, J: Integer;
  From: String;
begin
  { MemoDirInfo is empty when the folder page was skipped (an update keeps the previous folder) }
  Result := '';
  if MemoDirInfo <> '' then
    Result := MemoDirInfo + NewLine + NewLine;
  Result := Result + CustomMessage('ReadyMode') + NewLine + Space;
  if WizardIsTaskSelected('portable') then
    Result := Result + CustomMessage('ReadyPortable') + NewLine + Space +
              FmtMessage(CustomMessage('ReadyUserDir'), [AddBackslash(WizardDirValue) + 'userdata'])
  else
    Result := Result + CustomMessage('ReadyNormal') + NewLine + Space +
              FmtMessage(CustomMessage('ReadyUserDir'), [ExpandConstant('{userappdata}\OpenA4')]);
  Result := Result + NewLine + NewLine;
  if MemoTasksInfo <> '' then
    Result := Result + MemoTasksInfo + NewLine + NewLine;
  Result := Result + CustomMessage('ReadyGame') + NewLine;
  if ImportSources.Count = 0 then
    Result := Result + Space + CustomMessage('ReadyNoImport') + NewLine
  else
    for I := 0 to GetArrayLength(ProbeEditions) - 1 do
      if ProbeEditions[I].Complete then
      begin
        Result := Result + Space + FmtMessage(CustomMessage('ReadyImport'), [ProbeEditions[I].Name,
                  IntToStr(ProbeEditions[I].Files), IntToStr(ProbeEditions[I].MB), IntToStr(ProbeEditions[I].Maps)])
                  + NewLine;
        From := '';
        for J := 0 to GetArrayLength(ProbeSources) - 1 do
          if ProbeSources[J].Usable and (ProbeSources[J].Edition = ProbeEditions[I].Id) then
          begin
            if From <> '' then From := From + '; ';
            From := From + ProbeSources[J].Path;
          end;
        Result := Result + Space + Space + FmtMessage(CustomMessage('ReadyFrom'), [From]) + NewLine;
        if ProbeEditions[I].AudioTracks > 0 then
          Result := Result + Space + Space +
                    FmtMessage(CustomMessage('ReadyFlac'), [IntToStr(ProbeEditions[I].AudioTracks)]) + NewLine
        else if ProbeEditions[I].AudioUnavailable then
          Result := Result + Space + Space + CustomMessage('ReadyNoFlac') + NewLine;
      end;
  if ImportSources.Count > 0 then
    Result := Result + Space + FmtMessage(CustomMessage('ReadyTarget'), [DataDir]) + NewLine;
  Result := Result + Space + CustomMessage('ReadyKeep');
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Param: String;
  Parts: TStringList;
  I: Integer;
begin
  if CurStep <> ssPostInstall then
    Exit;
  { Unattended: every /SOURCES entry is imported as given (the importer refuses unusable ones) }
  if WizardSilent then
  begin
    ImportSources.Clear;
    Param := ExpandConstant('{param:SOURCES|}');
    Parts := TStringList.Create;
    try
      Parts.Delimiter := ';';
      Parts.StrictDelimiter := True;
      Parts.DelimitedText := Param;
      for I := 0 to Parts.Count - 1 do
        if Trim(Parts[I]) <> '' then
          ImportSources.Add(Trim(Parts[I]));
    finally
      Parts.Free;
    end;
  end;
  if ImportSources.Count > 0 then
    RunImport
  else
    Log('no game sources given: the game imports on its first start');
  WriteCombinedLog;
end;

procedure CurPageChanged(CurPageID: Integer);
var
  Extra: String;
begin
  if CurPageID <> wpFinished then
    Exit;
  Extra := '';
  if ImportAttempted then
  begin
    Extra := ImportResultText;
    if (ImportExitCode = 0) and (WizardForm.RunList.Items.Count > 0) then
      WizardForm.RunList.ItemCaption[0] := CustomMessage('LaunchGameReady');
  end;
  if CombinedLogPath <> '' then
  begin
    if Extra <> '' then Extra := Extra + #13#10#13#10;
    Extra := Extra + FmtMessage(CustomMessage('LogWritten'), [CombinedLogPath]);
  end;
  if Extra = '' then
    Exit;
  WizardForm.FinishedLabel.Caption := WizardForm.FinishedLabel.Caption + #13#10#13#10 + Extra;
  WizardForm.AdjustLabelHeight(WizardForm.FinishedLabel);
  WizardForm.RunList.Top := WizardForm.FinishedLabel.Top + WizardForm.FinishedLabel.Height + ScaleY(12);
end;

function GetCustomSetupExitCode: Integer;
begin
  Result := 0;
  if ImportAttempted and (ImportExitCode <> 0) then
    Result := 10 + ImportExitCode;
end;

procedure DeinitializeSetup;
begin
  { Rewrite the combined log with the setup log's last lines (only once the installation ran) }
  if CombinedLogPath <> '' then
    WriteCombinedLog;
end;
