# 0019: Lua 5.4 stays the mod language for 1.0 (Lua 5.5 re-check)

- Date: 2026-12-06
- Status: proposed (Claude, release preparation M10; the owner confirms)

## Context

Design decision D9 ([`../design/mod-api.md`](../design/mod-api.md) section 10) chose Lua 5.4 for the mod sandbox and
asked for a re-check of Lua 5.5 before 1.0 (sol2 and vcpkg support). The sandbox depends on more than the public API:
the overlay port `cmake/vcpkg-ports/oa4-lua` compiles Lua as C++, overrides `luai_makeseed`, `l_randomizePivot`,
`luai_numpow` and `lua_number2str` for determinism (mod-api.md 4.1), patches `lstrlib.c`, `lstring.c` and `lvm.c` to
charge pattern matching and string compares to the instruction budget (security review M8.13), and touches internals
in `oa4_lua_det.c` (`G(L)->tmname[TM_MODE]` to switch weak tables off, `L->allowhook`, `luaS_createlngstrobj`). Mods
are budgeted by the count hook (`LUA_MASKCOUNT`), so the number of VM instructions a script needs is part of the game
rules a save depends on.

## State of Lua 5.5 (checked 2026-12-06)

- **Released:** 5.5.0 on 22 Dec 2025, 5.5.1 on 3 Aug 2026. Lua 5.4 is still maintained: 5.4.9 came out on
  25 Aug 2026 (we use 5.4.8).
- **Language changes** (manual section 8.1): `global` is a reserved word (new global declarations; a chunk starts with
  an implicit `global *`); the control variable of a `for` loop is **read-only** (assigning to it is a compile error);
  a `__call` chain is limited to 15 objects; `error(nil)` becomes a string message. Integer `for` loops keep the 5.4
  semantics (no wrap-around, iteration count fixed before the loop); string-to-number coercions remain (the manual
  says they "may be removed in future versions").
- **Library and GC:** `collectgarbage("incremental"/"generational", ...)` no longer sets parameters (new `"param"`),
  major collections run incrementally, arrays are more compact, floats print with as many digits as needed to read them
  back (`tostring(1/3)` changes from 14 to 17 significant digits), `table.create`, `utf8.offset` returns the end too.
- **C API** (section 8.3): `lua_newstate(alloc, ud, seed)` takes the string-hash seed (the `luai_makeseed` override
  moves into our call); `nresults` at most 250; `lua_pushvfstring` reports errors instead of raising them;
  `lua_resetthread` / `lua_setcstacklimit` deprecated; `LUA_GCINC` / `LUA_GCGEN` replaced by `LUA_GCPARAM`; external
  strings change the `TString` layout.
- **sol2:** the last release (3.5.0) supports 5.1-5.4 only. Upstream support is the unmerged pull request
  ThePhD/sol2#1723 (open since July 2025; review asks for the seed and GC-wrapper changes). vcpkg's `sol2` port carries
  a variant of it as `lua-5.5.diff` (version guards and `lua_newstate(..., 0)`), and vcpkg's `lua` port is already at
  5.5.1 (our baseline `bfef7b78`). Our own `oa4-lua` overlay is unaffected: sol2's patch keeps the 5.4 path.

## Impact on OpenA4 if we switched

| Area | Effect |
|---|---|
| Sandbox / C API | small: pass the constant seed to `lua_newstate`; nothing in the sandbox uses the GC options, `lua_resetthread` or `lua_setcstacklimit` (`collectgarbage` is not exposed to mods) |
| Determinism patches | the two source patches and `oa4_lua_det.c` must be re-based on 5.5 internals (`TString` with external strings, the new GC); the weak-table switch-off and `allowhook` have to be re-verified by the existing determinism and security tests |
| Instruction budget | the 5.5 compiler emits other opcode sequences, so the instruction count of the same script changes: budget overruns, the mods' error and suspension counters (save sidecar) and everything a script decides after an overrun would not replay identically from a save made with 5.4. A switch after 1.0 is therefore a save-compatibility break for scripted saves |
| Output | `tostring` of floats changes (more digits): mod messages and any mod data that prints floats differ |
| Mods | scripts that assign to a `for` variable or use `global` as a name stop compiling (lint and `mod check` would need a rule) |
| sol2 | depends on an unreleased upstream change carried as a vcpkg patch; a future sol2 release may differ |
| Gains | lower memory for big tables, incremental major GC (no pauses we notice: mod states are small), `global` declarations for mod authors |

## Decision (proposed)

**Stay on Lua 5.4 for 1.0** (Lua API 1.x is "Lua 5.4"), and update the overlay port from 5.4.8 to **5.4.9** before
the release (bug fixes only; re-check that the two source patches still apply and the scripting tests stay green).

Reasons: 5.4 is maintained; the gains of 5.5 matter little for small mod states; sol2 has no released 5.5 support; the
switch changes instruction counts and float output and breaks some valid 5.4 scripts, so it must not happen silently
between two releases that share saves and mods. A move to 5.5 is planned **after 1.0** as a deliberate step: a new
major Lua API (`oa4.API_MAJOR` 2, since 5.4 scripts can stop compiling), a changelog entry, and scripted saves from
older versions marked "replay may differ"; start it once sol2 releases 5.5 support.

## Consequences

- No change in this branch; D9 stays (a). The overlay bump to 5.4.9 is a separate small change.
- Mod documentation keeps linking the Lua 5.4 manual. The lint (`lua_lint.cpp`) may already warn about assignments to
  loop variables and the name `global` so that mods stay 5.5-ready (optional).
- Re-check when sol2 publishes a release with Lua 5.5 support, or when 5.4 gets its last release.

## Sources

- Lua 5.5 readme ("Changes since Lua 5.4") and manual section 8: <https://www.lua.org/manual/5.5/readme.html>,
  <https://www.lua.org/manual/5.5/manual.html#8>
- Release dates: <https://www.lua.org/news.html>
- sol2 pull request for Lua 5.5: <https://github.com/ThePhD/sol2/pull/1723>; vcpkg `ports/sol2/lua-5.5.diff`
