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
