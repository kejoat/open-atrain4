# 0009: Fidelity, clean-room rule and published reverse-engineering facts

- Date: 2026-12-04
- Status: accepted (owner)

## Fidelity

In vanilla mode (no options, no mods) the remake behaves exactly like the original: bit-exact simulation, identical
UI at Classic 640×480. Deviations exist only behind options or are listed in `docs/deviations.md`. Reference edition:
the German CD; other editions follow (see 0004).

## Clean-room rule

- Decompiler and disassembler output (Ghidra pseudo-C, listings, memory dumps, extracted tables) is derived from
  Artdink's copyrighted code. It may be produced and used **locally** (`local/`, git-ignored) as much as needed, but is
  **never committed or published**.
- Work order: reverse engineering → a behaviour description in our own words (`docs/spec/`, public) → remake code
  written from that description → comparison test against the original. Remake code is never pasted or mechanically
  translated from decompiler output.

## Published reverse-engineering facts

Public docs may contain facts needed to understand and verify the game: addresses/offsets in the original EXE and
memory (e.g. "cash at DGROUP 0x1178, tax routine at image offset 0x4335"), names we gave to functions and variables
(`docs/re/labels.csv`: address, name, comment), file-format and struct layouts, formulas, short hex excerpts, and
hashes of test results. No code listings, no game data.
