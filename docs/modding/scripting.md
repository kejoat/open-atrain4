# Mod scripts (Lua): the sandbox rules

> This page lists the rules every script runs under; every function and hook is in the generated
> [Lua API reference](lua-api.md); step-by-step first mods are in [getting-started.md](getting-started.md), a complete
> example in [example-monthly-subsidy.md](example-monthly-subsidy.md). Check a script with `openA4-cli mod check`
> ([mod-check.md](mod-check.md)). Design background: [`../design/mod-api.md`](../design/mod-api.md) sections 4-6.

Mod scripts are **Lua 5.5** files ([manual](https://www.lua.org/manual/5.5/); coming from Lua 5.4, see
[Lua 5.5: what changed](#lua-55-what-changed-from-54)) in the `scripts/` folder of a [mod package](packages.md). Each mod gets its own Lua
state per context, so mods never see each other's variables:

- **sim context:** runs inside the game's tick. Everything it does must give the same result on every PC and after
  saving and loading, so the library is reduced to functions that are exact everywhere.
- **ui context:** runs between ticks for messages and windows. Same rules, plus the full `math` library.

## What is available

| Library | Available |
|---|---|
| base | `assert error ipairs next pairs pcall xpcall select type tostring tonumber rawequal rawget rawset rawlen getmetatable setmetatable print require _G _VERSION` |
| `string` | everything except `string.dump` |
| `table`, `utf8`, `coroutine` | everything (also Lua 5.5's `table.create`) |
| `math` (sim) | `abs max min tointeger type ult maxinteger mininteger floor ceil fmod huge pi sqrt` |
| `math` (ui) | everything |
| not available | `load loadfile dofile collectgarbage warn`, and the `io os debug package` libraries |

Changed behaviour:

- **`print(...)`** writes to the game log at INFO in your mod's own log module `mods.<id>` (see
  [Errors and the log](#errors-and-the-log)).
- **`require("name")`** loads `scripts/name.lua` from **your own mod package** (`require("ai.routes")` loads
  `scripts/ai/routes.lua`). Names may contain letters, digits, `_` and `.` only. Each module runs once; later calls
  return the cached result. Compiled Lua (bytecode) is refused; ship source files.
- **`setmetatable`** refuses metatables with `__gc` (finalizers) or `__mode` (weak tables): both run when the garbage
  collector decides, which differs between runs. Adding them later has no effect.
- **`getmetatable`** returns `nil` for strings and game objects.
- **`x ^ y`** only works with whole-number exponents (`2^10`, `x^-2`). Use `math.sqrt` for square roots.
- **`string.format`** (sim): `%e %f %g` refuse NaN and infinity; `%a` prints the same on every system.
- **`string.pack`, `unpack`, `packsize`** (sim): the options `l`, `L` (C `long`: 4 bytes on Windows, 8 on Linux and
  macOS), `T` and `!` without a size are refused; use sized options such as `i8`, `I4`, `!8`.
- `tostring(0/0)` is `nan` everywhere.

## Limits

- **Instruction budget:** each call into your script (a hook, the main chunk) may run about 10 million Lua
  instructions. Library functions that do a lot of work at once (`string.rep`, `table.concat`, `table.move`,
  `table.sort`, `table.insert`/`remove`, `table.create`) count by the amount of work; the pattern functions (`string.find`, `match`,
  `gmatch`, `gsub`) count every matching step, so a pattern that backtracks a lot uses up the budget instead of
  freezing the game. Every new string of 1 KiB or more costs one instruction per 16 bytes (concatenation,
  `string.sub`, `upper`, `format`, `print`, ...), and the functions that read a string without making one count the
  bytes they read the same way (`utf8.len`, `utf8.codepoint`, `utf8.offset`, `utf8.codes`, `string.byte`,
  `string.unpack`). Running out of budget aborts the call; `pcall` cannot catch this.
- **Memory:** 64 MiB per mod and context; one string holds at most **1 MiB**. Exceeding either aborts the call, also
  when you wrap it in `pcall`.
- **Errors:** a script error ends the current call and is logged with a traceback. After **3 errors**, or at once
  after a budget or memory abort, the mod is **suspended** for the rest of the game: the game continues without it
  and tells the player why (see [Errors and the log](#errors-and-the-log)).
- Time never counts: limits are measured in instructions and bytes, so the same script behaves the same on a slow
  and a fast PC.
- **Game-side limits** (a call that breaks one fails like any other error): one event handler call may produce at
  most 256 effects, of them at most 16 `oa4.events.emit` and 4 `oa4.messages.show`; one flush dispatches at most 4096
  events (later emits are dropped and logged); at most 32 message boxes wait for the player (later ones are dropped).
  In the ui context at most 32 messages wait, a mod has at most 16 Extras entries and 4 open dialogs, field and
  button ids have at most 32 characters; one call issues at most 64 player commands (`oa4.commands.*`), and a mod
  may open at most 16 dialogs in a row from `on_close` handlers (each one opened when the player closed the last). Text keys have at most 64 characters; texts that reach a window (messages,
  dialogs, labels) are cut after 4096 bytes, control characters in values become `?`. Error messages and log output
  of a script are cut after 1024 (errors) or 4096 bytes (log), with control characters escaped.

## Errors and the log

The game never stops because of a mod (owner decision D5). What happens when your script fails:

- **One call fails, nothing else.** A failing event handler applies none of its effects; a failing filter is skipped
  and the value goes on unchanged to the next mod. The rest of the game is not affected.
- **Error record.** Every failed call writes one ERROR record to the game log (`<user dir>/logs/openA4.log`) in your
  mod's own log module `mods.<id>`: mod id and version, context, hook, game date and tick, which error it was
  (`error 2 of 3`), the hook's arguments, the instruction and memory counters and the Lua traceback:

  ```text
  mod 'my_mod' 1.0.0 (sim) hook 'time.month' at 001-05-01 00:00 tick 0: error 1 of 3: scripts/main.lua:4: boom
    arguments: year=1 month=5
    counters: 2000 of 10000000 instructions, 61234 of 67108864 bytes
    stack traceback:
        [C]: in function 'error'
        scripts/main.lua:4: in function <scripts/main.lua:3>
  ```

  A budget or memory abort says `instruction budget exceeded (suspended at once)` or `memory cap exceeded
  (suspended at once)` instead of `error n of 3`.
- **Suspension.** After the third error in a context, or at once after a budget or memory abort, the mod is
  suspended: its hooks are skipped for the rest of the game, the log says why (`suspended for the rest of the game at
  <date>: ...`) and a message box in the game's style tells the player, e.g. *MOD MY_MOD 1.0.0 (MY_MOD.ZIP)
  ANGEHALTEN: 3 SKRIPTFEHLER, ZULETZT IN TIME.MONTH. DETAILS IM LOG.* (English: *... SUSPENDED: 3 SCRIPT ERRORS, LAST
  IN TIME.MONTH. DETAILS IN THE LOG.*). A mod whose sim script cannot start (an error in the main script, a newer
  API) and an installed mod that cannot load (package or `mod.json` error, missing dependency, ...) are shown the same
  way when a game starts.
- **Saves.** The sim context's error count and its suspension (reason and game date) are saved in `OPENA4.JSON`, so a
  loaded game suspends your mod at the same error as the game that was never saved. Errors and suspension never
  change the original's files: a save with no mods or without errors is written exactly as before. The ui context
  counts its own errors; its suspension lasts until the game is closed and is not saved (the ui context cannot change
  the game).
- **Your own log lines.** `print` and `oa4.log.*` go to `mods.<id>` too (`oa4.log.error` does not count as an error).
- **More or less detail without a rebuild:** start the game with `--log-level info,mods.my_mod=trace` (or set the
  environment variable `OPENA4_LOG` to the same text). `mods.lua=trace` logs every hook call of every mod with its
  instruction count; `mods` holds the loading of packages and the resolver.
- **Crash reports.** If the game crashes while your hook runs, the crash report (`<user dir>/crash/`) lists the call
  under "Active scopes" as `mod_hook ... mod=<id> <version> context=<sim|ui> hook=<name>`, and its app info lists the
  game's mods with version, package hash and state (running, suspended), and the ui scripts (`mods.ui[n]`).
- **Support bundles** for a bug report: in the game *System > Mods > SUPPORT-PAKET / SUPPORT BUNDLE* (key `P`), or
  `openA4-cli support-bundle <out-dir> [--mods-dir <dir>]` without the game. Both copy the logs and crash reports into
  a folder `opena4-support-<UTC time>/` with a `manifest.txt` that lists the same app info (in the game also the
  running game's mods) and the installed mods of the mods folder (`mods.installed[n]`: id, version, package hash, on /
  excluded / error with the reason). The game writes it to `<user dir>/support/` and shows the folder (button *ORDNER
  OEFFNEN / OPEN FOLDER*). It holds no saved games. **Personal data:** file paths in the logs and reports can contain
  the Windows user name, so the bundle's text files write the home folder as `~`; the logs also name the address of a
  mod index you set on the Online page of the Mods window; crash dumps (`.dmp`, Windows) hold parts of the game's
  memory and are copied as they are. The window says so too; look through the folder before you post it publicly.

## Lua 5.5: what changed from 5.4

OpenA4 1.0 uses Lua 5.5 (manual section [8](https://www.lua.org/manual/5.5/manual.html#8) lists every
incompatibility). What a mod author notices:

- **`for` loop variables are read-only.** `for i = 1, n do i = i + 1 end` no longer compiles ("attempt to assign to
  const variable 'i'"); the same for `for k, v in pairs(t)`. Copy it first: `local i = i`.
- **`global` is a reserved word.** It cannot be a variable or field name any more (`local global`, `t.global`,
  `{global = 1}`); write `t["global"]` if you must. New: `global` declarations. Once a block declares a global
  (`global counter`, `global function f() end`, `global<const> LIMIT = 10`), every other free name in that block must
  be declared too, also `oa4`, `print` or `string` (`global oa4, print, string`), so a typo like `conut = 1` becomes a
  compile error instead of a new global. Scripts without `global` work as before.
- **Floats print with as many digits as needed to read them back:** `tostring(1/3)` is `0.33333333333333331`
  (5.4: `0.33333333333333`), `0.1 + 0.2` is `0.30000000000000004`. Short values stay short (`0.1`, `2.5`). Format
  floats for players with `string.format("%.2f", x)`; in the sim context use integers anyway.
- **`error()` / `error(nil)`** now gives the message `<no error object>` instead of `nil`.
- **New:** `table.create(n [, m])` makes a table with room for `n` list and `m` other entries (charged per slot).
  `utf8.offset` also returns where the character ends.
- **Instruction counts** can differ slightly from Lua 5.4 (Lua does not promise the same compiled code); scripts far
  below the budget see no difference.
- Not relevant in the sandbox: the garbage-collector options (`collectgarbage` does not exist here) and the C API.

`openA4-cli mod check` loads every script with Lua 5.5, so both language changes show up there as errors with the
line.

## Writing deterministic scripts (sim context)

A sim script must give the same game on every PC and after every save/load: keep game state in `oa4.storage`, use
integers, draw random numbers only with `oa4.random`, do not depend on the `pairs()` order of table keys or of
`oa4.storage` after a load, never use addresses (`tostring` of a table), keep filters pure. The rules with their
reasons are in [determinism.md](determinism.md); `openA4-cli mod check` tests them ([mod-check.md](mod-check.md)).

## Writing a script

A sim script (`contents.scripts.sim` in `mod.json`, usually `scripts/main.lua`) registers its hooks while it runs;
later registrations are errors. A ui script (`contents.scripts.ui`) runs separately and can only talk to the game
through player commands.

```lua
-- Filter: gets the game's value and returns the value to use. Filters must be pure: no effects, no random draws,
-- no oa4.storage writes, no hidden state.
oa4.filter("economy.bank.rate", function(rate, ctx)
  return math.min(rate + 1, 99)  -- ctx.economy_index, ctx.surcharge
end)

-- Event handler: runs at the end of the tick, before the game-end check; changes the game through effects.
oa4.on("economy.tax_paid", function(ev)
  oa4.economy.book("buses", "income", ev.amount // 10)
  oa4.messages.show("refund", ev.amount // 10)  -- your text "refund" from texts/<lang>.json, %1 = the amount
end)

-- Saved data: only oa4.storage survives saving and loading.
oa4.on("game.init", function(ctx) oa4.storage.refunds = 0 end)

-- Events between mods: "<your mod id>.<name>", up to 4 integers, delivered in the same tick.
oa4.on("time.month", function(ev) oa4.events.emit("my_mod.new_month", ev.month) end)
oa4.on("my_mod.new_month", function(ev) oa4.log.info("month", ev.data[1]) end)
```

All effects of one handler call are checked first and then applied together; if one is invalid or the handler
raises an error, none of them is applied.

## Saved data (`oa4.storage`)

`oa4.storage` is a table that is saved with the game. It may hold booleans, **integers**, strings (up to 64 KiB) and
tables with integer or string keys, nested at most 16 levels, at most 1 MiB in all. **No floats** (store per mille
integers instead), no functions and no metatables. Everything else in your script (locals, globals, upvalues) is lost
when the game is saved and loaded, so keep game-relevant state in `oa4.storage`.

- `game.init(ctx)`: a new game starts (or your mod is new to a loaded save): fill `oa4.storage`.
- `game.migrate(ctx, from_version, storage)`: the save was written by another version of your mod: convert `storage`
  and return it.
- `game.load(ctx)`: after loading: rebuild caches. It must not change `oa4.storage` (the change is undone).
- `game.save(ctx)`: just before saving: last chance to update `oa4.storage`.

## Randomness

`math.random` does not exist in the sim context. `oa4.random(lo, hi)` draws from your mod's own generator: seeded
from the game and your mod id, saved with the game, separate from the game's own random numbers (so your mod never
changes what the original game would roll). It works in event handlers and `game.init`, not in filters.

## Texts, settings and messages

`oa4.text(key, ...)` returns your text `key` from the `"mod"` member of `texts/<lang>.json` in the player's menu
language (English as fallback), with `%1`..`%9` replaced by the arguments. Like all game texts it may use only
characters of the game's font (capital letters, digits, common punctuation, umlauts). `oa4.mod.settings` holds the
values of the settings declared in `mod.json`, as the player set them.

## What the player sees of a ui script

A ui script (`contents.scripts.ui`) starts with every game, new or loaded, with the settings the player chose in the
Mods window. It runs only when something happens: the map screen opens (`ui.screen_opened`, `ev.name == "map"`), a
game window opens (`ui.window_opened`), the player chooses one of its Extras entries or closes one of its dialogs. The
game stands still while a message or dialog of a mod is open, as with the original's own windows.

- **`oa4.ui.message(key, ...)`** shows a message box like the game's own (the advisor's portrait), also when the
  player switched messages off.
- **`oa4.ui.dialog{...}`** opens a window in the game's style: the `title` in the caption bar, the `text` word-wrapped
  (longer than 12 lines: scroll arrows, the mouse wheel scrolls), one row per number field (label, white value box,
  down/up arrows; `min` defaults to 0, `max` to 999,999,999, `value` to `min`) and the `buttons` centred at the
  bottom (none: one OK button with the id `ok`). Labels longer than 33 and button labels longer than 24 characters
  are cut. Dialogs are shown one after another. The player uses the mouse (buttons, arrows; the wheel over a field
  changes it), or the keyboard: `B`/`N` move between the fields and buttons, digits type a value (clamped to
  `min`..`max` when the field is left), Backspace deletes a digit, `+`/`-` step, SPACE or `E` presses the selected
  button. **Esc or a right click** closes the dialog with the button `cancel` if it has one, else with its last
  button, so `on_close(button, values)` always runs; `values` holds every field by id.

  ```lua
  oa4.ui.dialog{
    title = "loan_title", text = "loan_text",
    fields = {{id = "amount", label = "amount", value = 100, min = 10, max = 500}},
    buttons = {{id = "ok", label = "take"}, {id = "cancel", label = "cancel"}},
    on_close = function(button, values)
      if button == "ok" then oa4.commands.loan_take{amount = values.amount, term = 2} end
    end,
  }
  ```

- **`oa4.ui.extras_entry(key, fn)`** adds an entry to your mod's page in the Extras menu: *System > Mods*, select
  your mod, *EXTRAS* (key `X`; the button appears only in a running game and only for mods with entries). Choosing an
  entry closes the Mods window and runs `fn()`; a dialog it opens appears at once.
- **Settings.** The `settings` of `mod.json` (bool, int with `min`/`max`, choice) get a page in *System > Mods >
  EINSTELLUNGEN / SETTINGS* (key `S`): `B`/`N` row, SPACE/`E`/`+` next value, `-` previous. They are the defaults of
  the next new game; a ui script reads them from `oa4.mod.settings` when the game starts (a mod that changes the game
  itself keeps the settings of the game it was started with).
