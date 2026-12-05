# Mod scripts (Lua): the sandbox rules

> **Status:** the script runtime and the hook dispatch exist, but the game does not load mod scripts yet. The full game
> API (`oa4.*`) follows in a later step; this page lists the rules every script runs under and the first hook
> functions (see *Hooks (preview)*). Design background: [`../design/mod-api.md`](../design/mod-api.md) sections 4-6.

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

## Hooks (preview)

A sim-context script registers its hooks while its main script (`scripts/main.lua`) runs; later calls are errors.
Names and arguments come from the hook list in the design (section 6.6). This is a preview: names may still change
until the API is released.

```lua
-- Filter: gets the game's value and returns the value to use. Filters must be pure: no effects, no hidden state.
oa4.filter("economy.bank.rate", function(rate, ctx)
  return math.min(rate + 1, 99)  -- ctx.economy_index, ctx.surcharge
end)

-- Event handler: runs at the end of the tick, before the game-end check; may change the game through effects.
oa4.on("economy.tax_paid", function(ev)
  oa4.economy.book("buses", "income", ev.amount // 10)
end)

-- Events between mods: "<your mod id>.<name>", up to 4 integers, delivered in the same tick.
oa4.on("time.month", function(ev) oa4.events.emit("my.mod.new_month", ev.month) end)
oa4.on("my.mod.new_month", function(ev) print(ev.data[1]) end)
```

Effects (event handlers only): `oa4.economy.book(category, kind, amount)` (`"trains"`/`"buses"`/`"subsidiaries"`,
`"income"`/`"expense"`, 0 to 999,999,999), `oa4.economy.set_index(value)` (clamped to the game's range),
`oa4.bank.set_closed(closed)`, `oa4.events.emit(name, ...)`. All effects of one handler call are checked first and
then applied together; if one is invalid or the handler raises an error, none of them is applied. Read functions:
`oa4.date()`, `oa4.cash()`.
