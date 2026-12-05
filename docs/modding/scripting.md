# Mod scripts (Lua): the sandbox rules

> **Status:** the script runtime exists, but the game does not run mod scripts yet. The game API (`oa4.*`) and the
> hooks follow in later steps; until then this page lists the rules every script runs under. Design background:
> [`../design/mod-api.md`](../design/mod-api.md) section 4.

Mod scripts are **Lua 5.4** files in the `scripts/` folder of a [mod package](packages.md). Each mod gets its own Lua
state per context, so mods never see each other's variables:

- **sim context:** runs inside the game's tick. Everything it does must give the same result on every PC and after
  saving and loading, so the library is reduced to functions that are exact everywhere.
- **ui context:** runs between ticks for messages and windows. Same rules, plus the full `math` library.

## What is available

| Library | Available |
|---|---|
| base | `assert error ipairs next pairs pcall xpcall select type tostring tonumber rawequal rawget rawset rawlen getmetatable setmetatable print require _G _VERSION` |
| `string` | everything except `string.dump` |
| `table`, `utf8`, `coroutine` | everything |
| `math` (sim) | `abs max min tointeger type ult maxinteger mininteger floor ceil fmod huge pi sqrt` |
| `math` (ui) | everything |
| not available | `load loadfile dofile collectgarbage warn`, and the `io os debug package` libraries |

Changed behaviour:

- **`print(...)`** writes to the game log, tagged with your mod's id.
- **`require("name")`** loads `scripts/name.lua` from **your own mod package** (`require("ai.routes")` loads
  `scripts/ai/routes.lua`). Names may contain letters, digits, `_` and `.` only. Each module runs once; later calls
  return the cached result. Compiled Lua (bytecode) is refused; ship source files.
- **`setmetatable`** refuses metatables with `__gc` (finalizers) or `__mode` (weak tables): both run when the garbage
  collector decides, which differs between runs. Adding them later has no effect.
- **`getmetatable`** returns `nil` for strings and game objects.
- **`x ^ y`** only works with whole-number exponents (`2^10`, `x^-2`). Use `math.sqrt` for square roots.
- **`string.format`** (sim): `%e %f %g` refuse NaN and infinity; `%a` prints the same on every system.
- `tostring(0/0)` is `nan` everywhere.

## Limits

- **Instruction budget:** each call into your script (a hook, the main chunk) may run about 10 million Lua
  instructions. Library functions that do a lot of work at once (`string.rep`, `table.concat`, `table.move`,
  `table.sort`, `table.insert`/`remove`, pattern functions) count by the amount of work. Running out of budget aborts
  the call; `pcall` cannot catch this.
- **Memory:** 64 MiB per mod and context. Exceeding it aborts the call, also when you wrap it in `pcall`.
- **Errors:** a script error ends the current call and is logged with a traceback. After **3 errors**, or at once
  after a budget or memory abort, the mod is **suspended** for the rest of the session: the game continues without it
  and tells the player why.
- Time never counts: limits are measured in instructions and bytes, so the same script behaves the same on a slow
  and a fast PC.

## Writing deterministic scripts (sim context)

- `pairs()` visits string, number and boolean keys in the same order on every system. With **tables or functions as
  keys** the order changes from run to run: use `ipairs` over an array, or sort the keys first.
- `tostring()` of a table or function contains a memory address: never use it as a key or in game logic.
- `table.sort` is not stable, but its result is the same on every system.
- Coroutines are fine within one call; they are not saved with the game.
