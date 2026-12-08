# City growth, land, subsidiaries, stock market, news (German CD build)

Work package M7 RE (`docs/plan.md` M7, `docs/roadmap/dependencies.md`). Behaviour description in our own words
(clean-room rule, ADR 0009). Source: static analysis of `_.EXE.orig` (sha256 `1348…f1ccd`; Ghidra text export +
capstone), the data files of the German CD, and the memory snapshot `m3-berlin-start` (new game *Berlin*, 1 April
year 1, 10:00), 2026-12-04.

Markers: *(code)* read from the instructions, very likely right; *(snapshot)* value seen in the snapshot;
*(manual)* from [`manual-rules.md`](manual-rules.md); *(guess)* interpretation of meaning; **(verified: N)** = the
original routine was run in the Unicorn oracle (`original/tools/oracle`) on the snapshots `m3-berlin-start` and
`m3ref-berlin-1…3` with the `rng-gameclock` tick substitute, over N random inputs (or chained runs), and matched a Python
model written from this text bit for bit (return values, all written memory, `rand()` state and the order of the
`random_range` calls), 2026-12-04. Map accessors in those models follow [`formats/maps.md`](formats/maps.md).
**(verified: lock-step)** = the whole simulation of the original (new game + main-loop jobs) ran in step with the
remake over a game year, see section 11 (2026-12-05).
**Nothing here was checked in DOSBox yet** (see *Requested checks*); unmarked formulas are still disassembly readings.

Conventions as in [`economy.md`](economy.md): Ghidra `SSSS:OOOO`; `DS:X` = DGROUP; `5c31:X` / `6a1a:X` = the two far
data segments (snapshot: DGROUP `0x65E7`, `5c31` = `0x4DD4`, `6a1a` = `0x5BBD`). Money in units of 10 DM. Divisions
truncate toward zero. `rr(lo, hi)` = `random_range` (`1177:2750`, [`rng.md`](rng.md)): result in `lo … hi−1`, and
**`lo` when `hi ≤ lo`**. "Sprite at level L" = `DB[celltype × 16 + L]` (`1f6e:0294`), "track sprite" =
`DR` entry at level L (`1f6e:0536`), ground level L0 = lowest corner level (`31c9:0008`), all from
[`formats/maps.md`](formats/maps.md). Level 3 is normal ground; levels 0–2 are underground.

Interfaces with M6 (transport, [`transport.md`](transport.md) when written): this file only names the hooks that
vehicles call (station growth budget, materials, passenger demand); their call conditions belong to M6.

## 0. Schedule and RNG order (what decides bit-exact runs)

All jobs below run inside the tick order of [`main-loop.md`](main-loop.md). RNG consumers in **bold**.

| When | Routine | Section |
|---|---|---|
| every tick with sub-tick ∈ {0, 78, 156, 234} | **`town_growth_tick` `1bba:14a8`** → **`town_growth_site`** (tick step 16, after `vehicle_step`) | 1.2 |
| Monday 0:00, inside `sim_clock_advance`, before the day changes | **`stock_weekly_volume` `518d:00f6`** → **`518d:0062`** → `518d:0002`; `events_countdown` `4d31:1318` (fires events → **variant picker**); **`4d31:1542`** random news | 4.5, 6.4, 6.5 |
| every hour (sim_hourly step 4–7) | `land_valuation_row`; `map_tiles_hourly_scan` `4178:00a2` (tower storeys); odd hours `4178:000c`; `city_block_update_hourly` `1bba:009a` | 2, 1.6, 1.7, 1.9 |
| odd hours 9…19 | `factory_production` `1b60:0002` | 1.8 |
| 04:00 working days | **`stock_prices_daily` `2696:0040`** | 4.3 |
| Saturday 0:00 (`sim_daily`, weekday 5) | `stock_history_shift` `2696:0002` | 4.5 |
| Tuesday 10:00 | **`stock_broker_event` `2696:0602`** (one draw only in calm trends) | 4.7 |
| 22:00 | **`economy_index_drift`** ([`economy.md`](economy.md) 10) | 5 |
| day 1 0:00 | monthly subsidiary result (turnover `1bba:0a3a` / `1bba:135e`), asset valuation | 3 |
| any news event (any caller) | **`news_variant` `4d31:06ac`** (one draw for ids with variants) | 6.2 |

Corrections to [`rng.md`](rng.md): the nine draws listed under `4d31:04c8` belong to `4d31:06ac` (variant picker,
`04c8` is the countdown-end handler and draws nothing); `5388:1002` is the subsidiary market list builder (3.5),
and its only caller is the **new-game** branch of `4917:000c` (run once, before the first stock prices; the earlier
"not a new-game set-up" was wrong, *verified 2026-12-05*). The action counter that `random_range` adds is **`6a1a:762C`** (read through the segment table
entry `DS:[0x6160]`), not `DS:0x762C`; with that, the `random_range` description of rng.md is exact
**(verified: 5,000 calls on two snapshots, random `rand()` state, counter, clock and ranges incl. hi ≤ lo and
negative bounds)**. Correction to [`main-loop.md`](main-loop.md) steps 14/15: `5051:0e66` / `5051:0dee` execute the
two **super projects** (Starlight / Mag-Lev cost estimate and construction state `DS:0x1C02`, `DS:0x1C1A`), not stock
orders *(code: cost terms right-of-way … total in `5051:003c`)*.

## 1. City growth

### 1.1 Growth budget per station / bus stop *(code)*

- Each railway station (AS record, `5c31:7C08 + 0x3C·i`, i = 0…59) and bus stop (SB record, `5c31:04C4 + 0x34·j`,
  j = 0…39) carries a **growth budget** G = big-endian u16 at record bytes `+4` (high) / `+5` (low).
  Record byte `+0` = x, `+1` = y, `+2` = **level** of the station (Berlin: 1 = underground, 3 = ground, *snapshot*).
- **Source:** `station_counter_add(model, station, field, amount)` `4390:000c` adds `amount` to the big-endian u16 at
  record `+field`, capped at 30,000 (record type by vehicle model: models 43…52 = bus stops, else stations). Called
  only from `vehicle_step` with fields 4 (growth budget: passengers handled, several call sites, once with 2×),
  6, 8 and 10 (other counters, cleared on day 1). Exact amounts = M6.
- Nothing else writes `+4/+5`; the daily/monthly rolls touch `+6…+0xB` only *(code)*.
- **A new station or bus stop starts with G = 0** (`+4…+0xF` zeroed at creation, `1f6e:16bc` / `1f6e:1802`; *verified:
  oracle, M9.1 station oracle*). G rises by 2·load per passenger arrival (= passengers / 5) and by Δ per freight unit
  loaded or unloaded (cap 30,000), and is **not reset monthly**. Each site (stations 0…59, bus stops 60…99) is visited
  every **25¼ game hours** (1.3): e = G − 1 clamped 0…500 and written back, so G never exceeds 500 after a visit.
  Consequences *(verified: oracle for the visit rules, derived for the totals)*: a **brand-new station that sees no
  traffic within its first 25 h starts to erode its surroundings** (decline mode, one cell per visit: a bare lot becomes
  a field 0xB3, small houses and bigger buildings become bare lots, an unprotected tower is removed; business
  buildings and subsidiaries, MA bit 3, are untouched); 1 <= e <= 99 changes nothing; growth needs G >= 101 at the
  visit, i.e. about 255 passengers (51 points) delivered per 25 h on average to get one step per visit (each step
  costs 50 and needs >= 1 material unit within 16 rings); 2,500 delivered passengers fill the 500 cap. Deleting a
  station shifts the following records down: the sites keep their G but move to other visit slots.
- **In game** *(verified 2026-12-08, vanilla headless DOSBox, Berlin new game, #243)*: G of the stations with traffic rose
  between visits (e.g. a station set to 0 was back at 58 before its next visit); every visit wrote G − 1 (clamped),
  one growth step took 50 more (e.g. 174 → 123, 133 → 32 with a passage and a tower start 0xBC → 0x9C); the same site
  came back every 25.21…25.28 game hours; the twelve surface stations without traffic (G = 0) changed exactly one cell
  of their surroundings per visit: 0x00 → 0xB3, 0xBC / 0xBD → 0x00, towers 0x99 / 0x9A / 0x9B removed (to 0x00).

### 1.2 `town_growth_tick` `1bba:14a8` **(verified: 5,000, all sub-ticks 0…311, any counter value)**

When sub-tick mod 78 = 0: `g = DS:0x398E + 1`; if g < 0 or g > 100 then g = 0; store g; if g < 100 call
`town_growth_site(g)`. So the site index runs 1, 2, …, 99, (100: idle), 0, 1, … — a period of **101 slots, 100 sites**,
4 slots per game hour; each site is visited once every 25¼ game hours. `DS:0x398E` is not in AV.DAT *(saves.md)*;
snapshot value 39. *(Open: whether it survives a load — it is not reset by `av_deserialize` as far as seen.)*

### 1.3 `town_growth_site(k)` `1bba:14de` **(verified: 12,500 calls, ~122,000 draws)**

Checked as chained runs (rounds of all 100 sites, random budgets G, clock and `rand()` state; 7,500 calls with the
real `material_check`, 5,000 with `material_check` forced to succeed to reach more growth steps). Compared: every
`random_range` call in order, G, MA, and the sprite/track lists (16 + 12 levels) of every changed cell. Outcomes
covered: passages (loop A) ~1,600, decline ~1,600, growth steps ~100, towers ~40, business buildings ~25, clearance
failures ~300. `cell_free` and `material_check` ran as the original routines inside the model (not modelled here).

1. k < 60 → station record k, else bus-stop record k − 60. If byte 0 (x) is 0 → return (no draw).
2. `x0, y0, lv` = bytes 0, 1, 2. `e = G − 1`, clamped to 0…500, **written back** immediately.
3. If 0 < e < 100 → return (no draw). Otherwise e = 0 is **decline mode**, e ≥ 100 **growth mode**.
4. **Underground site (lv < 3):** loop A (passage), then loop B (buildings, 21 tries, no clearance test).
   **Surface site (lv ≥ 3):** loop C (buildings, 61 tries, with clearance test).
5. Store e (clamped ≥ 0) back into G; return.

**Candidate cell** for try i (identical in all loops; d = i / 10 in loop A, i / 7 in loops B and C):

```
x  = x0 − 100 + rr(95 − d, 105 + d)          ; x ∉ 0…127 → reject try now (no y draw)
y  = y0 − 100 + rr(90 − 2d, 110 + 2d)        ; y ∉ 0…127 → reject try now
y += rr(8, 12) − 10                          ; no new range check
x += rr(8, 12) − 10
```

So a rejected try costs 1 draw (x off the map) or 2 draws (y off the map), an accepted candidate 4 draws
*(verified; the first reading "2 draws for an off-map coordinate" was wrong)*. The search window grows with i (y twice as wide
as x: the staggered grid). The jitter (−2…+1) can push x/y to −2…128 *(quirk: accessors then read outside the map, see 1.12)*.

**Loop A** (lv < 3, i = 0…30): level L = lv. Track sprite t at (x, y, L) must be 0xFF (none) or 0x30, else next try.
s = sprite at L; `A = (e ≥ 50) ? landclass(x, y) : 0` (MR bits 10–11, 1.9). If s ∈ 0x30…0x32: set sprite 0x36 (soil)
and track sprite 0x30 at L, s = 0x36, t = 0x30. Then: e = 0 and t = 0x30 → new track 0xFF (passage filled); e > 0 and
A > 0 and s = 0x36 and t = 0xFF → new track 0x30, e −= 50. If a new track sprite was chosen: set it, redraw, stop
loop A; else next try. *(guess: track sprite 0x30 = underground shopping passage.)*

**Loops B / C** (try passes the candidate test, then):

- L = ground level L0 of (x, y); the four corner heights must be equal (flat) and the track sprite at (x, y, L) must be
  0xFF, else next try. s = sprite at L. `A = (e ≥ 50) ? landclass(x, y) : 0`.
- **Decline (e = 0):** s = 0 → set 0xB3; s ∈ {0xBC, 0xBD} → set 0 (each with redraw). Then: s ∈ 0xE8…0xED, 0xF0…0xF5,
  0xF8…0xFA (business buildings) → **next try** (a category/coordinate lookup is made but never changes the outcome,
  *quirk*); s ∈ 0x98…0xA1 → `tower_remove` (1.5); **end**. Any other s → end.
- **Growth (e ≠ 0):** the routine tests only `e = 0` here, not `e ≥ 100` *(code, 2026-12-05)*. Normally e ≥ 100, but
  on an underground site loop B runs **right after loop A without a new budget test**: a passage built by loop A
  (e −= 50) leaves 50 ≤ e < 100 when e was 100…149, and loop B then still runs in growth mode with `e/50` = 1 and A
  computed (e ≥ 50). (Loop A cannot bring e to 0: it builds only with e ≥ 100 and only fills with e = 0.) Steps:
  1. Loop C only: for each level v = L…15 call `cell_free(x, y, v, 1, 1, v < 12 ? 1 : 0)` (`2142:079e`, the
     construction occupancy test, spec with construction); stop at the first 0. If a level failed → **end**.
  2. `n = e/50 − d/5 + A + {s=0: 1, s=0xB3: 0, s=0xBD: 2, s=0xBC: 3}`; other s → end.
     `new = choose_type(n)` (1.4). new = −1 or new = s → end.
  3. Transitions (each one: `material_check(x, y, L, new)` (1.5) fails → **next try**; succeeds → set sprite new at
     L, redraw, e −= 50):
     s = 0xB3 → new ∈ {0, 0xBD, 0xBC}; s = 0 → new ∈ {0xBD, 0xBC}; s = 0xBD → new = 0xBC.
     For s ≠ 0xBC: end after this step (also when no transition matched).
  4. s = 0xBC: new ∈ 0x98…0xA1 → material check (fail → next try) → `tower_start(x, y, L)` (1.5), e −= 50.
     new ∈ {0xFE, 0xFF} → `r = rr(0, 4)`: base = 0xE8, 0xEB, 0xF0, 0xF3 for r = 0…3 (0xF8 for r = 4, **unreachable**);
     `new = base + rr(0, 2)` (only +0/+1); material check (fail → next try) → set sprite, redraw, e −= 50. Then end.

At most one change per call (except the passage of loop A plus one building in loop B). Sprite meaning *(guess)*:
0x00 bare lot, 0xB3 fallow/field, 0xBD small houses, 0xBC bigger building, 0x98–0xA1 office towers, 0xE8–0xFA business
buildings of the same ids the player builds (categories in 3.2).

### 1.4 `choose_type(n)` `1bba:244c` **(verified inside 1.3)**

n clamped to 0…7. Up to 10 times: `j = rr(0, 7)` (0…6), `r = rr(0, 99)` (0…98); if `r/10 < P[n][j]` return `T[j]`.
After 10 failures return −1. Tables from the EXE: `T` = 8 bytes at `DS:0x3990` (0xB3, 0x00, 0xBD, 0xBC, 0x98, 0x9D,
0xFE, 0xFF; entry 7 is never drawn), `P` = 8 × 8 signed bytes at `DS:0x3998` (row n; higher n favours towers and
business). 2 draws per round, 2…20 draws per call.

**j = −1** *(verified: Wien session lock-step, nominal clock, 24 June year 2)*: `rr(0, 7)` returns −1 when its 16-bit
sum is −32,768 (the time term T is then 32,768 − c%100 − r%100, so only with T near 32,768: the nominal clock passes
there after ~450 game days, the game clock never). The routine indexes unchecked (`[BX + SI + 0x3998]`,
`[BX + 0x3990]`): P[n][−1] is the byte before row n (row n − 1 entry 7; for n = 0 the byte T[7] = 0xFF = −1) and
T[−1] is `DS:0x398F`, the high byte of the growth index word `DS:0x398E` (0 in practice).

### 1.5 Placement helpers *(code; `tower_start` / `tower_remove` verified inside 1.3)*

- `material_check(x, y, L, type)` `1bba:22fa` **(verified 2026-12-08: oracle, 908 calls on Berlin and Göteborg against a
  model of this text and 1.8, 0 differences, #243)**: cost m by type: 0x98–0x9C → 6, 0x9D–0xA1 → 10, 0xBD → 1, 0xBC and
  0xE8–0xED → 3, 0xF0–0xF5 and 0xF8–0xFA → 4, all others 0. First a **dry run for 1 unit** within 16 rings (1.8); if not
  available return −1 (fail). Else consume m units within 16 rings (result ignored, may be partial) and return 0.
  So every growth step needs at least one material unit near the cell.
- `tower_start(x, y, L)` `1bba:24ca`: `k = rr(0, 8)` (0…7); `h = rr(0, F[k] + A − 4)` with F[k] = byte 0 of the tower
  record k (`DS:0x01FE + 9k`) and A the land class of the current growth try; check `cell_free(x, y, v, 1, 1, 1)` for
  v = L…L+h; if all free: `MA[y·128 + x] = 0x80 | h << 4` (growing, target h, built 0), sprite at L = 0x98 + k, redraw
  columns `152e:1c12`. (2 draws.)
- `tower_remove(x, y, L)` `1bba:25a0`: only if MA bit 3 (protected) is clear: MA = 0, sprite at L = 0, redraw.

### 1.6 Tower storeys: `map_tiles_hourly_scan` `4178:00a2` **(verified: 1,000 calls, 1,114 storeys added)**

Every hour: `p = 6a1a:A278 + 50`, wrap to 0 when ≥ 16,384; process cell indices p…p+49 (< 16,384). Index → cell
(`4178:024c`): `q = i / 128, r = i % 128`, `x = ((r − q) mod 128) XOR 0x14`, `y = ((r − 2q) mod 128) XOR 0x28`
(a scrambled order; a permutation of all 16,384 cells). Full cycle 328 hours. Per cell (`4178:0178`): L = L0; if the
sprite at L is 0x96…0xA7 and `built < target` (MA bits 0–2 < bits 4–6): dry run for **6 material units within 32
rings** (`material_ring(x, y, L, −6)` in take mode, target 0xFFFF, no sound, 1.8); if nothing is missing consume 6
(`material_ring(x, y, L, 6)`), built += 1 (MA = (MA & 0x88) | target << 4 | built), redraw. One storey per visit.
(The material routine itself ran as the original in the check.) **In game** *(verified 2026-12-08, Berlin, #243)*: at
their scan hour growing towers with 9…60 units within 32 rings (counted with the model of 1.8) got one storey each
time (six storeys on five towers) and the units in their rings dropped by exactly 6; growing towers with 0 units (three
natural ones, one of them twice 328 h apart, and a finished tower set back to "growing" by a poke) stayed unchanged.

### 1.7 Odd hours `4178:000c` **(verified: 1,000)**

`6a1a:5F98 += 1` (wrap at 16,384 → 0), same index → cell mapping; if the sprite at L0 is 0xB8, raise MR bits 14–15
(stage 0…3) by one up to 3 and redraw: a **forest** growing in 4 stages, one cell per 2 hours. 0xB8 is the forest
(*data:* the "woods" variants 4 and 5 of building tool 15 place it, transport.md 3.8.5; stages 0–2 draw young trees
0x198–0x19A, stage 3 tall forest 0x19B–0x19D, maps.md "Variants"; 2,849 of the 3,025 0xB8 cells of the shipped
maps are in stage 3). Earlier drafts called it "crops".

### 1.8 Materials *(code; ring walk and cell steps verified 2026-12-08)*

**Verified (oracle, #243):** a model of the ring walk, the cell step and the pile step below against the original
`1b60:02ae` (wrapper) on Berlin and Göteborg after the original new-game set-up, with random piles, ground sprites
(0x01, 0x0B, others) and track pieces placed by the original setters around the centre: 2,592 walks (take and deposit,
both target flags, 858 dry runs, radius 1…8, centres on the map edges) and 908 `material_check` calls, **0
differences** in the result and in every track sprite of the reached cells. In game (DOSBox, Berlin, 2026-12-08): a
growing tower with 50 units within 32 rings got its storey at its scan hour and the units in its rings dropped by 6.

- A **material pile** is stored as the track sprite of a cell level: 0xFB…0xFE = 1…4 units, 0xFF = none. Piles can only
  exist on cells whose sprite at that level is 0x01 (player land / warehouse area, *guess*) or 0x0B (factory yard,
  *guess*).
- `material_ring(x, y, L, amount)` `1b60:02ec` with mode globals (**`6a1a:4B22`** 0 deposit / 1 take, **`6a1a:9F86`**
  radius, **`5c31:DE8C`** deposit-target flag (0 → cells with sprite 0x01, ≠ 0 → 0x0B; see below), **`6a1a:9B6A`** sound; the segments are
  *verified*: the earlier `DS:` addresses were wrong). The wrapper `1b60:02ae(−1, x, y, L, amount, mode, radius,
  target, sound, 0x20)` sets the globals and calls `material_ring` (first and last arguments unused). Square spiral around (x, y) — for ring r = 1…radius,
  two legs of r steps, direction d starting at 1 and advancing by 2 (mod 8) after each leg (`1e54:0466` neighbour
  step); the centre cell is never used; cells off the map count as nothing moved. At each step min(rest, 4) units are
  offered to `1b60:03aa`; the walk stops when the rest is 0 and returns the rest (the units not placed / not found,
  always ≥ 0, also for a dry run). Negative amount = dry run (nothing written, the result counts as if it were).
- **Cell step** `1b60:03aa(x, y, L, n)`: the two levels are L then L+1 for L < 3, the ground level (`31c9:0008`) then
  level 2 for L ≥ 3. The pile step runs on the first level with n; **whatever it could not move (level not usable,
  a track piece there, a full pile on deposit, an empty or too small pile on take) is offered to the second level**;
  the step returns the units still left. *(Remake before #276: stopped after the first usable level.)*
- **`5c31:DE8C` is a flag, not a sprite id** (2026-12-05, *code* `1b60:0438`): in deposit mode a cell accepts a pile
  only if its sprite at the level is **0x01 when DE8C = 0** and **0x0B when DE8C ≠ 0**; in take mode both 0x01 and 0x0B
  qualify and DE8C is not read. Pile step per cell (`1b60:0438(x, y, L, n)`, |n| = 1…4, off-map → returns n): deposit
  adds n to the pile (0xFF counts as 0xFA, capped at 0xFE, the overflow is returned); take removes up to n (a pile that
  drops below 0xFB becomes 0xFF, the shortfall is returned); n < 0 = dry run (nothing written); a change writes the
  track sprite (`1f6e:037e`) and redraws.
- **Factory production** `1b60:0002` (odd hours 9…19, only if there is at least one category-0 subsidiary):
  phase `DS:0x1078` += 1 (wrap after 15); for i = 0…31 handle factory j = 16 i + phase if j < count[0]
  (`1b60:0046`) **(verified: lock-step, issue #55: the original books small (0x38) and large (0x3B) factories, full
  and partial deposits on Seattle, Vancouver and five more CD maps, and the round-3 runs of section 11 are identical
  there for 5 years)**:
  1. (x, y) = subsidiary j; L = ground level L0 of (x, y) (`31c9:0008`); **s = sprite of the factory cell itself at
     L** (read before moving). Mode: deposit (`6a1a:4B22` = 0), no sound, **DE8C = 1 → piles go onto 0x0B cells**.
  2. Move two steps in direction 3 (`1e54:0466`); the sprite read at the new cell after the steps is discarded (dead
     read). All deposits below pass the level L of the factory cell (`1b60:03aa` only asks whether L ≥ 3).
  3. left = 4. s = 0x38 (small factory): left = deposit(4) at the current cell; if left > 0: one step in dir 5,
     left = deposit(left) there; then `book_expense(2, 2)` (also when nothing was placed).
     s = 0x3B (large factory): left = deposit(4); then, while left > 0, step dir 5 → deposit, step dir 5 → deposit,
     step dir 7 → deposit, step dir 7 → deposit (each step from the previous cell, at most 5 cells); then
     `book_expense(2, 25)` in every case. Other s: nothing (left stays 4).
  4. d = 4 − left; if d > 0: `book_income(2, 25·d)` and `6a1a:9364[j]` += d/4 (so +1 only when all 4 were placed).
- **Materials needed per building** *(static-read: table `DS:0x3D22`; consumption verified: oracle, M9.1 building
  oracle, [`transport.md`](transport.md) 3.8.5)*: `DS:0x3D22` = 82 i16, parallel to the price words `DS:0x0F02` (index =
  Σ `DS:0x3DC4[0…k−1]` + variant). Only the building tools 10…18, 22, 23 use it (stations, bus stops, track and the land
  tool need no material); **q = 0 becomes 1**; every row was cross-checked against the captured build prices (price
  word × 2,000 DM plus land):

  | Tool: item (variants) | price words | **units** |
  |---|---|---|
  | 10 Fabrik 1 / 2 | 800 / 1080 | **12 / 16** |
  | 11 Vergnügung 1 / 2, Stadion, Aquarium | 800, 1000, 1920, 1500 | **18, 32, 18, 20** |
  | 12 Hotel / Pension / Motel (3 each) | 220–260 / 120–140 / 180–220 | **8 / 4 / 5** |
  | 13 Kaufhaus / Restaurant (3 each) | 220–240 / 205–220 | **9 / 4** |
  | 14 Golfclub / Skiort / Jachthafen | 2010 / 1080 / 1980 | **16 / 8 / 16** |
  | 15 Stadtpark / Wald / Kirche-Schule | 60 / 10, 40 / 1080 | **2 / 0 (becomes 1) / 8** |
  | 16 Wahrzeichen 1–2 / Messehalle | 880, 900 / 1000 | **12, 16 / 18** |
  | 17 Wohnungen / Häuser / Villen (3 each) | 340–350 / 70–90 / 100–120 | **8 / 2 / 3** |
  | 18 Bürohaus mittel / hoch / gross (5 each) | 700–780 / 1000–1080 / 1500–1580 | **12 / 16 / 48** x S / F |
  | 22 Flughafen | 8000 | **64** |
  | 23 Hafen | 8000 (base / 10) | **16** |

  Tool 18: S = storey setting `DS:0x0FE2 + 2(5G+V)` (default 4 / 5 / 6), F = the limit byte of the tower record
  (6 / 7 / 8); the default choice needs 8 / 11 / 36 units, the maximum 12 / 16 / 48 (build prices follow the same
  factor; capture: mittel 1 = 9,332,000 DM = 700 x 16/24 x 2,000 + land).
- **Consumption** (`2282:000a`, click, step 2): after the money check a dry run of `material_ring` in take mode for q
  units within **32 rings** around the clicked cell; any shortfall: message (0x14, 0x25) and nothing is built or
  booked (port: the port counter is decremented again). Otherwise q units are taken (nearest rings first, <= 4 per
  cell, the centre cell never). Remake rule `tweak.green_without_material` (#224, transport.md 3.8.5d): parks and
  woods skip this step. Tool-18 towers are placed with MA = `0x88 | a << 4`, a = min(S − 1, F − 1), built 0,
  and grow one storey step per hourly-scan visit (1.6) only if **6 more units** are available within 32 rings, so a
  default Bürohaus mittel needs 8 + 3 x 6 = 26 units and about 41 game days *(static-read)*. Tool 16 buildings are
  complete at once. Sources: factories deposit 4 units on 0x0B cells at odd hours 9–19; freight trains pick up around
  a station (radius 18) and deliver onto 0x01 cells around the destination; a freight train returning from a map-edge
  portal comes back with n − 1 units (4.5 of transport.md).
- Vehicles load/unload materials through the same helpers (`1b60:02ae` from `vehicle_step`, M6); the 14:00 state
  machine `41ce:04ba` is the port ship: it takes or deposits 2 units at its dock (transport.md 4.12).

### 1.9 City blocks, land class and statistics *(code)*

- 256 **blocks** of 8 × 8 cells (block b: bx = b mod 16, by = b / 16). Three nibble arrays in `6a1a`: `0x4818[b]` =
  c1 << 4 | c0, `0x4A18[b]` = c3 << 4 | c2, `0x4918[b]` = c5 << 4 | c4 (derived, not saved; rebuilt by
  `city_blocks_rebuild` `1bba:0182` after every load).
- `block_update(b)` `1bba:0558` **(verified: 600, half of them on randomly changed maps, incl. all corner blocks)**:
  nothing if b ∉ 0…255. Scan y = 8by − 4 … 8by + 11 (outer) and x = 8bx − 2 … 8bx + 9 (inner); **negative rows and
  columns are skipped**, a row past 127 ends the scan, a column past 127 ends that row. Per cell: v = track sprite at L0 if it is 0x30, else the sprite at L0; if v < 0xFF, w = byte table
  `DS:0x385C[v]`: 1…19 → c0 += w; 20…39 → c1 += w − 20; 40…59 → c2 += w − 40; 60…79 → c3 += w − 60; ≥ 80 → c4 += w − 80.
  Each ci = min(ci / 6, 15); c5 = min((c0 + c1 + c2 + c3) / 2, 15). **Meanings** *(static-read: table `DS:0x385C`, its
  readers and the Wachstum texts; replaces the earlier guess)*:

  | Nibble | Meaning | Sprites (weight) |
  |---|---|---|
  | c0 | **housing** | Häuser 0x93–0x95 (2, 2, 3), Wohnungen 0xF8–0xFA (6, 8, 9), small houses 0xBD (1), 0xDB–0xDD (3, 3, 4) |
  | c1 | **tourism / shops / leisure** | hotels 0xF0–F2 (4–6), Kaufhaus 0xF3–F5 (7–9), pensions, motels, restaurants (2–6), Vergnügung 0xAA/AB (8), Stadion 0xAC (9), Aquarium 0xAD (5), Messehalle 0xB2 (6), Wahrzeichen 0x96/97 (9, 8), golf 0xAE/AF (1), ski slopes 0x20–0x27 (5), parks/church 0xBE–0xC5 (1), 0x0D/0x0E, 0x2E–0x32 (3–5) |
  | c2 | **offices / business / transport** | office towers 0x98–0xA7 (4–9), bigger buildings 0xBC (2), stations 0xC8–0xD5 (1–3), bus stops 0xD8–0xDA, 0xDE/DF, shafts 0x1E/1F, factory sprites 0xA8/A9 (1), 0x10/0x11 (3), 0x37 (4) |
  | c3 | **industry** | factory yard 0x0B (3), 0x0C (6), small factory 0x38 (2) |
  | c4 | **agriculture** | fields 0xB3, forest 0xB8 (1) |
  | c5 | development | |

  The city type (largest of Σc0…Σc4) names WOHNSTADT, TOURISMUS, GESCHÄFTE, INDUSTRIE, LANDWIRTSCH. Uses: passenger
  demand (transport.md 5.1: A = c0, B = c1, C = c2 + c3), turnover (c1 for most businesses, c0 for Wohnungen, c2 for
  towers), land price class (2), city size Σc5 / 300, Wachstum VERTEILUNG (below).
- `city_block_update_hourly` `1bba:009a` **(verified: 600)**: `DS:0x395C` += 1; if it is then > 255 (signed compare)
  → 0, call `track_stats`, and recompute **city size**
  `DS:0x1674 = min(Σ c5 / 300, 4)` and **population index** `DS:0x1678 = ((Σc3 + Σc2 + Σc1)/2 + Σc0)/2`, with every
  sum **starting at 1** (the load-time rebuild starts at 0, *quirk*). Then `block_update(b)` and
  `landclass_update(b)` for b = `0x395C`.
- `landclass_update(b)` `1bba:075e` **(verified: 600)**: for the 64 cells of the block, `landclass = min(S / 16, 3)`
  stored in **MR bits 10–11** (`1f6e:007c`; saved with MR.DAT). S (`1bba:07fe`) sums over x−1…x+1, y−2…y+2 and levels
  0…L0 **of the centre cell** (reading the neighbour's own L0 fails the check); **neighbours with x or y outside
  0…127 are skipped** (the routine checks both, unlike the cell readers of 1.12; *code, verified: lock-step on Berlin,
  2026-12-05 — without the check a cell in column 127 counted the next row's column 0 and got land class 1 instead of
  0*): sprite kind (signed byte
  `DS:0x1C32[sprite]`) −16 → +5, else −15 → +4, else (−3 or sprite 0x30…0x32) → +3; independently for the track
  sprite t at that level: 0x8E → +4, else track kind (`DS:0x1D32[t]`) 6 → +2, else t = 0x30 → +3. *(guess: stations/roads/passages raise the class.)* **This is how
  transport drives growth**: the class feeds the growth level n (1.3) and the tower height (1.5).
- Load-time rebuild `1bba:0182` additionally sets: `DS:0x1676` city **type** = index of the largest of Σc0…Σc4 (4 if
  all 0), `DS:0x16B0…0x16B6` = distribution percentages (Σc4·6/128, Σc3·6/64, (Σc2+Σc1)·3/128, Σc0·6/128, each ≤ 100),
  `DS:0x16A4` stations, `DS:0x16A6` used train slots 0…29, `DS:0x16AA` bus stops, `DS:0x16AC` used bus slots 30…49,
  `DS:0x16AE` of those with bit 0 of byte 0. They are computed at load and **each time the Wachstum window opens** (it calls `1bba:0182`,
  [`ui.md`](ui.md) 8.4) *(code)*.
- `track_stats` `1bba:0452` (load and every full block round) **(verified: 200 incl. the snapshot values 0 / 25 / 875)**:
  for each of the 1024 DR entries whose DC count n (`5c31:4146 + 2k`, signed) is > 0, count over its 12 levels by
  track kind (`DS:0x1D32[sprite]`): kinds 5, 7 → a; kinds 1, 2, 4, 9…13 → c, and if the level is > 3 and the entry's
  level-2 sprite is 0xFF or 0x3D, **also** → b (such pieces count in both; the first reading "b instead of c" was
  wrong); kinds 3, 6, 8 and others are ignored. Then `DS:0x169C += n·a`, `DS:0x169E += n·b`, **`DS:0x16A8` (track
  length) `+= n·c`** (16-bit products and sums; all three start at 0).
  *(guess: tunnels / bridges / track length of the Growth window.)* `0x16A8` drives the second milestone machine of
  `check_game_end` (thresholds 200/500/1000/2000, [`economy.md`](economy.md) 11). Snapshot: 875.
- Passenger demand hook `1bba:0926(x, y)` (called by `vehicle_step`): formula and the two hourly profiles
  `DS:0x395E` / `DS:0x3976` in [`transport.md`](transport.md) 5.1 (A = c0, B = c1, C = c2 + c3).

### 1.10 What drives growth (summary) *(code)*

Passengers at a station/stop fill its budget (M6) → every 25¼ h the site spends 1 per visit and 50 per change; budget
0 makes the area decline. Growth needs flat, track-free cells, at least one material unit within 16 rings, and the
land class (stations, roads, passages nearby) raises the building level. Big stations matter only through the
passenger volume and the land-class terms *(guess from the code; manual 3.4 says large stations stimulate more)*.

### 1.11 Quirks to keep in vanilla mode

1. The growth index skips value 100 (101-slot period). 2. Candidate jitter is not range-checked. 3. The decline-mode
category search has no effect. 4. 0xF8 business buildings and growth-type entry 7 are never chosen; business variants
+2 never appear. 5. `material_check` tests 1 unit but consumes the full cost. 6. `cell_free` (`2142:079e`) returns 0 for
an empty sprite when the **current map window shows the underground view**: deepest level `DS:0x0ED4 + w2` < 3, with
`w2` = the active window's byte offset `5c31:0326` (not `DS:0x0326`) — town growth then depends on the view mode
**(verified: 300 cells; 270 empty-sprite cells free at level 15, all of them refused at level 2)**. Consequence
(issue #233) **(verified: oracle)**: loop C's clearance test (1.3 growth step 1) meets the empty level L + 1 above
every surface candidate, so **while the active window shows an underground level (0…2) no surface site (station or
bus stop at level ≥ 3) makes a growth step at all**; decline, loop A and loop B (underground sites, no clearance
test) are unaffected. The normal view (15) and the cut views of levels 3…11 behave alike. Oracle: 12 Berlin surface
stations, 6 visits each with G = 500 — growth steps with the view on 15 and 3, none on 2 and 0; two 120-day runs of
the same Berlin new game (lock-step harness of section 11) with the view held on 15 and on 2 draw differently from
20 April on and differ in 701 cells after 120 days. The remake keeps the quirk in Classic and Modern (the app sends
the active window's level with `set_view_level`); `fix.city.growth_view_independent` ("Wachstum ohne Ansicht")
removes it. 7. City size/population sums start at 1 hourly but 0 at load.

### 1.12 Cell setter and off-map reads (answers for the C++ port, 2026-12-05)

**Cell-type setter `1f6e:00aa(x, y, level, sprite)`** **(verified: 1,500 random calls on the Como map incl. off-map
x; compared return value, MB, MR, DB and DC bit for bit)**. Used by growth, towers, construction and the loader.

1. x or y outside 0…127 → return −2 (nothing written).
2. t = cell type of (x, y) (MB + MR bits 12–13, [`formats/maps.md`](formats/maps.md)); new list = the 16 bytes of
   `DB[t]` with byte `level` replaced by `sprite`.
3. Search the catalogue k = 0…511 in order for an entry whose 16 bytes equal the new list; entry 0 is always
   eligible, any other entry only while its count `DC[k]` ≠ 0. Found k = t → return t (no change at all).
4. Not found: k = first entry 1…511 with `DC[k]` = 0; none → return −1 (no change).
5. Release t: `DC[t]` −= 1; if it is then < 1 (signed): the **first 12** bytes of `DB[t]` become 0xFF (bytes 12…15
   keep their old values, *quirk*) and `DC[t]` = 0. Then for a found entry `DC[k]` += 1; for a new entry copy the 16
   bytes into `DB[k]` and set `DC[k]` = 1. (A new entry is chosen before t is released, so t is never reused in the
   same call.)
6. Write k into the cell: MB = k & 0xFF, MR bits 12–13 = k >> 8 (`1f6e:031e`); return k.

All accessors mirror (x, y) to (127 − x, 127 − y) while `DS:0x0ED2` ≠ 0 (only during the 180° drawing, maps.md).

**Off-map candidate cells** (1.3 jitter: x, y ∈ −2…128) *(code)*. The sprite/track/type readers (`1f6e:02b4`, `0294`,
`0536`, `0566`) and `cell_free` (`2142:079e`) have **no range check**: they add `y·128 + x` (MB, MH) or
`2·(y·128 + x)` (MR) to the 16-bit offset of the buffer's far pointer, wrapping inside its segment. The ground-level
reader `31c9:0008` instead **clamps** each corner coordinate to 0…127, so L0 and the flatness test come from the
nearest edge cells while the sprite list comes from the unchecked address. With the buffers of the reference set-up
(MB `E000:0000`, MR `E400:0000`, MH `EC00:0000`: one 64 KB EMS page frame, MB/MR/MH back to back; *snapshot*):

| Candidate | MB byte read (type bits 0–7) | MR word read (type bits 8–9, track entry, land class) |
|---|---|---|
| 0 ≤ y ≤ 127, x = −1/−2 | last cells of row y − 1 (row 0: MB offsets 0xFFFF/0xFFFE = **last bytes of MH**) | last cells of row y − 1 (row 0: offsets 0xFFFE/0xFFFC of segment E400 = **beyond the page frame**) |
| x = 128 | first cell of row y + 1 | same |
| y = 128 (x ≥ 0) | MB offset 0x4000 + x = **MR** bytes | MR offset 0x8000 + 2x = **MH** bytes |
| y = −1/−2 (x ≥ 0) | MB offset 0xFF80/0xFF00 + x = **MH** bytes near its end | E400 offset 0xFF00/0xFE00 + 2x = beyond the frame |

The type from such a read is any 0…1023, and `DB[type·16 + L]` / `DR[entry·12 + L]` stay inside segment `5c31`, so
nothing faults. The cell setter refuses off-map cells (−2), but **MA is addressed without a check**: `tower_start`
(`1bba:24ca`) and `tower_remove` (`1bba:25a0`) read and write `5c31:971C + y·128 + x`, and `cell_free` reads the storey
count there. Row −1/−2 lands in AT (`5c31:8A18…9717`, vehicle records 47…51) or in the MR far pointer `5c31:9718`
(E400:0000 in the reference set-up, read as 00 00 00 E4); row 128 lands in the MB/MH far pointers and variables from
`5c31:D71C` *(verified: Vancouver session lock-step, nominal clock: on 3 July year 1 at 05:00 a decline at (19, −1)
removed a "tower" there and wrote 0 into byte 0x17, the car count, of vehicle slot 50; the train then never finished
draining into the next portal, transport.md 4.1)*. **Remake:** `city::ma_read` / `ma_write` alias AT and the MR
pointer bytes; on row 128 they read the MB / MH pointer bytes of the reference set-up and read and write the outside
A-IV holder `D728` (x = 12/13); writes to the pointers, the BIOS tick base `D738` and the other row-128 bytes are
skipped with a warning (the original would corrupt its own state there; never seen; reachability in
[`rng.md`](rng.md#out-of-range-results)). Subsidiary cells use the same addressing with signed bytes (3.5). Growth
does not test the setter's result, so a
step that reaches such a cell changes nothing on the map but still subtracts 50 from e *(code reading; this path was
not hit in the oracle runs)*. **Remake:** emulate the reads through the same aliasing (MB, MR, MH as one 64 KB block
in this order). "Beyond the frame" is physical `F000:3E00…3FFF` (E400 offsets 0xFE00…0xFFFF, the only ones a
candidate reaches), which is **all zero** in DOSBox Staging (every memory snapshot of the reference set-up), so the
MR word read there is 0: track entry 0 (no track at any level), type bits 8–9 = 0, land class 0. The remake reads 0
**(verified 2026-12-06: Paris session lock-step; on 30 April loop B of station 23 at (75, 6) tries (76, −1), which the
original accepts as a growable cell and the earlier 0xFF substitute rejected as "track present", so the random
stream drifted from 1 May; other DOS set-ups with ROM or RAM there may differ, recorded as the vanilla
reference)*. Loop A uses the station's own level (no L0) and reads the aliased lists
directly.

## 2. Land *(code)*

- **Cell price class** `2142:0a06(x, y)` = min(15, (9·landclass + 2·c0 + c1 + 3·c2 + c3) / 16 + 1) with the block
  nibbles of (x, y) **(verified: 1,200, random block nibbles and cell types)**.
- **Price** `2142:0b6c(x, y, a, b)` **(verified: 1,200, a, b = 0…3)**: **a + 1 rows of b + 1 cells** (the earlier
  "(h+1) rows of (w+1) cells" had the two counts swapped): inside a row step in direction 5, the next row starts one
  direction-3 step from the previous row's start ([`transport.md`](transport.md) 3.2). Add the class of every cell
  whose sprite at L0 is not 0x01; once the sum exceeds 3 the walk ends; **price = min(sum, 3) × 100 units**. Callers: land valuation, construction (`2282:17a6`, `2282:291a`) and real
  estate (`3c1f:0ab8`, `3c1f:0e26`) *(their area arguments: open — a per-cell or per-block use is assumed)*.
- **Land valuation** `1177:3758` **(verified: 600)** (hourly; does nothing while `DS:0x15EC` = 0, day 20 sets it to 1):
  row r = `DS:0x15EC − 1`; for x = 0…127, a cell (x, r) counts if it is flat, its sprite at L0 is not 0xFF, and (it has
  a track sprite at L0, or the sprite is 0x01, 0x05, 0xC8…0xD5 or 0xD8…0xDF); counted cells add `price(r, x, 1, 1)`
  to the u32 `DS:0x15EE` — **with x and y swapped** *(quirk)*. Then `DS:0x15EC` += 1; when it exceeds 127 it becomes 0
  and `DS:0x1180` = `DS:0x15EE` ([`economy.md`](economy.md) 6). So only **rows 0…126** are valued; **row 127 never
  is** *(quirk; economy.md's "after row 127" means after the 127th row)*.
- **Off-map cells in the price walk** **(verified 2026-12-05: lock-step to 26 April on Como; the original's row 52 is
  5,100, the remake's 4,900, all other rows equal)**: because of the swap, the walk of a
  counted cell in column x = 126/127 starts at (r, 126/127) and reaches **y = 128 / 129**. Neither the class
  `2142:0a06` nor the land-class reader `1f6e:0056` checks the range: the block index (y/8)·16 + x/8 becomes
  256 + x/8, so the nibbles are read from `6a1a:0x4818 + 256` = **the c4/c5 array `0x4918`** (as c0/c1) and from
  `6a1a:0x4A18 + 256` = `0x4B18…` (as c2/c3), and the land class from MR "row 128" = the start of MH (1.12). On Como
  those cells have class 6, so the cell is priced 300 instead of 100. The sprite tests of the walk use the same
  aliased MB/MR reads (1.12). The 16 bytes `6a1a:0x4B18…0x4B27` hold UI values (window rectangles); in the reference
  set-up they are `00 00 6A 02 F2 01 8F 00 17 00 00 00 C0 01 E0 01` on both maps, before and after a new game
  *(snapshot, oracle 2026-12-05)* — the remake uses these bytes as the fixed vanilla substitute.
- Buying and selling land is the land tool 19 ([`transport.md`](transport.md) 3.8.5f): a rectangle of cells at the
  start cell's level, priced 2·`land_price(x, y, 1, 1)` per counted cell, ×5/4; it books into cash and the land assets
  `DS:0x1180` directly. The YOURS/OPEN counters of the real-estate window (`3c1f`) are not described.
- **BAULAND counts EIGEN / OFFEN / HÜGEL / AGRAR** (`land_overview` `1177:3630`, window 49 and the Filialen LAND
  numbers: window 79's hook calls it at `5388:0cd9` with `DS:0x1628` and prints the four words, **verified: oracle,
  #225**) *(code; start values verified: oracle + capture)*: **EIGEN is not "land owned"**. The routine
  scans the 128 x 128 cells row by row and puts each in one category: corners not all equal = HÜGEL; a track/road piece
  at the ground level (`1f6e:0536` ≠ 0xFF), sprite 0x01 (own land) or 0x05 = EIGEN; sprite 0xB3 = AGRAR; sprite 0x00,
  0x04, 0xB8 or 0xE0…0xF8 with sprite mod 8 > 5 = OFFEN; **any other cell (houses 0xBC / 0xBD, towers, business
  buildings, …) takes the category of the previous cell in scan order** (carry-over quirk). Scenario 5 sets HÜGEL to 0
  afterwards. PLAN COMO at 1 APR 0:00: 2171 / 6086 / 7423 / 704. Town growth and decline (1.3) turn cells between a fixed
  category and "inherits", so the numbers drift with no player input (capture: EIGEN 2171 → 2168; oracle: 6 APR 7:00
  cell (78, 98) 0x00 → 0xBD gives EIGEN +1). No land is lost and no assets change *(mechanism verified: oracle; the exact
  cells of the capture session not reproducible, its clock was pinned: hypothesis)*. Remake: `sim::city::land_counts`
  (`trading.cpp`) with the scenario-5 rule; `sim::city::land_overview` (`buildings.cpp`, BAULAND window) and the
  Filialen window both use it. Player-facing text must not describe EIGEN as "land owned".
  **Exact rule** *(verified: oracle `test_landstats.py`, 12 runs on Berlin, Seattle, Wien incl. scrambled sprites and
  scenario 5)*: the whole map, each cell once (sum 16,384), at the ground level: corners not all equal = HÜGEL; flat
  with sprite 0xFF = the class of the previous cell (scan order y outer, x inner; the class starts as EIGEN); flat with
  a track/road piece, or sprite 0x01 / 0x05 = EIGEN (so EIGEN = all ground-level rails and roads plus cleared/owned
  land); flat, no piece: sprite 0xB3 = AGRAR; sprite 0, 4, 0xB8 or 0xE0…0xF8 with sprite mod 8 > 5 = **OFFEN**; any
  other sprite = previous cell's class. Scenario 5 (Wien) forces HÜGEL to 0. The counts are recomputed when the
  window is drawn and change no rule (no purchase limit). The catalogue INDEX (2168 / 6089 / 7423 / 704) matches the
  capture image; the 2171 / 6086 above is from another moment of the same game.
- **Land under track** *(verified: oracle `test_land_track.py`, Berlin and Wien, original `2282:2f5e`)*: track built
  by the player sets the ground sprite to 0x01 itself (piece writer, transport.md 3.8.2b step 6), so the buy tool
  skips those cells (price 0, nothing changes). Cells under **map-provided track or roads** with ground sprite 0
  (bare) or 0xB3 (field) **can be bought** (sprite 0x01) and add **no price** (the land price counts only cells without a
  track piece); a selection made only of such cells costs the minimum 100 x 5/4 = **125 units (1,250 DM)** and the
  land assets rise by the same amount (observed: Berlin (21,2) road, (124,2) rail, (118,16) station track; Wien
  (62,2) rail). Cells under elevated track carry a support piece (0x3F etc.): same rule *(static-read)*. **Selling
  needs sprite 0x01 and no track piece**: land under any track cannot be sold.

## 3. Subsidiaries ("Filialen") *(code unless marked)*

### 3.1 Table

512 entries sorted by category: count per category `DS:0x15FE + 2c` (c = 0…20); category c occupies indices
`first(c) … first(c) + count(c) − 1`, `first(c) = Σ count(0…c−1)` (`1177:27b0`). Per entry: x `6a1a:5D98[i]`, y
`6a1a:5F9C[i]`, counter this year `6a1a:9364[i]`, last year `6a1a:9764[i]`. `subsidiary_alloc(c)` `1177:27f4`: refuses
(−1) when the total is ≥ 512, else inserts at the end of category c: entries 510 … end of c move up by one (the
whole table, the unused tail too) and the count grows; the caller writes the new entry. `subsidiary_free(c, k)`
`1177:28da` (−1 if c has no entry k): for categories 18…20 (towers) clears MA bit 3 of its cell and sets `6a1a:A280`
= 1; entries after it up to min(total, 511) move down by one, the last one stays as it was (not cleared); the count
shrinks **(verified: oracle, transport.md 3.8.5)**.
Berlin starts with no subsidiaries *(snapshot)*.

**Quirk (issue #160):** the x table follows the 60-byte message buffer `6a1a:5D5A` and the tool area word
`6a1a:5D96`; an own message text of 62 bytes or more overwrites x of the first entries ([`ui.md`](ui.md) 3,
*message buffer overflow*). The first new game of a run does this with the secretary's greeting before the market
list is built (Moskau's two factories move from x 86 / 118 to 69 / 83, also in the save); every opening of the Börse
with a takeover offer does it again. Remake fix `fix.ui.message_overflow`.

### 3.2 Building → category (turnover `1bba:0a3a`) **(verified with 3.3)**

The sprite at max(L0, 3) of the subsidiary cell gives category c and a size factor f (%):

| Sprites | c | f |
|---|---|---|
| 0x0D | 3 | 100 |
| 0x21, 0x26 | 10 | 100 |
| 0x93 / 0x94 / 0x95 | 16 | 100 / 108 / 116 |
| 0x96, 0x97 | 12, 13 | 100 |
| 0x98…0x9C | 18 | 100, 104, 107, 109, 112 |
| 0x9D…0xA1 | 19 | 115, 118, 121, 125, 129 |
| 0xAA, 0xAB | 1 (only if `152e:2b36` = 0x1F0) | 100, 150 |
| 0xAC | 2 (if `152e:2b36` = 0x1EC) | 100 |
| 0xAE, 0xAF | 9 (if = 0x1D9) | 100 |
| 0xB2 | 14 (if = 0x12C) | 100 |
| 0xE0…0xE2 | 6 | 100, 118, 136 |
| 0xE3…0xE5 | 17 | 100, 104, 108 |
| 0xE8…0xEA | 8 | 100, 114, 128 |
| 0xEB…0xED | 5 | 100, 112, 124 |
| 0xF0…0xF2 | 4 | 100, 115, 130 |
| 0xF3…0xF5 | 7 | 100, 121, 142 |
| 0xF8…0xFA | 15 | 100, 111, 122 |

`152e:2b36(x, y, L, sprite − 0xA8)` checks a multi-cell building footprint (*guess*). Sprites ≤ 0x0A, ≥ 0xFB or
unlisted (or a failed footprint test): category −1, turnover 0. Categories 0, 11 and 20 are never produced here. Category 0 = factories (0x38/0x3B, income from production 1.8); categories 11 and 20 use `1bba:135e` in the
monthly result. Category names: *guess* from the BUILD menu (manual 3.1); not mapped yet.

### 3.3 Yearly turnover T `1bba:0a3a(x, y, far &c)` **(verified: 3,000 cases × 2 snapshots; every category 1…10, 12…19, all flags, months, MA states)**

With the block nibbles c0…c5 of the cell, w = byte `DS:0x1630[c]`, S = city size `DS:0x1674`, I = economy index
(the news flags are bytes in DGROUP; signed divisions truncate toward zero):

```
V = ((w · (c5 + 10)) / 4 + c5) · (S + 5)          (16-bit first factor, 32-bit product)
V = V / 6 · (I / 2) / 50                           (32-bit)
```

c is written through the far pointer; T is returned in DX:AX.

Per category (32-bit, in order; "/k if F" = divide when news flag F is set, section 6.6):

| c | adjustment |
|---|---|
| 0 | V = 0 |
| 1 | V·c1/8; /3 if `254D` |
| 2 | V·c1/4; /4 if `2544`; /2 if `254A`; −100,000 if `254B`; ×3 if `254C` |
| 3 | V·c1/4; /2 if `2549`; ×2 if `254F`; ×3/4 if `2550` |
| 4 | V·c1/8; ×2 if `2552` |
| 5 | V·c1/12 |
| 6 | /5 if `253E`; V·c1/7; ×2 if `2552` |
| 7 | /5 if `2540`; /5 if `253E`; V·c1/4; /2 if `2551` |
| 8, 12, 13 | V·c1/16 (8) or V·c1/8 (12, 13) |
| 9 | months 3…11: V·c1/4, else V/20; ×2 if `2553` |
| 10 | months 1…2: V·c1, else V/20; /20 if `2548`; ×2 if `2554`; then /2 |
| 11 | months 6…8: V·c1/4, else V·c1/12 |
| 14 | /5 if `253E`; /5 if `2540`; V·(c1·c2)/16 |
| 15 | V·c0/8; /5 if `2545` |
| 16 | /5 if `2545` |
| 17 | 3V/2; /5 if `2545`; ×2 in June/July |
| 18, 19, 20 | /5 if `253D` or `253E`; tower complete (MA built = target): V = V·c2/(2·(24 − c)), then V = V·((MA & 7) + 3)/3, else 0; /10 if `2545` |

Finally `V = V · f / 100`, **T = V / 4**. The monthly booking (m = T/12, margin pct table `DS:0x3E03`) is in
[`economy.md`](economy.md) 4. `1bba:135e` (categories 11, 20 in the monthly result) uses the same base and a
fixed factor (100 for 11, 492 for 20) with the tower-complete term; exact form: [`economy.md`](economy.md) 4.1
*(verified: oracle)*.

### 3.4 Value `2142:11f4(c, 5, N, P)` **(verified: 3,000 random calls incl. every category 0…20, c > 20, negative and huge N, index edges 39/40/79/80/120/121/160/161; and the whole Como start valuation, section 11)**

Arguments as passed by the monthly valuation `408a:0b64` (the only other caller, `5388:13d2`, belongs to the
subsidiary trade window): c = category; a constant 5 (unused); **N = the subsidiary's counter of the current fiscal
year `6a1a:9364[i]`**, read as a signed 16-bit value and replaced by **1** when negative; **P = last year's counter
`6a1a:9764[i]`**, signed, replaced by 0 when negative. **Not the turnover T of 3.3**: T reaches the value only through
the counter (`N += T/12 + 1` in the monthly result, [`economy.md`](economy.md) 4), and a map's AV.DAT brings its own
counters (Como: e.g. 120, 136, 105 for its first category-4 entries; no last-year counters).

- c > 20 → c = 14 (signed test; the valuation loop only passes 0…20, so this guards the trade window).
- u = byte `DS:0x3E02 + 2c` · 11 / 5 (16-bit unsigned).
- c = 16 or 17: V = u·10·I / 4 (32-bit, I = economy index `DS:0x1C00`, signed division).
- Other c: base = 500·u, cap = 130·base, g = 30·N; e = 17 if P > 0 else 16; then **one** step up — e += 2 if
  I > 160, **else** e += 1 if I > 120 — and **one** step down — e −= 2 if I < 40, else e −= 1 if I < 80 (alternatives,
  not cumulative: I = 200 gives +2, not +3). V = min(base + e·(g + 15)/16, cap) (32-bit, signed division).
- Result **V / 3** (signed).

Monthly asset value per subsidiary = 25 × (result adjusted by the phase: < 2 → v − v/4, 2…3 → v − v/10, ≥ 4 →
v + v/5), summed with the saturating add ([`economy.md`](economy.md) 6). The base term dominates: Como's 366
subsidiaries are worth **120,865,375 units** at the start (*verified, section 11*; 1.2 billion DM), which makes a
wealth tax of ≈ 6.2 million units every June — the original's own behaviour, not a remake error.

### 3.5 Trading

The Filialen windows ([`ui.md`](ui.md) 13) list the owned subsidiaries (VERK) or the market list (KAUF) and buy or
sell one row; remake: `sim/city/trading.hpp`, commands `subsidiary_buy` / `subsidiary_sell`. `5388:1002` builds the list of businesses for sale: scan origin
`rr(0, 127)` twice, then per cell `rr(0, 60) > 1` decides whether to look at it (plus turnover). It runs at a new
game ([`economy.md`](economy.md) 12 step 4) and again **every time the Filialen window opens** ([`ui.md`](ui.md) 8.4) and is by far the biggest RNG consumer of the set-up: **18,380 draws on
Como, 18,549 on Berlin** (plus 234 for the first prices and 37 for the volume step) — this is where the ≈ 18,800
`rand()` steps after a new game seen in DOSBox (rng.md) come from. The remake must run it there to keep the RNG in
step.

**Draw order of `5388:1002`** *(code, 2026-12-05; verified: lock-step, section 11 — every draw of the Como and Berlin
set-up in order and arguments)*. The routine allocates the list (per category 0…20: up to 63 entries of x, y, a price
word and an offer word, plus a count) and fills it:

1. `ox = rr(0, 127)`, then `oy = rr(0, 127)`.
2. For a = 0…15, b = 0…15, k = 0…7, m = 0…7 (in this nesting): x = (ox + a + 16k) mod 128, y = (oy + b + 16m)
   mod 128 — every cell once. Per cell: `rr(0, 60)`; only a result > 1 looks at the cell: T = turnover(x, y) with its
   category c (`1bba:0a3a`, 3.3). The cell is listed when 0 ≤ c ≤ 20, T ≥ 0 (high word not negative), fewer than 63
   entries of c are listed and **no subsidiary of category c stands on (x, y)** (the table of 3.1, compared byte by
   byte). A listed cell costs **one more draw `rr(45, 145)`** (the offer factor; the counter word = T · f / 12 with
   f = (m + 8) mod 12 + 1, the fiscal month — no draw).
3. Then 21 × 64 draws `rr(0, 20)` and 512 draws `rr(0, 20)` fill two byte tables of the window (rating bytes).

So the set-up costs 2 + 16,384 + (listed cells) + 1,856 draws (Como: 138 cells listed). The draws use the clock the
loader left: the map's hour + 1 at tick 0 (saves.md 4.4; Como 3:00, Berlin 6:00), which enters the `random_range`
time term. The list is not saved, but buying takes its offers (below): the remake keeps it in `CityState::offers`
until the next rebuild.

**The list** *(code, 2026-12-05)*: heap arrays behind far pointers `DS:0xAE58…0xAE70` (allocated in one block from
`DS:0x0E7E`): count per category (`AE58`, 21 words); per offer k of category c (index 64 c + k, 63 used) the
**counter** word `AE5C` = low word of (T × f) / 12 (32-bit, f = fiscal month 1…12, `1177:2a3e`), the **last** word
`AE60` = low word of T × `rr(45, 145)`, x `AE64`, y `AE68` and a rating byte `AE6C` (the 1,344 `rr(0, 20)` draws);
`AE70` holds 512 rating bytes of the owned table (the last 512 draws). The builder clears only the counts and the
first 8 offers of each category. Nothing reads the rating bytes but the trade below (copied into `AE70`).

**Row figures `5388:13d2(k, …)`** *(code; verified: oracle, the window render and the buy / sell runs below)*: owned
list (mode `DS:0x15F8` = 0): i = first(c) + k, counter word N of `6a1a:9364[i]` — **0 is written back as 1** — and P of
`6a1a:9764[i]`, both replaced by 1 when ≤ 0. Market list (mode 1): N from `AE5C[64 c + k]` (0 written back as 1, then
≥ 1); P is an **uninitialised stack word** (`[bp − 4]`), forced to 1 when ≤ 0: 1 on every row but the first of a
redraw (3160 seen there in the oracle) and in the buy below, where only P > 0 matters. Then

- total = N / 4 (GESAMT-UMSATZ, printed × 100 as money);
- profit = low word of (margin % `DS:0x3E03 + 2c` × counter word / 100) × 10 / 4 (JAHRES GEWINN, printed × 10;
  `2142:1340`, the counter word after the 0 → 1 fix, negative values stay);
- growth = (N × 100 as a 16-bit product) / P (16-bit signed division), 999 when N < 0 or P < 1, capped at 999; the
  window prints "---%" above 998 and otherwise three digit cells without sign (−12,144 shows as 144 %);
- v = value 3.4 of (c, N, P) adjusted by the phase like the monthly valuation (< 2: v − v/4; 2…3: v + v/(−10);
  else v + v/5); **value V = v / 4** (GESCHÄTZ. WERT) and **commission C = v / 20 / 4** (MAKLER PROV.), both printed
  × 100. Since P ≥ 1, the value always uses e = 17 (+ the index steps).

**Buy `5388:167a(k)`** *(code; verified: oracle, Como new game)*: k ≥ count of c → nothing (−1). Figures as above,
then cost = (V + C) × 100 (32-bit); **cost > cash (signed) → message (0x1F, 0x0C)**. `subsidiary_alloc(c)` (3.1)
fails → (0x1F, 0x0F). Else the owned rating bytes `AE70[i…510]` move up one, **one draw `rr(0, 20)`** for `AE70[i]`,
overwritten at once by the offer's rating byte; the entry gets counter = N word, last = the offer's P word, x, y;
categories 18…20 set MA bit 3 of the cell and `6a1a:A280` = 1 (map redraw); offers k + 1…62 move down one, the count
shrinks. Booking: fees `DS:0x1378` += C × 100, cash −= C × 100 (plain 32-bit), then `1177:2dc0(2, (V − C) × 100)` (=
subsidiary expense, saturating, [`economy.md`](economy.md) 4): **paid V × 100** although the check used V + C.
Oracle (Como, index 131, phase 1, hotel offer N 76): V 3,598, C 179; cash 377,699 refused, 377,700 → 17,900; fees
+17,900, expense +341,900; the categories 11 and 20 never have offers (the window refuses their rows, ui.md 13).

**Sell `5388:18ce(k)`** *(code; verified: oracle)*: no subsidiary of c → (0x1F, 0x10); k ≥ count → nothing.
**Sales limit**: economy index / 3 + 10 < `DS:0x15FC` → (0x23, 0x13) (index 131: the 54th sale is refused).
**Construction check**: MA byte of the cell **of table entry k** — not first(c) + k (quirk, verified by forcing MA
0x12 on that cell: refused) — with built bits (& 7) ≠ target bits (>> 4 & 7) → (0x23, 0xCE). Then `DS:0x15FC` += 1
(it drops by 3 on day 1 of every month, min 0, and is 0 at a new game; AV 0x0184). Category 0 (factory): at the
ground level L of that cell, sprite 0x38 → footprint row 0 of `DS:0x5966` (−1, 3, 3, 5, 7, 7), else row 1
(−1, 3, 3, 5, 7, 7, 5, 3, 3): per step d > 0 move to the neighbour in direction d (−1 stays), then the cell sprite at
L becomes 0 (`1f6e:00aa`) and the track piece 0xFF (`1f6e:037e`) — the factory is demolished **(verified: lock-step, issue #55: five sales each on Seattle and Vancouver, both
footprint rows, identical map layers, books and subsidiary table for 120 days)**. Figures as above (N 0 → 1 written back), `subsidiary_free(c, k)`, rating bytes `AE70[i + 1…510]`
move down; sales gains `DS:0x15DC` += V × 100, fees += C × 100, cash += (V − C) × 100 (saturating `1177:2e7e`),
`6a1a:A280` = 1. No draw. Oracle: hotel N 105 → gains 366,000, fees 18,300, cash +347,700; store N 454 → 383,300 /
19,100 / +364,200.

## 4. Stock market *(code unless marked)*

### 4.1 Data

36 companies (company 0 = the player's own A-IV). Record `DS:0x16CE + 0x1A·i`: `+0` price P (u16 units),
`+2 … +0x18` = **prices of the last 12 Saturdays** (`+2` = last week; the 13-week graph). Shares outstanding
`DS:0x1AC2[i]` — **a constant from the EXE's initialised data** (18,500, 15,000, 60,000, 30,000, …): no instruction
writes it and it is not in AV.DAT (the AV loader's share loop ends at `0x1ABE`) *(code; snapshot = EXE bytes,
2026-12-05)*; held by the player `DS:0x1A76[i]`, tradable volume this week `DS:0x1B0A[i]` (not saved), trend
`DS:0x16C2`, reference index `DS:0x16C4` (written only by the loader: fixed per game, Berlin 100 *snapshot*), outside
holder of A-IV shares `5c31:D728` (new game: 0/2000/3000/2000/4000 by scenario; *guess: a raider*). New game
(`4917:000c`, [`economy.md`](economy.md) 12): held[0] = 6000, 5500, 5000, 4500, 4000, 3000, 2500, 2500, 1000, 500 for
scenarios 1…10 — set **after** the start valuation and the first `sim_daily` — then one `stock_weekly_volume` (4.5;
in phase 0…1 it already moves D728: Como starts with D728 = 190 when the first prices use the season palette, 186
with the snapshot palette of the first replay) and every volume is divided by 5 (scenario 1 and
≥ 6), 2 (2, 3), 3 (4) or 7 (5) **(verified: new-game replay, section 11)**. The A-IV price `+0` keeps its **AV.DAT
value** (Como 2000): the event reset that sets it to 500 runs before the AV load, not after it.

### 4.2 Base prices: original bug **(verified: snapshot bytes and the oracle runs of 4.3)**

`BASE.DAT` (72 bytes = 36 × u16 base prices 200…400) is loaded at start-up into an allocated buffer whose **far
pointer** is stored at `DS:0x1F26` (`1000:052f`). The stock routines (`2696:0040`, `058a`, `06d2`) read the words at
`DS:0x1F26 + 2i` (segment from the table entry `DS:[0x64CC]`, which holds DGROUP) as if they were the array itself.

What the code reads in the snapshots (all five identical): `DS:0x1F26` = `00 00 29 76` = far pointer **7629:0000**,
and at 7629:0000 lie exactly the 36 words of `BASE.DAT` (200 ×10, 220 ×11, 260 ×5, 280 ×6, 300 ×3, 400), which the
game never reads there. `DS:0x1F2A…0x1F6D` hold 6-bit RGB bytes (all ≤ 0x3F; the VGA palette buffer, colours 0…22).
So the effective bases are B[0] = 0 (pointer offset), B[1] = 0x7629 = 30,249 (pointer segment), B[2…35] = palette
words, e.g. B[2…7] = 0x0000, 0x3F00, 0x013F, 0x003F, 0x1F3F, 0x1F1F; ΣB = 316,805, **Bavg = 8,800** (instead of
≈ 242 from BASE.DAT). **Which palette** **(verified 2026-12-05: the original `1177:259a` + `1177:1f9a` run in the oracle for every season
and hour, with both settings of the Day-and-Night option)**: `DS:0x1F2A…0x1F6D` hold bytes 0…67 of one 768-byte band
of a `PLTn.COL` file (8 bands): file by season `DS:0x0FC2` — 2 → `PLT2.COL`, 3 → `PLT3.COL`, else `PLT1.COL`
(spring and summer share it); band = `DS:0x0FC0`, which is **3 whenever Day and Night is off** (`DS:0x0EEC` = 0 from
DIP.DAT) and otherwise follows the hour (`1f9a`). So B[2+i] = u16 at `PLTn.COL[768·band + 2i]`. With Day and Night off
the bases change only with the season file: ΣB = 316,805 (spring, summer, autumn) and 318,343 (winter); with it on,
the night bands give ΣB ≈ 287,000 and the day bands 309,586…320,894 (the user's installed DIP.DAT has it **on**, the
DOSBox snapshots were taken with it off). Writers: `1f9a(0)` at sub-tick 0 of every hour (before `sim_hourly`, so
before the 04:00 prices); `259a` + a refresh at a month change that changes the season; the newspaper picture
`2767:08ae` and the stock window `518d:0278` call `259a` + `1f9a` again when they close, so the bases are back to the
season/band values before the simulation continues. **At a new game** the first `2696:0040` runs **before** the
closing `259a` + `1f9a(1)` of `4917:000c` (economy.md 12): its bases are whatever palette the start/map-selection
screens left in the buffer *(code; the value was not captured — the replay used the snapshot's in-game palette)*.
**Remake:** the first prices use the season palette of 1 April 0:00 (the same rule as every later hour), recorded as a
deviation; the lock-step harness sets the original's buffer the same way. **B[1] follows the load address** *(verified
2026-12-08 in game, #243)*: headless DOSBox with `dosbox-a4.conf` and `_.EXE` started from the game folder: DGROUP
0x65E7, pointer 7629:0000 (as in the Windows snapshots); with `dosbox-test.conf` and a 128-byte variable added to the
DOS environment first: DGROUP 0x65EF, pointer **7631**:0000. In both the buffer lies at DGROUP + 0x1042 paragraphs,
so B[1] = DGROUP + 0x1042 changes with everything loaded below the game (environment size, drivers, DOS version)
and ΣB with it (+8 per paragraph). B depends on the heap layout (B[1]) and the palette state; vanilla
mode must reproduce it (record the pointer segment and palette words as inputs); a "fixed" mode would use `BASE.DAT`.

Consequences with these values *(oracle runs, 4 × 365 chained days)*: S·120/100 > 4·Bavg (35,200) and
ref − I > 15 → crash are never reached from a calm trend (prices stay ≤ 1,650), while 1.5·Bavg > S·80/100 always
holds, so a calm day turns into a **boom (t = 4) with 1/20** (plus 1/4 when I − ref > 15) and the daily routine never
starts a crash. Company 0 (A-IV) has B = 0: every day it gets the "P > 4·B" factor rr(85,99)/100, no noise term and
only the drift d, so **the player's own share price sinks to a low level** apart from trend moves and news (the
year-long chains ended at 12…75).

### 4.3 Daily prices `2696:0040` (04:00, working days) **(verified: 5,000 random states on two snapshots + 4 × 365 chained days)**

Random states covered the start trends 0, 1 and 3…11, P up to 65,535, B from the snapshot, from 200…400 and random 16-bit.

1. `S = Σ P[i] / 36`, `Bavg = Σ B[i] / 36` (u32, `2696:06d2`).
2. **Trend step** (state t = `DS:0x16C2`): t ∈ {4, 8}: `rr(0,100) < 75` → t += 1. t ∈ {5, 9}: t += 1. t ∈ {6, 10}:
   `rr(0,100) < 75` → t = 0. Other t (calm):
   - if S·120/100 > 4·Bavg: `rr(0,20) = 1` → t = 8 (crash), else continue below;
   - else if I − ref > 15: `rr(0,4) = 1` → t = 4 (boom), else continue;
   - continue: if 1.5·Bavg > S·80/100: `rr(0,20) = 1` → t = 4; else if ref − I > 15: `rr(0,4) = 1` → t = 8.
3. For each company i = 0…35 (trend re-read per company; v[i] = volatility bytes built on the stack, in company order
   `1E 14 14 14 1E 28 1E 1E 14 1E 14 1E 14 14 1E 14 14 14 14 14 0A 14 14 0A 14 14 14 14 1E 14 28 1E 14 14 28 0A`,
   i.e. 30/20/40/10):
   - t = 4: P = P·rr(100,110)/100. t = 5: `rr(0,100) < v+30` and P < 4·B → ·rr(120,140)/100, else ·rr(100,110)/100.
     t = 6: same test → ·rr(105,130)/100, else nothing. t = 8: ·rr(90,100)/100. t = 9: `rr(0,100) < v+30` and
     P > (B & 0x7FFF) → ·rr(60,80)/100, else ·rr(90,100)/100. t = 10: same test → ·rr(70,95)/100, else nothing.
     **Every "·k/100" here and below is `((k · P) mod 65,536) / 100`**: the 32-bit product is cut to 16 bits before
     the division *(verified; the first reading "32-bit product / 100" fails 94 % of the random states)*. So a price
     above 468…655 (depending on k) collapses on a percentage move (e.g. 700·105 = 73,500 → 7,964 → 79).
   - Mean reversion: P > 4·B → ·rr(85,99)/100; else P < B + B/2 → ·rr(101,115)/100 (4·B and B + B/2 both 16-bit,
     wrapping for B ≥ 16,384 / 43,691).
   - Drift: `rr(0,100) > v` → d = (I − 120) >> 4, else (I − 120) >> 3 (arithmetic shift); d ≤ 30.
     `P += rr(0, B/10) − B/20 + d` (16-bit).
   - Clamps in this order: P < 25 → 25 − rr(0,20); P > 1525 → 1525 + rr(0,125); P > W + 250 → W + 250 + rr(0,25);
     P + 200 < W → W − 200 + rr(0,25) (W = last week's price `+2`, 32-bit compares); again P < 25 → 25 − rr(0,20);
     P > 1525 → 1525 + rr(0,125).
   The number of draws per company depends on the state (3 to ~8).

### 4.4 Other trend writers

Stock window event 0x40 sets t = 8 (`518d:06d2`) **(verified: DOSBox, #225)**: with the Börse open, a key word
0x0340 (`@`, no shift flags) put into the BIOS keyboard buffer set `DS:0x16C2` from 0 or 3 to 8 while the clock stood
still; Shift+2 (the `@` of a US layout) left it at 0. `kbd_read` (`2965:0019`) adds the BIOS shift flags to a
character key (ui.md 4.2), so a Shift or AltGr `@` (0x2xx / 0x8xx) never reaches the window: only keyboards with an
unshifted `@` (the Japanese layout) can start the crash phase this way. Remake: `stock_close` field `trend_key`. `2696:058a` (re-initialise: P = rr(50, 2B)
clamped 20…225, then 13 × (history shift + 5 daily updates)) has no caller.

### 4.5 Weekly jobs **(verified: 3,000 random states + the chained runs of 4.3)**

All values u16; "·k/100" as in 4.3 (16-bit product, then / 100).

- Saturday 0:00 `2696:0002`: shift the 13 prices (`+0` → `+2` → … → `+0x18`; `+0` keeps its value).
- Monday 0:00 `stock_weekly_volume` `518d:00f6`: for company i: free = outstanding − held (16-bit wrap); for i = 0
  also: if D728 ≥ free then D728 = free and free = 0, else free −= D728. free = 0 → volume 0 (no draw), else
  volume = min(outstanding·rr(4,10)/100, free).
- Then `518d:0062`: **only if volume[0] ≠ 0** (else it returns at once, and the takeover check below is skipped too),
  by phase p (signed byte `5c31:DE84`): p 0…1 → m = rr(30,55)·vol0/100; p 2…3 → m = rr(0,30)·vol0/100; both:
  vol0 −= m, D728 += m. p 4…5 → m = (5·D728 mod 65,536)/100, vol0 += m, D728 −= m. Other p: nothing.
- Then `518d:0002`: if D728 > outstanding[0]/2 → **news 0x17 = takeover, game over** (6.3). Else if held[0] <
  outstanding[0]/2 and D728 > (outstanding[0]/2 − 2405 as u16) → warning `403b:04d6(0x23, 4, text DS:0x5884)`; the
  u16 wrap means **no warning while outstanding[0] < 4,810**.
- **In game** *(verified 2026-12-08, vanilla headless DOSBox, Berlin year 2, phase 3, #243)*: `D728` poked from 2,024
  to 9,300 on a Saturday (A-IV: 18,500 shares, player 6,000); at Monday 0:00 the holder bought 14 more (9,314 >
  9,250), the cover news 0x17 "A IV-Gruppe von seinem Hauptkonkurrenten geschluckt!" followed and then the ending's
  CODES window.
- *Quirk:* because of the volume[0] condition, a raider holding all free A-IV shares (free = 0 after the min step,
  D728 = free) is never checked for a takeover that week.
- **Defence** *(code; issue #35)*: D728 ≤ free ≤ outstanding[0] − held[0], so held[0] ≥ outstanding[0]/2 (A-IV: 9,250
  of 18,500) makes a takeover impossible; any smaller holding only lowers the ceiling. The player's cash, loans and the
  rule tweaks (e.g. `tweak.monthly_payment`) play no part. **Units on screen:** the exchange prints share counts with
  the money printer, × 10 (ui.md, `518d:088c`), and above 100 shares as hundreds with a "K" in the units cell: 9,250
  shares appear as "92K", the 18,500 A-IV shares as 185,000. Owner game of issue #35 (Moskau, phase 1 from the start):
  the warning came every Monday from D728 6,924; the player raised held[0] from 3,000 to 5,124 ("51K"), and D728
  reached 9,376 > 9,250 in the next weeks: the original rule, the same in the original's Moskau run (takeover in year 1).
- *Quirk with a balance effect:* the 16-bit product caps the weekly release. A-IV (18,500 shares) releases only
  84 / 169 / 269 / 354 / 454 / 639 shares for k = 4…9 instead of 740…1,665, so the outside holder gains about
  140 shares per slump week. **Pace without player action** *(verified: lock-step, original vs remake week by week,
  Monday values identical)*. The dates are one random path each, not fixed properties: they depend on the time term and
  on whether the game is the **first new game after the program start** (`DS:0x255A` = 1: intro, news 0x38 sets the
  A-IV price to 2000 and phase 1, so prices and news memory differ from day 1) or a later one. Takeover = Monday 0:00;
  the remake's weekly debug line carries the date before the day change (the Sunday). Wien = scenario 5 (player and
  holder 4,000), Moskau = scenario 6 (player 3,000, holder 4,000), German CD maps, installed `PLT1..3.COL`, `BASE.DAT`,
  `DIP.DAT` (day/night on), no player action:

  | Setup | Time term | Wien | Moskau |
  |---|---|---|---|
  | first new game: `openA4 --headless --new-game N` vs the oracle's `--first` run | game clock | warning 7 Sep, no takeover in 5 years | warning 17 Aug, takeover Mon 14 Dec |
  | first new game, same | nominal clock (session default) | warning 16 Nov, no takeover in 5 years | warning 10 Aug, takeover Mon 30 Nov |
  | second new game of a run: `openA4-cli sim run --map` (no news 0x38) vs the oracle without `--first` | game clock (CLI default) | takeover Mon 21 Dec | takeover Mon 16 Nov |
  | second new game, same | `--rng-clock nominal` | no takeover in 2 years (remake only) | takeover Mon 23 Nov |

  Wien survives where the Christmas boom (news 0x37, 25 December, phase 5) comes first: the holder then sells 5 % a
  week. The oracle runs stop at the takeover on the ending's unemulated DOS memory call (INT 21h 0x48). Re-measured for
  issue #163 on main cf42928a and on fd99e967 (the #51 fix): identical week by week, so no later merge changed this.
  A vanilla DOSBox sample with `rng-gameclock` (first new game, real set-up term) took Moskau over on Mon 21 Dec;
  Wien was in the boom with the holder selling on 15 January year 2. With the 32-bit product (remake option `tweak.full_share_volume`) the
  holder gains about 500 shares a week: Wien and Moskau are taken over around 1 June / 25 May year 1 *(remake run)*.
  The player's own trades never touch D728 (`518d:0f24` buy: held += Q, volume −= Q only; *static-read*); buying
  A-IV shares only shrinks the free shares and with them later releases.
- **Remake (#51):** `fix.market.percent_overflow` widens only the daily price moves (4.3); the weekly volumes and the
  holder's purchase keep the 16-bit product unless the gameplay tweak `tweak.full_share_volume` is on (before, the fix
  covered both and made a slump takeover about 3.5 times faster than in the original).

### 4.6 Trading (`518d:0f24` buy, `518d:11ee` sell; window open Mon–Fri 9–17, [`economy.md`](economy.md) 9.1) **(verified 2026-12-08: oracle, 5,000 random trades, 0 differences, #243)**

Checked: the original routines on the snapshot with random company, price, quantity (incl. 0, above volume or
holding, high word set), cash (incl. negative and the exact cost ± 2), fees and majority bits; compared cash, fees,
holding, volume, both flag words, the news calls, the refusal messages and the recompute of `DS:0x1ABE` / `0x1190`.
Q = the edited quantity `DS:0xAE44` (32 bit), P = price `+0`; P·Q, the fees and the sale proceeds use the C runtime's
**signed 32-bit** multiply / divide (`49aa:2106` / `206c`), so they wrap for P·Q > 2,147,483,647 and the sale fee
7·P·Q wraps for P·Q > 306,783,378 (not reachable with shipped prices; remake: 64 bit, noted in #277).
**In game** (vanilla headless DOSBox, Berlin, 10 June year 1): company 3 (30,000 shares) with the holding poked to
14,999 and 78 on offer; KAUF + `<OK>` bought the 78: cash −121,006 (= 1,536 × 78 + 1 %), fees +1,198, cover news 8
("Übernahme erfolgreich"), bit 3 of `61BE` set, A-IV price 24 → 25. VERK sold all 15,077: cash + P·Q − 1 %, fees
+8,105,395 (35 %), `DS:0x15DC` unchanged, the bit stayed set; closing the exchange showed news 0x26 (ui.md 1299).

- **Buy** Q shares of i: Q = 0 → message (0x1F + s, 0x59); **low 16 bits of Q > volume[i]** → refused (ui.md 15.1).
  fee = P·Q/100, cost = P·Q + fee; if cost ≤ cash (**unsigned** 32-bit compare: a negative cash passes): cash −= cost,
  fees `DS:0x1378` += fee, held += Q, volume −= Q (16 bit); else message (0x21, 0x0C). **News 8** only when the
  purchase **crosses** half: held ≤ outstanding/2 before and > outstanding/2 after, i ≠ 0, and the company's flag bit
  is clear (`6a1a:61BE` bit i for i < 16, `6a1a:61BC` bit i−16 for 16…31); then the bit is set. For i ≥ 32 the shift
  count is ≥ 16, the bit is 0 and lost, so news 8 comes again **at every new crossing** (sell below half, buy back),
  *quirk*; a purchase while already above half never gives it. News 8 runs the normal news mechanism (6.2), whose
  A-IV price op raised the A-IV price by 5 % in every news-8 case of the check (e.g. 1,606 → 1,686). Then the list
  `518d:088c` recomputes `DS:0x1ABE` = Σ held and `DS:0x1190` = Σ held·price (unsigned products, 32-bit sum).
  *(Remake before #277: news 8 at every purchase above half while the bit is clear, i.e. every purchase for i ≥ 32.)*
  **A majority has no other effect** (economy.md 9.7). `518d:01c0` (Börse window opens) shows advisor message 0x46B
  for every company i = 1…35 whose weekly volume `DS:0x1B0A[i]` is non-zero, held <= outstanding/2 and held + volume
  > outstanding/2: a "you could take the majority now" hint *(static-read)*.
- **Sell** Q: Q = 0 → message (0x1F + s, 0x59); low 16 bits of Q > held → message (0x1F, 0x5B). Else cash += P·Q −
  P·Q/100 (plain add; the code divides by −100 and adds); **fees += 7·P·Q/20** (35 % booked as an expense but not
  paid, *quirk*; *verified in game 2026-12-05*, economy.md 3); held −= Q; the quantity becomes the remaining holding.
  Sale proceeds are not income. Volume and the flag bits are not touched.

### 4.7 Tuesday 10:00 broker event `2696:0602` **(verified: 3,000, every outcome)**

Trend 4/5/6/8/9/10 → broker message `403b:00e6(0x1F, text, 0x2303, …)` (portrait 0x1F) with text
0x15/0x1B/0x17/0x18/0x1D/0x1A (no draw). Calm trend:
`rr(0,3) = 1` required; then I < 70 → text 0x19; else S·120/100 > 4·Bavg → text 0x1C; else I > 130 → news 9.

### 4.8 Dividends

1 July, rate from the weekly change P − W ([`economy.md`](economy.md) 9.6; the "second price" is last Saturday's).

## 5. Economy index and phase *(code)*

Index `DS:0x1C00` (5…220): drift at 22:00 ([`economy.md`](economy.md) 10). Phase `5c31:DE84` (0…5, set to 1 on every
load before AV is read): changed only by news events (CJ bits 0–2: 1 → 0, 2 → 5, 3 → −2, 4 → +2, 5 → −1, 6 → +1,
clamped to 0…5; **verified** with 6.2). Uses: drift direction, loan surcharge clearing, subsidiary values, A-IV news price moves (6.2), raider
trading (4.5), random news masks (6.5).

**Meaning of the phases** *(static-read, from the readers)*: **0–1 = slump** (index drifts down x3, subsidiary values
−25 %, the outside A-IV holder buys), **2–3 = weak** (index drifts down, values −10 %), **4–5 = boom** (index drifts up
x2, values +20 %, the outside holder sells, loan surcharge 2547 cleared weekly). The drift happens only on about 9 % of
days (r > 90 at 22:00).

**News that move the phase** *(static-read, CJ table `DS:0x5605`, German build)*:

| op | news ids |
|---|---|
| set 0 (crash) | 0x05, 0x22 |
| set 5 (boom) | **0x37 (25 December, every year)**, 0x3F (all share prices +100) |
| −2 | **0x06 (1 December)**, 0x0A, 0x0B, 0x2A, 0x31, 0x40 (building prices +10 %), 0x49, 0x4D, **0x58 (1 October)**, 0x75 |
| −1 | 0x61, 0x69, 0x7A (0x0C is disabled) |
| +1 | 0x09 (broker news), 0x4C, 0x55, 0x5F, 0x60, 0x66 (0x4A disabled) |
| +2 | 0x2C, 0x30, 0x39 (airport built), 0x3A (win), 0x5D, 0x6A, **0x73 (1 January)** |

**Yearly cycle** *(derived from the table)*: the calendar news give a fixed cycle: October −2, December −2, **Christmas:
boom (5)**, New Year +2 (stays 5). Random weekly news (pool `DS:0x5420`, masks per 6.5, incl. the quirks that summer
matches nothing and masks without a phase bit never match): in **every phase** only the 0xFF records (events 1, 2, 4
(cash losses; 4 needs the airport), 0x61 (−1), the sector booms 0x85…0x95); **in phases 0–3** also 0x0A, 0x0B, 0x40,
0x75 (−2), 0x22 (crash to 0), 0x3F (boom to 5); **in phases 0–1** also 0x0D and 0x41 (loan surcharge +5). All other
pool records never fire; in July–September there is no random news.

**Start phase and index per map** *(static-read of the map data; snapshot-checked where marked)*: AV.DAT offset 0x12 =
phase, 0x12A6 = index `DS:0x1C00`; the event reset's phase 1 is overwritten by the map; a new game changes neither.
Berlin 1 / 131 (snapshot), **Göteborg 0 / 85**, Seattle 1 / 143 (snapshot), Barcelona 1 / 121, Wien 1 / 132 (snapshot),
Moskau 1 / 121, **Paris 2 / 90**, London 1 / 131, Cayman Islands 1 / 121, Washington 1 / 121 (CD MAP01…MAP10); floppy:
Como 1 / 131, Vancouver 1 / 92. The reference index `DS:0x16C4` is 100 on every map.

## 6. News events (149 ids, `4d31`)

### 6.1 Tables (EXE data, per event n = 1…149) *(code)*

`A[n]` = `DS:0x54D9 + n`: bit 7 picture variant flag, bit 6 one-shot, bits 0–4 follow-up delay (weeks).
`CEinit[n]` = `DS:0x556F + n`: effect duration (weeks). `CJ[n]` = `DS:0x5605 + n` (saved): bits 0–2 phase op,
bits 5–6 A-IV price op, bit 7 used. Countdowns `CI` (`DS:0x569B + n`) and `CE` (`DS:0x5731 + n`) as in
[`formats/saves.md`](formats/saves.md) 10. Random-news pool: 63 records of 3 bytes at `DS:0x5420`: condition mask,
event id, group (bits 6–7) | cooldown (bits 0–5).

### 6.2 `news_event(n)` `4d31:0852` **(steps 1–4 and CE[n] verified: 2,981 calls on two snapshots, ids 1…149, random CJ, phase, A-IV price)**

1. n ∈ {10, 0x22} in scenario 5 (`DS:0xFA4`) → nothing. Disabled ids (return at once): 0x0C, 0x1E, 0x23–0x25, 0x2F,
   0x34, 0x35, 0x3B, **0x4A, 0x4B** (0x4C is *not* disabled; the earlier list was wrong), 0x4E, 0x56, 0x65, 0x68,
   0x6B–0x70, 0x76, 0x7B, 0x7E, 0x81, 0x82. Then a UI call `2965:1107(0)`.
2. `n = news_variant(n)` `4d31:06ac` **(verified: 3,000)**: for these pairs one r = `rr(0, 10)` (0…9) picks the id;
   either member of a pair gives the same result:

   | ids | result |
   |---|---|
   | 0x12 / 0x18 | r ≥ 8 → 0x12, else 0x18 |
   | 0x13 / 0x1A | r ≥ 8 → 0x13, else 0x1A |
   | 0x28 / 0x4C | first `DS:0x2542` = 0 (word); r ≥ 7 → 0x28, else 0x4C |
   | 0x29 / 0x2E | r ≥ 7 → 0x29, else 0x2E |
   | 0x30 / 0x49 | r ≥ 7 → 0x49, else 0x30 |
   | 0x46 / 0x77 | r ≥ 8 → 0x77, else 0x46 |
   | 0x4F / 0x54 | r ≥ 6 → 0x4F, else 0x54 |
   | 0x78 / 0x79 | r ≥ 8 → 0x79, else 0x78 |
   | 0x69 | r ≥ 8 → 0x69, else 0 (nothing) |
   | 0x48 / 0x59 | no draw: `DS:0x1602` (category-2 count, signed) ≥ 5 → 0x59, else 0x48 |

   All other ids are returned unchanged. n = 0 → nothing.
3. n ≠ 8 and CJ[n] bit 7 set → nothing (already used). If A[n] bit 6 or CEinit[n] ≠ 0 → set CJ[n] bit 7.
4. UI call `2965:11da(0x140, 0xC8)`; newspaper picture `2767:08ae(n, A[n] >> 7)`; phase op (5) `4d31:03da(CJ & 7)`;
   then the A-IV price op `4d31:0004(CJ & 0x60)` with the **new** phase: 0x20 → P·4/5 (phase < 2), P·47/50 (2…3),
   P·24/25 (≥ 4); 0x40/0x60 → P·21/20, P·6/5, P·7/5; each `((P·k) mod 65,536) / d` (*quirk*: wraps above P ≈ 1,394
   for ·47 or P ≈ 9,362 for ·7).
5. `CE[n] = CEinit[n]`; the secretary's message `show_message(0x23, record)` with the record of the final id from
   the jump table at `4d31:09d6` (6.8; none for some ids).
6. Event effect (6.3).

### 6.3 Event effects *(code)*

"sched m" = `CI[m] = A[m] & 0x1F` if CI[m] = 0 (follow-up news after that many weeks). Flags in 6.6.

| n | effect |
|---|---|
| 1 / 2 | cash −500,000 / −1,000,000 |
| 3 | sched 0x50, then cash −500,000 (plain subtract) **(verified 2026-12-05)**. Event 3 is the *blocked vehicle at 8:00* news of [`transport.md`](transport.md) 4.7: each time it is shown it costs 500,000 units (5 million DM), and its CJ bits (0xA0) also apply the A-IV price drop of step 4. CEinit = 1, so after the next Monday countdown it can come again: **at most once per week, 500,000 units each time** |
| 4 | cash −500,000, sched 0x51 |
| 5 | cash −375,000, sched 0x69 |
| 7 / 10 | 7: sched 0x7A. `news_event` itself calls `4d31:045e` once **(verified: oracle + lock-step, #55)**, so the train income booked so far that day becomes 0 and the finished day's entry is smaller. While CE runs, the Monday countdown (6.4) calls `4d31:045e`, which divides the **day-history entry** `DS:0x142C` (train income, day period, age 0) by 5 thirty times (signed 32-bit), i.e. sets it to 0 **(verified)**. At Monday 0:00 that entry is the finished Sunday (the day roll comes later in the same tick), so only the day graph shows 0: cash, the month and year income and the balance sheet are **not** changed |
| 0x0B, 0x0D, 0x22 | flag 253D, 253E, 2540 |
| 0x0E, 0x0F, 0x10, 0x11, 0x14, 0x1B, 0x1C, 0x1D | sched 0x10, 0x19, 0x16, 0x20, 0x1C, 0x11, 0x13, 0x0F |
| 0x17 | **takeover: ending `4c42:0574` and game-over bit (`6a1a:61BE` bit 0) → lost at the next hour** |
| 0x20 | sched 0x12, **bank closed** (253F) |
| 0x19, 0x21 / 0x2B / 0x13, 0x72 / 0x12, 0x71 | flag 2556 / 2557 / 2558 / 2559 (message variants) |
| 0x27 | `DS:0x2542` = next year (June news 0x28) |
| 0x28 | flag 2544, cash −25,000 |
| 0x29 | cash −500,000, A-IV price drop = the 0x20 price op of step 4 once more *(verified)* |
| 0x2C / 0x50 / 0x51 / 0x69 / 0x7C | sched 0x48 / 0x78 / 0x2E / 0x6A / 0x7D |
| 0x30 | prices of companies 9, 23, 27 +500 |
| 0x33, 0x3D, 0x41, 0x42, 0x44, 0x4C, 0x59, 0x5A, 0x5D, 0x5E, 0x5F, 0x60 | flag 2545, 2546, **2547 (loan +5)**, 2548, 254A, 254C, 254E, 254F, 2552, 2553, 2554, 2555 |
| 0x38 | A-IV price = 2000, phase = 1 |
| 0x3F | all prices +100 (A-IV verified) |
| 0x40 | each of the 82 words `DS:0x0F02…0x0FA5` += word/10 (signed 16-bit) **(verified)**. `DS:0x0F02` is the construction price table read by `2142:0a9c` (480, 480, 480, 480, 960, …), so building gets 10 % dearer each time; the 82nd word is the **scenario number `DS:0x0FA4`** (quirk: unchanged for 1…9, 10 → 11) |
| 0x43 / 0x57 / 0x5B / 0x5C | flag 2549 + sched 0x5B / 254D + sched 0x5C / sched 0x46 + 2550 / sched 0x54 + 2551 |
| 0x48 | cash −250,000, flag 254B |
| 0x49 | prices of companies 23, 27, 9 = 30, 60, 20 |
| 0x63 / 0x64 | cash +2,500 + sched 0x7C / cash +12,500 |
| 0x78 / 0x4F, 0x7A | cash −125,000 / −50,000 |
| 0x85…0x95 | sector booms: +200 (16-bit add) on the price `+0` of these companies **(verified: every id run in the oracle, 2026-12-05)**: 0x85: 1, 12, 22, 29, 32 · 0x86: 4, 18, 19, 26, 33 · 0x87: 8, 10, 28, 35 · 0x88: 24, 29 · 0x89: 8, 10, 13, 24, 28, 35 · 0x8A: 8, 27, 32, 35 · 0x8B: 12, 32 · 0x8C: 30, 34 · 0x8D: 3, 31, 34 · 0x8E: 11, 14, 17, 21, 24 · 0x8F: 7, 9, 27 · 0x90: 5, 23 · 0x91: 8, 14, 16, 20, 22, 35 · 0x92: 14, 35 · 0x93: 15, 16, 20 · 0x94: 2, 3, 21, 31 · 0x95: 6, 15, 16, 20, 30 |

Cash changes here are plain 32-bit adds (no saturation). All other ids: picture/message only.

### 6.4 Weekly countdown `4d31:1318` (Monday 0:00) **(verified: 300, handlers stubbed and their calls compared)**

For n = 1…149, in this order per id: CI[n] ≠ 0 → −1, at 0 fire `news_event(n)`; then CE[n] ≠ 0 → −1; at 0
`4d31:04c8(n)` clears the flag the event set **only for 0x0B, 0x0D, 0x20, 0x22, 0x28, 0x33, 0x42–0x44, 0x48, 0x4C,
0x57, 0x59–0x60** (verified: oracle, every id, #55; the portrait flags 2556…2559 of 0x12, 0x13, 0x19, 0x21, 0x2B, 0x71,
0x72, the flag 2546 of 0x3D and 2547 of 0x41 stay set until the next load) and CJ bit 7 unless one-shot **or n occurs among the 63 raw bytes
`DS:0x5420..0x545E`** (a byte scan over masks, event ids and cooldown bytes of pool records 0–20 alike, quirk; a
pool event so keeps its mark until its pool cooldown ends, **verified: Washington lock-step, news 0x40, 2026-12-06**); still running → `4d31:045e(n)` (called
for every running id; it acts for events 7 and 10 only, *code*). Then the 63 pool cooldowns (byte 2 bits 0–5) that are
≠ 0: −1; at 0 decrement the group counter (byte, `6a1a:4B48` / `4B47` / `4B46` for group 1 / 2 / 3, wrapping below 0)
and clear CJ bit 7 of the pool's event unless one-shot (A bit 6). Records of **group 0** (bits 6–7 = 0) are never
picked by 6.5, but a non-zero cooldown (initial data or a save) still counts down; at 0 **no group counter is
decremented**, only the CJ bit is cleared *(code, 2026-12-05)*. `2547` has no CE-end handler: it ends only by the weekly phase rule or a load.

### 6.5 Random news `4d31:1542` (Monday 0:00, after the countdown) **(verified: 4,000 random states on two snapshots; 971 firings, 122 of them the record-0 quirk)**

Wealth level by cash (signed): ≤ 100,000,000 → 1; ≤ 1,000,000,000 → 2; else 3.
Level 1: `pick1(30)`. Level 2: `pick3(2)`, else `pick2(5)`, else `pick3(30)`. Level 3: `pick3(5)`, else `pick2(10)`,
else `pick1(30)`. Then if phase > 3: flag 2547 = 0, and if also cash > 100,000,000 and no category-9 subsidiary
(`DS:0x1610` = 0): news 0x47.
`pickG(p)` (`4d31:1408` G=1, `1472` G=2, `14da` G=3): G1 is blocked when its counter `6a1a:4B48` is **≠ 0**, G2 when
`4B47` > 5, G3 when `4B46` > 2 (signed bytes). **Quirk** **(verified: lock-step, section 11)**: the counters are
cleared on 1 July and 1 January, but a cooldown that ends later still decrements them (6.4), so they go to −1. A G2/G3
counter of −1 just allows one more event, but **G1 at −1 is "≠ 0" and stays blocked until the next reset** (Como: the
0x8D picked on 20 April ends its 13-week cooldown on 21 July, after the July reset → no group-1 news until 1 January).
When blocked → **no draw**; G2/G3 then return "failed", so the next picker in the chain runs (G1 returns
"done", but it is always the last picker of its chain, so this changes nothing); else `rr(0,100) ≤ p`
required; mask (`4d31:020a`) = (phase < 2: 3, < 4: 5, else 9) | season bit by `DS:0x0FC2` (0 spring 0x40, 1 summer
0x80, 2 autumn 0x10, 3 winter 0x20, other: none). Candidates (`4d31:0278`, list built from index 0 at `DS:0x57C8`):
pool records k = 0…62 whose event's CJ bit 7 is clear (the cooldown bits are **not** checked), whose group bits 6–7
equal G, with `(mask_rec & mask) == mask` (compared as 16 bit after sign-extending the mask byte), and whose event
passes its prerequisite: a non-zero word at `DS:0x16A0` for event 0x04 (`DS:0x16A0` = 1 while the player owns the
airport: set by building tool 22 together with news 0x39, cleared by its remove mode, [`transport.md`](transport.md)
3.8.5d; loaded from AV.DAT by `55c5:1604`; **verified: oracle**), else the subsidiary count of a category
(`DS:0x15FE + 2c`): 0x57 → c 1; 0x2C, 0x44 → c 2; 0x43, 0x5A → c 3; 0x5D → c 6; 0x5E → c 9; 0x42, 0x5F → c 10;
0x52 → c 11; 0x67 → c 13; 0x66 → c 14. Count c; none → fail. Counter += 1; k = 1 if c < 2 else `rr(1, c)`; pool
index = list[k]; `4d31:12b6` **ORs** the cooldown (G1 13, G2 26, G3 52 weeks) into byte 2 and fires the event.
**List order** *(code, 2026-12-05)*: candidates are stored in ascending pool order from **list[0]** (`DS:0x57C8`,
bytes), followed by a 0 terminator at list[c]. So k = `rr(1, c)` (1…c−1) picks one of candidates 2…c and **never the
first candidate (list[0])**; the last one can be picked. With c = 1, k = 1 reads the terminator: pool record 0.
**Quirks** *(verified)*: (a) the mask is sign-extended, so with the summer bit **no record matches** (**in game
2026-12-08**, vanilla headless DOSBox, Berlin, cash held at wealth level 2 so the G2/G3 pickers run, all group
counters 0: four pool firings in October–November of year 1, none in the 13 summer weeks July–September of year 2); (b) `rr(1, c)`
never picks the **first** candidate (list[0]; the earlier wording "never the last" was wrong); with exactly one
candidate list[1] is the terminator 0, so
**pool record 0 (event 1, cash −500,000)** fires instead; (c) records whose mask has only bit 0 of the phase bits never
match; (d) a record whose event was re-enabled while its cooldown still runs gets the new cooldown ORed into the old.

### 6.6 Flags `DS:0x253D…0x2559` (reset on load) — readers *(code)*

253D/253E/2540: subsidiary turnover (3.3); 253F bank closed; 2542 June news year; 2544, 2548…254D, 254F…2554:
turnover; 2545: turnover (categories 15–20); 2546: June/October news (main-loop; once set by 0x3D they come every year until a load); 2547: loan rate +5; 2556…2559:
message display `403b:00e6`; 254E, 2555: no reader found.

### 6.7 Other news sources

Calendar news (main-loop: Dec 25 0x37, Jan 1 0x73, each followed by the secretary's greeting, [`ui.md`](ui.md) 3.3;
Oct 0x58/0x63, Dec 6, June 0x64/0x28), annual report 0x74/0x36, game end 0x3A/0x1F, big loan 0x32, majority holding 8, takeover 0x17, broker 9, construction (`2282:04d6`, `1ea6`,
`236c`), `vehicle_step`, super projects (`5051:03d8`), and **news 0x38 in the first new game after the program start**
(`4917:000c` step 2 of [`economy.md`](economy.md) 12: `DS:0x255A` is 1 in the EXE's data until the first new game
clears it; **verified in DOSBox 2026-12-05**: a fresh start's first new game shows the newspaper `NEWS0056` and leaves
CJ[0x38] bit 7 set, the second new game of the same run shows nothing and CJ[0x38] stays 0).

### 6.8 What the player sees: picture show and message **(table verified in the oracle for every id, 2026-12-05)**

Every news event that passes step 3 shows, in this order and inside the tick (the game stands still until the player
answers):

1. **The picture show** `2767:08ae(n)` (the second argument, A[n] bit 7, is not read): cursor off, the picture
   `NEWS<nnnn>.256` from the CD drive (`%c:\NEWS%04i.256`, n in decimal, e.g. `NEWS0056` for 0x38) over the whole
   screen with its own palette `NEWS<nnnn>.PAL` (8-bit values, written as v >> 2), the music stopped, the clip
   `NEWS.VOC` played to the end, then `wait_any_event` (any key, a right click, a left click above y 400) and the
   button release; then the screen and the season/hour palette come back and the music resumes. Every enabled id has
   its picture on the German CD (125 pictures; `NEWS0150` and `NEWS0030` are never shown). **Esc / a right click
   during the clip stops it and skips the wait** (`DS:0x2561` = 1). `voice_play` clears that flag only when it plays,
   so with digital sound off the flag of the last stopped clip still decides (*quirk*). **Animated variant**
   (*verified in DOSBox*, [`ui.md`](ui.md) 3.2): when `%c:RE_%03i.256` opens, the video option `DS:0x255F` is on
   (default; the command-line switch `/NV` clears it) and n ≠ 3, the show draws `RE_<nnn>.256` and plays
   `RE_<nnn>.FLC` inside it while `NEWS.VOC` runs (35 ids on the German CD), then waits **twice**. A missing `.256` or
   `.PAL` of the newspaper ends the original with a file error.
2. **The secretary's message** `show_message(0x23, record)` (PNAME 0x23 = private secretary, portrait 30), unless the
   record is 0 (no call). Record **0xA0 is never shown**: `show_message` returns at once for that number (ui.md 3), so
   those ids show the picture only (*quirk*; the record holds a real text). The message obeys the NACHRICHT option and
   the portrait flags `DS:0x2556…0x2559` as they are **before** the event's own effect (step 6).

Record per final id (after the variant picker; disabled ids left out):

| record | ids |
|---|---|
| none | 0x06, 0x08, 0x14–0x17, 0x2C, 0x30, 0x37, 0x38, 0x3A, 0x3C, 0x3E, 0x3F, 0x41, 0x47, 0x49, 0x59, 0x60, 0x63, 0x73, 0x75, 0x7A, 0x86–0x95 |
| 0x8D | 0x03, 0x04, 0x43, 0x57 |
| 0x8E | 0x2E, 0x46, 0x54, 0x79 |
| 0x8F | 0x29, 0x4F, 0x77, 0x78 |
| 0x90 | 0x0A, 0x0B |
| 0x92 | 0x0D |
| 0x93 | 0x27, 0x39, 0x3D, 0x45, 0x53, 0x62, 0x83, 0x84 |
| 0x94 | 0x50, 0x51, 0x5B, 0x5C |
| 0x95 | 0x01, 0x02 |
| 0x96 | 0x40 |
| 0x97 | 0x05, 0x4D, 0x61 |
| 0x98 | 0x2A |
| 0x99 | 0x4C, 0x5D, 0x5F |
| 0x9A | 0x28, 0x42 |
| 0x9B | 0x44 |
| 0x9C | 0x33 |
| 0x9D | 0x18, 0x1A, 0x2D, 0x52, 0x55, 0x5A, 0x5E, 0x64, 0x66, 0x67 |
| 0x9E | 0x11, 0x12, 0x13, 0x1B, 0x1C, 0x22, 0x48, 0x7F, 0x80 |
| 0x9F | 0x07, 0x58 |
| 0xA0 (not shown) | 0x0E, 0x0F, 0x10, 0x19, 0x1D, 0x20, 0x21, 0x2B, 0x32, 0x71, 0x72, 0x74 |
| 0xA1 | 0x09, 0x85 |
| 0xA2 | 0x26 |
| 0xA3 | 0x31 |
| 0xA4 | 0x36 |
| 0xA6 | 0x69, 0x7C |
| 0xA7 | 0x6A, 0x7D |
| 0xA8 | 0x1F |

The disabled ids also have records in the table (0x0C 0x91, 0x1E 0xA8, 0x23–0x25 0x93, …); they never fire.

**Other messages around the news** *(code)*: the weekly takeover warning (4.5) is the own text `DS:0x5884` with
`403b:04d6(0x23, 4, …)` (secretary, variant 0); the first new game's greeting is the own text `DS:0x52D3` with
`403b:04d6(0x87, 1, …)` (secretary, variant 1) over the plain title picture `OVER05.256` (palette `PLTI.COL` bank 3),
shown before news 0x38. The broker messages (4.7), the Börse majority hint (4.6) and the banker and accountant
messages ([`economy.md`](economy.md) 7, 9) use `show_message` the same way.

### 6.9 Names of the picture-only events *(read from the news pictures, 2026-12-08)*

The message log (#313) names the events that show no secretary message by what their picture reports (own short
words; the headline is not reproduced). Ids 0x0E, 0x0F, 0x10, 0x19, 0x1D, 0x20, 0x21, 0x2B, 0x32, 0x71, 0x72, 0x74
have a record 0xA0 (never shown), the others record 0.

| id | meaning | id | meaning |
|---|---|---|---|
| 0x06 | winter arrives (1 December) | 0x3A | goal reached (win) |
| 0x08 | majority stake in the A IV share acquired | 0x3C | tax deadline |
| 0x0E | finances of the group audited | 0x3E | traffic chaos |
| 0x0F | insider trading suspicion | 0x3F | all share prices rise |
| 0x10 | directors on trial (first hearing) | 0x41 | interest rates rise (loan +5) |
| 0x14 | corruption investigation involves the group | 0x47 | golf craze (cash > 100 million, no category-9 subsidiary) |
| 0x16 | bankruptcy rumours | 0x49 | three shares jump |
| 0x17 | takeover of the player's group (game over) | 0x59 | Olympics a success |
| 0x19 | directors convicted | 0x60 | ski world championship in town |
| 0x1D | exchange watchdog investigates | 0x63 | unexpected income |
| 0x20 | bank closed | 0x71 | number 3 of the group resigns |
| 0x21 | number 2 of the group resigns | 0x72 | number 4 of the group resigns |
| 0x2B | death of a key member | 0x73 | New Year |
| 0x2C | Olympics contract awarded | 0x74 | heavy losses (annual report) |
| 0x30 | share prices rise | 0x75 | economy still in crisis |
| 0x32 | unexpected debt (big loan) | 0x7A | unexpected expense |
| 0x37 | Christmas | 0x38 | A IV share price surges (first new game) |
| 0x86…0x95 | sector booms (6.3) | 0x15 | secret deal with the rivals |

Only the never-fired ids 0x4B, 0x6D, 0x70 keep the generic name.

## 7. Win, lose, goals *(code)*

Win at cash ≥ 1,900,000,000 units, bankruptcy at cash ≤ 0, year 1000 — [`economy.md`](economy.md) 11. Additional
**loss: hostile takeover** (news 0x17 when the outside A-IV holder `5c31:D728` exceeds half of the A-IV shares;
weekly, 4.5). The second milestone machine follows the track length `0x16A8`. No scenario-specific goals were found:
the scenario number only changes the start values (`D728`, A-IV share count) and suppresses news 10/34 in scenario 5.

## 8. Proposed corrections to other specs

- `economy.md` 3.4/9.6: stock `+2` = last Saturday's price; dividends depend on the weekly change.
- `economy.md` 11: second milestone level follows the track length.
- `main-loop.md` steps 14/15: super projects; `rng.md`: see section 0.
- `saves.md` 4.2: `DS:16C4` = reference economy index (load only); `6a1a:61BE` bits 1…15 / `61BC` = majority flags.
- `rng.md`: action counter `6a1a:762C` (not `DS:`; its "stayed 0" DOSBox observation read the wrong address).
- `economy.md` 6 / `main-loop.md` 4: the land valuation covers rows 0…126 only (2).
- `transport.md` 3.8: `land_price(x, y, a, b)` walks a + 1 rows of b + 1 cells (2); `cell_free`'s view test reads the
  window offset `5c31:0326` and the level `DS:0x0ED4 + offset` (1.11.6).
- 2026-12-05 (section 11): `saves.md` 11 — for a map the A-IV price is the AV.DAT value (the event reset with 500 runs
  before the load) and the weekday is the AV.DAT value; `main-loop.md` hour 0 — the day-type rules are in
  [`economy.md`](economy.md) *Day type*; `economy.md` 13.1 — the installed DIP.DAT has Day and Night = 1, which
  changes the stock base prices (4.2).

## 9. Open questions

Closed (2026-12-07 cleanup, #229): the palette at the first stock prices of a new game (4.2, oracle 2026-12-05, see 10);
off-map reads beyond the EMS page frame (1.12; accepted difference A2 of the parity list); factory production, every
news id and the factory demolition in the oracle (#55, section 11); the takeover inputs (#51, 4.5; dates #163); the land
tool hover price (it is the building tools' preview, 4 x land_price at the ground pick, *verified in the original
2026-12-06*, [`ui.md`](ui.md) 16, commit 110875c); `1bba:135e` is in [`economy.md`](economy.md) 4.1 *(verified: oracle)*.

Still open (tracked in #243 unless named):

- Exact amounts vehicles add to the growth budget and the material flow of trains/ships (M6, `41ce:04ba`).
- Sprite meanings (0x00/0xB3/0xBD/0xBC, 0x01/0x05/0x0B), category names, `152e:2b36` footprint test.
- `5388` trading formulas.
- Whether the Growth window refreshes `0x1676`, `0x16A4...`; persistence of `DS:0x398E` and `DS:0x1078`.

## 10. Requested checks

Oracle: done 2026-12-04 for sections 1.2-1.7, 1.9, 1.11.6, 2, 3.2-3.3, 4.2-4.7, 5, 6.2 (steps 1-4), 6.4, 6.5, and
2026-12-05 for 1.12, 3.4, 4.2 (palette), 6.3 (listed ids) and the whole-year lock-step of section 11 (see the
**verified** markers); the news ids and factories in #55.
In-game (DOSBox): all done (vanilla headless DOSBox, Berlin new game, 2026-12-08, #243; item 3 in #233):
1. Station G rises with traffic, cells change at the ~25 h visits, G = 0 declines: **done** (1.1).
2. Tower storeys only with material within 32 rings: **done** (1.6; the walk itself verified by the oracle, 1.8).
3. ~~Growth with the map in underground view vs. normal view (quirk 1.11.6).~~ Done with the oracle (#233, 1.11.6).
4. Summer: no random news from the pool: **done** (6.5); the one-candidate case (event 1) stays oracle-verified only
   (6.5, 4,000 states), it needs a single matching pool record, which a running game does not set up on purpose.
5. Buy > 50 %: news 8 **done** (4.6, in game and oracle); `D728` above half → takeover at the next Monday: **done** (4.5)
6. Sell shares: fees + 35 % of the sale value: **done 2026-12-05** (economy.md 3), again 2026-12-08 (4.6).
7. B[1] between two DOSBox configurations: **done**, it moves with DGROUP (4.2).

## 11. Lock-step against the original (2026-12-05)

**Harness** (scratch, `local/tmp/m7-lockstep/`, not published): the original EXE runs in Unicorn on the snapshot
`m3-berlin-start` (code and heap only; the snapshot's bank-open/no-tax patch bytes are restored to the original,
`rng-gameclock` tick substitute). The map files are read by the original loader `4917:069e` through a small INT 21h
file emulation, the new-game branch of `4917:000c` is replayed step by step ([`economy.md`](economy.md) 12; UI left
out), and every tick replays main-loop steps 7–18 ([`main-loop.md`](main-loop.md)) with the original routines:
`sim_clock_advance`, `daylight_palette_update`, `sim_hourly` (with `sim_daily`), `vehicle_step`, `41ce:04ba`, the
super projects, `town_growth_tick`, `check_game_end`. Only UI, sound, picture and window routines are stubbed (RETF).
The remake runs `sim run --days N --map <folder> --exe _.EXE.orig` with `sim=trace,city=trace` (since 2026-12-06 its
start state is built by `save::start_new_game` like the game session's: every AV.DAT field, as a second new game of
the run); compared are
**every `random_range` call in order (arguments)**, the `rand()` state, cash, economy index and news **per day**.
Because the remake's start is not the original's (see the first row), a **lock-step mode** starts the original the way
the remake does (rand = 1 before the first prices, weekday 1, A-IV price 500, held shares 6000, Day and Night on, no
`5388:1002` / volume step); each divergence found later is reproduced in the original ("alignment") so that the search
can continue past it. Maps: Como (MAP01 of the installed game) and Berlin (CD MAP01).

**Divergences found** (remake → original; all fixed in this file or [`economy.md`](economy.md)):

| # | First seen | Cause | Spec |
|---|---|---|---|
| 1 | new game | set-up order: `5388:1002` (18,380 draws), weekday kept from AV.DAT (Como Friday), A-IV price kept from AV.DAT (event reset runs before the load), held shares / D728 set after the valuation, volume step + scenario divisor, palette of the first prices | economy.md 12, 4.1, 4.2 |
| 2 | Como, Mon 14 April | day type: fixed holidays (1 Jan, 25/26 Dec) and the Monday windows in April/May/August were missing (no 04:00 prices) | economy.md *Day type* |
| 3 | Como, 21 April | sector booms 0x85…0x95 change prices (+200 on fixed companies) | 6.3 |
| 4 | Como, 21 July | group-1 random news is blocked by a counter ≠ 0, and the counter can be −1 after the July/January reset | 6.5 |
| 5 | Como, 1 June (tax) | subsidiary value takes the fiscal-year counter, not the turnover (start value 120,865,375 vs 121,353,350; tax due 24,399 lower) | 3.4, economy.md 6 |
| 6 | Como, land valuation day 25 | price walk reads off-map cells (y = 128/129) through aliased memory: row 52 = 5,100, not 4,900 | 2 |
| 7 | Berlin, 5 May year 2, 22:00 | loop A candidate jittered to x = 128 (128, 83): the remake built a passage there; the original reads the aliased cell (row-major next cell, (0, 84)), finds no 0x36/0xFF match and goes on to the next try | 1.12 |

**Agreement after these alignments** (rows 2–4 reproduced in the original; rows 5/6 change no draw and show only as a
cash offset and a land value 200 higher): **every `random_range` call of the first fiscal year identical in order and
arguments — Como 66,889 calls, Berlin 264,178** — and over **400 game days (1 April year 1 … 5 May year 2)** the daily
`rand()` state, draw count, economy index, news ids and the daily cash change identical on both maps; the only cash
differences are Como's tax offset of row 5 (−24,399 on 1 June) and its echo in the monthly deposit interest (−24 per
month). Berlin's first difference after that is row 7 (5 May year 2, after 326,119 identical calls).
**(verified: lock-step)** therefore covers town growth (1.2–1.7, 1.9), land (2), the monthly subsidiary result and
value (3), the whole stock market (4.3–4.7), the index drift (5), news (6.2–6.5) and the money schedule of
[`economy.md`](economy.md) (bookings, upkeep, taxes, interest, dividends, balance sheet) on these two maps.

**Como's bankruptcy is genuine** **(verified: original run without alignments, 1 April year 1 → 1 June year 2)**.
The original new game on Como starts with 12,539,156 units and a tax due of 6,204,193 (wealth tax on 120.9 million
units of subsidiaries, 3.4) and pays it on 1 June year 1 (cash 12,645,906 → 6,442,448). The subsidiary value then
follows the phase and the growing counters (100.8 M in May, 87.3 M from July in phase 0, 140.1 M in January and
202.1 M in April year 2 in phase 5), so the tax fixed on 1 April year 2 is **10,564,603** against 7,218,326 cash on
1 June: the original goes bankrupt at 1 June year 2, 09:00, exactly like the remake. Nothing in the city/market rules
needs changing for that; a player has to sell subsidiaries or borrow before June.

**C++ remake in step without alignments (2026-12-05).** With every correction of this section implemented, the
remake's `sim run --days 400 --map` was compared with the original's **true** new game (no lock-step mode, no
alignment); the only harness inputs are the two values the original takes from outside the simulation: Day and Night =
1 (the installed DIP.DAT) and the first prices' palette (4.2, set like the remake). Result on both maps over **400 game
days (1 April year 1 … 5 May year 2)**: the set-up (`5388:1002`, first prices, volume step; Como 18,649 draws, Berlin
18,822) and then every `random_range` call in order and arguments and every day's draw count, `rand()` state, cash,
economy index and news identical (disabled news ids, which `news_event` drops at once, are not compared). One more rule
came out of this run: the land-class sum of 1.9 skips neighbours outside 0…127 (Berlin, 19 February year 2: a cell in
column 127 had counted the next row's column 0). Rows 5 and 6 of the table above need no alignment any more.

**Long parity run (2026-12-06, main f1a8844).** The game session (`openA4 --headless --new-game`, city/market, news,
super projects) against the original's first new game of a run in the oracle, full state compared every day at 0:00
(all money and book fields, prices, holdings, population, milestones, news memory, `rand()` state, hashes of all map and
record buffers), on the 10 CD maps plus Como and Vancouver: **Berlin and Göteborg identical for 5 game years, Como up to
its bankruptcy (426 days)**, Kaiman Inseln up to the takeover, apart from two new-game details; Seattle, London and
Washington keep the same random stream, maps and prices for 5 years with a small money offset. Divergences found, each
*verified: lock-step* against the original routine named:

1. New game: `DS:0x15FC` (subsidiary sales) must be 0; the remake keeps the map's AV value (minus 3 on day 1), because
   the new-game set-up writes 0 only into the AV bytes, not into the decoded state (3.5, economy.md 12 step 5).
2. Population history: `sim_daily` (`408a:0120`) shifts `0x1678… → 0x167A…` on every 1 April, also at the new game
   (not gated by `0x255A`), with the **live** population; the remake shifts only at a fiscal-year close and shifts the
   copy the Wachstum window refreshes, so its 18-year graph shows the map's stale value.
3. Monthly subsidiary result (`408a:0120`): **category 0 is skipped** (`index ≥ 0 and category > 0`); the remake also
   counts category-0 objects (counter +1 per month, value, wealth tax, tax due; Vancouver also its income at the new game).
4. Ships are not modelled: `41ce:04ba` (sub-tick 7) walks the ship sprites over three cells (`41ce:0bb8`, set_piece at
   level 3) and loads/unloads with a booking (`41ce:06ee`); state `6a1a:6420…` and records `6a1a:6466` come from AV.
   Every map with a ship in its AV (Barcelona, Wien, Paris, Washington, Vancouver) differs from day 1; on Barcelona, Wien
   and Paris the random stream follows after 1–3 months.
5. The track-length milestone (`DS:0x0FBE`, `check_game_end`) also goes **down**: Washington starts with level 4 and track
   length 929 and drops to 3 on day 1; the remake's provisional rule only goes up.

All five are fixed since (rounds 2 and 3, below). An end-to-end year in DOSBox (vanilla, so with real-time randomness)
on Berlin, Seattle and Como showed cash within ±1.2 % and population, track length and subsidiaries alike, but average
share prices about 20 % higher than the remake with the game clock; the cause was the time term of `random_range`
(rng.md "Nominal clock"). The CLI
`sim run --map` builds its state with the game session's `start_new_game` since; the #55 runs below compare it with the
whole state.

**Long parity run, round 3 (2026-12-06, main 9e04cac: ships, Paris off-map read, fixes 1–3 and 5 above, nominal
clock).** Same comparison on all 12 maps (10 CD maps, Como, Vancouver) for 5 game years or to the oracle's game end,
twice: with the game clock on both sides, and with the **nominal clock** on both sides (the oracle's term getter
`113c:000e` returns `floor(S·7/720)`, S = ticks since the new game, rng.md). **Game clock: all 12 maps identical every
day** (5 years on Berlin, Göteborg, Seattle, Barcelona, Wien, London, Washington; Moskau, Paris, Kaiman to their
takeover, Como and Vancouver to their bankruptcy) except Washington's news memory for 12 weeks. **Nominal clock:**
identical on Göteborg, Barcelona, London (5 years) and Moskau, Paris, Kaiman, Como (game end); five maps diverged, and
four more original rules
came out of it, each *verified: lock-step* and fixed: the CJ mark scan of `4d31:04c8` (6.4; Seattle, Washington), the
unchecked MA address of the tower routines (1.12; Vancouver) and the car count 0 it can leave
([`transport.md`](transport.md) 4.1), and `choose_type` with j = −1 (1.4; Wien, Berlin). After the fixes Washington, Seattle,
Vancouver, Wien and Berlin run identical to the original over the re-run spans (Vancouver to its bankruptcy, Wien 700
days, Berlin 1,370 days past its old divergence on day 1,350).
An end-to-end year (vanilla DOSBox against `openA4 --headless` with the nominal clock) on Berlin, Seattle, Paris and Como
gives average share prices within ±4.5 % (orig / remake: 597 / 589, 587 / 574, 590 / 617, 591 / 600), cash within ±1.1 %
and population, track length and subsidiaries alike; the remaining spread is the original's own: the oracle on Seattle
with different T paths gives 537…589 (rng.md). Issue #51: the takeover inputs (phase, weekly A-IV volume, investor
holding `5c31:D728`, first warning, takeover date) are identical week by week on Wien and Moskau with both clocks
(Moskau takeover on day 243 / 257, Wien warnings from the first autumn and no takeover in 5 years).

**Issue #55 (2026-12-06): factory production, factory demolition and every news id.** `sim run --map` (it now builds
the whole state like the game session) against the oracle with the game clock, one state line per day as in round 3
plus the bank / loan flags, the June-news year and the construction price words `DS:0x0F02`. News: `news_event(n)`
injected before the same tick on both sides for every id 1…149 except the takeover 0x17 (#51), one id every 2 or 3 days,
on Como and Vancouver (250 days, and again to their bankruptcy after 254…426 days) and Seattle (450 days), so follow-ups, effect ends, flag readers (turnover,
loan rate, bank, June / October news) and the next year's June news run too. Factory demolition: `5388:18ce` in sell
mode for category 0 at the same tick as the `subsidiary_sell` command, five sales per map on Seattle and Vancouver.
Factory production ran in all of them (Seattle, Vancouver) and in round 3. Three rules came out, each fixed: the effect
end clears only some flags (6.4), news 7 / 10 clear today's train income at once (6.3), and the October news 0x63
comes on the first **Tuesday** (weekday word 1; [`main-loop.md`](main-loop.md) step 9). After the fixes all runs are
identical every day.

**Answers to the questions of the C++ port** (each in its section):
1. News 3 does cost 500,000 units per showing (at most once a week): 6.3 and [`transport.md`](transport.md) 4.7.
2. Subsidiary value: the counters, not the turnover; one index step up and one down (alternatives); c > 20 → 14 only
   guards the trade window: 3.4.
3. Factory production: DE8C = 1 selects **0x0B** cells; the sprite is read on the factory cell at its L0; the 0x3B
   chain is 5, 5, 7, 7 from the previous cell: 1.8.
4. Cell setter `1f6e:00aa`: 1.12 (verified).
5. Off-map jittered cells: 1.12 (and the land-price edge, 2).
6. Loop B runs after loop A without a new budget test; 50 ≤ e < 100 is growth mode: 1.3.
7. Random-news list order (first candidate never picked) and group-0 cooldowns: 6.4, 6.5; plus the group-1 quirk.
8. `DS:0x1AC2` is a constant (EXE data, never written, not saved); `DS:0x16A0` is the airport flag of building
   tool 22 ([`transport.md`](transport.md) 3.8.5d): 4.1, 6.5.
9. Base-price palette: season file and band (3 without Day and Night), refreshed every hour; at a new game the
   first prices use the menu screens' palette: 4.2.
10. Events 7/10 zero only the finished Sunday's train-income history entry (no money); news 0x40 raises the
    construction prices (and the scenario word): 6.3.
11. Start cash: the remake's 12,539,156 is right ([`economy.md`](economy.md) 12).
