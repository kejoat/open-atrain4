---
title: Getting started with mods
description: "Build your first two OpenA4 mods step by step - a data mod that makes stations cheaper and a Lua mod that pays a bonus - then check, install and share them."
sidebar:
  order: 5.2
  label: "Getting started with mods"
---

This page builds the two sample mods of [`examples/mods`](https://github.com/kejoat/open-atrain4/blob/main/examples/mods/README.md) from nothing: first a
**data mod** that makes stations cheaper to run, then a **Lua mod** that pays a bonus every few months. You need a
text editor and OpenA4; no programming experience is needed for the first part. German version:
[Deutsch](/open-atrain4/de/modding/getting-started/).

## What you need

- **OpenA4**, set up with your own copy of the game (see the main [README](https://github.com/kejoat/open-atrain4/blob/main/README.md)).
- **`openA4-cli`**, the command-line tool next to the game: `openA4-cli.exe` in the program folder on Windows,
  `./OpenA4-<version>-x86_64.AppImage --cli` on Linux, `local/build/<preset>/src/cli/openA4-cli` if you build OpenA4
  yourself. Below it is written as `openA4-cli`.
- A **working folder** for your mod. Any folder works; the examples use `my_mods/`.
- Your **mods folder**, where the game looks for mods ([packages.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/packages.md)):

  | System | Folder |
  |---|---|
  | Windows | `%APPDATA%\OpenA4\mods` |
  | Linux | `~/.local/share/OpenA4/mods` (or `$XDG_DATA_HOME/OpenA4/mods`) |
  | Portable install | `userdata/mods` next to the program |

Save every file as **UTF-8** (any modern editor does that). JSON files allow no comments and no comma after the last
entry.

## Part 1: a data mod (cheaper stations)

A data mod changes the game without code. This one lowers the daily upkeep of stations from 3 / 5 / 3 to 1 / 2 / 1
(small station, large station, per extension; in units of 10 DM).

### 1. The folder and `mod.json`

Create the folder `my_mods/cheap_stations/` and in it the file `mod.json`:

```json
{
  "manifest": 1,
  "id": "cheap_stations",
  "name": { "en": "Cheap stations", "de": "Billige Bahnhöfe" },
  "description": {
    "en": "Sample data mod: cuts the daily upkeep of stations and bus stops to about a third.",
    "de": "Beispiel-Datenmod: senkt die täglichen Unterhaltskosten von Bahnhöfen und Bushaltestellen auf etwa ein Drittel."
  },
  "version": "1.0.0",
  "authors": ["OpenA4 contributors"],
  "license": "CC0-1.0",
  "game": "*",
  "contents": {
    "rules": ["rules/upkeep.json"]
  },
  "tags": ["rules", "texts"]
}
```

- `manifest` is always `1`. `id` is the mod's unique name: small letters, digits and `_`, starting with a letter.
  Use the same name for the folder.
- `name` and `description` are shown in the game's mod manager, per language.
- `version` follows *major.minor.patch*; raise it when you publish a change.
- `authors` and `license` are yours to choose ([licence of your mod](/open-atrain4/modding/mods-overview/#licence-of-your-mod)).
- `game` says which OpenA4 versions the mod works with; `"*"` means all.
- `contents.rules` lists the rule files of the next step.

Every field is explained in [manifest.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/manifest.md).

### 2. The rule patch

Create `my_mods/cheap_stations/rules/upkeep.json`:

```json
{
  "set": {
    "economy.upkeep.station.small": 1,
    "economy.upkeep.station.large": 2,
    "economy.upkeep.station.extra": 1
  }
}
```

Each line sets one **rule key** to a whole number. All keys, with the range each one allows, are listed in
[rules.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/rules.md) (or run `openA4-cli mod rules`). A file is used all or nothing: one wrong key or a value out of
range and the whole file is skipped, so check it (step 4).

### 3. Own texts (optional)

A mod can bring its own texts, in German and English. Create `my_mods/cheap_stations/texts/en.json`:

```json
{
  "mod": {
    "about": "STATION UPKEEP IS CUT TO ABOUT A THIRD."
  }
}
```

and `my_mods/cheap_stations/texts/de.json`:

```json
{
  "mod": {
    "about": "DIE UNTERHALTSKOSTEN DER BAHNHÖFE SINKEN AUF CA. EIN DRITTEL."
  }
}
```

The game's font has **capital letters only** (plus digits, punctuation and umlauts), so write texts in capitals; a
character the font does not have is reported. `texts/<lang>.json` can also replace the game's own texts
([assets.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md#texts)).

### 4. Check it

```
openA4-cli mod check my_mods/cheap_stations
```

The last line says `OK` or `FAILED`; every problem is one line with the file, the place in the file and what is wrong.
For this mod you should see:

```
mod check 'cheap_stations' 1.0.0 (my_mods/cheap_stations)
  info    package: 4 file(s), mod.json valid, package hash ...
  info    compat: loads in OpenA4 ...
  info    rules: 1 of 1 file(s) applied, 3 key(s) set, 3 key(s) differ from vanilla
  info    texts: texts/en.json, 1 text(s)
  info    texts: texts/de.json, 1 text(s)
my_mods/cheap_stations: OK, 0 error(s), 0 warning(s)
```

Everything `mod check` looks at is in [Checking a mod](/open-atrain4/modding/mod-check/).

### 5. Install and play

Copy the folder `cheap_stations` into your mods folder (so that `mods/cheap_stations/mod.json` exists) and start
OpenA4. In **System → Mods** the mod is listed as **ON**. Rule patches change the game itself, so they apply to the
**next new game**: start one and build a station; its daily upkeep is now lower. The game remembers the mod in its
saves: a game started with it keeps it, a game started without it stays without.

To see what the game will do with your mods folder without starting it, run `openA4-cli mod list --mods-dir my_mods`:
each mod is listed as `on` (with its load order) or with the reason it is not loaded.

## Part 2: a Lua mod (loyalty bonus)

A Lua mod runs a small script inside the game. This one pays a bonus every few months and shows a message. If you
have never written Lua: the [Lua 5.5 manual](https://www.lua.org/manual/5.5/) and its first chapters are enough; the
script below uses only `local`, functions, `if` and arithmetic.

:::note[Coming from Lua 5.4?]
OpenA4 uses **Lua 5.5**. Changes you may notice: the variable of a `for` loop is read-only (copy it with
`local i = i` to change it); `global` is a reserved word (no variable or field may be called `global`, and the new
`global` declarations make undeclared names an error); floats print with all the digits needed to read them back
(`tostring(1/3)` is `0.33333333333333331`); `error()` without a value gives the message `<no error object>`; new
`table.create`. The full list is in
[scripting.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/scripting.md#lua-55-what-changed-from-54);
`mod check` reports both language changes with the line.
:::

### 1. `mod.json`

Create `my_mods/loyalty_bonus/mod.json`:

```json
{
  "manifest": 1,
  "id": "loyalty_bonus",
  "name": { "en": "Loyalty bonus", "de": "Treuebonus" },
  "description": {
    "en": "Sample Lua mod: every few months the state adds a bonus to your cash and says so.",
    "de": "Beispiel-Lua-Mod: alle paar Monate schreibt der Staat einen Bonus gut und meldet es."
  },
  "version": "1.1.0",
  "authors": ["OpenA4 contributors"],
  "license": "CC0-1.0",
  "game": "*",
  "api": "1.0",
  "contents": {
    "scripts": { "sim": "scripts/main.lua" }
  },
  "settings": [
    {
      "id": "bonus",
      "type": "int",
      "default": 100000,
      "min": 1000,
      "max": 10000000,
      "name": { "en": "Bonus (x 10 DM)", "de": "Bonus (x 10 DM)" }
    },
    {
      "id": "interval",
      "type": "int",
      "default": 3,
      "min": 1,
      "max": 12,
      "name": { "en": "Paid every N months", "de": "Ausgezahlt alle N Monate" }
    }
  ],
  "tags": ["scripts", "cheats"]
}
```

New compared to part 1:

- `api` is the version of the Lua API the script is written for ([lua-api.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/lua-api.md)); it is required when a
  mod has scripts.
- `contents.scripts.sim` is the script that runs inside the game's simulation ("sim context").
- `settings` are options the player can change in the mod manager before a new game; the script reads them.

### 2. The script

Create `my_mods/loyalty_bonus/scripts/main.lua`:

```lua
-- Loyalty bonus: every "interval" months the state pays the "bonus" setting and a message box says so.
-- Cash and the setting are in units of 10 DM.
local settings = oa4.mod.settings

-- oa4.storage is the only state that survives a save; plain Lua variables are lost on load.
oa4.on("game.init", function(ctx)
  oa4.storage.months = 0 -- months seen so far
  oa4.storage.paid = 0 -- total paid, in units of 10 DM
end)

-- time.month runs on the 1st of a month. The effects below are applied together after the handler returns, so an
-- error in this function books and shows nothing.
oa4.on("time.month", function(ev)
  oa4.storage.months = oa4.storage.months + 1
  if oa4.storage.months % settings.interval ~= 0 then
    return
  end
  oa4.economy.book("subsidiaries", "income", settings.bonus)
  oa4.storage.paid = oa4.storage.paid + settings.bonus
  -- Message arguments are integers; the texts show them in DM, so multiply the unit of 10 DM back.
  oa4.messages.show("bonus", settings.bonus * 10, oa4.storage.paid * 10)
  oa4.log.info("bonus paid", ev.year, ev.month, oa4.storage.paid)
end)
```

What happens:

- The script runs once when a game starts. It only **registers handlers** with `oa4.on(hook, function)`; the game
  calls them later. Every hook is listed in [lua-api.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/lua-api.md#hooks).
- `game.init` runs for a new game. It fills `oa4.storage`, the table that is **saved with the game**. Anything else
  (the variable `settings`, other locals) is rebuilt when a game is loaded, so keep everything that matters for the
  game in `oa4.storage` ([determinism.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/determinism.md)).
- `time.month` runs on the 1st of every month. `oa4.economy.book` books income, `oa4.messages.show` shows your text
  `bonus` in a message box with `%1` and `%2` replaced, `oa4.log.info` writes a line into the log.

### 3. The texts

`my_mods/loyalty_bonus/texts/en.json`:

```json
{
  "mod": {
    "bonus": "LOYALTY BONUS OF %1 DM PAID. TOTAL SO FAR: %2 DM."
  }
}
```

`my_mods/loyalty_bonus/texts/de.json`:

```json
{
  "mod": {
    "bonus": "TREUEBONUS VON %1 DM AUSGEZAHLT. BISHER INSGESAMT: %2 DM."
  }
}
```

### 4. Check it

```
openA4-cli mod check my_mods/loyalty_bonus
```

Besides the steps of part 1, the check now loads the script in the game's Lua sandbox, looks through it for common
mistakes and **plays it**: about four months of a test game without map, three times, one of them saved and loaded in
the middle, and compares the results every game hour. The last lines should read:

```
  info    scripts: scripts/main.lua loads in the sim sandbox
  info    lint: 1 Lua file(s)
  info    determinism: 120 day(s) to 001-07-30 00:00 on a synthetic economy, twice and with a save/load at ...: identical (1 message(s), ...)
my_mods/loyalty_bonus: OK, 0 error(s), 0 warning(s)
```

Try a mistake to see what the check says: replace `oa4.storage.months` in the `time.month` handler by a local
variable (`local months = 0` at the top, `months = months + 1` in the handler). `mod check` then warns about the line
(`state-outside-storage`) and fails the determinism run: after the save/load the count starts again.

### 5. Install, test, read the log

Copy `loyalty_bonus` into your mods folder, start a new game and wait for the 1st of July: a message box says the
bonus was paid. (`time.month` runs when a new month begins, that is on the 1st of May, June, July, ...; the 1st of April
at the start of a new game is not a month change, so the count is 3 on the 1st of July.) Change the settings in **System → Mods → Settings** before a new game.

If something goes wrong in a script, the game keeps running: the error is written to the log with the mod, the hook,
the game date and a Lua traceback, and after three errors the mod is stopped with a message box
([scripting.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/scripting.md#errors-and-the-log)). `print` and `oa4.log.*` lines go to the log, too; start the game
with `--log-level info,mods.loyalty_bonus=trace` to see everything your mod does.

### 6. Change it later: `migrate`

When a new version of your mod stores its data differently, old saves still have the old `oa4.storage`. The handler
`game.migrate` converts it when such a save is loaded (only when the mod's version differs from the one that wrote the
save). Version 1.0.0 of the sample stored only `count` (the number of
payments); version 1.1.0 converts it:

```lua
oa4.on("game.migrate", function(ctx, from_version, storage)
  if from_version == "1.0.0" then
    local count = storage.count or 0
    return { months = count * settings.interval, paid = count * settings.bonus }
  end
  return storage
end)
```

Put the handler into `scripts/main.lua` of the same mod, after the other `oa4.on(...)` handlers (the order of the
handlers does not matter; it only has to be in the file that runs at start). `mod check` does not run it on its own,
because its test game always has the current version. Test it headless with:

```
openA4-cli mod check my_mods/loyalty_bonus --migrate-from 1.0.0
```

The check saves the test game, marks the save as written by 1.0.0, loads it (the handler runs) and plays on; the line
`info    migrate: ...` shows the storage before and after, an error in the handler fails the check.

The complete sample (with this handler) is [`examples/mods/loyalty_bonus`](https://github.com/kejoat/open-atrain4/blob/main/examples/mods/loyalty_bonus/README.md).

## Share it

Pack the **contents** of the mod folder into a zip (so that `mod.json` is at the top of the zip, not inside a folder),
name it after the mod (`loyalty_bonus.zip`) and check the zip once more. In `my_mods`:

```
# Windows, PowerShell 7 (pwsh)
Compress-Archive -Path .\loyalty_bonus\* -DestinationPath .\loyalty_bonus.zip

# Linux / macOS
(cd loyalty_bonus && zip -r ../loyalty_bonus.zip .)

openA4-cli mod check loyalty_bonus.zip
```

The old Windows PowerShell 5.1 (`powershell.exe`) writes backslashes into the zip, which `mod check` rejects; use `pwsh`
or the Explorer menu *Send to > Compressed folder* on the files inside the folder.

Players put the zip as it is into their mods folder. Packaging, the zip rules and a checklist before you publish are in
[Checking a mod](/open-atrain4/modding/mod-check/).

## Where to go next

- Change other numbers: [rules.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/rules.md) and [rule-patches.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/rule-patches.md).
- Replace pictures, sounds, texts, add maps: [assets.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md).
- Larger and true-colour art that follows night and seasons: [HD art and palette colours](/open-atrain4/modding/hd-colours/).
- More hooks and functions: [lua-api.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/lua-api.md); the sandbox rules: [scripting.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/scripting.md); a second
  commented example: [example-monthly-subsidy.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/example-monthly-subsidy.md).
- Before you publish: [determinism.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/determinism.md) and [Checking a mod](/open-atrain4/modding/mod-check/).
