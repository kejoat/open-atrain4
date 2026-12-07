# Rule patches: change the game's numbers with a data mod

A data mod can change the numbers of the game rules (prices, fares, capacities, taxes, loan limits, stock market
bands, news timers, ...) without any code. The numbers are the **rule keys** listed in [`rules.md`](rules.md); a mod
sets some of them in a JSON file. Rule patches are **game-affecting**: they are fixed for one game (decision D3 of the
[design](../design/mod-api.md)), so a game keeps the rules it was started with.

## The file

A mod lists its rule files in `mod.json` under `contents.rules` ([`manifest.md`](manifest.md)); each file looks like
this:

```json
{
  "set": {
    "transport.model.40.price": 250,
    "transport.running_cost.bus": 2
  }
}
```

- `set` maps a rule key to an **integer**. Nothing else is allowed at the top level.
- The key must exist in the catalogue (`openA4-cli mod rules` lists them).
- The value must be inside the key's **range**: what the original game's own field can hold (u8, i16, ...; divisors
  start at 1). This keeps every game made with your mod loadable in the original game.
- Keys that are a **field of the original's `_.EXE`** (`transport.model.*`, `construction.building_price.*`,
  `news.*`, `city.growth.*`, `subsidiary.*`, `market.company.*.shares`) are patched on top of the values read from
  your own copy of the game at start-up. They need the game data; the keys of the other kind are numbers of the
  game's code and work everywhere.

## Example: cheaper buses (sample mod)

A bus model's purchase price and the running cost of a bus per ten moves:

`mods/cheaper_buses/mod.json`

```json
{
  "manifest": 1,
  "id": "cheaper_buses",
  "name": "Cheaper buses",
  "version": "1.0.0",
  "authors": ["Your name"],
  "license": "MIT",
  "game": "*",
  "contents": { "rules": ["rules/buses.json"] }
}
```

`mods/cheaper_buses/rules/buses.json`

```json
{ "set": { "transport.model.40.price": 250, "transport.running_cost.bus": 2 } }
```

Check it with `openA4-cli mod check mods/cheaper_buses` (keys, values and ranges; [mod-check.md](mod-check.md)) and see the effect on the rules hash with
`openA4-cli sim run --days 30 --map <MAP folder> --exe <your _.EXE> --mods-dir mods`.

A complete, tested sample is [examples/mods/cheap_stations](../../examples/mods/cheap_stations/README.md) (with German and English texts).

## How patches are merged

1. The mods that load are resolved first ([`packages.md`](packages.md)): the order is the **load order**.
2. For each mod in that order, its rule files are applied in the order of `contents.rules`.
3. **A file is applied all or nothing.** If anything in it is wrong the whole file is skipped and the game goes on
   without it: unknown key, value that is not an integer (`1.5`, `"5"`, `true`), value outside the range, an
   unknown property next to `set`, invalid JSON, or an EXE key when the game data is not available.
4. **Conflict:** a key that an earlier file (of the same or another mod) already set to a *different* value is a
   conflict. **The later file in the load order wins**, and a warning names the key, both mods and both values. Setting
   a key to the value it already has is not a conflict.

Every problem is logged in module `mods` with the mod id and version, the file, the JSON pointer and the value, for
example:

```
WARN [mods] rule patch rejected: mod bad 2.1.0: rules/bad.json /set/transport.model.40.fare: transport.model.40.fare = 70000 is outside 0..65535 (u16)
WARN [mods] rule patch conflict: rule key economy.win_cash is set by mod a 1.0.0 (rules/a.json) to 1000 and by mod b 2.0.0 (rules/b.json) to 2000; the later one wins
```

## What a patch changes in the game

The patched RuleSet reaches the simulation in two ways:

- **Code constants** (`economy.*`, `transport.running_cost.*`, `transport.max_passengers`, `construction.*` except
  the price words, `city.growth.*` and `city.material.*`, `city.tower.storey_*`, `market.price.*`, fees,
  `market.scenario.*`, `market.company.*.volatility`, `news.random.cooldown.*`) are read by the simulation from a
  parameter block (`RuleOptions::params`).
- **EXE fields** are written into the game tables before the world is built, so every part of the game that reads
  them (vehicle models, price words of the construction tools, growth tables, news tables, ...) sees the patched value.

`economy.cash.max` / `economy.cash.min` clamp the cash bookings (the saturating add of
[`../spec/economy.md`](../spec/economy.md) 2; the asset sums of the monthly valuation keep the original's clamp); the
option `tweak.higher_cash_cap` overrides the maximum with 2,147,483,647 (issue #57), `tweak.cash_64bit` with
999,999,999,999,999 and 64-bit cash (issue #152).

Rule keys that are **not wired yet** and have no effect: `economy.low_cash_warning` (a message of the user interface),
`transport.station.stat_cap` (belongs to the 16-bit statistic quirk, `fix.transport.station_stat_cap`) and
`construction.station.tool_price.<t>` (the station tools read their price from the price words: patch
`construction.building_price.<k>` instead). They are accepted and recorded in the rules hash so a mod can already set
them.

**Bugs of the original are not rule keys.** A patch changes numbers only; the original's bugs are switched off by the
`fix.*` rule options of the Patches page ([`rules.md`](rules.md)), each off in Classic. Example:
`fix.ui.message_overflow` stops a message text of 60 characters or more from running past its buffer, which in the
original moves the first subsidiaries (the start greeting turns Moskau's two factories into city blocks, issue #160).

## The rules hash

All rule values, the active rule options and the catalogue version are hashed (SHA-256) into the **effective rules
hash**. Without mods and options it equals the vanilla hash of your `_.EXE`; any patch changes it. The hash is

- printed by `openA4-cli sim run` as `rules hash sha256:... (N key(s) patched by mods)`,
- stored by a save in `OPENA4.JSON` as `"rules_hash"`; loading a game whose stored hash differs from the current
  rules logs a warning (the game then runs with the rules of the moment, so a missing or changed mod is visible).

## Command line

`openA4-cli sim run ... --mods-dir <mods folder> [--enable <id>]... [--edition <id>]` loads the mods like
`openA4-cli mod list` and applies their rule files; without `--mods-dir` no mod is loaded (a plain run is vanilla and
reproducible).
