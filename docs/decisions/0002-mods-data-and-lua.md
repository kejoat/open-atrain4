# 0002: Mods = rule options + data mods + sandboxed Lua, from the start

- Date: 2026-12-04
- Status: accepted (owner)

## Context

The remake must be pure vanilla by default, but players (and the owner's own tweaks such as "bank always open",
"no tax", "monthly payment") should be able to change rules, graphics, texts and maps, managed in an in-game mod
browser. Native code plugins (DLLs) cannot be sandboxed in any language: they run with the full rights of the game
and could also break the exact simulation.

## Decision

1. **Rule options** (built in, own in-game menu): the owner's tweaks as individually selectable options, all off by
   default, chosen per new game, stored in the save and marked as "modified rules".
2. **Data mods**: folder or zip in `mods/` with a `mod.json` manifest (id, semver version, author, description,
   license, supported editions, dependencies, conflicts, load order hints). Rule values are patched against a
   published, validated schema; graphics, sounds, texts and maps can be added or replaced. Mods must not contain
   original game files.
3. **Lua scripts**: Lua 5.4 (5.5 since ADR [0019](0019-lua-version-for-1.0.md)) embedded via sol2, planned in the architecture from the start. Scripts run in a sandbox:
   only the API the game offers, no file/network/OS access, integer-only helpers, an instruction budget per call, and
   only at defined hook points (e.g. month start, tax calculation, vehicle arrival). Vanilla has no hooks active.
4. **Never** native code plugins.

The mod browser shows installed mods, status, details (what changes), enable/disable, load order and validation
errors. Changes apply at the next new game or load. With no options and no mods the effective rules must equal the
original's (automated hash test). Player documentation lives in `docs/modding/`.

## Consequences

The simulation exposes rules as data and offers explicit hook points instead of letting mods reach internals. The
Lua API is versioned; scripts are deterministic so saves and replays stay reproducible.
