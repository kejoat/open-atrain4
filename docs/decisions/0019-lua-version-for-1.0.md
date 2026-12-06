# 0019: Lua 5.5 for 1.0

- Date: 2026-12-06
- Status: accepted (the owner asked for Lua 5.5 in 1.0 if it works cleanly, issue #52; the trial port below is clean on
  every compiler)

## Context

Design decision D9 ([`../design/mod-api.md`](../design/mod-api.md) section 10) chose Lua 5.4 for the mod sandbox and
asked for a re-check of Lua 5.5 before 1.0 (sol2 and vcpkg support). A first re-check (this ADR, proposed earlier the
same day) recommended staying on 5.4 because sol2 has no released 5.5 support. The owner then asked for a trial port.

The sandbox depends on more than the public API: the overlay port `cmake/vcpkg-ports/oa4-lua` compiles Lua as C++,
fixes the string-hash seed, the `table.sort` pivot, `luai_numpow` and the printing of NaN/inf for determinism
(mod-api.md 4.1), patches `lstrlib.c`, `lstring.c` and `lvm.c` to charge pattern matching and string compares to the
instruction budget (security review M8.13), and touches internals in `oa4_lua_det.c` (`G(L)->tmname[TM_MODE]` to
switch weak tables off, `L->allowhook`, `luaS_createlngstrobj`). Mods are budgeted by the count hook
(`LUA_MASKCOUNT`), so the number of VM instructions a script needs is part of the game rules.

## State of Lua 5.5 (checked 2026-12-06)

- **Released:** 5.5.0 on 22 Dec 2025, 5.5.1 on 3 Aug 2026. Lua 5.4 is still maintained (5.4.9, 25 Aug 2026).
- **Language** (manual section 8.1): `global` is a reserved word (global declarations); the control variable of a
  `for` loop is read-only; a `__call` chain is limited to 15 objects; `error(nil)` becomes a string message. Integer
  `for` loops keep the 5.4 semantics.
- **Library:** `collectgarbage` takes its GC parameters through the new option `"param"`; floats print with as many
  digits as needed to read them back (`"%.15g"`, else `"%.17g"`); `table.create`; `utf8.offset` also returns the end
  of the character.
- **C API** (section 8.3): `lua_newstate(alloc, ud, seed)`; `nresults` at most 250; `lua_pushvfstring` reports errors;
  `lua_resetthread` and `lua_setcstacklimit` deprecated; `LUA_GCPARAM`; external strings change the `TString` layout.
- **sol2:** the last release (3.5.0) supports 5.1-5.4. Upstream 5.5 support is the open pull request
  ThePhD/sol2#1723 (also the answer in issue ThePhD/sol2#1747); `develop` does not have it either. vcpkg's `sol2`
  port carries a variant of it as `lua-5.5.diff` (version guards, `LUA_ERRGCMM` for 5.5, `lua_newstate(..., 0)` in
  `sol::state`'s allocator constructor), and is in our vcpkg baseline `bfef7b78` (sol2 3.5.0, port version 1).

## The port

- **sol2 base: vcpkg's patched 3.5.0 release, unchanged.** Considered: (a) the vcpkg-patched release: already in our
  baseline, built by vcpkg's CI, the smallest change; the one place that differs from #1723 (seed 0 in
  `sol::state(panic, alloc, ud)`) is never used by us, our states come from `oa4_lua_newstate`; (b) a pinned `develop`
  commit: has no 5.5 support, so it would still need a patch and adds unreleased changes; (c) our own overlay patch:
  would duplicate (a). Chosen: (a). When sol2 releases 5.5 support, the vcpkg port drops its patch and we get it
  with a baseline update.
- **Lua 5.5.1** from lua.org (the same SHA-512 as vcpkg's `lua` port). Changes in `oa4-lua`:
  - the seed is passed to `lua_newstate` by `oa4_lua_newstate` (constant `0x0A4A4A4A`); upstream's random
    `luaL_makeseed` stays and only seeds `math.random` (ui context only), as in 5.4;
  - `l_randomizePivot(L)` takes the state now; still 0;
  - `lua_number2str` no longer exists (5.5 prints floats in `tostringbuffFloat`): the NaN/inf spelling moves into
    the small patch `lobject-float-text.patch` (calls `oa4_lua_nonfinite2str`);
  - `lstrlib-match-steps.patch` and `lvm-compare-bytes.patch` re-based: 5.5 compares long and external strings in
    `luaS_eqstr`, which lost 5.4's "same object" shortcut; the patch adds it back so an identical string is free, as
    in 5.4;
  - **external strings:** 5.5's `luaL_pushresult` hands a grown `luaL_Buffer` over to a new *external* string
    instead of copying it. The sandbox allocator then saw only the string header: results of `string.rep`, `gsub`,
    `format`, `table.concat` and the like escaped the 1 MiB string cap and the per-length budget charge (security
    review M8.13), and the GC did not count their memory, so garbage near the memory cap became a memory abort. The
    trial run showed this as three failing sandbox tests (and one that ran for minutes). The small patch
    `lauxlib-buffer-copy.patch` copies the result into a regular string as 5.4 did; the core creates no other
    external strings (only binary-chunk loading, which the sandbox refuses, and `loadlib.c`, which is not built);
  - `LUA_COMPAT_GLOBAL=0`: `global` is a reserved word as the manual defines the language (upstream's default still
    allows it as a name; the option is announced to go away, mods must not depend on it);
  - weak tables off (`tmname[TM_MODE]` replaced by a long string) and `allowhook` work unchanged in 5.5: the GC still
    finds `__mode` by pointer comparison, and the sandbox tests for both pass.
- **Sandbox:** `table.create` (new) is wrapped and charged per slot like `table.move`; the lint knows `global` as a
  keyword. `collectgarbage`, `lua_resetthread`, `lua_setcstacklimit` and the GC options are not used.
- **Tests** (Windows MSVC debug and ASan, Linux GCC debug and Clang ASan/UBSan): all green. The determinism reference
  (`tests/scripting/data/determinism.expected`) changed only where 5.5 differs by design and is byte-identical on all
  four builds: float printing (`tostring(1/3)` = `0.33333333333333331`, `5e-324` = `4.94065645841247e-324`, 7 of
  38 lines). The instruction count of the script stays 56804, as with 5.4.8; `pairs` order, sorting, string
  formatting, patterns, coroutines and error messages are unchanged too. (Lua does not promise equal instruction
  counts between versions, so other scripts may still differ slightly.) The budget tests are relative and
  unchanged.
- **Saves:** a save stores each mod's suspension and error counters, not instruction counts, so the record format is
  unchanged. No OpenA4 release shipped Lua 5.4; a development save from a 5.4 build loads, only the exact point of a
  later budget overrun can differ.

## Decision

**Lua 5.5 (5.5.1) for 1.0.** The **Lua API stays 1.0** (`oa4.API_MAJOR` 1, `oa4.API_REVISION` 0): no release ever
shipped API 1 with Lua 5.4, so API 1 is defined as Lua 5.5 from the start. A later Lua version that stops valid
scripts from compiling or changes instruction counts needs a new API major (as planned before for 5.4 → 5.5).

Reasons: the owner's wish; the port is small (four short source patches, no sol2 change of our own); 5.5 is the
current line, 5.4 gets bug fixes only; switching after 1.0 would break mods and the replay of scripted saves and need
API 2, switching now costs players nothing; `global` declarations catch typos in mod scripts; determinism is the same
as with 5.4.

## Breaking changes for mod scripts (5.4 → 5.5)

Listed for modders in [`../modding/scripting.md`](../modding/scripting.md#lua-55-what-changed-from-54) and on the
website (getting started):

- assigning to a `for` loop variable is a compile error (`local i = i` first);
- `global` is reserved: no variable or field may be called `global` (`t["global"]` still works); a `global`
  declaration makes every undeclared free name in its block a compile error;
- floats print with up to 17 significant digits (round-trip), so messages that print floats change;
- `error()` / `error(nil)` give the message `<no error object>`;
- new `table.create`; `utf8.offset` returns a second value;
- instruction counts may differ slightly (the reference script needs exactly as many as with 5.4), so a script very
  close to the budget could hit it at another point.

None of the example mods (`examples/mods`), test mods or code blocks in the modding docs used a removed feature
(checked with Lua 5.5's compiler).

## Consequences

- D9 is now (b). `mod check` reports both language changes with the line (it loads the scripts with this Lua).
- The bump to 5.4.9 is not needed.
- Re-check when sol2 releases Lua 5.5 support (then the vcpkg patch goes away with a baseline update) and when
  Lua 5.5.2 comes out (re-base the four patches; run the determinism test on all builds).

## Sources

- Lua 5.5 readme ("Changes since Lua 5.4") and manual section 8: <https://www.lua.org/manual/5.5/readme.html>,
  <https://www.lua.org/manual/5.5/manual.html#8>
- Release dates: <https://www.lua.org/news.html>
- sol2 issue and pull request for Lua 5.5: <https://github.com/ThePhD/sol2/issues/1747>,
  <https://github.com/ThePhD/sol2/pull/1723>; vcpkg `ports/sol2/lua-5.5.diff`
