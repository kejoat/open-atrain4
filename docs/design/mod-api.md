# Mod system and Lua API (design proposal, M8)

Status: **proposal, 2026-12-05**. Owner decisions are collected in section 10; once taken they become an ADR (or
amend [0002](../decisions/0002-mods-data-and-lua.md) / [0008](../decisions/0008-mod-packages-and-options-menu.md))
and this page is updated. Work packages: [`../roadmap/m8.md`](../roadmap/m8.md).

Binding inputs: ADR 0002 (rule options + data mods + sandboxed Lua, never native plugins), 0003 (logging, crash
reports), 0006 (original save files + `OPENA4.JSON` sidecar, old saves never break), 0008 (zip or folder + `mod.json`,
Extras entry in the System menu, everything off after install), 0009 (vanilla bit-exact), 0012 (de/en menus, per-user
data folder), 0013 (no automatic downloads), 0014 (reproducible RNG).

## 1. Goals and non-goals

Goals:

1. **Vanilla stays bit-exact.** With no options and no mods, the effective rules hash equals the vanilla hash and no
   hook is ever called (one branch per call point).
2. **Mods are deterministic.** The same save + the same mods + the same player commands give the same state on every
   run, after a save/load in the middle, and on Windows and Linux.
3. **Mods cannot hurt the player's PC** (no file, network, process or OS access; bounded CPU and memory) and cannot
   crash the game (every mod error becomes a log entry and a message, never a crash).
4. **Saves stay compatible:** the original's files keep their layout, so a save made with mods still loads in the
   original game in DOSBox (which then plays it with its own rules); mod data lives in the sidecar.
5. **Stable, versioned API** so mods keep working across releases.

Non-goals for M8: native code plugins (never), multiplayer, adding new record types beyond the original's fixed
tables (new vehicle models, new news events; see decision D7), high-resolution/true-colour art (D6), online mod
download (D4).

## 2. How comparable projects do it

| Project | Script/data model | State and saves | Security / determinism | Versioning |
|---|---|---|---|---|
| **OpenTTD** GameScript (Squirrel) + NewGRF (data + callbacks) | GS runs as a cooperative script, suspended after a configurable opcode budget (`script_max_opcode_till_suspend`) and resumed next tick; NewGRF properties override data by id, callbacks compute values | `Save()` returns a plain table (max 25 levels, no class instances), `Load(version, data)` | opcode budget, no OS access; NewGRF callbacks are pure | per API version `compat_N.nut` scripts emulate older APIs |
| **OpenRCT2** plugins (JavaScript, duktape) | `registerPlugin({name, version, authors, type, licence, minApiVersion, targetApiVersion, main})`; types *local*, *remote*, *intransient* | plugin storage per park | in multiplayer only *remote* plugins may change game state, and only inside custom **game actions** (commands), so all clients stay in sync | `targetApiVersion` selects old behaviour where the API changed |
| **OpenMW** (Lua 5.1 + extras) | `.omwscripts` registers global/local/player/menu scripts; available packages depend on the script type | `onSave()` returns data, `onLoad(savedData, initData)`; `onInit` when a script is new to a save | sandbox, per-type package lists | `core.API_REVISION`, incremented on every API change |
| **Factorio** (modified Lua 5.2) | `info.json` (`dependencies` with `?` optional, `!` incompatible, version operators), events like `on_tick` | only the `storage` table is persisted; `on_load` must not change game state | Lua modified for deterministic lock-step multiplayer | game version in `info.json` |

What we take: data overrides by stable id plus pure "callbacks" (NewGRF) = our **filters**; plain-data save tables
with a version-aware load (OpenTTD, OpenMW, Factorio) = our **storage + migrate**; state changes only through
validated effects/commands (OpenRCT2 game actions); separate script contexts with different package lists (OpenMW)
= our **sim** and **ui** contexts; an integer API revision with compatibility shims (OpenMW, OpenTTD); Factorio's
dependency syntax ideas. What we do differently: a hook that runs out of budget is **aborted**, not suspended, because
our hooks run inline at fixed tick positions and must return before the tick continues.

## 3. Layers

```mermaid
flowchart TB
  App["App (openA4): wires everything, owns the game thread"]
  UI["ui: System menu → Extras: rule options, mod browser (plain data models, no Lua)"]
  ModsUi["mods_ui: Lua ui context (messages, Extras entries, dialogs, player commands)"]
  Mods["mods: manifest, catalog, resolver, package reader, rule patches, Lua runtime + sim API, sidecar records"]
  Content["content: virtual file system (imported data + mod layers)"]
  Save["save: OPENA4.JSON sidecar"]
  Sim["sim: RuleSet, RuleOptions, ModHooks interface (no Lua, no I/O)"]
  Core["core / formats / world"]
  App --> UI & ModsUi & Mods
  ModsUi --> Mods & UI
  Mods --> Content & Save & Sim
  UI --> Sim
  Content --> Core
  Sim --> Core
```

- **`sim`** knows nothing about Lua or files. It gets three inputs: the **`RuleSet`** (every number a mod may change,
  vanilla values read from the player's own EXE or fixed by the spec), the **`RuleOptions`** (named switches, today
  `sim/rules.hpp`) and a **`ModHooks`** interface (like the existing `World` seam: default no-op, a bitset says which
  hooks have subscribers, so an unused call point costs one bit test).
- **`mods`** (new library, planned in [`plan.md`](../plan.md) section 2) implements `ModHooks` with Lua, reads mod
  packages, resolves dependencies, applies rule patches, mounts data layers in `content`, and produces the sidecar's
  mod records. It links `sim`, `content`, `save`, `formats`, `core`; never `ui`, `render` or `platform`.
- **`mods_ui`** (small library) holds the ui-context bindings, because those need `ui`/`render` types. The mod
  browser screen in `ui` takes plain data (a list model) so `ui` does not link `mods`.
- **sol2 stays inside `src/mods/lua/`.** Bindings are registered from one table-driven registry (name, kind, context,
  `since` revision, argument/return types), which also generates the API reference. Swapping sol2 for the plain C API
  later would touch only that folder.

## 4. Lua runtime and sandbox

### 4.1 Build

- **Lua 5.5.x** (ADR 0002, version per ADR [0019](../decisions/0019-lua-version-for-1.0.md); 5.5.1), built **as
  C++** so Lua errors unwind C++ destructors (`SOL_EXCEPTIONS_SAFE_PROPAGATION` is then valid), through a vcpkg
  overlay port with these settings (and small source patches since M8.13: the pattern matcher in `lstrlib.c` and the
  string comparisons report their work, see 4.4 and [`mod-security.md`](mod-security.md); NaN/inf are printed the
  same on every C library; `luaL_Buffer` results are regular strings, not 5.5's external strings, so the allocator
  caps and charges them):
  - a constant string-hash seed (`oa4_lua_newstate` passes it to `lua_newstate`): upstream seeds it from `time(NULL)`
    and an address (`luaL_makeseed`), so `pairs()` order over string keys could differ between runs.
  - `l_randomizePivot` = 0: `table.sort` keeps equal elements in the same order on every run.
  - `LUA_COMPAT_GLOBAL=0`: `global` is a reserved word, as the 5.5 manual defines the language.
  - `luai_numpow` = deterministic power: exact for integer exponents (square-and-multiply), error for others.
    `pow()` from the C library is not guaranteed to round the same on MSVC and glibc.
  - strict floating point (`/fp:precise`, `-ffp-contract=off`, never fast-math) so `+ − × ÷` on floats give the same
    bits on both platforms.
- **sol2** (vcpkg 3.5.0 with vcpkg's Lua 5.5 patch `lua-5.5.diff`, ADR 0019) with `SOL_ALL_SAFETIES_ON` and
  `SOL_EXCEPTIONS_SAFE_PROPAGATION`. All numbers crossing the API are checked by our own range-checked conversions
  (not by implicit casts).

### 4.2 States and contexts

- **One `lua_State` per mod and context** (recommendation D1): a mod with sim and ui scripts gets two states. Own
  states give per-mod memory accounting, per-mod budgets and no way for one mod to read another mod's globals.
- **sim context:** deterministic, runs inside the tick, may read the game state, may change it only through effects
  (section 6.3), persists data only in `storage`.
- **ui context:** runs between ticks on the game thread for presentation (messages, Extras entries, simple dialogs).
  It may read a snapshot of the state and may change the game only by issuing **player commands** (the same commands
  a click produces; they are recorded for replays), never directly. It has no `storage` that reaches the save.
- Mods talk to each other only through published **events** (`oa4.events.emit("<mod_id>.<name>", data)`,
  delivered in the sim context at the next flush point) and through declared dependencies; there is no shared global
  table.

### 4.3 Allowed library (sim context)

| Library | Available |
|---|---|
| base | `assert error ipairs next pairs pcall xpcall select type tostring tonumber rawequal rawget rawset rawlen getmetatable`; `setmetatable` wrapped: refuses `__gc` and `__mode` (finalizers and weak tables run when the GC decides); `print` → mod log at INFO |
| removed | `load`, `loadfile`, `dofile`, `collectgarbage`, `string.dump`, the standard `require`, all of `io`, `os`, `debug`, `package` |
| `require(name)` | own version: loads `scripts/<name>.lua` from the **same mod package only**, text chunks only (mode `"t"`, binary chunks can crash the VM), sandbox environment, cached |
| `string table utf8 coroutine` | yes (coroutines only within one hook call; they are not saved) |
| `math` | `abs max min tointeger type ult maxinteger mininteger floor ceil fmod huge pi`; `sqrt` (IEEE exact); **no** `sin cos tan asin acos atan exp log random randomseed` |
| `oa4.*` | the game API (section 6) |

The ui context gets the same list plus the full `math` library (floats are harmless there) and `oa4.ui.*`.

### 4.4 Limits

- **Instruction budget** per hook call (count hook every 1,000 VM instructions; default budget 10 million
  instructions per call, configurable per context; *to be tuned with a benchmark in M8.7*). On overrun the hook
  raises an error and **re-arms itself to fire on every following instruction**, so `pcall` inside the script cannot
  swallow the abort; the call unwinds to C++.
- **Memory cap** per state through a counting `lua_Alloc` (default 64 MiB per mod). Exceeding it fails the
  allocation (`LUA_ERRMEM`), handled like any mod error. Note: a host function counts as one instruction, so host
  functions that can be expensive (string building, table copies) check sizes themselves, and host-side queues
  (effects, ui messages, Extras entries, dialogs) have their own count limits (M8.13).
- **Pattern matching** (`string.find/match/gmatch/gsub`) is charged per matching step, scanned character and compared
  byte (patched `lstrlib.c`, M8.13), so backtracking cannot freeze the game.
- **Never wall-clock limits:** aborting on time would make results depend on the PC. Hook timing is measured only for
  the log and the diagnostics overlay ("slow mod" warning).
- Recursion depth: Lua's own C-stack limit (`LUAI_MAXCCALLS`) turns deep recursion into a normal error.

## 5. Hooks: where they run in the tick

Two kinds (names are stable dotted strings, section 8):

- **Filters** compute a value the simulation then uses: they get the current value (the vanilla result, or the
  previous mod's result in load order) and a read-only context, and return a value of the declared type and range.
  **Filters are pure:** effects and `storage` writes are disabled while a filter runs, so the sim (and the ui, e.g. to
  grey out the bank button) may call a filter any number of times without changing determinism. The vanilla
  computation always runs first, so its RNG draws happen exactly as without mods.
- **Events** report something that happened. They are queued while the tick runs and dispatched in order of
  occurrence at the **flush point**; handlers may produce effects. Lifecycle events (`game.*`) run outside the tick.

Tick positions (step numbers of [`../spec/main-loop.md`](../spec/main-loop.md) "Order of work inside one tick"):

| Tick step | What mods get |
|---|---|
| 6 dispatch | queued **player commands** (also those issued by ui-context scripts) execute here, like clicks; command filters (e.g. `economy.bank.open`, `construction.price`) run inside them |
| 7 clock (Monday 0:00 weekly jobs) | filters of the weekly jobs; events `time.week`, `market.weekly`, `news.fired` queued |
| 9 `sim_hourly` incl. `sim_daily` at 0:00 | filters at their spec points (taxes, bank, interest, dividends, stock prices, monthly results, valuation); events `time.hour`, `time.day`, `time.month`, `time.fiscal_year`, `time.season`, `economy.*` queued |
| 11 `vehicle_step` | filters `vehicle.revenue`, `vehicle.running_cost`; events `vehicle.*` queued |
| 16 town growth | events `city.grew` queued |
| **16b (new) flush point** | queued events are dispatched in order, each handler as one transaction (section 7); mod-to-mod events emitted here are dispatched in the same flush, up to a fixed depth (8), then dropped with an error |
| 17 `check_game_end` | filter `game.end_check` (e.g. a "cash floor" mod), then events `game.won` / `game.lost` (dispatched at once, the game ends after them) |

Player commands are implemented (M8.0): `oa4/sim/commands/command.hpp` lists them (stable names, i32 fields,
`CommandRecord` for serialisation), `execute.hpp` applies or validates them, `Simulation::submit/schedule/execute_now`
runs them at step 6 and keeps the journal that replays a run; `oa4.commands.<name>(...)` (6.4) will map onto them.

The flush point lies **before** the game-end check on purpose: a June-1 tax payment that empties the cash is booked
at step 9 and the game-end check at step 17 declares bankruptcy in the same tick (economy.md section 8), so an
`economy.tax_paid` handler must run before step 17 to be able to react.

**Threading:** the game currently runs the simulation and the presentation on one thread. All Lua runs on that
thread; worker threads may only read and hash mod packages at start-up. If the simulation later moves to its own
thread, sim-context states move with it, and the ui context talks to it only through commands and read-only
snapshots.

**Cost:** with no subscriber a call point is one bit test. Event payloads are built only when the hook has
subscribers. A benchmark in M8.8 checks that fast-forward speed with no mods stays unchanged and records the cost of
an empty handler on `vehicle.arrived` (the most frequent event).

**Implementation (M8.8):** `oa4/sim/mod_hooks.hpp` holds the hook catalogue (ids, names, kinds, spec references,
argument names, filter ranges), the `ModHooks` interface (subscriber bitset, event queue, `run_filter`/`run_event`)
and the call-point helpers `hooks::filter`/`emit`/`post`/`flush`; `oa4/scripting/lua_hooks.hpp` binds sandboxed
sim-context states to it (`oa4.on`, `oa4.filter`, the effects of 6.3 that exist so far, a minimal read API; the full
API v1 is M8.9). Decisions taken there:

- The hooks pointer rides in `RuleOptions::hooks` (not compared, not saved), so the economy, bank, transport and city
  rules reach their call points through the rules they already read; `Simulation::set_hooks` keeps the attached
  network's copy in step.
- Filters see the state read-only and get no effect sink; inside a Lua filter every effect function raises an error.
  A result outside the declared range is refused (vanilla value, error log). `ModHooks::set_verify_filters` runs every
  filter twice and refuses a result that changes (hidden state in a "pure" filter); the tests run with it.
- Each handler's effects are validated first and then applied all or none (`hooks::apply_effects`); the next handler
  sees the result. A Lua error in a handler discards its effects.
- Command events (`economy.loan_taken`, `vehicle.bought`/`sold`, `construction.built`/`removed`) are queued by
  `Simulation` after a command executed (not for `free` editor commands), never inside the command layer:
  `Simulation::check` runs commands on copies and mutes the queue.
- `game.end_check` runs after the vanilla `check_game_end` (whose milestone bookkeeping stays untouched) and may
  replace its outcome; the `game_won`/`game_lost` event of the UI list follows the filtered outcome (`kLostByMod` = 3
  as the reason when a mod ends the game).
- `news.fire` may only cancel (return 0): another id would skip that news' own variant draw. A mod that wants
  another news fires it with the effect `oa4.news.fire(id)` (M8.9).
- `construction.price` (M8.9) runs once per price in every construction tool (`transport::filtered_price`: drag,
  slope, station / bus stop, station stage, building tools, land tool) with the original's tool number k (3.8.1),
  the cells, the level and the remove flag; the result replaces the total the tool tests and books (land included).
- The lifecycle hooks `game.*` of 6.1 run outside the tick through `LuaModHooks::game_init/game_save/game_load`
  (M8.9); the sidecar that stores their `ModRecord`s is M8.10.
- Events are dispatched every tick at 16b, so the queue is empty between ticks and needs no place in the save. A
  command run with `execute_now` between ticks queues its event for the next tick's flush; a save taken right then
  would lose it (M8.10 must flush or store it).

## 6. API surface (v1)

**Implemented in M8.9** (`src/scripting`; reference generated from the registry: [`../modding/lua-api.md`](../modding/lua-api.md)).
Differences to the draft below, decided while building it:

- The read function `oa4.economy()` is `oa4.economy.status()`: `oa4.economy` is also the table of the effects.
- Text placeholders are `%1`..`%9` (`%%` = `%`): the game font has no braces, so `{1}` could not pass the mod-text
  check.
- `mods_ui` is not a separate library: the ui context produces plain data (messages, Extras entries, dialog
  descriptions) and issues commands through a callback, so it needs no `ui`/`render` types and lives in `scripting`
  (`oa4/scripting/mods_ui.hpp`). sol2 stays inside `src/scripting`.
- Effects added to the M8.8 records: `message` (queued in `ModHooks::message_outbox()`, the host resolves the text),
  `news_fire` (needs the city), `growth_budget` (needs the network); `flush` gets the models through `EffectTargets`.
- `oa4.storage` is a field of `oa4`; storage writes in filters are refused when filters are verified
  (`set_verify_filters`), random draws in filters always. `game.load` may not change storage (the change is undone).
- A deprecated name is bound only for mods that declare a revision older than the deprecation; it warns once per
  mod and session. API 1.0 has no deprecations; the path is tested with a fake revision.

### 6.1 Lifecycle (sim context)

| Hook | When | Purpose |
|---|---|---|
| `game.init(ctx)` | new game, after set-up, before the first tick | fill `storage`, read mod settings |
| `game.migrate(ctx, from_version, storage) → storage` | load of a save written with another version of this mod | convert stored data (OpenTTD `Load(version, data)`) |
| `game.load(ctx)` | after a save is loaded and `storage` restored | rebuild caches; **must not change game state** (Factorio's `on_load` rule) |
| `game.save(ctx)` | before the sidecar is written | last chance to update `storage` (no other effects) |

### 6.2 Read API (both contexts; the ui context reads a snapshot)

`oa4.date()` (year, month, day, hour, weekday, season, day type), `oa4.cash()`, `oa4.loans()`, `oa4.accounts(period,
category)`, `oa4.rules.get(id)` (effective rule values), `oa4.options.get(id)`, `oa4.stations()`, `oa4.bus_stops()`,
`oa4.vehicles()` (slot, model, position, load), `oa4.cell(x, y)` (type, height, owner, track), `oa4.stocks()`,
`oa4.economy()` (index, phase), `oa4.subsidiaries()`, `oa4.mod.settings`, `oa4.mod.id`, `oa4.mod.version`,
`oa4.API_REVISION`, `oa4.text(key, ...)` (the mod's own texts in the current menu language, fallback English),
`oa4.log.trace/debug/info/warn/error(...)`. All return copies (plain tables/integers), never references into C++ state.

### 6.3 Effects (sim context, events only)

Each effect is validated like a player command and logged at DEBUG with mod id and values. v1 list:
`oa4.economy.book(category, kind, amount)` (income/expense through the original's booking rules, so balance sheet and
taxes stay consistent), `oa4.messages.show(text_key, args)` (original-style message box, queued to the ui),
`oa4.news.fire(id)` (the original's news handler, including its RNG draw), `oa4.economy.set_index(value)` (clamped
to the original's range), `oa4.bank.set_closed(bool)` (the news-event flag), `oa4.city.add_growth_budget(stop, n)`,
`oa4.random(lo, hi)` (see below; events and `game.init` only, since a draw changes state), `oa4.events.emit(name,
data)`.

**Randomness:** `oa4.random` draws from a **per-mod generator** (seeded from the game seed and the mod id, state kept
in the sidecar), never from the game's generator, so a mod that rolls dice does not shift the original's random
sequence (rng.md, ADR 0014).

### 6.4 ui context

`oa4.ui.message(text_key, args)`, `oa4.ui.extras_entry(text_key, callback)` (adds an entry to the mod's page in the
Extras menu), `oa4.ui.dialog{...}` (simple dialog from labels, buttons, number fields, laid out by the game in the
original style), `oa4.commands.<name>(...)` (issue a player command), events `ui.screen_opened`, `ui.window_opened`,
`ui.message_shown`. In the app (2026-12-06) the Extras entries are on the mod's page of *System > Mods* (*EXTRAS*) and
the dialogs are windows in the original style, shown one after another; Esc answers with the button `cancel` or the
last button (player view: [`../modding/scripting.md`](../modding/scripting.md)). Map overlays (`render.map_overlay`: markers on cells in palette colours) are planned for a later
revision of API 1 (`since` > first release).

### 6.5 Storage

`storage` is a table per mod in the sim context, saved in the sidecar. Allowed values: booleans, **integers**,
strings (≤ 64 KiB each), and tables with string or integer keys, nesting ≤ 16 levels, total ≤ 1 MiB serialized.
**No floats** (cross-platform risk; use per-mille integers), no functions, userdata or metatables. Serialization is
canonical (keys sorted) so the sidecar is stable. Everything outside `storage` (locals, upvalues, coroutines) is lost
on save/load; the determinism test (section 9) catches mods that depend on it.

### 6.6 First hook list (derived from the specs)

Kind: F = filter, E = event. Context: all sim unless marked ui.

| Hook | Kind | Arguments → return | Call point (spec) |
|---|---|---|---|
| `time.hour`, `time.day`, `time.week`, `time.month`, `time.fiscal_year`, `time.season` | E | date | main-loop.md *Hourly*, *Daily*; economy.md 7 |
| `economy.tax.due` | F | closed year's profit, assets → due (i32 units) | economy.md 7 step 4, 8 (1 April) |
| `economy.tax.pay` | F | due → amount paid | economy.md 8 (1 June 09:00) |
| `economy.tax_paid` | E | amount | `EventKind::tax_paid` |
| `economy.bank.open` | F | day type, office hours → bool | economy.md 9.1 |
| `economy.bank.rate` | F | economy index, surcharge flag → % (6…19) | economy.md 9.2 |
| `economy.bank.limit` | F | assets, loans → limit | economy.md 9.2 |
| `economy.loan_taken`, `economy.loan_repaid`, `economy.loan_reminder` | E | slot, amount, due | economy.md 9.3, 9.4 |
| `economy.deposit_interest` | F | lowest cash → interest | economy.md 9.5 |
| `economy.dividend_rate` | F | price, last Saturday's price → rate | economy.md 9.6 |
| `economy.interest_paid`, `economy.dividends_paid`, `economy.annual_report`, `economy.milestone` | E | amount / profit, text id / level | existing `EventKind`s |
| `economy.monthly_result` | F | subsidiary, turnover, margin → margin | economy.md 4, city-and-market.md 3.3 |
| `game.end_check` | F | cash, year overflow, vanilla outcome → outcome | economy.md 11 |
| `game.won`, `game.lost` | E | reason | economy.md 11 |
| `vehicle.revenue` | F | slot, station, passengers/freight, vanilla revenue → revenue | transport.md 4.6 |
| `vehicle.running_cost` | F | slot, cars → cost | transport.md 4.4 step 1 (every 10 moves) |
| `vehicle.arrived`, `vehicle.departed`, `vehicle.blocked` | E | slot, station/stop, boarded, unloaded, revenue | transport.md 4.6, 4.7 (news 3) |
| `vehicle.bought`, `vehicle.sold` | E | slot, model, price | transport.md 6.1 |
| `construction.price` | F | tool, cells, level, vanilla price → price | transport.md 3.8.2–3.8.5 |
| `construction.built`, `construction.removed` | E | tool, cells, cost | transport.md 3.8, 6.2 |
| `city.grew` | E | site, cell, building type | city-and-market.md 1.3 |
| `market.prices` | F | stock, vanilla new price → price | city-and-market.md 4.3 (04:00) |
| `market.weekly`, `market.broker_event` | E | — / text id | city-and-market.md 4.5, 4.7 |
| `news.fire` | F | news id → id or 0 (cancel) | city-and-market.md 6.2 |
| `news.fired` | E | id, variant | city-and-market.md 6.2 |
| `ui.screen_opened`, `ui.window_opened`, `ui.message_shown` | E (ui) | name / window id / text id | ui.md 2, 3, 5 |

Filters that replace a computation never skip the vanilla computation (RNG order, section 5). Each hook entry in the
registry carries its spec reference, so the generated reference links to the behaviour it changes.

## 7. Data mods and override points

Data mods use no code. A package's data is mounted as a **layer of the virtual file system** (content module) above
the imported game data, in load order; the last layer wins per item.

| Area | Override point | Format in the mod | Validation |
|---|---|---|---|
| Rule values | `RuleSet` keys, e.g. `economy.tax.income_divisor`, `economy.bank.limit_factor` (7/10), `economy.bank.rate_clamp`, `economy.win_cash`, `transport.model.<m>.price/fare/capacity/speed_delay` (transport.md 2.3), construction prices (3.8), `city.growth_budget_cap` (30,000), `market.index_clamp`, `newgame.cash` (economy.md 12), news tables A/CE/CJ and the random pool (city-and-market.md 6.1) | `rules/*.json`: `{ "set": { "<key>": value } }` | key exists, type, range; **range = what the original's field can hold** (u8/u16/i32), so files stay loadable in DOSBox |
| Texts | `A4.FMT` window/message strings by window and record id, the remake's own texts by id, own mod texts | `texts/<lang>.json` (lang `de`, `en`; `fmt`, `messages`, `remake`, `mod`) | encoding to the game font's character set, length fits the window field, messages fit the box (`ui::message_text_fits` / `message_record_fits`), placeholders |
| Pictures | `.256` pictures by file name, palettes (`.COL` bank, `.PAL`) | indexed PNG, same size as the original, the original's palette | size, colour type, palette match |
| Sprites | map sprites by sheet and index (formats/sprites.md) | indexed PNG per sprite | size per slot, transparency index |
| Fonts | glyphs of `ASC08?`/`ASC16?` | 1-bit PNG sheet, optional metrics `fonts/<FILE>.json` (cell height, the sheet's characters) | glyph grid, characters of the font; missing glyphs fall back to the game font |
| Sounds, music | VOC and `.CD` voices by name, CD tracks 02..13 | WAV, Ogg Vorbis, CD-format FLAC | length, sample format, rate; loudness normalised at playback |
| Maps | new map folders (original 16-file set + `map.json` with name/description de/en) | `maps/<folder>/` | the original map validator (M5); file hashes must **not** match any known original map |

**Built (M8.5):** `src/content` `vfs.hpp` (layers, D3 content classes: maps/rules/scripts are game content, the rest
cosmetic), `png_decode.hpp`, `replacements.hpp` (paths, D6 (a) checks, `ArtPolicy` as the extension point for larger
or true-colour art); `src/mods` `vfs_layer.hpp`, `mod_setup.hpp`, `mod_texts.hpp` (`texts/<lang>.json` with `fmt`,
`messages`, `mod`), `mod_maps.hpp` (`maps/<folder>/map.json`; MAPnn names reserved; original map files rejected); the
game checks mod maps with the map file sizes and `world::MapData` and lists them after the original maps. A rejected
file falls back to the next lower layer. Player rules: [`docs/modding/assets.md`](../modding/assets.md).

**Built (D6 (b), post-1.0):** HD art at 2×/3×/4× below `hd/<k>x/` (pictures, sprites), indexed or 8-bit RGB/RGBA;
true colour follows the palette effects through an anchor index (design [`hd-art.md`](hd-art.md));
`Replacements::hd_picture`/`hd_sprite`, `render::HdCanvas`, `MapRenderer::set_hd`, `mods::check_hd_art` in
`mod validate`, `map render --scale --mods-dir`. Player rules: [`docs/modding/hd-art.md`](../modding/hd-art.md).

**Built (2026-12-06):** the game applies cosmetic mods itself (`app::GameArt`: palettes, pictures, map sprites of the
enabled mods in load order, replaced in place, again when the mod manager's selection changes, also in a running game;
never recorded in saves) and shows HD art in the window as layers under the 8-bit canvas (`ui::LayerPlane`,
`app::HdComposer`, `platform::Window::present` with under-layers; design [`hd-art.md`](hd-art.md) 5.1).

**Built (issue #26):** fonts, sounds, music and texts in the game, all cosmetic (D3 (c)): `app::GameArt` keeps the
four fonts and `A4.FMT`, `DIALH.TXT`, `PNAME.TXT` and replaces them in place (game texts in the menu language,
`ArtSource::set_text_language`); the remake's own texts (`app::Text`) are replaced by id through
`app::set_text_overrides` after `app::check_mod_texts` (ids, placeholders, caption length, message box fit), the
same check `mod check` runs. Fonts: `content::read_font_sheet` with optional metrics (`mods::parse_font_metrics`;
the JSON reader lives in `mods`), glyphs the sheet leaves out keep the game font's. Sounds and music:
`content/sound_file.hpp` (WAV, Ogg Vorbis via libvorbisfile, CD-format FLAC; per layer WAV > Ogg > FLAC);
`audio::SoundBoard` takes clips and tracks from `audio::ModSounds` (GameArt), normalises a clip to the RMS of the
original it replaces and music to -16 dBFS RMS (at most +12 dB, peak -1 dBFS), converts music to CD format and
decodes it on the worker thread (a broken file: the CD track). `mod check` stage `assets`
(`mods::check_mod_assets`). Classic loads no mod (#87), so everything is the original there.

Rules: rule patches are merged in load order; two mods setting the same key is a **conflict warning** in the browser
(the later mod wins). The final `RuleSet` is serialized canonically and hashed (SHA-256) = **effective rules hash**;
with no options and no mods it must equal the vanilla hash (test). Mods may not switch rule options (player choice);
a manifest can only *recommend* options, which the browser shows.

**Original-file guard:** every file in a package is hashed and compared with the edition database
(`data/editions/*.tsv`); a match rejects the package ("contains an original game file"). Mods must never ship
original data (ADR 0002, 0009).

## 8. Package, manifest, versioning

### 8.1 Package and discovery

- `mods/` in the per-user data folder (ADR 0012); each mod is `<anything>.zip` or a folder with `mod.json` at its
  root. A folder and a zip with the same id: the folder wins, warning (ADR 0008).
- **Zip reading rules** (security): only stored/deflate entries; reject absolute paths, drive letters, `..`,
  backslashes, symlinks, names that collide case-insensitively, more than 10,000 entries, more than 512 MiB
  uncompressed or a compression ratio above 100:1; file types by allowlist (`json lua png wav flac ogg txt md` and the
  original map file names inside `maps/`). Files are read through the VFS, never extracted to disk.
- **Built (M8.4, libzip per D10):** `src/mods` `zip_reader.hpp`, `package.hpp`, `resolver.hpp`. Additions to the
  rules above: per-file limit 128 MiB; the ratio check applies to entries of 64 KiB or more and to the whole zip; no
  encrypted entries; paths ASCII only, no `.` or empty components, no names ending in a dot or space, no
  `: * ? " < > |`, no Windows device names, at most 255 characters; reads are streamed in 64 KiB chunks and stop when an
  entry produces more than its declared size. Folders follow the same rules (no symlinks or junctions). Every file is
  checked against the sizes and SHA-256 hashes of `data/editions/*.tsv` (content match, whatever the name). A rejected
  zip is not unpacked further; only its `mod.json` is read to name the mod in messages (D5). Player-facing rules:
  [`docs/modding/packages.md`](../modding/packages.md).
- Package identity = SHA-256 over the files sorted by path, each contributing `<path> NUL <content sha256 hex> LF`;
  recorded in saves.

### 8.2 Versions and compatibility policy

- **Mod version:** semver (ADR 0013 style).
- **Game version** (`game` in the manifest): a semver range; outside the range → "incompatible", not loadable.
- **API version** (`api`: `"MAJOR.REVISION"`): MAJOR changes only for breaking changes; REVISION is incremented with
  every addition (OpenMW's `API_REVISION`). The game loads a mod when its MAJOR is supported and its REVISION ≤ the
  game's. Old MAJORs are kept working through compatibility shims (OpenTTD `compat_N`) for at least one MAJOR after
  the change; deprecated functions log one WARN per mod and session.
- **Hook names are stable.** A hook whose meaning changes gets a new name (`economy.tax.due2`); the old one stays
  until the next MAJOR. Rule keys follow the same policy.
- **Manifest format** (`manifest`: integer): unknown keys are errors (typos are caught) except keys starting with `x-`;
  a newer manifest format → "needs a newer OpenA4".
- **Dependencies:** `"dependencies": { "other_mod": ">=1.2.0 <2.0.0" }`, optional ones with `{ "version": "...",
  "optional": true }`; `"conflicts": { "id": "*" }`; `load_after` / `load_before` hints. Resolution: drop disabled or
  incompatible mods (with reason), check versions, topological sort by dependencies and hints, ties broken by the
  player's order, then by id — the result is deterministic and shown in the browser. Cycles are errors naming the
  cycle. Details decided in M8.4 (`resolver.hpp`, [`docs/modding/packages.md`](../modding/packages.md)): a conflict
  excludes the mod that declares it, not the other one; an optional dependency that loads must be inside its range;
  every mod on a cycle (dependencies plus load hints) is excluded; each exclusion has a reason code and a text with
  the values.

### 8.3 `mod.json` schema (draft, JSON Schema 2020-12)

```json
{
  "$schema": "https://json-schema.org/draft/2020-12/schema",
  "$id": "urn:opena4:schema:mod-manifest:1",
  "title": "OpenA4 mod manifest",
  "type": "object",
  "required": ["manifest", "id", "name", "version", "authors", "license", "game"],
  "additionalProperties": false,
  "patternProperties": { "^x-": {} },
  "properties": {
    "manifest": { "const": 1 },
    "id": { "$ref": "#/$defs/modId" },
    "name": { "$ref": "#/$defs/localized", "description": "max 48 characters per language" },
    "description": { "$ref": "#/$defs/localized" },
    "version": { "$ref": "#/$defs/semver" },
    "authors": { "type": "array", "items": { "type": "string", "minLength": 1, "maxLength": 64 }, "minItems": 1 },
    "license": { "type": "string", "description": "SPDX license expression", "minLength": 1, "maxLength": 64 },
    "homepage": { "type": "string", "format": "uri" },
    "game": { "$ref": "#/$defs/range", "description": "supported OpenA4 releases" },
    "api": { "type": "string", "pattern": "^[0-9]+\\.[0-9]+$", "description": "Lua API MAJOR.REVISION; required with scripts" },
    "editions": {
      "type": "array",
      "items": { "type": "string", "pattern": "^(any|[a-z0-9]+(-[a-z0-9]+)*)$" },
      "default": ["any"],
      "description": "edition ids of data/editions (de-cd, us-cd-ceo, en-floppy-a, ...)"
    },
    "dependencies": {
      "type": "object",
      "propertyNames": { "$ref": "#/$defs/modId" },
      "additionalProperties": {
        "oneOf": [
          { "$ref": "#/$defs/range" },
          {
            "type": "object",
            "required": ["version"],
            "additionalProperties": false,
            "properties": { "version": { "$ref": "#/$defs/range" }, "optional": { "type": "boolean", "default": false } }
          }
        ]
      }
    },
    "conflicts": { "type": "object", "propertyNames": { "$ref": "#/$defs/modId" }, "additionalProperties": { "$ref": "#/$defs/range" } },
    "load_after": { "type": "array", "items": { "$ref": "#/$defs/modId" }, "uniqueItems": true },
    "load_before": { "type": "array", "items": { "$ref": "#/$defs/modId" }, "uniqueItems": true },
    "contents": {
      "type": "object",
      "additionalProperties": false,
      "properties": {
        "rules": { "type": "array", "items": { "$ref": "#/$defs/path" } },
        "texts": { "$ref": "#/$defs/path" },
        "assets": { "$ref": "#/$defs/path" },
        "maps": { "type": "array", "items": { "$ref": "#/$defs/path" } },
        "scripts": {
          "type": "object",
          "additionalProperties": false,
          "properties": { "sim": { "$ref": "#/$defs/path" }, "ui": { "$ref": "#/$defs/path" } }
        }
      }
    },
    "settings": { "type": "array", "items": { "$ref": "#/$defs/setting" }, "maxItems": 64 },
    "recommends_options": { "type": "array", "items": { "type": "string", "pattern": "^(tweak|fix)\\.[a-z0-9_.]+$" } },
    "remake_only": { "type": "boolean", "default": false, "description": "saves need data the original files cannot hold" },
    "tags": { "type": "array", "items": { "enum": ["rules", "graphics", "sound", "texts", "maps", "scripts", "fixes", "cheats"] } }
  },
  "if": { "properties": { "contents": { "required": ["scripts"] } }, "required": ["contents"] },
  "then": { "required": ["api"] },
  "$defs": {
    "modId": {
      "type": "string",
      "pattern": "^[a-z][a-z0-9_]{1,47}$",
      "not": { "enum": ["opena4", "vanilla", "core", "game", "mods"] },
      "description": "also a Lua identifier and the log module name mods.<id>"
    },
    "semver": {
      "type": "string",
      "pattern": "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)(-[0-9A-Za-z.-]+)?$"
    },
    "range": {
      "type": "string",
      "description": "'*', 'X.Y.Z', '^X.Y.Z', '~X.Y.Z' or comparators (>=, >, <=, <, =) separated by spaces",
      "pattern": "^(\\*|[\\^~]?[0-9]+\\.[0-9]+\\.[0-9]+|((>=|<=|>|<|=)[0-9]+\\.[0-9]+\\.[0-9]+)( (>=|<=|>|<|=)[0-9]+\\.[0-9]+\\.[0-9]+)*)$"
    },
    "localized": {
      "oneOf": [
        { "type": "string", "minLength": 1, "maxLength": 2000 },
        {
          "type": "object",
          "propertyNames": { "pattern": "^[a-z]{2}$" },
          "additionalProperties": { "type": "string", "minLength": 1, "maxLength": 2000 },
          "minProperties": 1
        }
      ]
    },
    "path": {
      "type": "string",
      "pattern": "^(?!/)(?!.*(^|/)\\.\\.(/|$))(?!.*\\\\)[A-Za-z0-9_][A-Za-z0-9_./-]*$",
      "maxLength": 200
    },
    "setting": {
      "type": "object",
      "required": ["id", "type", "default", "name"],
      "additionalProperties": false,
      "properties": {
        "id": { "type": "string", "pattern": "^[a-z][a-z0-9_]{0,31}$" },
        "type": { "enum": ["bool", "int", "choice"] },
        "default": { "type": ["boolean", "integer", "string"] },
        "min": { "type": "integer" },
        "max": { "type": "integer" },
        "choices": { "type": "array", "items": { "type": "string" }, "minItems": 2 },
        "name": { "$ref": "#/$defs/localized" },
        "description": { "$ref": "#/$defs/localized" }
      }
    }
  }
}
```

The C++ validator implements exactly this schema by hand (no schema-engine dependency) and reports every error with
the JSON pointer and the offending value (`mod.json /dependencies/foo: "1.x" is not a version range`); a CI test
validates the sample manifests and a set of bad manifests against the published schema with a standard validator,
so code and schema cannot drift apart. Mod settings are chosen when a new game starts and are fixed for that game
(they may change simulation results).

## 9. Saves, determinism checks, errors

### 9.1 Sidecar

`OPENA4.JSON` (save module, today version 1 with a placeholder `mods` array) moves to **version 2** with a migration
step from 1:

```json
{
  "format": "openA4-save", "version": 2, "release": "0.8.0", "vanilla": false,
  "options": { "tweak.bank_always_open": true },
  "rules_hash": "sha256:…",
  "mods": [
    { "id": "monthly_subsidy", "version": "1.0.0", "package": "sha256:…", "api": "1.0",
      "settings": { "amount": 50000 }, "storage": { "paid_months": 3 }, "rng": "…", "suspended": null }
  ]
}
```

- **Original files are written exactly as without mods.** Rule ranges (section 7) guarantee every value fits the
  original's fields, so a save made with mods loads in DOSBox; the original then plays it with its own rules (ADR
  0006). Mods with `remake_only` mark the save "remake only" in the sidecar and in the load list.
- **Loading** compares the sidecar's mod list with the installed mods: missing mod, other version, other package hash
  → a dialog lists the differences (load anyway / cancel). A missing mod's record is kept and written back unchanged
  (like unknown keys today), so loading with a mod temporarily removed does not destroy its data. A different version
  calls `game.migrate`. The effective rules hash is recomputed; a mismatch is shown as a warning.
- Saves made with no options and no mods keep `"vanilla": true` and an empty `mods` array, as today.

**Built (M8.10):** as above, with these details: `package` is `"sha256:"` + the package hash; `storage` is the
canonical storage text as a JSON string (the sidecar's JSON reader decodes `\u00XX` as Unicode, so an embedded object
would not keep arbitrary Lua bytes); `rng` is 16 hex digits; `suspended` is `null` or `{"reason", "date"}`; hook
events that wait for the next flush (a command run between two ticks with `execute_now`) are saved as
`"pending_events": [{"hook", "args", "name", "depth"}]` and queued again on load; only game-affecting mods are
recorded (D3 (c)); the top-level `"remake_only": true` is written when a recorded mod declares it. A load uses only
the recorded mods: an installed game-affecting mod that the save does not list stays off for that game.

### 9.2 Determinism checks (tool and tests)

`openA4-cli mod check <mod> [--days N]` runs the mod's sim script twice and once with a save/load in the middle and
compares the game state (AV image, cash, storage, messages, outcome) at every in-game hour; a difference names the
first hour and what differs. **Built (M8.14)** on a synthetic economy (the `sim run` start state, no map, no game
data), so it needs no save: hooks of vehicles and towns do not fire there. Mod authors run it before publishing; the
sample mods run it in CI. A variant on a player's save (`--save`) can follow once the CLI loads whole saves with the
transport and city models. Player docs: [`../modding/mod-check.md`](../modding/mod-check.md).

### 9.3 Error handling and logging (ADR 0003)

- **Log modules:** `mods` (manager, resolver, packages), `mods.lua` (runtime), `mods.<id>` per mod (its `print` and
  `oa4.log` output, its errors), so `--log-module mods.monthly_subsidy=trace` works without rebuild.
- **Every mod error logs where and with which values:** mod id and version, hook name, game date and tick, the hook's
  arguments, the Lua traceback (`luaL_traceback`), and for budget/memory aborts the counters. Load-time errors log the
  package path, the file inside it and the JSON pointer/value.
- **Breadcrumbs:** every hook call runs inside `LOG_SCOPE("mod_hook", mod_id, hook)`; a crash during a hook shows the
  mod and hook in the crash report. The crash report's game-state summary and the support bundle list active mods
  with versions and package hashes.
- **Transactions:** effects of an event handler are buffered and applied only when the handler returns without error;
  a failing handler has no effect. A failing filter returns its input value (the chain continues). Both are
  deterministic, because the errors are.
- **Suspension policy** (D5): after 3 errors in a session, or at once on a budget or memory abort, the mod is
  suspended for the rest of the game: its hooks are skipped, a message box in the original style tells the player,
  and the sidecar records the suspension date so a reload reproduces the same course. The game itself never stops
  because of a mod.
- Messages to the player are short and translated (de/en); details go to the log and the browser's detail view.

**Built (M8.12):** `oa4/scripting/mod_errors.hpp`. The log modules are as above; the per-mod handle is a log
module named at run time (`OA4_LOG_TO`), so a level spec `info,mods.<id>=trace` (`--log-level`, `OPENA4_LOG`) works
without a rebuild. Every call into a sandbox runs inside `OA4_LOG_SCOPE("mod_hook", "mod=<id> <version>
context=<sim|ui> hook=<name>")`; `mods.lua` logs each call at TRACE. A failed call logs one ERROR record in `mods.<id>`
(first line: mod, version, context, hook, game date and sub-tick, `error n of 3` or the abort, message; then
`arguments:`, `counters:` instructions and bytes against their limits, the Lua traceback); the arguments and date
are built only for a failed call (a non-owning `DescribeCall` callback), so successful calls format nothing. Errors
are counted per sandbox, i.e. per context: the sim context's count is saved in the sidecar record (`"errors"`,
written only when > 0, so saves without mod errors keep the M8.10 layout) together with the suspension, so a reload
suspends at the same error; the ui context's count and suspension last for the session only (the ui context cannot
change the simulation, so lock-step and replays are unaffected). Suspensions are reported once
(`LuaModHooks::take_suspensions`, `ModsUi::take_suspensions`); the app (`SessionMods::take_notices`) adds the
package file and shows a message box with the advisor in the original style (`MOD <id> <version> (<file>)
ANGEHALTEN: 3 SKRIPTFEHLER, ZULETZT IN <hook>. DETAILS IM LOG.`; budget/memory: `RECHENZEIT` / `SPEICHERGRENZE
ÜBERSCHRITTEN IN <hook>`; English alike), also with messages switched off. A sim script that cannot start and, once
per mod set, every installed mod that cannot load (rejected package with its first error incl. JSON pointer, or a
resolver exclusion other than *disabled*) get a message `KANN NICHT STARTEN` / `NICHT GELADEN: <reason>` when a game
starts. The crash handler's app info (and the support bundle manifest, section `[app info]`) lists the game's mods:
`mods.active[n]: <id> <version> <sha256:package> (running, n script error(s) | suspended: <reason> | data only |
missing: record kept)`; the running hook is in the report's active scopes. Determinism: errors are deterministic
in the sim context, logging never feeds back, and a game with no mods writes exactly what it wrote before.

## 10. Open decisions for the owner

| # | Question | Options | Recommendation | Decision (owner, 2026-12-05) |
|---|---|---|---|---|
| D1 | Lua states | (a) one state per mod and context; (b) one shared state with an environment per mod | **(a)**: isolation, per-mod memory/budget accounting, a broken mod cannot touch others; costs some hundred KB per mod | **(a)**, as recommended |
| D2 | Which quirk fixes the Extras menu shows (ADR 0008: only on request) | (a) all `fix.*` options individually; (b) one "fix original bugs" switch with a details list; (c) only owner-selected ones, rest via data mods | (a), with a master action | **decided (2026-12-05): all fixes individually selectable on their own Bug fixes page, with Fix all / None; separate from mods and tweaks.** The owner: "For the bugfixes there should be a separate menu from the typical 'mods' (which we might incorporate later), with each one to select or deselect, and a 'fix all' to select everything at once." Implemented in M8.2: Extras entries *Fehlerbehebungen / Bug fixes* and *Spielregeln / Gameplay tweaks* (`src/app/src/rule_page.cpp`); no master switch and no per-group visibility, the groups are headings; a *Mods* entry follows with M8.11 |
| D3 | When the mod set may change | (a) global, any time; (b) fixed per game; (c) game-affecting content (rules, maps, sim scripts, mod settings) fixed per game, cosmetic content (pictures, sounds, texts, ui scripts) global | **(c)**: reproducible games, and players can still swap graphics on an old save | **(c)**, as recommended |
| D4 | Online mod index | (a) in M8; (b) after 1.0; (c) never | **(b)**: M8 is local only (mods folder + "open folder"). Later: opt-in static `index.json` (id, versions, URL, SHA-256, size, api, license), only on the player's click, hashes checked, index signed with a key built into the game; needs an HTTP library, hosting and a moderation rule against game data | **No hosting for now:** no online index is hosted until the owner decides otherwise (M8 stays local only). The post-1.0 client was built and then removed (2026-12-07, [ADR 0020](../decisions/0020-no-online-mod-index.md)): mods are installed by putting them into the mods folder; history in [`mod-index.md`](mod-index.md) |
| D5 | Mod error policy | (a) suspend at first error; (b) suspend after N errors; (c) stop the game | **(b) N = 3**, budget/memory aborts suspend at once; game always continues | **(b) N = 3**, as recommended. Requirement: when a mod cannot load or is suspended, the log and the in-game message name the mod (id, version, file) and exactly why (validation error with JSON pointer, missing or incompatible dependency, Lua error with traceback, budget or memory abort) |
| D6 | Replacement art | (a) indexed PNG, original size and palette; (b) also larger/true-colour art | **(a) in M8**; (b) needs renderer changes and is incompatible with the pixel-exact Classic mode; revisit after 1.0 | **(a) in M8**. Long-term goal after 1.0: replacement art in larger sizes and true-colour/limited-palette PNG for mod-friendliness, keeping pixel-perfect presentation (integer scaling, exact output in Classic mode) |
| D7 | New content records (vehicle models, buildings, news events beyond the original tables) | (a) values only; (b) new records, saves "remake only" | **(a) in M8**; (b) as a later milestone with its own design (sidecar tables, UI lists) | **(a)**, as recommended |
| D8 | Lua script licence vs AGPL (ADR 0017) | (a) say nothing; (b) state that the mod API is an interface and mods (scripts + data) may use any licence; (c) require AGPL-compatible licences | **(b)**, written into `docs/modding/` and the contributor docs; needs your decision as licence holder | **(b)**, as recommended: the mod API is an interface, mods may use any licence; to be written into `docs/modding/` and the contributor docs |
| D9 | Lua version | (a) 5.4 (ADR 0002); (b) 5.5 (released Dec 2025) | **(a)**: sol2 and vcpkg support are proven for 5.4; re-check after 1.0 | **(a) Lua 5.4**, then re-checked 2026-12-06: **(b) Lua 5.5 for 1.0** (owner, issue #52; trial port clean on all compilers, ADR [0019](../decisions/0019-lua-version-for-1.0.md)) |
| D10 | Zip reader | (a) miniz (small, MIT); (b) libzip; (c) minizip-ng | **(b) libzip** (BSD-3-Clause): libzip, minizip-ng and miniz are all actively maintained and permissively licensed; libzip is preferred for its steady maintenance and safe handling of untrusted zips (mods are untrusted input); via vcpkg | **(b) libzip** (BSD-3), decided |
| D11 | Sample mods' themes | e.g. data: "cheaper buses" (rule patch + own texts); Lua: "monthly subsidy" (pays a set amount on the 1st when cash is low, message box, setting for the amount) | as proposed; also good first content for `docs/modding/` | as proposed |
| D12 | HTTPS and signature libraries for the mod index (post-1.0) | HTTPS: (a) libcurl; (b) cpp-httplib; (c) platform APIs. Ed25519/BLAKE2b: (a) libsodium; (b) Monocypher; (c) OpenSSL 3 | **libcurl + libsodium** ([`mod-index.md`](mod-index.md) section 9) | Decided 2026-12-05 (libcurl + libsodium); **superseded 2026-12-07**: the index client and both libraries were removed ([ADR 0020](../decisions/0020-no-online-mod-index.md)) |

## 11. Sources

- Lua versions and releases: <https://lua.org/versions.html>
- Lua 5.5 `lauxlib.c` (`luaL_makeseed`, the seed argument of `lua_newstate`): <https://www.lua.org/manual/5.5/manual.html#lua_newstate>;
  5.4's `lstate.c` (`luai_makeseed`): <https://github.com/lua/lua/blob/v5.4.7/lstate.c>; seed override discussion:
  <https://lua-users.org/lists/lua-l/2020-03/msg00073.html>
- sol2 safety and exceptions: <https://sol2.readthedocs.io/en/latest/safety.html>,
  <https://sol2.readthedocs.io/en/latest/exceptions.html>
- OpenTTD script save/load: <https://wiki.openttd.org/en/Development/Script/Save%20and%20Load>; GameScript save
  chunk compatibility: <https://docs.openttd.org/source/dc/d14/game__sl__compat_8h_source>; online content service
  (BaNaNaS): <https://wiki.openttd.org/en/Manual/Online%20content>,
  <https://docs.openttd.org/source/dd/db9/network__content_8cpp_source.html>
- OpenRCT2 scripting: <https://sources.debian.org/src/openrct2/0.4.32%2Bds-1/distribution/scripting.md>
- OpenMW Lua: <https://sources.debian.org/src/openmw/0.50.0-1/docs/source/reference/lua-scripting/overview.rst>,
  <https://sources.debian.org/src/openmw/0.50.0-1/docs/source/reference/lua-scripting/engine_handlers.rst>
- Factorio mod structure and dependencies: <https://lua-api.factorio.com/latest/auxiliary/mod-structure.html>
