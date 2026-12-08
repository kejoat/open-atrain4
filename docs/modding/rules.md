# Rules reference: tunable numbers and rule options

The remake keeps every number of the game rules a mod may change in one catalogue, the **RuleSet**
(`src/sim/include/oa4/sim/rule_set.hpp`), and every switch that changes a rule in the **rule options**
(`src/sim/include/oa4/sim/rules.hpp`). Design: [`../design/mod-api.md`](../design/mod-api.md) section 7; decisions:
ADR 0008 (options off by default) and 0009 (clean room).

## Rule keys

- **Key:** stable name, `<area>.<thing>`; families with an index write it as a placeholder (`transport.model.<m>.fare`
  stands for `transport.model.0.fare` ... `transport.model.54.fare`).
- **Range:** what the original's field can hold (u8, i8, u16, i16, i32, or the bits of a bit field; divisors start at
  1). Values outside are refused, so a save made with changed rules still loads in the original game.
- **Vanilla source:** `DS:<offset>` = a field of the data segment of your own `_.EXE`, read when the game starts;
  `spec constant` = a constant of the original's code as the spec names it. **This page lists no values**: they are
  data of the original game. To see them, run `openA4-cli mod rules --exe <your _.EXE>` (prints every key with its
  value and the vanilla rules hash; nothing is stored).
- **Patching:** a data mod changes keys with `rules/*.json` ([`rule-patches.md`](rule-patches.md)); the patched values
  reach the simulation and change the rules hash.

## Rule options

`fix.*` options switch off one quirk of the original (the quirk lists in `docs/spec/economy.md` 14,
`transport.md` 8, `city-and-market.md` 1.11, 2, 4, 6, `super-projects.md` 8). `tweak.*` options are comfort changes. All are **off** after a
fresh install and in every game unless chosen at a new game; off is the original's behaviour bit for bit. The System
menu pages *Patches* (every `fix.*` option on its own switch, with *ALLES EIN* / *ALLES AUS*) and *Gameplay tweaks* (the
`tweak.*` options; M8.2, [`../building.md`](../building.md) "Playing the game") choose them at a new game; in a running game they
change the game's own options at once, except the few that must not change mid-game (greyed there, see *Changing
rules in a running game* below; issue #148, replacing owner decision D2's read-only pages). The legend below each page shows a longer explanation of the rule under the mouse, in German or English: what the original does and what the option changes (texts in `src/app/src/rule_page.cpp`; a test requires one per option and language); a click on a rule's heading pins it there and fills the heading light blue, a second click releases it (keyboard: "N" / "B" pick the rule, "I" pins it; issue #177). Titles and texts use player words; the option ids and the original's internals stay in this file and [`rule-patches.md`](rule-patches.md) (issue #176). A rule that acts only when a new game is set up (`tweak.start_capital`) carries a *NEUES SPIEL / NEW GAME* badge. The *Gameplay tweaks* page groups the tweaks by topic: *Wirtschaft / Economy* (`tweak.bank_always_open`, `tweak.cash_64bit`, `tweak.full_share_volume`, `tweak.land_content_surcharge`, `tweak.green_without_material`), *Strecken / Routes* (auto-connect ramps, station with rails, `tweak.larger_country_station`, `tweak.player_portals`, `tweak.flexible_tunnels`, `tweak.monorail_any_platform`), *Gebäude / Buildings* (`tweak.demolish_town`, build over, project builds over, project on map, `tweak.unlimited_catalogue`, `tweak.free_building_placement`, reserve buildings; at most seven entries per group, owner decision 2026-12-07), *Spielende / Game end*, *Spielablauf / Game* (`tweak.freight_stop_control`, `tweak.real_time_rng`, and the count-limit switches `tweak.more_ports`, `tweak.more_airports` of issue #363 and `tweak.more_buses` of issue #377; the inventory of every count limit of the original is [`../spec/transport.md`](../spec/transport.md) 3.8.5j) and last *Mogeln / Cheats* (`tweak.monthly_payment`, `tweak.start_capital`, `tweak.higher_loan_limit`, `tweak.no_tax`, `tweak.no_bankruptcy`, `tweak.no_takeover`; issue #179: only the page order, keys, saves, the rule hash and replays are unchanged). The group *Spielende / Game end* starts with the preset *Endlosspiel / Endless game* (ON switches `tweak.no_win`, `tweak.no_bankruptcy`, `tweak.no_takeover` and `tweak.no_year_limit` on, OFF switches them off; it shows ON only while all four are on; issue #58, [`../spec/economy.md`](../spec/economy.md) 11). The page also lists the rule-changing remake extras (auto-connect ramps, station with rails (#116), build over, project builds over, project on map, reserve buildings (#230); issue #101): they are program settings (`"rule_extras"` in `openA4.json`), not rule options, so they are not stored with a save (a save records only that one was used, `"remake_extras"`) and stay switchable in a running game. Mods get a separate entry later. The choice is remembered in the settings file `openA4.json` (`"rules"`, by id) as the default of the next new game, together with `"fixes_profile"` (`all` / `none` / `custom`): with `all`, every fix is on at load, also one a later version adds.

- **Saves:** `OPENA4.JSON` stores the options by id under `"options"`: every switch that is on as `"<id>": true`, the
  number of a tweak that is on as `"<id>": <number>` (e.g. `"tweak.start_capital.amount": 12500000`). `"vanilla"` is
  `false` when any option is on. Loading a save uses the options stored with it; the version-1 names
  `bank_always_open` / `no_tax` are still read. The retired `tweak.cash_floor` (replaced by `tweak.start_capital`,
  #137) is dropped with a log line, in saves and in `openA4.json`.
- **Effective rules hash:** SHA-256 of the catalogue version, every key with its value and every active option
  (`"rules_hash"` in `OPENA4.JSON`). With no options and no mods it equals the vanilla hash of your EXE; a load with
  other rules logs a warning.
- **Command line:** `openA4-cli sim run ... --option <id>[=value]` (repeatable).

### Changing rules in a running game

Decided per option from the code (issue #148; `sim::option_mid_game()`, column *In a running game* of the catalogue
below). In a running **Modern** game the Patches / Spielregeln pages change the game's options; a **Classic** game
keeps the rules it started with, as the original does (every rule is dimmed there). An option may change when the code
reads it each time it acts and keeps nothing derived from it: the bookings, upkeep, valuations, movement, growth, market
and news rules read the switch at the moment they act, so a change applies from the next booking, step or week on.

Every change is a **player command** `set_rule` (`oa4/sim/commands/command.hpp`): the page sends one command per option
whose value changed, executed at once like the other windows' commands and written to the replay journal, so a replay,
a bug report's journal and a save → load → replay give the same game bit for bit. The command carries the option's
stable key (`sim::option_key`, FNV-1a of the id); its JSON form names the id: `{"tick": 3000, "cmd": "set_rule",
"option": "tweak.no_tax", "value": 1}`. It is refused (and changes nothing) with `rules_classic` (Classic),
`unknown_option`, `option_value` (a switch not 0 / 1, a number outside its range), `no_effect` (the value is set
already) or `rule_locked`, whose `code` is the `cmd::RuleLock`. Mods cannot send it (`oa4.commands` has no
`set_rule`): the rules stay the player's choice. A locked rule is drawn dimmed (every other pixel in the window's
colour, the chosen button still green), takes no clicks and the legend says why:

| Option | In a running game | Why |
|---|---|---|
| `tweak.start_capital` (and its amount) | never (`new_game_only`) | read only by the new-game set-up (`economy::start_new_game`); a running game has started already |
| `tweak.real_time_rng` | never (`random_source`) | the random source is chosen once when the simulation is set up; a replay needs one source from the start |
| `fix.market.stock_base_prices` | never (`price_base`) | the daily prices move around the base prices it selects; a switch makes every price jump (a free profit) |
| `tweak.unlimited_catalogue` | on at any time; off only while the catalogue fits DB.DAT (`catalogue_extended`) | with more than 511 stacks the map no longer fits the original's DB.DAT and the save would need the extension |
| `fix.construction.super_project_cost` | not while a Super Project is picked but not accepted (`project_planned`) | the pick stores its cost lines in the width of its moment (`project_pick`), ACCEPT charges in the width of its own: a switch in between mixes both. Once accepted (or before a pick) it may change |
| `tweak.cash_64bit` | on at any time; off only while the money fits the lower cap (`money_over_cap`) | switching off lowers the cash cap (or ends 64-bit money): cash above the new cap, or a balance-sheet value outside the i32 range, would be cut |
| `tweak.free_building_placement` | on at any time; off only while no freely placed building exists (`free_placed`) | the pieces of a building placed off the grid are known only from the piece layer the switch keeps (transport.md 3.8.5a′); once the last such building is gone it changes freely again |
| `tweak.more_ports`, `tweak.more_airports`, `tweak.more_buses` | on at any time; off only while the game holds no more than the original's count (`over_limit`) | the ship records of ports beyond the fifth, the planes of airports beyond the first and the buses 21..30 (slots 52..61) exist only with the switch (saves.md 14d); once the count is back at five ports / one airport / no bus 21..30 it changes freely again |

`tweak.demolish_town` (#191) is read at each demolish click: switching it off leaves the cells it cleared as they
are.

The money lock holds for every change that lowers `RuleOptions::cash_max()` below the cash held. A change reaches the
simulation, the transport / city rules and the money limits at once; the effective rules hash follows and the game
counts as changed since its last save, whose `OPENA4.JSON` then stores the new options. The next new game's choice
(`"rules"` in `openA4.json`) is not touched. `openA4-cli sim run --modern` replays a journal with `set_rule` commands
(without it the run is Classic and refuses them). The rule-changing remake extras are app settings and switch in a
running game as before. Of them GEBÄUDE RESERVIEREN (`rule_extras.reserve_buildings`, #230, transport.md 3.8.5i) is
the only one whose effect lives in the simulation: its command `building_reserve` is a journal command and a reservation
(kept in `OPENA4.JSON` `"reservations"`, no cost) blocks material piles and other building on its cells, so a game that
made one is remake-only; the switch itself only decides whether the tools issue the command. No option of the general Optionen window changes the simulation (they are display, sound and
input settings), so none of them has this problem.

Quirks that are not options, and why:

| Quirk | Why no option |
|---|---|
| economy.md 14.2 dead cash clamp, 14.8 unreachable warning 0x36 | no behaviour to change (dead code; the low-cash warning is a message of the UI, not of the simulation) |
| economy.md 14.4 valuation of slots 0..49 | slots 50/51 are the Super Project trains, which are not bought as vehicles; counting them is a design question, not a bug |
| transport.md 8.3 Super Project slots read past their records | the intended record layout for slots 50/51 is unknown |
| transport.md 8.6 `last_hour` 0 at hour 0 | the saved byte cannot tell "hour 0" from "none"; a fix needs a new saved field |
| transport.md 8.9 running cost, 8.12 flat monorail price, 8.13 land scaled by the level factor | balance values, not bugs: rule keys `transport.running_cost.*`, `construction.monorail.drag_value` |
| transport.md 8.14 big-endian day counters, 8.17 catalogue fill and release order | storage details without an effect on play |
| transport.md 8.19 news 3 at most once per week | the original's rate limit, not a bug |
| transport.md 8.20, 8.21, 8.22, 8.24 junction records, bridge combination, pillar spacing, rail left by a removed station | construction internals whose intended result the spec does not define |
| city-and-market.md 1.11.3 decline-mode lookup | the lookup changes nothing |
| city-and-market.md 4.6 majority flag of companies 32..35 | needs saved state the original's files have no place for |
| city-and-market.md 6.5 (c) records with phase bit 0 only | the intended matching rule is unknown |
| saves.md 2.2 missing MB.DAT, 4.4 six bytes not restored | the remake refuses incomplete sets; nobody reads the six bytes |
| saves.md 10 news flags reset by a load | needs the flags in the sidecar (sidecar version 2, M8.10) |

## Catalogue

Generated by `openA4-cli mod rules --markdown`; the test `cli.rules-doc` fails when this part is out of date.

<!-- generated by openA4-cli mod rules --markdown: do not edit below -->
rule catalogue version 3, 1483 keys

| Key | Index | Type | Range | Vanilla source | Spec | Meaning |
|---|---|---|---|---|---|---|
| `economy.newgame.cash` |  | i32 | -2147483648..2147483647 | spec constant | economy.md 12 | cash of a new game on every map |
| `economy.newgame.map_divisor` |  | i16 | 1..32767 | spec constant | economy.md 12 | the map's Stammkapital, profit and loans are divided by this at a new game |
| `economy.currency` |  | u8 | 0..3 | spec constant | economy.md 17 | money scale and code rules of the edition: 0 DM (German CD, prices / 4), 1 dollars (US CD, / 6, no New Year rest), 2 pounds (English floppy, / 10, the win does not end the game), 3 DM in the floppy's code (German floppy, / 4, the floppy rules) |
| `economy.cash.max` |  | i32 | -2147483648..2147483647 | spec constant | economy.md 2 | upper clamp of the saturating bookings |
| `economy.cash.min` |  | i32 | -2147483648..2147483647 | spec constant | economy.md 2 | lower clamp of the saturating bookings |
| `economy.win_cash` |  | i32 | -2147483648..2147483647 | spec constant | economy.md 11 | cash that wins the game |
| `economy.milestone.<n>.up` | n = 0..4 | i32 | -2147483648..2147483647 | spec constant | economy.md 11 | cash milestone: level n goes up when cash exceeds this |
| `economy.milestone.<n>.down` | n = 1..5 | i32 | -2147483648..2147483647 | spec constant | economy.md 11 | cash milestone: level n goes down when cash falls below this |
| `economy.milestone2.<n>.length` | n = 0..3 | u16 | 0..65535 | spec constant | economy.md 11 | track-length milestone thresholds |
| `economy.milestone2.<n>.down` | n = 1..4 | u16 | 0..65535 | spec constant | economy.md 11 | track-length milestone: level n goes down when the length falls below this |
| `economy.tax.income_divisor` |  | i16 | 1..32767 | spec constant | economy.md 5, 8 | income tax = profit / this + minimum |
| `economy.tax.income_minimum` |  | i32 | -2147483648..2147483647 | spec constant | economy.md 5, 8 | minimum income tax |
| `economy.tax.wealth_divisor` |  | i16 | 1..32767 | spec constant | economy.md 5, 8 | wealth tax = (land + buildings + subsidiaries) / this |
| `economy.upkeep.station.small` |  | i16 | -32768..32767 | spec constant | economy.md 4 | daily upkeep of a station, size < 4 |
| `economy.upkeep.station.large` |  | i16 | -32768..32767 | spec constant | economy.md 4 | daily upkeep of a station, size >= 4 |
| `economy.upkeep.station.extra` |  | i16 | -32768..32767 | spec constant | economy.md 4 | upkeep per station extension |
| `economy.upkeep.stop.small` |  | i16 | -32768..32767 | spec constant | economy.md 4 | daily upkeep of a bus stop, size < 4 |
| `economy.upkeep.stop.large` |  | i16 | -32768..32767 | spec constant | economy.md 4 | daily upkeep of a bus stop, size >= 4 |
| `economy.value.station.small` |  | i32 | -2147483648..2147483647 | spec constant | economy.md 6 | asset value of a station, size < 4 |
| `economy.value.station.large` |  | i32 | -2147483648..2147483647 | spec constant | economy.md 6 | asset value of a station, size >= 4 |
| `economy.value.stop.plain` |  | i32 | -2147483648..2147483647 | spec constant | economy.md 6 | asset value of a plain bus stop |
| `economy.value.stop.built` |  | i32 | -2147483648..2147483647 | spec constant | economy.md 6 | asset value of a bus stop with a building |
| `economy.value.subsidiary_factor` |  | i16 | -32768..32767 | spec constant | economy.md 6 | subsidiary asset value = this x V |
| `economy.bank.rate_factor` |  | i16 | -32768..32767 | spec constant | economy.md 9.2 | loan rate = economy index x this / 100 |
| `economy.bank.rate_min` |  | i16 | -32768..32767 | spec constant | economy.md 9.2 | lowest loan rate (% per year) |
| `economy.bank.rate_max` |  | i16 | -32768..32767 | spec constant | economy.md 9.2 | highest loan rate (% per year) |
| `economy.bank.rate_surcharge` |  | i16 | -32768..32767 | spec constant | economy.md 9.2 | rate surcharge of the news flag |
| `economy.bank.limit_numerator` |  | i16 | -32768..32767 | spec constant | economy.md 9.2 | loan limit = AKTIVA x this / denominator |
| `economy.bank.limit_denominator` |  | i16 | 1..32767 | spec constant | economy.md 9.2 | see limit_numerator |
| `economy.bank.big_loan_numerator` |  | i16 | -32768..32767 | spec constant | economy.md 9.3 | a loan above limit x this / denominator raises the big-loan news |
| `economy.bank.big_loan_denominator` |  | i16 | 1..32767 | spec constant | economy.md 9.3 | see big_loan_numerator |
| `economy.bank.rich_cash` |  | i32 | -2147483648..2147483647 | spec constant | economy.md 9.2 | no loans above this cash |
| `economy.bank.max_interest` |  | i32 | -2147483648..2147483647 | spec constant | economy.md 9.3 | cap of the up-front loan interest |
| `economy.bank.max_term` |  | u16 | 1..65535 | spec constant | economy.md 9.2 | longest loan term in years |
| `economy.interest.divisor` |  | i16 | 1..32767 | spec constant | economy.md 9.5 | deposit interest = lowest cash / this |
| `economy.dividend.base` |  | i16 | -32768..32767 | spec constant | economy.md 9.6 | dividend rate = change / divisor + base |
| `economy.dividend.divisor` |  | i16 | 1..32767 | spec constant | economy.md 9.6 | see dividend.base |
| `economy.dividend.rate_min` |  | i16 | -32768..32767 | spec constant | economy.md 9.6 | lowest dividend rate |
| `economy.dividend.rate_max` |  | i16 | -32768..32767 | spec constant | economy.md 9.6 | highest dividend rate |
| `economy.dividend.per_share` |  | i16 | -32768..32767 | spec constant | economy.md 9.6 | dividend = held x this x rate / 100 |
| `economy.index.min` |  | i16 | -32768..32767 | spec constant | economy.md 10 | lowest economy index |
| `economy.index.max` |  | i16 | -32768..32767 | spec constant | economy.md 10 | highest economy index |
| `economy.index.drift_threshold` |  | i16 | -32768..32767 | spec constant | economy.md 10 | the 22:00 index drift moves only when the draw 1..99 is above this |
| `economy.low_cash_warning` |  | i32 | -2147483648..2147483647 | spec constant | economy.md 2 | the low-cash warning (message 0x35, issue #282) comes when the cash after a tool's price would be below this; not in the English floppy edition |
| `transport.model.<m>.price` | m = 0..54 | u16 | 0..65535 | DS:0x00ea + 2m | transport.md 2.3, 6.1 | price base of the model (trains: book value formula; buses x 25 / 4) |
| `transport.model.<m>.fare` | m = 0..54 | u16 | 0..65535 | DS:0x0158 + 2m | transport.md 2.3, 4.6 | fare: revenue = fare x q x load / 100 |
| `transport.model.<m>.capacity` | m = 0..54 | u8 | 0..255 | DS:0x01c6 + m | transport.md 2.3, 4.6 | passengers per car (tens), cap = capacity x cars x 2 |
| `transport.model.<m>.speed_delay` | m = 0..54 | u8 | 0..255 | DS:0x007a + m | transport.md 2.3, 4.2 | turns skipped between two moves (higher = slower) |
| `transport.distance_factor.<d>` | d = 0..24 | u8 | 0..255 | DS:0x4b04 + d | transport.md 4.6 | distance factor of a trip of d x 4 cells (f = value / 5) |
| `transport.demand.profile_a.<h>` | h = 0..23 | i8 | -128..127 | DS:0x395e + h | transport.md 5.1 | hourly passenger profile A |
| `transport.demand.profile_b.<h>` | h = 0..23 | i8 | -128..127 | DS:0x3976 + h | transport.md 5.1 | hourly passenger profile B |
| `transport.running_cost.interval` |  | u8 | 1..255 | spec constant | transport.md 4.4 | moves per running-cost booking |
| `transport.running_cost.train` |  | i16 | -32768..32767 | spec constant | transport.md 4.4 | running cost per car (trains) |
| `transport.running_cost.bus` |  | i16 | -32768..32767 | spec constant | transport.md 4.4 | running cost per bus |
| `transport.max_passengers` |  | u16 | 0..65535 | spec constant | transport.md 4.5, 4.6 | most passengers one boarding takes |
| `transport.station.stat_cap` |  | u16 | 0..65535 | spec constant | transport.md 4.6; city-and-market.md 1.1 | cap of the station statistics, incl. the growth budget |
| `construction.building_price.<k>` | k = 0..80 | i16 | -32768..32767 | DS:0x0f02 + 2k | transport.md 3.8.5; city-and-market.md 6.3 | price word of construction item k (start value; news 0x40 raises it) |
| `construction.station.tool_price.<t>` | t = 0..7 | i16 | -32768..32767 | spec constant | transport.md 3.8.4 | station tool price of type t (shown x 1000 / 4) |
| `construction.tunnel.step_factor` |  | i16 | -32768..32767 | spec constant | transport.md 3.8.2 | tunnel price per step |
| `construction.tunnel.value_factor` |  | i16 | -32768..32767 | spec constant | transport.md 3.8.2 | tunnel price multiplier |
| `construction.bridge.step_factor` |  | i16 | -32768..32767 | spec constant | transport.md 3.8.2 | bridge price per step |
| `construction.monorail.drag_value` |  | i16 | -32768..32767 | spec constant | transport.md 3.8.2, 8.12 | flat monorail price value per drag (price = value x 1000 / 4) |
| `construction.remove_divisor` |  | i16 | 1..32767 | spec constant | transport.md 3.8.2 | removing costs the build price / this |
| `city.growth.type.<j>` | j = 0..7 | u8 | 0..255 | DS:0x3990 + j | city-and-market.md 1.4 | growth type T[j] (sprite id; 0xFE/0xFF = business) |
| `city.growth.chance.<n>.<j>` | n = 0..7, j = 0..7 | i8 | -128..127 | DS:0x3998 + 8n + j | city-and-market.md 1.4 | chance P[n][j] (tenths) of type j at growth level n |
| `city.tower.height.<k>` | k = 0..7 | u8 | 0..255 | DS:0x01fe + 9k | city-and-market.md 1.5 | height base F[k] of tower kind k |
| `city.growth.budget_max` |  | i16 | -32768..32767 | spec constant | city-and-market.md 1.3 | growth budget clamp per site |
| `city.growth.step_cost` |  | i16 | -32768..32767 | spec constant | city-and-market.md 1.3 | budget spent per growth step |
| `city.material.radius` |  | u8 | 0..255 | spec constant | city-and-market.md 1.5 | rings searched for growth material |
| `city.tower.storey_units` |  | i16 | -32768..32767 | spec constant | city-and-market.md 1.6 | material units per tower storey |
| `city.tower.storey_radius` |  | u8 | 0..255 | spec constant | city-and-market.md 1.6 | rings searched per storey |
| `subsidiary.<c>.value_byte` | c = 0..20 | u8 | 0..255 | DS:0x3e02 + 2c | city-and-market.md 3.4 | value table byte of category c |
| `subsidiary.<c>.margin_percent` | c = 0..20 | u8 | 0..255 | DS:0x3e03 + 2c | economy.md 4 | monthly margin of category c in percent of the turnover |
| `subsidiary.<c>.turnover_weight` | c = 0..20 | u8 | 0..255 | DS:0x1630 + c | city-and-market.md 3.3 | turnover weight w of category c |
| `market.company.<i>.shares` | i = 0..35 | u16 | 0..65535 | DS:0x1ac2 + 2i | city-and-market.md 4.1 | shares outstanding of company i |
| `market.company.<i>.volatility` | i = 0..35 | u8 | 0..255 | spec constant | city-and-market.md 4.3 | volatility v of company i |
| `market.price.floor` |  | i16 | -32768..32767 | spec constant | city-and-market.md 4.3 | price floor (25 - rr(0, 20) below) |
| `market.price.ceiling` |  | i16 | -32768..32767 | spec constant | city-and-market.md 4.3 | price ceiling (+ rr(0, 125) above) |
| `market.price.week_up` |  | i16 | -32768..32767 | spec constant | city-and-market.md 4.3 | most a price rises over last week's |
| `market.price.week_down` |  | i16 | -32768..32767 | spec constant | city-and-market.md 4.3 | most a price falls under last week's |
| `market.fee_divisor` |  | i16 | 1..32767 | spec constant | city-and-market.md 4.6 | trading fee = P x Q / this |
| `market.sell_fee.numerator` |  | i16 | -32768..32767 | spec constant | city-and-market.md 4.6 | fee booked on a sale = P x Q x numerator / denominator |
| `market.sell_fee.denominator` |  | i16 | 1..32767 | spec constant | city-and-market.md 4.6 | see numerator |
| `market.scenario.<s>.held_shares` | s = 1..10 | u16 | 0..65535 | spec constant | city-and-market.md 4.1 | A-IV shares held at the start of scenario s |
| `market.scenario.<s>.outside_holder` | s = 1..10 | u16 | 0..65535 | spec constant | city-and-market.md 4.1 | A-IV shares of the outside holder at the start |
| `market.takeover.warning_margin` |  | u16 | 0..65535 | spec constant | city-and-market.md 4.5 | takeover warning above half the A-IV shares minus this |
| `news.<n>.follow_up_weeks` | n = 1..149 | bits | 0..31 | DS:0x54da + n, bits 0x1f | city-and-market.md 6.1 | A[n] bits 0-4: weeks until a scheduled follow-up of event n |
| `news.<n>.duration_weeks` | n = 1..149 | u8 | 0..255 | DS:0x5570 + n | city-and-market.md 6.1 | CEinit[n]: effect duration of event n in weeks |
| `news.<n>.phase_op` | n = 1..149 | bits | 0..7 | DS:0x5606 + n, bits 0x07 | city-and-market.md 5, 6.1 | CJ[n] bits 0-2: economy phase change of event n |
| `news.<n>.price_op` | n = 1..149 | bits | 0..3 | DS:0x5606 + n, bits 0x60 | city-and-market.md 6.2 | CJ[n] bits 5-6: A-IV price change of event n |
| `news.pool.<k>.mask` | k = 0..61 | u8 | 0..255 | DS:0x5420 + 3k | city-and-market.md 6.5 | condition mask of random-news record k (phase, season) |
| `news.pool.<k>.event` | k = 0..61 | u8 | 0..149 | DS:0x5421 + 3k | city-and-market.md 6.5 | event id of random-news record k |
| `news.pool.<k>.group` | k = 0..61 | bits | 0..3 | DS:0x5422 + 3k, bits 0xc0 | city-and-market.md 6.5 | group of random-news record k (0 = never picked) |
| `news.random.cooldown.<g>` | g = 1..3 | u8 | 0..63 | spec constant | city-and-market.md 6.5 | weeks a fired record of group g waits (6-bit field) |

| Option | Kind | Spec | When on | In a running game |
|---|---|---|---|---|
| `fix.economy.saturating_cash` | fix | economy.md 2, 14.1 | deposit interest, dividends, the June tax and loan repayments use the clamped cash add of the bookings | yes |
| `fix.economy.stop_upkeep_size` | fix | economy.md 4, 14.3 | bus-stop upkeep uses the size class of the stop itself, not of the station with the same index | yes |
| `fix.economy.dividend_signed_change` | fix | economy.md 9.6, 14.5 | a share price below last Saturday's lowers the dividend rate (signed difference, rate 8..28) | yes |
| `fix.economy.leap_day_loans` | fix | economy.md 9.4, 14.6 | a loan due on 29 February of a year without that day is reminded and repaid as due on 28 February | yes |
| `fix.economy.keep_tax_on_load` | fix | economy.md 8, 14.7 | loading a game clears the tax due only outside April..June and pays it when the load lands on 1 June 9:00, so a save from 1 June before 9:00 still pays | yes |
| `fix.economy.no_milestone_marker` | fix | economy.md 8, 11, 14.9 | unpaid tax or loan repayments leave the cash milestone level alone (no 0x10 / 0x11 marker) | yes |
| `fix.economy.vehicle_value_sell_mode` | fix | economy.md 6; transport.md 8.8 | the monthly vehicle valuation ignores the train dialog's sell mode (no x 6/10) | yes |
| `fix.economy.report_after_load` | fix | economy.md 7, 12 | a game loaded before the first new game of the program run still gets its 1 April annual report | yes |
| `fix.land.valuation_xy` | fix | city-and-market.md 2; economy.md 6 | the land valuation prices a counted cell from the cell itself, not from (row, column) swapped | yes |
| `fix.land.last_row` | fix | city-and-market.md 2; economy.md 6 | the land valuation covers map row 127 too | yes |
| `fix.transport.station_track_field` | fix | transport.md 4.6, 8.1 | the station stop test reads the 2-bit track field of each cell (shift 2 x (j mod 4), masked) | yes |
| `fix.transport.schedule_12_13` | fix | transport.md 4.6, 8.2 | schedule nibbles 12 and 13 stop one hour like the default 14 | yes |
| `fix.transport.station_revenue_stat` | fix | transport.md 4.6, 8.4 | train stations add the booked income (R / 4) to their revenue statistic, not R | yes |
| `fix.transport.boarding_cost_category` | fix | transport.md 4.6, 8.5 | buses book their boarding cost as bus expense (category 1) | yes |
| `fix.transport.freight_income` | fix | transport.md 4.6, 8.5 | freight income fare x delta x f / 150 / 4 without the two 16-bit products | yes |
| `fix.transport.no_self_block` | fix | transport.md 4.3, 8.7 | a moving vehicle is not blocked by its own cars | yes |
| `fix.transport.bus_sale` | fix | transport.md 6.1, 8.8 | selling a bus needs no cash | yes |
| `fix.transport.removal_fee` | fix | transport.md 6.2, 8.10 | removing a vehicle costs the placement fee of the removed vehicle (not the selected one's, not doubled) | yes |
| `fix.transport.bus_on_monorail` | fix | transport.md 6.2, 8.11 | buses can be placed on road pieces only, not on monorail track | yes |
| `fix.transport.remove_on_slope` | fix | transport.md 6.2, 8.25 | a vehicle standing on a slope piece can be removed (the original refuses with message 0x39) | yes |
| `fix.transport.reversal_sprites` | fix | transport.md 4.4, 8.15 | a reversal computes the car sprite codes like a move (masked level, slope fix-up) | yes |
| `fix.transport.station_stat_cap` | fix | transport.md 4.6, 8.16 | station statistics stop at 30,000 (no escape past 32,767, no creep) | yes |
| `fix.transport.signed_demand` | fix | transport.md 4.5, 4.6, 8.18 | a negative demand boards nobody: arithmetic halving for buses, signed portal caps | yes |
| `fix.construction.drag_price_overflow` | fix | transport.md 3.8.2, 8.13 | the track drag price multiplies the steps in 32 bits (no 16-bit wrap on very long drags) | yes |
| `fix.construction.slope_price` | fix | transport.md 3.8.3, 8.12 | the slope tool tests the full price for affordability, not a quarter of it | yes |
| `fix.construction.station_price` | fix | transport.md 3.8.4b, 8.23 | the station / bus-stop tool tests the full price and refunds it when the record cannot be created | yes |
| `fix.construction.super_project_cost` | fix | super-projects.md 4.4, 8.2 | the Super Project cost lines and their sum are not cut to 16 bits: ACCEPT charges the real (positive) price instead of crediting a wrapped negative total | yes, unless a Super Project is picked but not accepted |
| `fix.city.growth_period` | fix | city-and-market.md 1.2, 1.11.1 | the growth site index runs 0..99 without the idle slot 100 | yes |
| `fix.city.jitter_range_check` | fix | city-and-market.md 1.3, 1.11.2 | a growth candidate pushed off the map by the jitter is rejected | yes |
| `fix.city.all_building_types` | fix | city-and-market.md 1.3, 1.4, 1.11.4 | growth can draw type entry 7, the 0xF8 business buildings and the +2 variants | yes |
| `fix.city.material_check` | fix | city-and-market.md 1.5, 1.11.5 | the growth material test asks for the full cost, not for 1 unit | yes |
| `fix.city.growth_view_independent` | fix | city-and-market.md 1.11.6 | town growth's clearance test ignores the view mode of the map window | yes |
| `fix.city.stats_start_at_zero` | fix | city-and-market.md 1.9, 1.11.7 | the hourly city size and population sums start at 0 like the load-time ones | yes |
| `fix.market.stock_base_prices` | fix | city-and-market.md 4.2 | stock base prices come from BASE.DAT, not from the pointer and palette words | no: the share prices would jump to the other base prices |
| `fix.market.percent_overflow` | fix | city-and-market.md 4.3 | daily stock price percentages use a 32-bit product (capped at 65,535); the weekly volumes stay as in the original (see tweak.full_share_volume) | yes |
| `fix.market.takeover_check` | fix | city-and-market.md 4.5 | the weekly takeover check runs also when the A-IV volume is 0 | yes |
| `fix.market.takeover_warning` | fix | city-and-market.md 4.5 | the takeover warning threshold (half - 2,405) does not wrap when fewer than 4,810 shares exist | yes |
| `fix.market.sell_fee` | fix | city-and-market.md 4.6 | a share sale books the 1 % fee it charges as expense, not 35 % | yes |
| `fix.news.price_op_overflow` | fix | city-and-market.md 6.2 | the A-IV price changes of news events use a 32-bit product (capped at 65,535) | yes |
| `fix.news.keep_scenario` | fix | city-and-market.md 6.3 | news 0x40 raises the 81 building prices only, not the scenario number after them | yes |
| `fix.news.group_counter_floor` | fix | city-and-market.md 6.4, 6.5 | a random-news group counter does not drop below 0 (group 1 is not blocked until the next reset) | yes |
| `fix.news.summer_mask` | fix | city-and-market.md 6.5 (a) | the season mask is compared without sign extension, so summer news can fire | yes |
| `fix.news.pick_any_candidate` | fix | city-and-market.md 6.5 (b) | the random news pick covers every candidate and never fires pool record 0 instead | yes |
| `fix.news.cooldown_replace` | fix | city-and-market.md 6.5 (d) | a fired pool record's cooldown is set, not ORed into a running one | yes |
| `fix.ui.boerse_refresh` | fix | ui.md 15.1 | after a buy the stock exchange window redraws the offered quantity, value and fee at once, not only after another share was chosen | yes |
| `fix.ui.message_overflow` | fix | ui.md 3 | an own message text of 60 characters or more no longer overwrites the building tool's area and the map position (x) of the first subsidiaries | yes |
| `tweak.bank_always_open` | tweak | economy.md 9.1, 13.3 | bank and stock exchange are open every day at every hour (a news closure still applies) | yes |
| `tweak.no_tax` | tweak | economy.md 8, 13.3 | the 1 June tax payment is skipped | yes |
| `tweak.monthly_payment` | tweak | economy.md 13.3 | a fixed amount is added to cash on day 1 of every month at 0:00 (no income booking, not taxed) | yes |
| `tweak.monthly_payment.amount` | number 1..100000000 (with `tweak.monthly_payment`) | economy.md 13.3 | amount in units of 10 DM | yes |
| `tweak.start_capital` | tweak | economy.md 12, 13.3 | a new game starts with this cash instead of the original's start cash (applied once at the start, never during play) | no: acts only when a new game starts |
| `tweak.start_capital.amount` | number 1..1000000000 (with `tweak.start_capital`) | economy.md 12, 13.3 | start cash in units of 10 DM | no: acts only when a new game starts |
| `tweak.higher_loan_limit` | tweak | economy.md 9.2, 13.3 | the loan limit is AKTIVA x percent / 100 - loans instead of x 7 / 10 | yes |
| `tweak.higher_loan_limit.percent` | number 1..1000 (with `tweak.higher_loan_limit`) | economy.md 9.2 | percent of AKTIVA | yes |
| `tweak.real_time_rng` | tweak | rng.md; ADR 0014 | random numbers use the original's real-time term (BIOS clock) instead of the nominal clock: runs are not reproducible | no: the random source is fixed for the whole run |
| `tweak.full_share_volume` | tweak | city-and-market.md 4.5 | weekly share volumes are 4-9 % of the shares (32-bit product); in a slump the outside investor then buys about three times as many A-IV shares: buy A-IV shares regularly, otherwise a hostile takeover threatens | yes |
| `tweak.unlimited_catalogue` | tweak | saves.md 8, 13; map-editor.md E7 | the cell catalogue grows beyond 511 stacks and its counts are recounted; a map or save that uses more is written in the remake-only extension, which the original lists as an empty slot | yes; off only while the catalogue fits 511 stacks |
| `tweak.no_win` | tweak | economy.md 11 | reaching economy.win_cash (19 bn DM) no longer wins the game; the cash milestones still run; money adds saturate | yes |
| `tweak.no_bankruptcy` | tweak | economy.md 11 | cash <= 0 no longer loses the game: cash may stay negative down to economy.cash.min (-10 bn DM); the bank and the affordability tests still refuse; on day 24 negative cash costs overdraft interest (lowest cash / economy.interest.divisor), booked as interest expense; money adds saturate | yes |
| `tweak.no_takeover` | tweak | economy.md 11; city-and-market.md 4.5, 7 | an outside majority of A-IV shares shows the takeover warning instead of news 0x17 and no longer loses the game; money adds saturate | yes |
| `tweak.no_year_limit` | tweak | economy.md 11; main-loop.md | the calendar stays at year 999 instead of rolling over to year 1 (which loses the game); months and seasons go on and dates after 999 (loan due dates) move one year closer every new year; money adds saturate | yes |
| `tweak.cash_64bit` | tweak | economy.md 2, 11; saves.md 14 | cash is 64-bit and capped at 999,999,999,999,999 units (about 10,000 trillion DM): the full value is kept in the save's OPENA4.JSON, AV.DAT holds it clamped to 2,147,483,647; money fields abbreviate what does not fit (12,345 MRD / 12,345 BN); money adds saturate | yes; off only while the money fits the lower cap |
| `tweak.player_portals` | tweak | transport.md 4.5a | Modern only: rail track laid to the map edge can be opened as a map-edge portal for a one-time fee (base fee + city size class x class fee); the rail tool's remove mode takes a portal away. A game that built one is marked remake-only | yes |
| `tweak.player_portals.amount` | number 0..100000000 (with `tweak.player_portals`) | transport.md 4.5a | fixed part of the one-time fee in units of 10 DM | yes |
| `tweak.player_portals.class.amount` | number 0..100000000 (with `tweak.player_portals`) | transport.md 4.5a | fee per city size class (DS:0x1674, 0..4) in units of 10 DM | yes |
| `tweak.land_content_surcharge` | tweak | transport.md 3.8.5f; economy.md 13.3 | Modern only: buying a cell that holds a field or a town house costs a surcharge on top of the land price (the original charges the same for empty land, fields and houses) | yes |
| `tweak.land_content_surcharge.field.percent` | number 0..1000 (with `tweak.land_content_surcharge`) | transport.md 3.8.5f | surcharge on a field cell in percent of its price | yes |
| `tweak.land_content_surcharge.house.percent` | number 0..1000 (with `tweak.land_content_surcharge`) | transport.md 3.8.5f | surcharge on a town house cell in percent of its price | yes |
| `tweak.demolish_town` | tweak | transport.md 3.8.5h | Modern only: the demolish tool also takes away the town's houses, its fields and buildings nobody owns that the market never sells (factories, the big towers): the player pays the land price of the cells (land tool rule) plus the removal, the cells become own land. A game that did is marked remake-only | yes |
| `tweak.monorail_any_platform` | tweak | transport.md 3.8.2, 3.8.4a | Modern only: an S-Bahn (monorail) line may start on any track of an elevated station at level 4 or higher, not only on platform 5 of a station expanded twice; a drag along the station's rows turns that track into S-Bahn track (trains can no longer use it). A game that did so is marked remake-only | yes |
| `tweak.flexible_tunnels` | tweak | transport.md 3.8.2 | Modern only: a tunnel drag may start outside the hill (the tunnel begins where the drag line enters the terrain), tunnels are no longer limited to 31 cells either side of that point, and above ground the tool builds on the ground level where the drag starts | yes |
| `tweak.free_building_placement` | tweak | transport.md 3.8.5a; saves.md 15 | Modern only: the building tools put multi-cell buildings (amusement parks, stadium, leisure buildings, trade fair hall, parks) on any cell instead of every second / third / fourth one; the piece each cell shows is kept in a remake-only layer of the save. A game with such a building is marked remake-only and the switch stays on while one stands | yes; off only while no freely placed building exists |
| `tweak.freight_stop_control` | tweak | transport.md 4.6a | the timetable of a freight train chooses per stop whether it loads (L) and / or unloads (A / U) material there (default both = the original's automatic rule; load-only tops up a partial load); a delivery is paid by the distance from the stop where the material was picked up, not from the last stop. The settings are kept in the save's OPENA4.JSON and ignored while the switch is off | yes |
| `tweak.larger_country_station` | tweak | transport.md 3.8.4e | a small station (type 0..3) can be expanded once: a second track and a second platform (the rows 0..3 of the original's first expansion, without its outer track); price, upkeep and pieces as the original's; no third track, no second expansion | yes |
| `tweak.green_without_material` | tweak | transport.md 3.8.5d | parks and woods (building tool 15 variants 0..5) need no building material: no dry run, no units taken; every other building still needs its material | yes |
| `tweak.more_ports` | tweak | transport.md 3.8.5j; saves.md 14d | the port tool builds more than five ports; a port beyond the fifth ship record gets a ship of its own (kept in the save's OPENA4.JSON). A game with more than five ports is marked remake-only and the switch stays on while it has them | yes; off only while the game holds no more than the original's count |
| `tweak.more_airports` | tweak | transport.md 3.8.5j; saves.md 14d | more than one airport: every airport gets its own two planes (the further ones kept in the save's OPENA4.JSON, AV.DAT keeps the airport flag at 1). A game with more than one airport is marked remake-only and the switch stays on while it has them | yes; off only while the game holds no more than the original's count |
| `tweak.more_buses` | tweak | transport.md 3.8.5j; saves.md 14d | up to 30 buses instead of 20: buses 21..30 run in remake-only slots, each right after bus 1..10 in the same tick (the first 20 keep their timing); they and their timetables live in the save's OPENA4.JSON. A game with more than 20 buses is marked remake-only and the switch stays on while it has them | yes; off only while the game holds no more than the original's count |
<!-- end of generated part -->
