# Random number generator (German CD build)

Work package M1.1 (static analysis of `_.EXE.orig`, 2026-12-04) and M1.2 (DOSBox checks); address conventions as in
[`main-loop.md`](main-loop.md). Statements are *hypotheses* unless marked *verified* (see
[*Verified in DOSBox*](#verified-in-dosbox-m12-2026-12-04)); *(code)* marks facts read directly from the instructions.

## Summary

The game has **one** random source: `random_range(lo, hi)` at Ghidra `1177:2750` (image `0x3EC0`). It mixes three
inputs: the Microsoft C `rand()`, a counter of player/fast-forward actions, and the **BIOS real-time tick count**.
The last one makes the original's simulation depend on wall-clock time, so two runs with identical input are not
reproducible unless the tick source is controlled (see *Determinism*).

## Base generator: C runtime `rand()` *(code)*

- `crt_rand` = Ghidra `59aa:1f50`, image `0x4B9F0` (Microsoft C 6/7 runtime).
- State: one u32 at **DGROUP `DS:0x60B8`** (Ghidra `7448:6078`), plain DS-relative (not via the segment table).
- Step: `state = state × 214013 + 2531011 (mod 2^32)` (constants `0x343FD`, `0x269EC3`); result
  `(state >> 16) & 0x7FFF` (0…32767). *(verified: every state seen in DOSBox is reached from seed 1 by this step)*
- Seed: the initial value in the EXE's data is **1** (C default). `crt_srand` (`59aa:1f3e`, image `0x4B9DE`) has
  **no call sites**, and no other instruction writes `DS:0x60B8` (byte-pattern search). So the sequence restarts
  from seed 1 at every program start and is never reseeded by time, new game or loading a save. Whether a save
  stores the state is unknown (it is a C-runtime variable, so probably not). *(seed 1 and "no reseeding" verified:
  after the new-game setup the state was exactly 18,803 / 18,812 / 18,820 steps from 1 in three runs)*
- `rand()` has exactly one caller: `random_range`. Each `random_range` call advances the state by exactly one step.

## `random_range(lo, hi)` *(code)*

Arguments are two signed 16-bit values (`lo` pushed last). Steps:

1. `r = rand()`.
2. `s = (6a1a:762C mod 100) + (r mod 100)` (signed 16-bit division, remainder has the sign of the dividend).
3. `s = s + T`, where `T` = low 16 bits of `bios_ticks_since_start()` (16-bit wrap-around).
4. `v = |s|` (16-bit; −32768 stays −32768).
5. If `hi ≤ lo` return `lo`; else return `lo + (v mod (hi − lo))` (signed division).

So the result lies in `[lo, hi−1]` (except for the `v = −32768` edge case, which can return a value below `lo`; see
[*Out-of-range results*](#out-of-range-results)).

## Out-of-range results

*(code; issue #62, 2026-12-06)* When the 16-bit sum `s` is exactly −32768, `|s|` stays −32768 and the signed remainder
is negative: **`random_range(lo, hi)` = `lo − (32768 mod (hi − lo))`**, i.e. `lo` for a power-of-two width and below
`lo` otherwise. It needs `T + c mod 100 + r mod 100 ≡ 32768 (mod 65536)`, so only a term near 32,768 reaches it: the
original's BIOS term in the upper half of its hour, the remake's nominal clock for about 4 game days in each wrap of
~900 days (T 32,570…32,867, then about 1 draw in 200), `tweak.real_time_rng` likewise; never the game clock (T ≤ 7,487)
and never a new game's set-up (T = 0). Every call site was checked for what it does with such a value
(remake: `tests/sim/rng_edge_test.cpp` forces each case through the nominal clock):

| Caller | Draw (edge value) | Original with the edge value | Remake |
|---|---|---|---|
| `1bba:244c` choose_type | `rr(0, 7)` (−1) | `P[n][−1]` = previous row's entry 7, `T[−1]` = high byte of the growth index word `DS:0x398E` (city-and-market.md 1.4) | same *(verified: Wien lock-step)* |
| `1bba:24ca` tower_start | `rr(0, 8)` (0); height `rr(0, f + land class − 4)` (< 0 unless the width is a power of two) | the clearance loop does not run, so its result word `[BP−8]` is never written; it still holds the low word of the dword 0 that `material_check` (`1bba:22fa`) pushed last for `material_ring` at the same stack address, so nothing is built (the caller still pays the step) | same: nothing built |
| `1bba:14de` business type | `rr(0, 4)` (0), variant `rr(0, 2)` (0) | `switch`: 0…3 → 0xE8/EB/F0/F3, default 0xF8 | vanilla never out of range; `fix.city.all_building_types` (`rr(0, 5)` = −3, `rr(0, 3)` = −2) takes the default 0xF8 and variant 0 |
| `1bba:14de` candidate cell | offsets `rr(95−d, 105+d)` etc. (below `lo`), jitter `rr(8, 12)` (8) | plain arithmetic, then the same signed range check | same |
| `4d31:1408/1472/14da` random news pick | `rr(1, c)` (1 − 32768 mod (c − 1), down to 3 − c) | byte `DS:0x57C8 + k`: below the list lie the CE countdowns (`DS:0x578C…0x57C7`), values 0…52, i.e. a valid pool record | same (`fix.news.pick_any_candidate` keeps the pick in the list) |
| `4d31:1408…` chance, `4d31:06ac` variants, `4178:0100` economy drift, `2696:0602` broker, `5388:1002` per-cell `rr(0, 60) > 1` | various | **signed** compares (`JLE`, `JL`, `JG`) or equality | same |
| `2696:0040` daily prices: trend switches `rr(0, 100) < 75` (−68), volatility tests `rr(0, 100) < v + 30` | | **unsigned** compares (`JAE`, `JBE`): 0xFFBC is never below the threshold | same (was signed: the trend stepped) |
| `2696:0040` percentage moves `rr(lo, hi)` | 77…112 for the ranges used | unsigned 16-bit `MUL` | same |
| `2696:0040` noise, clamps; `518d:0062` holder move `rr(0, 30)` (−8) | | 16-bit arithmetic; the holder move multiplies 0xFFF8 unsigned | same (`percent16`) |
| `5388:1002` market list origin | `rr(0, 127)` (−2) | x or y = −2/−1 (C remainder) for the first a / b; the cells are read through the aliased layers (turnover `1bba:0a3a`: signed block index, i.e. block 0), listed with the bytes 0xFE / 0xFF; column / row 126…127 are then never scanned | same. Such an offer stays signed everywhere: the buy's tower marker (`5388:167a`), the sale's MA test (`5388:18ce`), `subsidiary_free` (`1177:28da`) and the monthly turnover (`408a:0120`, `CBW`) address `y·128 + x` with signed bytes, i.e. the previous row (row 0: the MR pointer bytes) |
| `5388:1002` offer factor `rr(45, 145)` (−23), ratings `rr(0, 20)` (−8 = 0xF8) | | signed 32-bit product; rating bytes only copied | same |
| `518d:00f6` volume `rr(4, 10)` (2) | | in range | — |
| `55c5:0000` save serializer | `rr(0, 20)`, `rr(0, 100)`, `rr(0, 2000)` | written to AV.DAT words that nothing reads | — |
| `2696:058a` (no caller) | `rr(50, 2B)` | unsigned clamps | not used |

**Off-map MA writes** (city-and-market.md 1.12): growth candidates reach rows −2…128 and tower_start / tower_remove
write MA without a range check. Row 128 (x ≥ 0) is `5c31:D71C…D79C`: the MB / MH far pointers, the outside A-IV
holder `D728`, the BIOS tick base `D738` (u32) and the DIP.DAT buffer `D780`. Such a write needs a station within
~26 rows of the bottom edge, a jittered candidate on row 128 and an aliased cell list (the MR bytes of row 0 as cell
type, MH bytes as its high bits) that shows a tower (decline) or 0xBC (growth) at the ground level: possible on maps
with track or hills along row 0, not seen in any oracle or lock-step run. The remake emulates what it models: reads of
the pointer bytes give the reference set-up's values, writes to `D728` change the outside holder (x = 12/13); writes to
the pointers (the original would corrupt its map), the tick base (its random term) and other bytes are skipped with a
warning. The edge results above add nothing to this: the jitter draw `rr(8, 12)` stays in range and an edge offset
only moves the candidate inside the rows already checked.

Inputs:

| Input | Location | Behaviour |
|---|---|---|
| `rand()` state | `DS:0x60B8` (u32) | LCG above |
| action counter | far `6a1a:762C` (i16) | +1 on every tick in fast-forward mode (`main_loop`, image `0x1911`) and on every call of `2282:000a` (building / land tool handler, image `0x1282A`; the `inc` is its first statement after `enter`, *verified: disassembly and oracle 2026-12-08, #247*): the counter steps **before any check**, so refused clicks, and every other event the dispatcher passes to the handler (its button events 0x3E8..0x3F6) count too; never reset (wraps after 32,767 → negative remainders) |
| BIOS ticks | INT 1Ah AH=0 minus base `5c31:d738` (u32, far data segment reached through `DS:[0x6102]`, **not** DGROUP *(verified)*) | `bios_ticks_since_start` (`113c:000e`, image `0x13CE`): ticks (18.2 Hz) since `bios_ticks_set_base` (`113c:0064`, image `0x1424`) ran during start-up; returns 0xFFFFFFFF if the BIOS count is below the base (after midnight) |

**Remake (#247):** one step per **click command** that reaches the tool code: `land_buy`, `land_sell`, `building_place`, `building_remove`, `building_replace`, `demolish`, `building_demolish`, also when the game then refuses the click (cash, occupied cell, nothing to remove; the original steps before any check). Malformed commands (argument out of range, unknown tool) are no click of the game and do not count; the track, station, vehicle and Super Project handlers do not step. Not modelled: the extra steps for button events (UI-dependent). Same in Classic and Modern. First difference this closes: Berlin new game, land click 2 April 10:00 (counter 0 to 1), then the map hashes at 0:00 of the next day and `rand()` from 4 April.

## Call sites of `random_range`

73 far calls in 17 routines (image offsets of the `call` instructions). Purposes are *guesses* from context unless
stated. "Ranges" lists `(lo, hi)` pairs seen in the arguments.

| Routine (Ghidra) | Calls | Image offsets | When it runs | Purpose / ranges |
|---|---|---|---|---|
| `town_growth_site` `1bba:14de` | 16 | `0xD1A5 0xD1D5 0xD1F9 0xD215 0xD6D1 0xD711 0xD7C3 0xD7F3 0xD817 0xD835 0xD967 0xD997 0xD9BB 0xD9D7 0xDDFF 0xDE3F` | 4× per game hour, one site per call (tick step 16) | pick tiles around a station/site to build or upgrade: offsets `(95−k, 105+k)`, jitter `(8, 12)`, building variant `(0, 4)`, `(0, 2)` |
| `1bba:244c` | 2 | `0xE017 0xE028` | from town growth | choose the building type for a growth level |
| `1bba:24ca` | 2 | `0xE075 0xE0A9` | from town growth | place a multi-tile building |
| `stock_prices_daily` `2696:0040` | 20 | `0x16A88 0x16ABE 0x16B0F 0x16B38 0x16B4C 0x16B6A 0x16BC0 0x16C04 0x16C48 0x16C88 0x16CD0 0x16D30 0x16D52 0x16DAB 0x16DD8 0x16DFF 0x16E35 0x16E6E 0x16E96 0x16EBD` | 04:00 on working days | market trend switches `(0, 100)`, `(0, 4)`, `(0, 20)`; per-stock percentage moves e.g. `(100, 110)`, `(90, 100)`, `(85, 99)`, `(101, 115)`, `(0, price/10)`, clamps `(0, 20)`, `(0, 25)`, `(0, 125)` *(code)* |
| `2696:058a` | 1 | `0x16F07` | no direct caller found | stock market helper |
| `2696:0602` | 1 | `0x16F95` | Tuesdays 10:00 | random market event, chance `(0, 3)` = 1 *(code)* |
| `4178:0100` (inside Ghidra's `map_tiles_hourly_scan` body) | 1 | `0x31885` | 22:00 daily | economy index `DS:0x1C00` drift, `(1, 100)` > 90 *(code)* |
| `4d31:06ac` (`news_variant`) | 9 | `0x3DA58 0x3DA74 0x3DA97 0x3DAB2 0x3DACE 0x3DAEC 0x3DB1A 0x3DB34 0x3DB4E` | whenever a news event is raised (`4d31:0852`); one `(0, 10)` draw for ids with variants | variant picker (the offsets were first attributed to `4d31:04c8`, the countdown-end handler, which draws nothing; see [`city-and-market.md`](city-and-market.md) 6.2) |
| `4d31:1408`, `4d31:1472`, `4d31:14da` | 2 each | `0x3E72E 0x3E76B`; `0x3E79C 0x3E7D3`; `0x3E804 0x3E83B` | weekly (`4d31:1542`), depending on cash | pick wealth-dependent news events |
| `stock_weekly_volume` `518d:00f6` | 1 | `0x419E7` | weekly | tradable volume per company `(4, 10)` % *(code)* |
| `518d:0062` | 1 | `0x41952` | weekly, after `518d:00f6` | stock volume follow-up |
| `5388:1002` | 6 | `0x449D0 0x449DF 0x44A37 0x44B96 0x44C11 0x44C37` | subsidiary market list builder; its only caller is the **new-game** branch of `4917:000c`, which runs it once before the first stock prices (verified 2026-12-05: new-game replay, [`economy.md`](economy.md) 12), so a new game's first draws are its own: **18,380 on Como, 18,549 on Berlin**, then 234 for the first stock prices and 37 for the volume step — this accounts for the ≈ 18,800 `rand()` steps measured after a new game (below) | scan origin `rr(0, 127)` twice, then `rr(0, 60) > 1` per cell ([`city-and-market.md`](city-and-market.md) 3.5) |
| `5388:167a` | 1 | `0x44FB4` | no direct caller found | set-up helper |
| `55c5:0000` | 3 | `0x45EEF 0x45F07 0x45F1F` | new game / load set-up (`4917:0890`) | initial values |

The vehicle movement (`vehicle_step`) and all transport code (follower, stations, demand, freight, purchase; see [`transport.md`](transport.md)) draw no random numbers; the hourly/daily bookkeeping, taxes, loans and the balance sheet do **not**
call the RNG (no call sites in those routines).

## Determinism

- The BIOS tick term changes 18.2 times per real second and is added to every random draw, so the outcome of town
  growth, stock prices and news depends on **how fast the game runs in real time** (DOSBox cycles, speed setting,
  time spent in menus). The original is therefore not bit-reproducible between runs, even with identical input.
  *(verified: two identical tick-gated runs differ in the stock records and the `rand()` state from the new-game
  setup on)*
- **Sign regimes of T** *(code reading + capture of the tick base, 2026-12-06)*: T is the 16-bit difference of the INT 1Ah
  count and the start-up base `[DS:0x6102]:0xD738`, so it wraps every 65,536 ticks (about 1 h). In the first half of each
  such hour (T < 0x8000) `s` is positive, in the second half the 16-bit sum is negative and `|s|` turns the drift
  around; the CD-audio loop (`4820:0214`) reads the DOS time only and never touches the tick base. Remake: a fixed T
  (1248 at the 04:00 stock run) gives a fixed daily price drift; a nominal clock replaces it (the deviation stays a
  recorded fidelity decision, ADR 0009).
- Within one BIOS tick (55 ms) the term is constant; a burst of draws in one game tick normally shares the value.
- For comparison runs the optional patch **`rng-gameclock`** (`original/tools/a4patch.py`) replaces the start of
  `bios_ticks_since_start` (image `0x13CE`, 25 bytes, no relocations) with code that returns the game clock:

  ```
  T = hour × 312 + sub_tick        (game ticks since midnight, 0…7487; DX:AX = 0:T)
  ```

  read from `DS:0x0FB2` / `DS:0x0FB4` (through the segment table entry `DS:[0x61A2]`) at the moment `random_range`
  is called. Bytes: `8E 06 A2 61` `26 A1 B2 0F` `69 C0 38 01` `26 03 06 B4 0F` `33 D2` `CB` + 5 × `90` (the rest of
  the old routine is dead code). BX/CX are preserved, ES and flags clobbered as before. `bios_ticks_set_base` still
  stores the value at start-up (`5c31:d738`, then 2496 = 8:00 of the start-up clock), but nothing reads it. T no
  longer depends on real time or on the tick counter of the tick gate, so a run from a given game state is
  repeatable; the random sequence differs from an unpatched run (fine for comparisons, the remake reference uses the
  same rule). Writing the BIOS counter at `0040:006C` through the REST API would be a weaker alternative because
  the timer interrupt keeps incrementing it during a tick.
- The remake cannot reproduce real-time input to the RNG; its substitute is the nominal clock below (ADR 0014
  amendment), a recorded deviation.

## Nominal clock (remake default, ADR 0014 amendment 2026-12-06)

**Why the term matters** *(verified in DOSBox, one game year each on Berlin / Seattle / Como)*: the daily prices
(`2696:0040`, [`city-and-market.md`](city-and-market.md) 4.3) add the noise `rr(0, B/10) - B/20` with B/10 up to
3,024. `random_range` returns `lo + |c%100 + r%100 + T| mod n`, so for n > 100 one draw reaches only a ~200-wide
window of residues starting at T mod n. The level of the whole market therefore depends on how T moves:

| Term | T at the 04:00 update | Berlin | Seattle | Como |
|---|---|---|---|---|
| vanilla, T in its lower half (first 30 real minutes of every hour since start-up) | rises ~35-73 per day | 595 | 551 | 603 |
| vanilla, T in its upper half (base poked to 34,000) | rises; the 16-bit `abs` mirrors it | 521 | 527 | 570 |
| `rng-gameclock` (= `game_clock`) | 1248 every day | 491 | 478 | 499 |
| remake, `nominal_clock` (first game year, T 72 to ~26,800) | rises 72-73 per day | 588 | 569 | 599 |

(average of the 36 prices per day over the first game year, remake through the game session; the Como upper-half run
counts only the 297 days before its T wrapped; the original's T base is the u32 at `[DS:0x6102]:0xD738` and can be poked through
the REST API to choose the regime.) With the game clock every company gets the same window every day, i.e. a fixed
drift between about -320 and +492 per day instead of zero-mean noise. Only this noise draw matters: fixing T for the
other draws of the routine leaves the level unchanged (Monte Carlo of 4.3).

**One T path is one sample** *(verified: oracle, Seattle, first game year, 2026-12-06)*: with the original routines and
the term following a fixed path the level is 581 (T +20 per day), 558 (+35), 564 (+35 from 4,000), 589 (+80 from
4,000), 544 (+150), 573 (+72.8 from 10,000), 537 (+72.8 from 20,000), and 562 with the T samples of a vanilla DOSBox
run whose own level was 587. With the nominal path the original routines give exactly the remake's 568 (session
lock-step, [`city-and-market.md`](city-and-market.md) "round 3"), so a remake level a few per cent away from one
vanilla run is the T path, not a rule difference.

**Definition** (`Rng::nominal_clock_term`, `TermSource::nominal_clock`):

```
T = floor(S x 7 / 720) mod 65536      S = game ticks since the session started
```

- 7 / 720 = 72.8 BIOS ticks (18.2 Hz x 4 s) per game day of 7,488 ticks: the original's pace at its default speed
  ("12 game hours per 2 real seconds", [`original/README.md`](../../original/README.md)). T rises by 72 or 73 per
  game day, enters the mirrored upper half after ~450 game days and wraps after ~900. The original's real pace
  varies with CPU and speed by two orders of magnitude: in the DOSBox reference setup (25,000 cycles,
  [`main-loop.md`](main-loop.md) *Game speed*) 44-88 ticks/s at speed 0-40, i.e. 1,550-3,100 BIOS ticks per game
  day; headless at speed 80 about 35. So the rate is a choice (ADR 0014 amendment, accepted by the owner 2026-12-06). Any rate from ~20 to ~100 per
  day gives the same market level in the Monte Carlo of 4.3 (Berlin 584-592, vs 578 for a random T per day); faster
  rates flip the regime every few game weeks instead of every ~450 game days.
- S starts at 0 with a new game (the original's term after a program start; the new game's set-up draws all use
  T = 0) and advances once per simulation tick (`Simulation::tick`, after the tick's work). Pauses do not advance it.
- S is saved in `OPENA4.JSON` as `rng.ticks` (next to `rng.state` and `rng.actions`), so a loaded game continues
  the same term; a save without it (vanilla, older releases) starts at 0.
- `game_clock` (T = hour x 312 + sub-tick) stays the term of the lock-step tests, the oracle and `openA4-cli sim run`
  (`--rng-clock nominal` selects the nominal clock there); `tweak.real_time_rng` uses an 18.2 Hz real-time clock.
- Tests: `tests/sim/rng_test.cpp` (definition; the daily noise averages out over a year with the nominal clock and
  keeps a fixed drift per company with the game clock), `tests/app/app_test.cpp` (two runs with a save and load in
  the middle are identical; a save without the count starts at 0).

## Which mode uses which time term (summary)

| Mode | T | Reproducible |
|---|---|---|
| Original / "Classic" (DOS program) | BIOS ticks since start-up, real time | no |
| Remake default (also with the Classic 640x480 canvas, which is display only) | nominal clock, `floor(S x 7 / 720)`, S saved as `rng.ticks` in `OPENA4.JSON` | yes |
| Remake with `tweak.real_time_rng` | 18.2 Hz real-time clock | no |
| Parity tests, oracle, `sim run` | `game_clock` (`hour x 312 + sub-tick`), or the nominal clock with `--rng-clock nominal` | yes |

Why: with the same T at every daily update, every company's price noise would hit the same residues every day (a fixed
drift); the original's moving T averages them out, and the nominal clock reproduces that without real time. See
[ADR 0014](../decisions/0014-random-numbers.md).

## Verified in DOSBox (M1.2, 2026-12-04)

Setup and full results: [`main-loop.md`](main-loop.md#verified-in-dosbox-m12-2026-12-04).

- `rand()` state `DS:0x60B8`: reached from seed 1 by exactly 18,803 / 18,812 / 18,820 LCG steps after the new-game
  setup (three runs), and the first game day (7,800 ticks) drew 1,178 / 1,033 values in two unpatched runs and
  1,061 with `rng-gameclock`: the number of draws itself depends on earlier random results.
- ~~far `6a1a:762C` stayed 0 for a whole game day without fast-forward or construction.~~ **Invalid/unchecked:** that reading used `DS:0x762C` instead of `6a1a:762C` (verified, see [`city-and-market.md`](city-and-market.md)).
- Without `rng-gameclock`, identical tick-gated runs differ (stock records, `rand()` state, far heap); with
  `tick-gate` + `rng-gameclock`, three runs (two with an earlier build of the gate code) gave **identical DGROUP,
  VRAM and EMS page frame** after one game day; the only conventional-memory differences are the Sound Blaster IRQ
  stack and a wall-clock DOS time (`5c31:ddb0`), neither read by the simulation *(guess for the latter)*.

## Still to verify

- Re-check (with the correct address `6a1a:762C`) that the far counter grows in fast-forward mode and on construction actions.
- Whether a save stores the `rand()` state (load a save twice and compare).
