# Installing OpenA4 and importing the original game

OpenA4 ships no original game data. Every player imports their own copy of the original once; afterwards the game runs
from the imported copy only (no CD, no image). Decisions: ADR [0004](decisions/0004-installer-and-data-import.md)
(import), [0011](decisions/0011-editions-and-content.md) (editions), [0018](decisions/0018-installers.md) (packages,
first-run import).

## Installing

Released versions (from 1.0, latest 1.1) are on the [Releases page](https://github.com/kejoat/open-atrain4/releases/latest) ([release.md](release.md)); test builds come from
manual CI runs or a local build ([building.md](building.md#release-packages)).

- **Windows** (10/11, x64): run `OpenA4-<version>-setup-x64.exe`. It installs for the current user without
  administrator rights (or for all users), adds Start-menu entries *OpenA4* (Modern) and *OpenA4 Classic* (`--classic`, the original picture) and an uninstaller;
  the task *desktop shortcuts* adds both on the desktop. Classic is chosen per launch and never stored: from Modern the
  title's *Klass. starten* restarts into Classic, inside Classic only closing and starting *OpenA4* again leads back. The task *Portable mode* puts
  `portable.txt` next to the game instead: saves, settings and the imported game then stay in `userdata\` in the
  program folder (choose a writable folder, e.g. on a USB stick); no uninstaller, no Start-menu entry. The setup is
  not code-signed yet, so Windows SmartScreen may warn about an unknown publisher. The setup also imports the game
  data (below, *The Windows setup wizard*). Unattended:
  `OpenA4-<version>-setup-x64.exe /VERYSILENT /SUPPRESSMSGBOXES /CURRENTUSER [/DIR="..."] [/TASKS="portable"]
  [/SOURCES="D:\games\AIV.mds;C:\FLOPPY\A4"]`. Uninstalling keeps saves, settings and the imported game
  (`%APPDATA%\OpenA4`, or `userdata\` of a portable folder): the uninstaller never deletes them and does not ask;
  delete that folder by hand to remove them.
- **Linux** (x86_64, glibc 2.39 or newer: Ubuntu 24.04+, Debian 13, Fedora 40+, Arch):
  `chmod +x OpenA4-<version>-x86_64.AppImage` and run it (`--classic` starts Classic; the desktop entry has an
  *OpenA4 Classic* action where the desktop shows actions). `./OpenA4-<version>-x86_64.AppImage --cli <command>` runs
  `openA4-cli`.

Both packages contain the programs, `LICENSE`, `COMMERCIAL.md`, `THIRD_PARTY_NOTICES.md` and the licence texts of all
linked libraries (`licenses/`), and nothing of the original game.

## The Windows setup wizard

The Windows setup (Inno Setup, `packaging/windows/openA4.iss`, issue #172) is a normal windowed wizard, in English or
German (the Windows language; the welcome page switches it by restarting setup in the other language):

1. **Welcome**: what OpenA4 is, the project page, the maintainer (the project owner, kejoat), the language.
2. **Licence** (AGPL-3.0).
3. **Game sources**: a list with *Add folder* (an installed game or the files of the floppy version), *Add image
   file* (`.iso`, `.cue` + `.bin`, `.mds` + `.mdf`, `.ccd` + `.img`, or one floppy disk image `.ima`/`.img`/`.vfd` per
   disk), *Add drive* (every CD/DVD drive with a disc,
   mounted images included) and *Remove*. An empty list installs without importing (after a question; not asked when
   `%APPDATA%\OpenA4\data` already holds an import).
4. **Check**: `openA4-cli import --probe` runs on the list (extracted from the setup, nothing is installed yet) with a
   progress bar, then shows per source *will be imported* or *will be skipped* with the language, CD or floppy, the
   edition and build (recognised by the game program or closest match, installed copy, image), incomplete editions with
   the missing files, and whether the CD music is converted (the music is taken from one image per edition; another image of the same edition says "taken from <that source>", #300). *Next* is blocked while nothing is usable; unusable
   sources are left out of the import.
5. **Folder** and **tasks** (desktop shortcuts, portable mode), then the **summary** (Ready page): what is imported
   (files, size, maps, CD music to FLAC), from which sources, into which data folder, normal or portable.
6. **Install**: after the program files, `openA4-cli import --json-progress` imports the usable sources into the data
   folder of the chosen mode (`%APPDATA%\OpenA4\data` or `<folder>\userdata\data`) with the progress bar of the
   install page. The finish page says what was imported (editions, map count) or why it failed; the game then
   still offers its own import screen on the first start.

**Log:** setup always writes its log (`SetupLogging`); the importer writes its own log (`--log-file`). Both go into
one file `OpenA4-setup-<date>_<time>.log` next to the setup exe, or in `%TEMP%` when that folder is not writable; the
finish page names it. `/LOG=<file>` additionally keeps Inno Setup's own log there.

**Unattended:** `/SOURCES="<src>;<src>"` imports these sources after installing (with `/SILENT` or `/VERYSILENT`;
in the interactive wizard it fills the list). Unlike the wizard, every source must be usable, as with
`openA4-cli import`. Exit code 0 means installed (and imported, if sources were given); a failed import ends with
**10 + the importer's exit code** (11 error, 12 usage, 13 source not recognised, incomplete or modified); the
program is installed anyway and the game asks on its first start. `/EDITIONS=<folder>` passes extra edition
manifests (`--editions`, for tests with made-up editions).

In *all users* mode the import goes to the data folder of the account that runs the elevated setup, which is the
player's own unless another administrator's credentials were entered; otherwise the game imports on its first start.

## First start: the import screen

When the data folder holds no imported game (no setup import, or another platform), OpenA4 shows the import screen before the title screen (German or
English, following the system language; switchable at the top):

1. Add one or more sources: a detected **CD drive**, **Choose a CD image ...**, **Choose a game folder ...** (e.g. an
   installed game or a DOSBox drive C), or type a path. Sources can be combined, e.g. an installed copy plus the CD
   image (an installed CD edition lacks the maps, videos and music of the CD).
2. **Import**: the sources are identified and checked, the files copied and verified, the CD music converted to FLAC,
   with a progress bar per stage. **Cancel** stops it; verified files are kept and the next import continues.
3. The result: the imported editions, maps and music, or what is wrong (unknown source, missing or different files,
   an edition known by its EXE only) and what to do. **Start the game** opens the title screen.

The data folder is `<player data folder>/data`: `%APPDATA%\OpenA4\data` on Windows, `~/.local/share/OpenA4/data` on
Linux, `userdata/data` next to the program in portable mode. `openA4 --data <folder>` uses another folder (an imported
one or a plain game folder) and skips the import screen.

## Sources and editions

You need one supported edition of the original as a **source**:

- a CD image file: `.iso`, `.cue` (+ `.bin`), `.mds` (+ `.mdf`, Alcohol 120%), `.ccd` (+ `.img`, CloneCD). MDS/MDF and CUE/BIN both give the 12 music tracks, but not bit-identical audio: the two rips of the
  same CD are offset by 667 samples and cut the tracks differently (an MDS track includes the next track's pregap);
  the MDS rip matches the edition's reference hashes, the CUE/BIN rip only produces a "differs from the reference" warning;
- floppy disk images: `.ima`, `.img` or `.vfd` (raw FAT12, 720 KB / 1.44 MB), one per disk. Give every disk as its own
  `--source`, or one folder that holds only disk images (plus `.txt`/`.nfo`/`.diz` notes): all images in it are one disk set (#305). In the probe the disks of a set are one source (every member reports the same verdict and `disks`, the number of images in the set), and the wizard lists them as one entry: the images are read directly (read-only FAT12 reader, 8.3 names, subfolders), ordered by volume label
  then file name and merged into one tree, then detected and imported exactly like the folder with the copied files.
  `.img` is a floppy image unless a `.ccd` of the same name sits next to it (CloneCD). A damaged, truncated or
  non-FAT12 image is reported with its name and the reason; a file that sits on several disks is taken from the first.
  The disks of a floppy **installer** (`UNPAK.EXE` and `*.PAK` archives: the English v1.122 and German v1.06
  releases) are read as the folder the original installer leaves: OpenA4 unpacks the archives itself (an archive split
  over several disks is joined in disk order) and places the files like `PAKINST.BAT`
  ([`spec/formats/pak.md`](spec/formats/pak.md)); the same works for a folder with one sub folder per copied disk;
- the CD in a drive (`D:`) or a mounted image (the music cannot be read from a drive yet: use an image to get it);
- a folder that holds one CD image (a `.cue` with its `.bin` files, an `.mds` with its `.mdf`, a `.ccd` with its `.img`, or a lone `.iso`, plus notes such as `.txt`) is read as that image, music included (#343);
- a folder with the game files (an installed game such as `C:\INFOGRAM\A4`, or a floppy installation).

Supported editions (recognised by the SHA-256 of the game program `_.EXE`):

| Edition id | Edition | Import | Play |
|---|---|---|---|
| `de-cd` | A IV Network$, German CD (reference) | yes | yes |
| `us-cd-ceo` | C.E.O., US CD | yes | yes (alone, or adds its maps to `de-cd`) |
| `en-floppy-a` | A IV Network$, English floppy (build A) | yes | yes (alone, or adds Como and Vancouver to `de-cd`) |
| `us-ceo-netplay` | C.E.O., US standalone install with `NETPLAY.EXE` (#299) | yes (594 files; no CD music, no videos, one news picture) | yes (alone; its program file is read like `us-cd-ceo`) |
| `en-floppy-v1122` | A IV Network$, English floppy v1.122 (#298) | yes (556 files) | yes (alone, or adds Como and Vancouver to `de-cd`; the program is read like `en-floppy-a`) |
| `de-floppy-v106` | A IV Network$, German floppy v1.06 | yes (disk images, or an installed folder) | yes (alone, or adds its Como and Vancouver to `de-cd`; German money with the floppy rules, issue #302) |
| `fr-cd` | French CD | recognised only | no |

**Which editions play (issues #164, #174):** the game reads its map, rule and window tables, the mouse pointer and
some texts from `_.EXE`. They lie at other offsets in every build; OpenA4 knows the offsets of the German CD, the US CD
and the English and German floppy builds ([`spec/formats/exe-layouts.md`](spec/formats/exe-layouts.md), `formats::known_exes()`,
`world::is_supported_exe`). Any of those editions can be imported alone and played: the tables, own texts, day and
month names, vehicle names and the cursor then come from that edition's program file, the windows, messages and
pictures from its files, and so does the money scale: the builds scale prices in their code (US ×2/3, English floppy
×0.4 against the German DM values; the German floppy keeps DM) and Classic follows the edition that drives the game ([`spec/economy.md`](spec/economy.md)
17, issue #274). An import with none of these
(e.g. the French CD alone) succeeds, but the import screen notes that the game cannot be played with it alone, and
starting the game shows a message that names the edition and what to import (`app::unsupported_exe_message`) instead
of failing in the first table reader. The preferred edition (manifest `priority`: German CD 10, German floppy 15, US
CD 20, English floppy 40) drives the game with its program file and texts; the other imported editions add their maps.

Import without a window (scripts, sandbox tests; the import screen calls the same importer):

```
openA4 --import D:\games\AIV.mds                                          # into the player data folder, JSON result
openA4 --import cd.cue --import C:\FLOPPY\A4 [--no-audio] [--data <dir>]  # several editions at once
openA4-cli import --source D:\games\AIV.mds --target "%APPDATA%\OpenA4\data"
openA4-cli import --source cd.cue --source C:\FLOPPY\A4 --target data     # several editions at once
openA4-cli identify <source>                                              # only check what a source is
```

`openA4 --import` honours `--user-dir` and the portable mode and uses the exit codes of `openA4-cli import`
(below).

What happens: every source is identified and checked file by file first. If a source is unknown, incomplete or
modified, **nothing is copied** and the message lists the missing or different files. An installed copy alone is not
enough for a CD edition (maps, videos and music stay on the CD): give the CD or its image as a second `--source`.
Sources are only read, never changed. Everything runs offline.

Running the import again is safe: files that are already there and correct are kept (it only re-checks them), damaged
or missing ones are copied again, and an interrupted import continues where it stopped. Importing a second edition
adds its content: for example the English floppy brings the maps Como and Vancouver, which the CD editions lack. Add
it as a second source on the import screen (or a second `--import`), or import it later into the same data folder.

**In the game**, *Neues Spiel* lists the maps of every imported edition: those of the preferred edition (`primary`,
below) first, then the maps only the other editions have, each under the name in its own `AV.DAT` (German CD +
English floppy: the CD's ten, then COME and VANCOUVER). A map that another edition has too (the floppy's GOTEBORG,
CLEVELAND, CAYMAN ISLANDS) appears once, in the preferred edition's form. A map keeps the scenario number of its folder
in its own edition (Como 1, Vancouver 4, as the floppy release plays them); texts, rules and pictures come from the
preferred edition. **Second edition as text source:** with the menus in another language than the preferred edition
(Optionen > SPRACHE), the original windows, messages and speaker titles come from the first imported edition in that
language (manifest `language`), e.g. the English floppy or the US CD next to the German CD; nothing else changes
(ADR 0012, [ui.md 8.5](spec/ui.md)). More than ten entries make the list scroll (arrows and mouse wheel, [ui.md 5.4](spec/ui.md)).

## Command line reference

`openA4-cli import --source <src> [--source <src2> ...] --target <dir> [options]`

| Option | Meaning |
|---|---|
| `--silent` | no progress output; prints the result as one JSON document on stdout (for installers and scripts) |
| `--json-log <file>` | appends one JSON object per event (source identified, file copied/verified, audio track, result) |
| `--no-audio` | do not convert the CD audio |
| `--force` | copy and convert everything again, even what is already verified |
| `--flac-level 0-8` | FLAC compression level (default 8) |
| `--editions <dir>` | load extra or replacement edition manifests (`*.tsv`) from a folder |
| `--json-progress` | prints the events of `--json-log` plus `progress` lines on stdout, one JSON object per line, nothing else (the Windows setup reads them) |
| `--probe` | only identifies and checks the sources (no `--target`, nothing written), see below |

`openA4-cli import --probe --source <src> [--source ...] [--json-progress | --silent]` applies the importer's rules
without copying: per source the edition (id, name, language, CD or floppy), whether the EXE matched, installed copy,
the counts of ok/missing/different files, `disks` (floppy set size), CD music, and *usable* (its edition is complete with the other sources of
the same edition); per edition the files, size, map folders, audio tracks and the missing files. Unlike an import, an
unknown or unreadable source does not fail the probe: the exit code is 0 when at least one edition can be imported,
3 otherwise. The setup then imports only the usable sources.

`--json-progress` lines (flat objects): `progress` (`stage` = `hash` / `copy` / `audio`, `item`, `done`, `total`,
`percent` of the stage), the probe's `probe_start` (`index`, `source`), `probe_source` (`index`, `source`,
`source_type`, `error`, `edition`, `name`, `language`, `medium`, `exe_sha256`, `exe_match`, `installed_layout`,
`exe_only`, `ok`, `missing`, `different`, `audio`, `usable`) and `probe_edition` (`edition`, `name`, `language`,
`medium`, `complete`, `files`, `bytes`, `maps`, `audio_tracks`, `audio_unavailable`, `missing`, `missing_files`),
the import's `source`, `edition_start`, `file`, `audio`, `warning`, `edition_done`, and finally `result` (`status`,
`message`; for an import also `available`, `primary`, `music`, `maps` = number of distinct maps). Log lines go to
stderr.

Global options (`--log-level`, `--log-file`, `--crash-dir`) go before the command, see `openA4-cli --help`.

Exit codes of `import` and `identify`: **0** ok (identify: recognised and complete), **1** error (I/O, verification),
**2** usage error (bad arguments, target inside a source folder), **3** a source is not recognised, incomplete or
modified.

Debug helpers: `openA4-cli image tracks|ls|cat <image> [path] [--recursive] [--out <file>]` lists the tracks or the
ISO 9660 files of an image or extracts one file; `openA4-cli make-manifest` creates manifests (below).

## Data folder layout

```
<target>/import.json                          summary: editions, primary edition, music source, merged map list
<target>/editions/<id>/manifest.tsv           the manifest the files were verified against
<target>/editions/<id>/imported.tsv           import record: status, counts, FLAC hashes (used to resume/skip)
<target>/editions/<id>/files/<path>           verified copies, medium layout, upper-case names (HD/_.EXE, MAP01/AV.DAT)
<target>/editions/<id>/audio/trackNN.flac     CD-audio tracks 2..13, lossless
```

Each edition keeps its own copy in the layout of its medium (CD editions: the install folder `HD/` plus the CD root
with `MAPnn/`, MUX videos and news pictures; floppy editions: the installed game folder). The runtime's virtual file
system (later work package) maps this to what the original expected (`C:\INFOGRAM\A4` + CD drive). `import.json` is
rebuilt from all complete editions in the target after every run.

## How it works (technical)

**Edition database.** One manifest per edition in [`data/editions/<id>.tsv`](../data/editions/): file names, sizes and
SHA-256 hashes plus the CD-audio tracks (length in sectors, SHA-256 of the raw PCM). These are facts, not game data
(ADR 0009), and are compiled into the program (`src/content/CMakeLists.txt` embeds them); `--editions <dir>` adds or
replaces manifests at runtime. Text format: one record per line, tab-separated, documented in
`src/content/include/oa4/content/edition.hpp`. A plain text format was chosen over JSON: no new dependency, readable
diffs, trivially parsed.

**File kinds** decide what is imported:

| Kind | Which files | Imported |
|---|---|---|
| `game` | the install folder of a CD (`HD/`, what the original installer copies to the hard disk), every file of a floppy edition | yes |
| `map` | `MAP01`..`MAP99` folders of the medium | yes |
| `media` | other files of a CD that the DOS game or its launcher reads from the CD (MUX videos, news pictures, `.FLC`, launcher configs) | yes |
| `extra` | not needed: installer (`INSTALL.*`, `WINSTALL.EXE`; on a floppy also `DINSTALL.EXE`, `UNPAK.EXE`, `PAKINST.BAT`, `VER`, icons and PIFs), Windows version (`*.AVI`, `VFW/`), demos of other games (`DEMO/`), readme files | no (identification only) |

Plus the CD-audio tracks of CD editions (to FLAC). The EXE stays part of the import: the remake reads rule tables and
texts from the player's own EXE.

**Identification** (`oa4::content::identify`):

1. Every source file with an edition's EXE name and size is hashed and looked up. Where it lies gives the layout:
   the medium (`HD/_.EXE`), an installed copy (`_.EXE`, the CD's `HD/` contents), possibly in a sub folder
   (`INFOGRAM/A4/_.EXE`). File names are compared case-insensitively.
2. Without an EXE match (unknown build, patched EXE) the edition whose file names and sizes match best (at least a
   tenth of its files) is reported as the closest match, so the user sees exactly which files differ.
3. Every manifest file is hashed in the source: `ok`, `missing` or `different`; files the manifest does not know are
   listed as unknown (ignored). For images every audio track is hashed and compared with the reference rip.

**Import rules.** All sources are identified first; an edition can be put together from several sources (e.g. an
installed copy with a patched EXE plus the CD image: every needed file is taken from the first source where it is
correct). Nothing is written unless every source is recognised and every edition complete. Each file is copied to
`<file>.part` while hashing the read bytes, then the written file is hashed again from disk and only then renamed;
existing correct files are skipped. Audio tracks are read completely, encoded with libFLAC, decoded again and the
SHA-256 of the decoded PCM must equal the source PCM; libFLAC additionally checks frame CRCs and the stream MD5.
Audio that differs from the reference rip (rips of the same CD can differ in gaps and offsets) is imported with a
warning; audio never blocks an import. The record `imported.tsv` stores each FLAC's hash, so re-runs skip verified
tracks without decoding.

**Merge rules.** Editions are ordered by the manifest `priority` (German CD first as the reference, then the other CD
editions, then floppies). `primary` in `import.json` is the first imported edition in that order (texts and rules);
`music` is `cd-audio:<id>` of the first CD edition with audio, otherwise `opl:<id>` (synthesizer music of a floppy
edition, played through OPL emulation: `NW<n>.ADD`, [adlib-music.md](spec/formats/adlib-music.md)). Maps of all editions are listed; a map whose four 128×128 grids (`MA/MB/MH/MR.DAT`)
equal those of a map of a preferred edition is marked `duplicate_of` it (same map under another name or with other
company data: the floppy's Göteborg, Cleveland and Cayman Islands are the CD's Göteborg, Seattle and Kaiman Inseln;
Como and Vancouver are new). The map name comes from `AV.DAT` offset `0x20` (16 bytes; the game's font draws `g` as Ö).
The game applies the same rules when it reads the data folder (`discover_game_data`, `src/app/src/game_data.cpp`;
`viewer::DataSet` orders the editions by the manifest `priority` in `editions/<id>/manifest.tsv`, so every game file
is taken from the preferred edition); it does not need `import.json` for that.

**DIP.DAT is user data (#304).** The original rewrites its settings file `DIP.DAT` whenever the player changes an
option, so an installed folder it has run from never matches the manifest's hash. The check therefore accepts any
`DIP.DAT` of the manifest's size (a different size still counts as damage) and imports the file as it is, without the
hash comparison; a re-import copies it again. Why the user's file and not the pristine one: the pristine bytes exist
only on the disk images, and the player's own options (messages, toolbar, clock, day/night, music) are the better
first-start defaults of the remake (`docs/spec/economy.md` 13.1); the remake never writes the file.

**Making a manifest** (developers, from an own copy; never commit anything but the manifest):

```
openA4-cli make-manifest <image|folder|disk images...> <edition-id> --name "<display name>" --language <xx> --priority <n> \
    [--medium cd|floppy] [--install-prefix HD] [--exe HD/_.EXE] --out data/editions/<edition-id>.tsv
```

CD manifests are made from the CD image (never from an installed copy: its `_.EXE` may be patched). The CD install
folder `HD/` is detected automatically. Floppy manifests are made from all disk images of the release (several
sources); they list the unpacked files and the installer's own files, not the archives.

## Measured (owner's machine, 2026-12-04, release build, files in the OS cache)

| Import | Result | Time |
|---|---|---|
| German CD image (MDS/MDF, 591 MB) | 951 files (217 MB) + 12 audio tracks (124 MB PCM → 55 MB FLAC, 44.7 %), target 276 MB | 21 s |
| same again (everything verified in place) | nothing copied | 3 s |
| German CD + English floppy | 951 + 561 files, target 303 MB, 15 maps (12 unique) | 26 s |

A debug build needs about 6× longer (SHA-256 and FLAC without optimisation).

## Open points

- Reading CD audio from a physical drive (raw audio sector reads per platform) is not implemented: a CD in a drive
  imports everything except the music, with a warning.
- Manifests for the French CD are not recorded yet (it is recognised by its EXE).
- The importer refuses a target inside a source folder, so the player data folder must not lie inside the game folder
  being imported (choose another `--user-dir` then).
