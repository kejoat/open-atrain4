# Random number generator (German CD build)

Work package M1.1. Own-words description from static analysis of `_.EXE.orig` (2026-12-04); address conventions as
in [`main-loop.md`](main-loop.md). **Not verified in the running game yet** (*hypothesis* throughout); *(code)* marks
facts read directly from the instructions.

## Summary

The game has **one** random source: `random_range(lo, hi)` at Ghidra `1177:2750` (image `0x3EC0`). It mixes three
inputs: the Microsoft C `rand()`, a counter of player/fast-forward actions, and the **BIOS real-time tick count**.
The last one makes the original's simulation depend on wall-clock time, so two runs with identical input are not
reproducible unless the tick source is controlled (see *Determinism*).

## Base generator: C runtime `rand()` *(code)*

- `crt_rand` = Ghidra `59aa:1f50`, image `0x4B9F0` (Microsoft C 6/7 runtime).
- State: one u32 at **DGROUP `DS:0x60B8`** (Ghidra `7448:6078`), plain DS-relative (not via the segment table).
- Step: `state = state × 214013 + 2531011 (mod 2^32)` (constants `0x343FD`, `0x269EC3`); result
  `(state >> 16) & 0x7FFF` (0…32767).
- Seed: the initial value in the EXE's data is **1** (C default). `crt_srand` (`59aa:1f3e`, image `0x4B9DE`) has
  **no call sites**, and no other instruction writes `DS:0x60B8` (byte-pattern search). So the sequence restarts
  from seed 1 at every program start and is never reseeded by time, new game or loading a save. Whether a save
  stores the state is unknown (it is a C-runtime variable, so probably not).
- `rand()` has exactly one caller: `random_range`. Each `random_range` call advances the state by exactly one step.

## `random_range(lo, hi)` *(code)*

Arguments are two signed 16-bit values (`lo` pushed last). Steps:

1. `r = rand()`.
2. `s = (DS:0x762C mod 100) + (r mod 100)` (signed 16-bit division, remainder has the sign of the dividend).
3. `s = s + T`, where `T` = low 16 bits of `bios_ticks_since_start()` (16-bit wrap-around).
4. `v = |s|` (16-bit; −32768 stays −32768).
5. If `hi ≤ lo` return `lo`; else return `lo + (v mod (hi − lo))` (signed division).

So the result lies in `[lo, hi−1]` (except for the `v = −32768` edge case, which can return a value below `lo`).

Inputs:

| Input | Location | Behaviour |
|---|---|---|
| `rand()` state | `DS:0x60B8` (u32) | LCG above |
| action counter | `DS:0x762C` (i16) | +1 on every tick in fast-forward mode (`main_loop`, image `0x1911`) and on every call of `2282:000a` (construction/action handler, image `0x1282A`, *guess*); never reset (wraps after 32,767 → negative remainders) |
| BIOS ticks | INT 1Ah AH=0 minus base `DS:0xD738` (u32) | `bios_ticks_since_start` (`113c:000e`, image `0x13CE`): ticks (18.2 Hz) since `bios_ticks_set_base` (`113c:0064`, image `0x1424`) ran during start-up; returns 0xFFFFFFFF if the BIOS count is below the base (after midnight) |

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
| `2696:0602` | 1 | `0x16F95` | Mondays 10:00 | random market event, chance `(0, 3)` = 1 *(code)* |
| `4178:0100` (inside Ghidra's `map_tiles_hourly_scan` body) | 1 | `0x31885` | 22:00 daily | economy index `DS:0x1C00` drift, `(1, 100)` > 90 *(code)* |
| `4d31:04c8` | 9 | `0x3DA58 0x3DA74 0x3DA97 0x3DAB2 0x3DACE 0x3DAEC 0x3DB1A 0x3DB34 0x3DB4E` | weekly, when a news/event timer expires (`4d31:1318`) | event effects / news variants |
| `4d31:1408`, `4d31:1472`, `4d31:14da` | 2 each | `0x3E72E 0x3E76B`; `0x3E79C 0x3E7D3`; `0x3E804 0x3E83B` | weekly (`4d31:1542`), depending on cash | pick wealth-dependent news events |
| `stock_weekly_volume` `518d:00f6` | 1 | `0x419E7` | weekly | tradable volume per company `(4, 10)` % *(code)* |
| `518d:0062` | 1 | `0x41952` | weekly, after `518d:00f6` | stock volume follow-up |
| `5388:1002` | 6 | `0x449D0 0x449DF 0x44A37 0x44B96 0x44C11 0x44C37` | new game / map set-up (`4917:000c` from the System menu) | initial random distribution |
| `5388:167a` | 1 | `0x44FB4` | no direct caller found | set-up helper |
| `55c5:0000` | 3 | `0x45EEF 0x45F07 0x45F1F` | new game / load set-up (`4917:0890`) | initial values |

The vehicle movement (`vehicle_step`), the hourly/daily bookkeeping, taxes, loans and the balance sheet do **not**
call the RNG (no call sites in those routines).

## Determinism

- The BIOS tick term changes 18.2 times per real second and is added to every random draw, so the outcome of town
  growth, stock prices and news depends on **how fast the game runs in real time** (DOSBox cycles, speed setting,
  time spent in menus). The original is therefore not bit-reproducible between runs, even with identical input.
- Within one BIOS tick (55 ms) the term is constant; a burst of draws in one game tick normally shares the value.
- For the comparison harness (M1.2–M1.4) the recommended fix is to make the term a function of game ticks: patch
  `bios_ticks_since_start` (`113c:000e`) to return a counter that the tick gate advances (proposal in
  `local/tmp/m1-1/tick-gate-proposal.md`). Writing the BIOS counter at `0040:006C` through the REST API is a weaker
  alternative because the timer interrupt keeps incrementing it during a tick.
- **Open question for the owner (fidelity, ADR 0009):** "bit-exact" vanilla mode cannot reproduce real-time input
  to the RNG. The remake needs a defined substitute for the tick term (e.g. a nominal 18.2 Hz clock derived from game
  ticks at a reference speed, or the deterministic harness variant), recorded as a deviation.

## To verify in DOSBox

- Read `DS:0x60B8` right after start (expect 1, then advancing only while the simulation calls `random_range`).
- Confirm that `DS:0x762C` grows only in fast-forward mode and on construction actions.
- With the tick-gate + deterministic-tick patch, two runs from the same save must produce identical memory.
