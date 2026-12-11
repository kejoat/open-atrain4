---
title: Checking and packaging a mod
description: "openA4-cli mod check: what the command checks, how to read its output, the determinism run, the lint rules, zip packaging and a checklist before you publish."
sidebar:
  order: 5.3
  label: "Checking a mod"
---

`mod check` is the one command to run before you install, share or publish a mod. It checks everything that can be
checked without the original game data, from the manifest to a short test game with your script. It never changes
your files.

```
openA4-cli mod check <folder or .zip> [--days N] [--strict] [--migrate-from <version>] [--editions <dir>]
```

| Option | Meaning |
|---|---|
| `--days N` | length of the determinism run in game days (default 120, 0 to 3650; 0 skips it) |
| `--strict` | warnings fail the check too (for a release or a CI job) |
| `--migrate-from <version>` | also tests `game.migrate`: a save "written by" that version of your mod is loaded in the test game and the handler runs (see [below](#testing-gamemigrate)) |
| `--editions <dir>` | more edition lists for the original-file guard (the built-in ones are always used) |

**Exit code:** 0 = no errors (warnings are allowed unless `--strict`), 1 = the check found errors (or warnings with
`--strict`), 2 = wrong command line or the path does not exist. The `mod` commands print only their result, warnings and errors; for
more detail on the console add `--log-level` before `mod` (`openA4-cli --log-level debug mod check my_mod`, or set the
environment variable `OPENA4_LOG`).

`openA4-cli mod validate <folder|zip>` is the quick check of the manifest and package rules alone (the first stage
below); the game itself checks the same when it finds the mod.

## Reading the output

```
mod check 'lost_state' 1.0.0 (my_mods/lost_state)
  info    package: 2 file(s), mod.json valid, package hash a20c3d1df31650cc
  info    compat: loads in OpenA4 1.0.0 (Lua API 1.0)
  info    scripts: scripts/main.lua loads in the sim sandbox
  info    lint: 1 Lua file(s)
warning lint         scripts/main.lua:9: top-level local `days` is changed here and lost on save/load [state-outside-storage]
error   determinism  scripts/main.lua: the run saved and loaded at 001-04-21 12:00 differs from the first run at 001-04-22 00:00: oa4.storage differs: {"s:days":21} vs {"s:days":1}
                     the script keeps game state outside oa4.storage (locals, globals, upvalues), ...
my_mods/lost_state: FAILED, 1 error(s), 1 warning(s)
```

- `info` lines say what each stage checked.
- Each finding is one line: `error` or `warning`, the stage, the place (`file:line`, or the file and a JSON pointer such
  as `rules/bad.json /set/economy.no_such_key`), what is wrong and, for lint findings, the rule id in brackets.
  Indented lines below it add details (a Lua traceback, a hint).
- The last line is the verdict.

## What it checks

| Stage | Checks | Errors | Warnings |
|---|---|---|---|
| `package` | the [package rules](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/packages.md#what-a-package-may-contain) (file types, paths, zip limits, no original game files) and `mod.json` against the [manifest rules](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/manifest.md) | every problem; the later stages need a valid package | — |
| `compat` | the mod's `game` range and `api` against this OpenA4 | wrong OpenA4 version or Lua API | missing or mismatched dependencies (the mod is checked alone) |
| `art` | the files below `hd/` ([HD art and palette colours](/open-atrain4/modding/hd-colours/)): path, PNG format, alpha, size a multiple of the scale (the exact size and the palette are checked when the game loads the art) | each bad file | — |
| `assets` | fonts, sounds and music ([assets.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md#what-the-files-must-look-like)): font names, sheet size and metrics, sound formats (WAV, Ogg Vorbis, CD-format FLAC), sample rate, length, music track names | each bad file | characters and umlauts a font leaves out (the game font's glyphs are drawn for them) |
| `presets` | `assets/display/presets/<id>.json` ([display presets](/open-atrain4/modding/display-presets/)): file name, JSON, built-in effect name, values 0..100, no unknown keys | each bad file with its JSON pointer | — |
| `rules` | every file of `contents.rules`: known keys, whole numbers, inside each key's range ([rule-patches.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/rule-patches.md)) | each rejected file with the key and value | a key set by two of your files |
| `texts` | `texts/en.json` and `texts/de.json`: format, keys, characters of the game font, the ids and fit of `remake` texts and the message box fit of `messages` ([assets.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md#texts)) | each rejected text | — |
| `maps` | every `maps/<folder>/map.json` and the original-map guard ([assets.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md#new-maps)) | each rejected map | — |
| `scripts` | the sim and ui scripts load in the game's sandbox: syntax, `require` of your files, registration of hooks, the main script within the budget | the Lua error with its traceback | — |
| `lint` | every `.lua` file against the rules below; the literal text keys against `texts/en.json` | see the table | see the table |
| `determinism` | the sim script plays a test game ([below](#the-determinism-run)) | the first difference, script errors during the run | refused effects |

What it cannot check without the game data, so the game checks it when it loads the mod (and logs every problem):
rule values against your own `_.EXE` (the check uses the ranges only), whether a replaced picture has the size
and palette of the original it replaces, whether a replaced game text (`fmt`) fits its window, and the map files themselves
(run the map editor's validator, [map-rules.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/map-rules.md), on your map folder).

## The determinism run

When the mod has a sim script, `mod check` plays it on a **synthetic economy**: a new game from 1 April of year 1 with
the start cash of the original and no map, no vehicles and no town, so it needs no game data. Your rule patches and
the default values of your settings are used. Three games run side by side for `--days` days:

1. the game,
2. the same game again,
3. the same game, saved and loaded at noon of the middle day: `game.save` runs, the Lua state is thrown away, a new
   one runs your main script, `game.migrate` (not here: same version) and `game.load` restore it from the saved
   records, exactly as when a player loads a save.

At the start of every game hour the check compares the games: the outcome, `oa4.storage`, the message boxes so far, the
cash and the whole game state as it would be saved (`AV.DAT`). The first difference fails the check with its time and
what differs; [determinism.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/determinism.md) explains the usual causes. Script errors during the run fail it too
(the log has each one with its traceback).

The synthetic game has no stations, trains or town, so hooks such as `vehicle.arrived` or `city.grew` do not fire in
it; test those in a real game. A longer run (`--days 400`) covers a whole fiscal year with its taxes.

## Lint rules

The lint reads your Lua files without running them. Errors are calls that fail when they run; warnings are patterns
that work but can make a game take another course on another PC or after a save/load. The ui main script (and every
file of a mod that has only a ui script) is checked with the ui rules, all other files with the sim rules.

| Rule | Severity | Context | What it finds |
|---|---|---|---|
| `no-library` | error | sim, ui | `os`, `io`, `debug` and `package` do not exist in the sandbox: the call fails when it runs. |
| `no-function` | error | sim, ui | `load`, `loadfile`, `dofile`, `collectgarbage`, `warn` and `string.dump` do not exist in the sandbox. |
| `sim-math` | error | sim | `math.random`, `math.randomseed` and `sin cos tan asin acos atan exp log` do not exist in the sim context (their results differ between PCs); draw numbers with `oa4.random(lo, hi)`. |
| `sim-pack` | error | sim | `string.pack`, `string.unpack` or `string.packsize` with the option `l`, `L`, `T` or `!` without a size: their sizes differ between PCs, so the sim context refuses them; use sized options such as `i8`. |
| `unknown-api` | error | sim, ui | An `oa4.*` name the Lua API does not have in this context: a typo, or a ui function in a sim script (or the other way round). The reference is lua-api.md. |
| `unknown-command` | error | ui | `oa4.commands.<name>` with a name that is not a player command (list in lua-api.md). |
| `rule-key` | error | sim, ui | `oa4.rules.get` with a literal key that is not in the rule catalogue (rules.md). |
| `float-division` | warning | sim | `/` always gives a float. Floats cannot be stored in `oa4.storage` and effects take integers: use `//` (integer division). |
| `float-literal` | warning | sim | A number with a decimal point or an exponent is a float (see `float-division`); use integers, e.g. per mille. |
| `pairs-storage` | warning | sim | `pairs(oa4.storage...)`: a load rebuilds the table from the save in sorted key order, so the visiting order can differ from the game that was not saved; sort the keys when the order matters. |
| `state-outside-storage` | warning | sim | A top-level `local` that a function changes (assignment, field assignment, `table.insert` / `table.remove`): it is lost on save/load, so the loaded game takes another course. Keep game state in `oa4.storage`; caches rebuilt in a `game.init` or `game.load` handler are fine and not reported. |
| `text-key` | warning | sim, ui | `oa4.text`, `oa4.messages.show`, `oa4.ui.message` or `oa4.ui.extras_entry` with a literal key that `texts/en.json` (member "mod") does not have: English players (and, without a German text, everyone) see `[key]`. |
| `unterminated` | error | sim, ui | A string or long comment that never ends; the check stops reading the file there (the load reports the syntax error). |
| `check-limit` | warning | sim, ui | The check reads at most 1 MiB of a file and lists at most 500 findings per file; the rest is not checked. |

`openA4-cli mod lint-rules` prints the same list; the test `cli.lint-rules-doc` keeps this table in step with the
code. The lint is a helper, not a proof: it can miss a case (the determinism run catches what matters) and it can warn
about code that is fine (a warning never stops the mod from loading).

## Testing game.migrate

`mod check` normally loads the save of the same version, so `game.migrate` never runs. With
`--migrate-from 1.0.0` the check plays 5 days of the test game, saves, writes the old version into the save record,
loads it (now `game.migrate(ctx, "1.0.0", storage)` runs with the storage as it was saved), and plays 5 more days. The
`info migrate:` line shows the storage before and after; an error in the handler fails the check. The test game
has the storage your own script produced in those days, which is the *new* shape; the old shape (the `count` of
version 1.0.0) is not there, so the line often reads "unchanged". Use the run to see that the handler starts and does
not fail; to see it convert real old data, load a save of the old version in the game.

## Packaging

A mod is shared as a **zip file**:

1. Put only what the mod needs into its folder: `mod.json`, the files `contents` names, `texts/`, and if you like a
   `README.md` and a `LICENSE`. File types and path rules: [packages.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/packages.md#what-a-package-may-contain).
2. Zip the **contents** of the folder, not the folder: `mod.json` must be at the top level of the zip. Use the normal
   "deflate" or "store" compression (every zip tool's default); no encryption.
   - Windows, **PowerShell 7** (`pwsh`): `Compress-Archive -Path .\my_mod\* -DestinationPath .\my_mod.zip`. Or select the
     files inside the folder, right-click → *Send to* → *Compressed (zipped) folder*.
     **Not** with the older Windows PowerShell 5.1 (the blue `powershell.exe`): its `Compress-Archive` writes paths with
     backslashes and `mod check` rejects the zip ("backslash in the path"; zip paths use `/`). Also not
     `tar -a -cf my_mod.zip *` (rejected as "not a valid zip file"). With PowerShell 5.1 use the Explorer menu or 7-Zip
     (`7z a my_mod.zip .\my_mod\*`).
   - Linux / macOS: `cd my_mod && zip -r ../my_mod.zip .`
3. Name the zip after the mod id and version, e.g. `loyalty_bonus-1.1.0.zip` (the game does not need the name; it
   reads the id from `mod.json`).
4. Check the zip itself: `openA4-cli mod check loyalty_bonus-1.1.0.zip`. A folder and a zip with the same files
   have the same package hash, so the check also tells you whether the zip holds exactly your folder.

Players put the zip as it is into their mods folder; the game reads it without unpacking.

## Checklist before you publish

- `openA4-cli mod check <your zip> --strict` passes, or you know why each warning is fine.
- Raise `version` for every published change; when `oa4.storage` changes its shape, add a `game.migrate` handler
  ([Getting started](/open-atrain4/modding/getting-started/#6-change-it-later-migrate)) and test it with `openA4-cli mod check <mod> --migrate-from <old version>` (or a save of the old version).
- `game` and `api` name the versions you tested with.
- The mod contains only your own work and states its licence ([Modding overview](/open-atrain4/modding/mods-overview/#what-may-not-be-in-a-mod)).
- Texts exist in English (the fallback for every language) and, if you can, in German.
- You played it once in a real game: stations, trains and towns do not exist in the check's test game.
