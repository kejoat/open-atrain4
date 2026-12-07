# Installing OpenA4 and importing the original game

OpenA4 ships no original game data. Every player imports their own copy of the original once; afterwards the game runs
from the imported copy only (no CD, no image). Decisions: ADR [0004](decisions/0004-installer-and-data-import.md)
(import), [0011](decisions/0011-editions-and-content.md) (editions), [0018](decisions/0018-installers.md) (packages,
first-run import).

## Installing

There are no public packages before 1.0 (ADR 0013); test builds come from manual CI runs or a local build
([building.md](building.md#release-packages)).

- **Windows** (10/11, x64): run `OpenA4-<version>-setup-x64.exe`. It installs for the current user without
  administrator rights (or for all users), adds Start-menu entries *OpenA4* (Modern) and *OpenA4 Classic* (`--classic`, the original picture) and an uninstaller;
  the task *desktop shortcuts* adds both on the desktop. Classic is chosen per launch and never stored: from Modern the
  title's *Klass. starten* restarts into Classic, inside Classic only closing and starting *OpenA4* again leads back. The task *Portable mode* puts
  `portable.txt` next to the game instead: saves, settings and the imported game then stay in `userdata\` in the
  program folder (choose a writable folder, e.g. on a USB stick); no uninstaller, no Start-menu entry. The setup is
  not code-signed yet, so Windows SmartScreen may warn about an unknown publisher. Unattended:
  `OpenA4-<version>-setup-x64.exe /VERYSILENT /SUPPRESSMSGBOXES /CURRENTUSER [/DIR="..."] [/TASKS="portable"]`.
  Uninstalling keeps saves, settings and the imported game (`%APPDATA%\OpenA4`).
- **Linux** (x86_64, glibc 2.39 or newer: Ubuntu 24.04+, Debian 13, Fedora 40+, Arch):
  `chmod +x OpenA4-<version>-x86_64.AppImage` and run it (`--classic` starts Classic; the desktop entry has an
  *OpenA4 Classic* action where the desktop shows actions). `./OpenA4-<version>-x86_64.AppImage --cli <command>` runs
  `openA4-cli`.

Both packages contain the programs, `LICENSE`, `COMMERCIAL.md`, `THIRD_PARTY_NOTICES.md` and the licence texts of all
linked libraries (`licenses/`), and nothing of the original game.

## First start: the import screen

When the data folder holds no imported game, OpenA4 shows the import screen before the title screen (German or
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

- a CD image file: `.iso`, `.cue` (+ `.bin`), `.mds` (+ `.mdf`, Alcohol 120%), `.ccd` (+ `.img`, CloneCD);
- the CD in a drive (`D:`) or a mounted image (the music cannot be read from a drive yet: use an image to get it);
- a folder with the game files (an installed game such as `C:\INFOGRAM\A4`, or a floppy installation).

Supported editions (recognised by the SHA-256 of the game program `_.EXE`):

| Edition id | Edition | Import | Play |
|---|---|---|---|
| `de-cd` | A IV Network$, German CD (reference) | yes | yes |
| `us-cd-ceo` | C.E.O., US CD | yes | only together with `de-cd` (adds its maps) |
| `en-floppy-a` | A IV Network$, English floppy (build A) | yes | only together with `de-cd` (adds Como and Vancouver) |
| `us-ceo-netplay`, `fr-cd`, `en-floppy-v1122` | US standalone install, French CD, English floppy v1.122 | recognised only (file list not recorded yet) | no |

**Why only the German CD plays (issue #164):** the game reads its map, rule and window tables, the mouse pointer and
some texts at fixed offsets of the German CD's `_.EXE` (`world::is_supported_exe`, `src/world/src/exe_tables.cpp`).
The other builds hold the same tables at other offsets and with prices scaled to their currency
([editions.md](editions.md) "Code"), and those offsets are not mapped yet. An import without the German CD succeeds,
but the import screen notes that the game cannot be played with it alone, and starting the game shows a message that
names the edition and what to import (`app::unsupported_exe_message`) instead of failing in the first table reader.
The German CD is always the preferred edition when it is imported (manifest `priority` 10), so its program file and
texts drive the game and the other editions add their maps.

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
| `extra` | not needed: installer (`INSTALL.*`, `WINSTALL.EXE`), Windows version (`*.AVI`, `VFW/`), demos of other games (`DEMO/`), readme files | no (identification only) |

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
edition, played through OPL emulation). Maps of all editions are listed; a map whose four 128×128 grids (`MA/MB/MH/MR.DAT`)
equal those of a map of a preferred edition is marked `duplicate_of` it (same map under another name or with other
company data: the floppy's Göteborg, Cleveland and Cayman Islands are the CD's Göteborg, Seattle and Kaiman Inseln;
Como and Vancouver are new). The map name comes from `AV.DAT` offset `0x20` (16 bytes; the game's font draws `g` as Ö).
The game applies the same rules when it reads the data folder (`discover_game_data`, `src/app/src/game_data.cpp`;
`viewer::DataSet` orders the editions by the manifest `priority` in `editions/<id>/manifest.tsv`, so every game file
is taken from the preferred edition); it does not need `import.json` for that.

**Making a manifest** (developers, from an own copy; never commit anything but the manifest):

```
openA4-cli make-manifest <image|folder> <edition-id> --name "<display name>" --language <xx> --priority <n> \
    [--medium cd|floppy] [--install-prefix HD] [--exe HD/_.EXE] --out data/editions/<edition-id>.tsv
```

CD manifests are made from the CD image (never from an installed copy: its `_.EXE` may be patched). The CD install
folder `HD/` is detected automatically.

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
- Manifests for the French CD, the US standalone build, the English floppy v1.122 and the German floppy v1.06 are not
  recorded yet (the first three are recognised by their EXE).
- The importer refuses a target inside a source folder, so the player data folder must not lie inside the game folder
  being imported (choose another `--user-dir` then).
