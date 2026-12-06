# Mod packages, the mods folder and the load order

A mod is a **folder** (handy while you develop it) or a **`.zip` file** (for sharing) with [`mod.json`](manifest.md)
at its top level. Put it into the `mods` folder of the player data folder:

| System | Folder |
|---|---|
| Windows | `%APPDATA%\OpenA4\mods` |
| Linux | `$XDG_DATA_HOME/OpenA4/mods` (default `~/.local/share/OpenA4/mods`) |
| Portable install (`portable.txt` next to the program) | `userdata/mods` next to the program |

Check a package and see what the game will do with your mods folder:

```
openA4-cli mod validate path/to/my_mod          (a folder)
openA4-cli mod validate path/to/my_mod.zip      (a zip)
openA4-cli mod list [--mods-dir <folder>] [--edition <id>] [--enable <id>]...
```

`mod validate` prints one error per line and exits with 1 when the package is rejected; `mod list` exits with 1 when at
least one package in the folder is rejected (`error` rows), otherwise 0, also when mods are `off`, `excluded` or
`shadowed`; wrong command line or a missing folder gives 2. The `mod` commands print only their result, warnings and
errors (add `--log-level info` before `mod` for more); `mod check` does the same and
then checks rule patches, texts and scripts and plays a test game ([mod-check.md](mod-check.md)). `mod list` shows every mod
with its status: `on` (with its place in the load order), `off` (not enabled), `excluded` (enabled but cannot load,
with the reason), `error` (the package is rejected) or `shadowed` (another copy of the same mod is used). Without
`--enable`, all installed mods count as enabled; with it, the given ids in that order are the player's selection.
Every mod that cannot load is also written to the log as a warning with its id, version, file and the exact reason;
in the game, a message box names it (id, version, file, reason) when the first game starts (once per set of mods).

## The mod manager in the game

System menu → **Mods** (title screen or running game) lists every package of the `mods` folder:

| Status | Meaning |
|---|---|
| ON | loads, in the order shown (the enabled mods come first, in load order) |
| OFF | installed, not enabled |
| ERROR | rejected package (the validation errors are in the details), conflict, load-order cycle, or enabled but not installed |
| INCOMPATIBLE | wrong game version, Lua API or edition |
| MISSING (dependency) | a required mod is missing, disabled, not loadable or has the wrong version |

The box on the right shows the author, licence, the exact reason for every state other than ON/OFF, what the mod changes
(rule keys, asset folder, maps, scripts, texts), its dependencies and conflicts, and rule keys that another enabled mod
sets too. **ON/OFF** switches the selected mod, the arrow buttons move it in the load order (later mods win), **Settings**
shows the mod's settings (click a value to change it; they are the defaults of the next new game), **Open folder**
shows the mods folder in your file manager (restart the game after adding mods). Keys: `B`/`N` previous / next mod,
`E` or Space on/off, `U`/`D` order, `S` settings, `O` folder, `+`/`-` scroll the details.

Your choice is stored in `openA4.json` (`"mods"`: `"enabled"` in load order, `"defaults"` per mod and setting). Until you
change something, every installed mod is on; after that, a mod you install later is off until you switch it on.

**What applies when.** A mod that changes the game itself (rule patches, maps, sim scripts) applies to the *next new
game*: a game is played with the mods it started with, and a running game shows those mods locked. Cosmetic mods (texts,
pictures, sounds, UI scripts) can be switched at any time. Maps of a newly enabled mod appear in the new-game list after a
restart; a disabled mod's maps leave it at once.

## What a package may contain

- File types: `json lua png wav flac ogg txt md`, licence and readme files without extension (`LICENSE`, `LICENCE`,
  `COPYING`, `README`, `NOTICE`, `AUTHORS`), and inside `maps/` the file names of the original map folders (`AV.DAT`,
  `MA.DAT`, ...). Anything else rejects the package.
- Paths: ASCII only, `/` as separator; no absolute paths, drive letters, backslashes, `..` or `.` parts, empty parts,
  names ending in a dot or space, the characters `: * ? " < > |`, or Windows device names (`CON`, `NUL`, `COM1`, ...);
  at most 255 characters. Two paths that differ only in letter case (`Texts/a.json` and `texts/b.json`) are not
  allowed, because the package would look different on Windows and Linux.
- No symbolic links, junctions or other special files.
- Zip files: entries stored or deflated (no other methods, no encryption); at most 10,000 entries, 128 MiB per file,
  512 MiB in total, and a compression ratio of at most 100:1 for every file of 64 KiB or more and for the whole zip.
  The game never unpacks a zip to disk; it reads the files directly and stops as soon as a file produces more data
  than its header says.
- JSON data files (rule patches, `texts/<lang>.json`, `maps/<folder>/map.json`): at most 4 MiB and 500,000 values
  each, nesting at most 64 levels, no duplicate keys; `mod.json` at most 1 MiB. Only the first 50 problems of a file
  are listed.
- **No files of the original game.** A mod must not contain any file of A IV Network$ / A-Train IV / C.E.O., renamed
  or not: every file is compared with the sizes and SHA-256 hashes of all known editions (`data/editions/*.tsv`), and
  a match rejects the package with the name of the original file. The game reads original data from the player's
  own installation; a mod contains only its own work.

Zip the *contents* of your mod folder, not the folder itself: `mod.json` must be at the top level of the zip.

## Package hash

Each package has a SHA-256 identity over its files: the files sorted by path, each contributing
`<path>` NUL `<SHA-256 of its content in lower-case hex>` newline. A folder and a zip with the same files have the same
hash; saves record it so a game can tell whether a mod has changed.

## Mod index (online page)

OpenA4 can install and update mods from a **signed index** (`index.json` + a minisign signature + the zips, on any
static web host (HTTPS) or a local folder (`file://`); design [`../design/mod-index.md`](../design/mod-index.md)).
No index is built in and none is hosted by the project. In the game: System → Mods → **ONLINE**, switch **ONLINE: ON**,
enter the index's **ADDRESS** (the URL of its `index.json`) and the publisher's **KEY** (the minisign public key,
pasting the whole `.pub` file works), press **CHECK**, choose a mod and press **INSTALL** (also for updates). The game
contacts the server only when you press CHECK or INSTALL; the server sees your IP address and which files were
fetched, nothing else. An installed mod is off until you switch it on. An update deletes the zips of that mod with an
**older** version (the details name them before you press INSTALL); zips with the same or a newer version and mod
folders stay. Enter only keys and addresses you trust: whatever that key signs can be installed. To prepare and test
an index:

```
openA4-cli mod index build path/to/zips --out path/to/zips/index.json [--base-url https://...] [--expires-days 30]
minisign -S -m path/to/zips/index.json
openA4-cli mod index verify path/to/zips/index.json --pubkey minisign.pub
```

`build` refuses every zip that `mod validate` rejects and writes the SHA-256, size and package hash of each zip.
Every index expires (default 30 days, at most 365): sign a new one with a higher sequence before that. To bind the
index to its address, sign it with `minisign -S -m index.json -t "file:index.json url:<the index URL>"`.
`verify` checks the signature (with `--pubkey`, the minisign `.pub` file), the index and every local package it lists;
`--skip-signature` checks only the index and the packages. The signature's trusted comment must name the index file
(`file:index.json`, as minisign writes by default).

## Several copies of the same mod

When the mods folder holds more than one valid package with the same id, a **folder wins over a zip** (so you can
work on a copy of an installed mod); otherwise the first by file name wins. The others are shown as `shadowed` and a
warning is logged.

## Which mods load, and in which order

The rules are applied in this order; the result is always the same for the same mods and selection.

1. A mod that is installed but not enabled is `off`. An enabled id with no usable package is "not installed".
2. **Compatibility:** the mod's `game` range must contain the running OpenA4 version; its `api` must have the same
   MAJOR as the game's Lua API and a REVISION no newer than the game's; its `editions` must list `any` or the player's
   edition.
3. **Dependencies** (repeated until nothing changes): a required dependency must be loaded and its version inside the
   range. An optional dependency may be missing, disabled or excluded; but when it loads, its version must be inside
   the range (confirmed by the owner, 2026-12-05). A mod whose dependency cannot load is excluded with that dependency's reason.
4. **Conflicts:** a mod that declares a conflict with a loaded mod whose version is inside the conflict range is
   excluded; the other mod stays (confirmed by the owner, 2026-12-05: a conflict excludes only the declaring mod). Conflicts with mods that are excluded anyway do not count. Then step 3 runs again.
5. **Order:** every dependency (required, or optional and loaded) loads before the mod that needs it; `load_after`
   and `load_before` add more "before" rules (names of mods that do not load are ignored). Where these rules leave a
   choice, the player's order decides, then the id (alphabetical). Mods on a cycle of such rules (for example `a`
   needs `b`, and `b` says `load_after: ["a"]`) are excluded, and the message names the cycle (`a -> b -> a`); mods
   that need them are excluded too.

Version ranges compare MAJOR.MINOR.PATCH only: `>=1.2.0 <2.0.0` accepts `1.2.0` and `1.9.9` but not `2.0.0` or
`2.0.0-rc.1`; see [Version ranges](manifest.md#version-ranges).

## What a mod's files do

Mods that load are stacked over the game data in load order; the last mod wins per file. How pictures, sprites,
palettes, fonts, sounds, texts and new maps are replaced or added: [Replacing assets](assets.md); art at 2×–4× and in
true colour: [Larger and true-colour art](hd-art.md).

## Reasons shown for mods that do not load

| Reason | Meaning |
|---|---|
| disabled | installed, not enabled |
| not installed | enabled, but no usable package with this id |
| incompatible game version | `game` does not contain this OpenA4 version |
| incompatible Lua API | `api` MAJOR differs or REVISION is newer than the game's |
| wrong edition | `editions` does not list the player's edition |
| missing dependency | a required dependency is not installed |
| dependency disabled | a required dependency is installed but not enabled |
| dependency version | a dependency's version is outside the range |
| dependency not loaded | a required dependency is excluded itself (its reason follows) |
| conflict | the mod declares a conflict with a loaded mod |
| cycle | the mod is on a load-order cycle |
