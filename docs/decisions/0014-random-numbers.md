# 0014: Random numbers: reproducible by default, original real-time behaviour as an option

- Date: 2026-12-04
- Status: accepted (owner)

## Context

The original uses MS C `rand()` (seed 1) but adds the BIOS tick count since start-up to every random number
(`random_range`, see `docs/spec/rng.md`). Random events (town growth, stock prices, news, new-game setup) therefore
depend on real time, and two identical play-throughs differ. Vehicles, accounting and taxes use no randomness.

## Decision (option C)

- **Default:** the remake uses the same formula, but the real-time term is replaced by an **in-game counter** that
  advances with the simulation (same role and value range). Random events have the original's character and
  distribution, while saves, replays and bug reports are **reproducible**.
- **Option "original real-time randomness"** in the extras menu: uses a real-time term like the original (not
  reproducible). Off by default.
- **Comparison tests:** the original is patched the same way (`a4patch.py` `rng-gameclock`), so remake and original
  run bit-exactly side by side.
- The definition of the in-game counter is fixed in `docs/spec/rng.md` once verified; it is part of the save
  (sidecar) so a loaded game continues the same sequence.

## Amendment 2026-12-06: the in-game counter is a nominal clock

- Status: **accepted** (decided by Claude overnight with the recommended option; confirmed by the owner 2026-12-06:
  keep as designed, document Classic vs remake).
- Finding (rng.md *Nominal clock*): the first in-game counter, T = hour x 312 + sub-tick, is 1248 at **every** 04:00
  price update, so each company's daily price noise lands in the same window every day: a fixed drift per company
  that the original never has. Over one game year the original's share prices run 15-21 % above that while its BIOS
  term is in its lower half (the first 30 real minutes of every hour since start-up) and 6-12 % above in the upper
  half.
- Decision: the default term of a played game is a **nominal clock**: T = low 16 bits of floor(S x 7 / 720),
  S = game ticks since the session started (new game: 0; a loaded game continues the saved S). That is an 18.2 Hz
  BIOS clock at 4 real seconds per game day (72.8 ticks per 7,488 game ticks), the pace noted for the original at
  its default speed in `original/README.md`. It is deterministic, moves the noise window day by day like the original and reproduces its regime
  switch (the 16-bit `abs`) every ~450 game days instead of every 30 real minutes.
- S is saved in `OPENA4.JSON` (`rng.ticks`); a save without it (a vanilla save, an older release) starts at 0, like
  the original after a program start. Pauses (menus, messages) do not advance S, unlike the BIOS clock.
- `game_clock` stays the term of the lock-step tests, the Unicorn oracle and `openA4-cli sim run` (`--rng-clock
  nominal` selects the new one), matching the original patched with `rng-gameclock`; `tweak.real_time_rng` stays the
  real-time option.
- Owner to confirm: the reference pace (72.8 BIOS ticks per game day; the original's real pace depends on CPU and
  speed, 35 to ~3,100 per game day in the DOSBox measurements, rng.md) and continuing S from the save (the original
  restarts its term at every program start).

## Summary: which time source each mode uses (2026-12-06)

| Mode | Time term T of every random number | Reproducible | Saved |
|---|---|---|---|
| **Original game / "Classic" (the DOS program, DOSBox)** | BIOS tick count since start-up (18.2 Hz, real time) | no | not at all (the original saves no clock) |
| **Remake, default** (also with the Classic 640x480 canvas: the canvas is a display option and does not touch the dice) | **nominal clock**: `floor(S x 7 / 720)`, S = game ticks of the session | yes | `OPENA4.JSON` `rng.ticks` (S), next to `rng.state` / `rng.actions` |
| **Remake, rule option `tweak.real_time_rng`** (Gameplay tweaks, "Real-time random") | 18.2 Hz real-time clock, like the original | no | the rest as above |
| **Parity tests, Unicorn oracle, `openA4-cli sim run`** (not a player mode) | `game_clock`: `hour x 312 + sub-tick`; `--rng-clock nominal` selects the nominal clock | yes | n/a |

Effect on share prices: the original's term moves between the daily 04:00 price updates, so each company's daily
price noise lands in a different window every day and averages out. `game_clock` would give every company the same
window every day (a fixed drift); the nominal clock moves the window day by day like the original. Player-facing
explanation: the website page "Random numbers", linked from the stock-market guide.
