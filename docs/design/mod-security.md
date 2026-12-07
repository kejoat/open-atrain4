# Mod system security review (M8.13)

Status: review of 2026-12-05 against `main` after M8.11 (`e2e5ee4`), fixes on branch `feat-mod-security`. Scope:
everything a mod package or a foreign save can feed into OpenA4 (design [`mod-api.md`](mod-api.md) sections 4, 8 and
9, roadmap [`../roadmap/m8.md`](../roadmap/m8.md) row M8.13). The roadmap asks for a second review by an independent
review agent before the M8 exit; this document is its input.

## 1. Threat model

### 1.1 Assets

| Asset | Why it matters |
|---|---|
| The player's PC: files, processes, credentials | a mod must never read, write or run anything outside its sandbox |
| The game process: memory safety, availability | a crash or hang loses the running game; memory corruption could become code execution |
| The original game files (`data/editions`) and the player's installation | read-only for the game; mods must not ship copies (copyright, ADR 0009) |
| Saves (original files + `OPENA4.JSON`) | must stay loadable in DOSBox and in OpenA4; a mod must not break them for other mods |
| Determinism of the simulation | replays, `mod check`, save/load equality (design 9.2) |
| The log and the support bundle | must say truthfully what happened (ADR 0003); a mod must not forge lines in it |
| The player's attention | message boxes, windows and dialogs must stay usable |

### 1.2 Attackers

1. **Malicious mod author** (main threat): ships a zip or folder with hand-crafted files and Lua scripts, distributed
   outside any official channel (no index is hosted, D4; a player-configured signed index only pins hashes, P16).
   Controls every byte of the package.
2. **Careless mod author**: same input surface, no intent; produces huge files, catastrophic patterns, endless loops.
3. **Foreign save**: a player loads a save made by someone else (shared on a forum). Controls the original save files
   and `OPENA4.JSON`, including each mod's `storage`, settings, generator state, suspension record and the pending
   hook events, but no code.
4. Out of scope: an attacker who can already write to the player's user folder or game folder (can replace the
   executable anyway), and the original's own files (the player's installation is trusted).

### 1.3 Trust boundaries

```text
 mods/<pkg>.zip|folder ──(package reader: zip_reader, package)──> Package record (paths, sizes, hashes, manifest)
        │                                                               │
        │                     mod.json ──(json_value, manifest)────────>│ ModManifest ──> resolver ──> load order
        │                                                               │
        └─(read_package_file, hash re-checked)──> VFS layer ──┬─ rules/*.json ──(rule_patch)──> RuleSet ──> sim
                                                              ├─ texts/<lang>.json ──(mod_texts)──> A4.FMT, DIAL*, mod texts
                                                              ├─ maps/<f>/map.json + map files ──(mod_maps, map loader)──> new-game list
                                                              ├─ pictures, sprites, palettes, fonts ──(png_decode, replacements)──> renderer
                                                              ├─ sounds ──(wav, flac, replacements)──> audio
                                                              └─ scripts/*.lua ──(Sandbox: Lua 5.5 + sol2)──> LuaModHooks (sim), ModsUi (ui)
                                                                     │ effects (transactional) ──> GameState
                                                                     │ messages, Extras entries, dialogs ──> windows (original font)
                                                                     │ player commands (ui) ──> command layer ──> sim
                                                                     │ oa4.storage ──(storage)──> OPENA4.JSON
                                                                     └ print / oa4.log / errors ──> log file
 foreign save folder ──(save_set, Json, sidecar)──> mod records (storage, settings, rng, suspension), pending events
                                                     ──> LuaModHooks::game_load (push_storage), hook queue
 mod manager window ──> "open mods folder" ──> platform::open_folder (SDL_OpenURL file://)
```

Every arrow that starts at a mod file or a save crosses a trust boundary; the reader on its right side is the
component under review.

### 1.4 Input paths and their guards

| # | Input | Reader | Guards (after this review) |
|---|---|---|---|
| P1 | zip directory and entries | `mods/zip_reader.cpp` (libzip) | entry count before any work, per-file / total / ratio limits, stored+deflate only, no encryption, no symlinks or special files, path rules, case collisions, streamed reads that stop at the declared size, never extracted; entry names escaped in messages |
| P2 | folder packages | `mods/package.cpp` | same path rules, symlinks/junctions/special files rejected, size caps while hashing, hash re-checked on every later read |
| P3 | `mod.json` | `mods/json_value.cpp`, `mods/manifest.cpp` | 1 MiB, strict RFC 8259 parser (UTF-8 validated, depth 64, 500,000 values, duplicate keys rejected in linear time), hand-written schema validator with length limits |
| P4 | rule patches | `mods/rule_patch.cpp` | 4 MiB, same parser, every key/range checked, file all-or-nothing, at most 50 listed problems |
| P5 | texts | `mods/mod_texts.cpp` | 4 MiB, same parser, game-font round trip (rejects control characters), record length checks, at most 50 rejections per file |
| P6 | mod maps | `mods/mod_maps.cpp`, `app/game_data.cpp` | `map.json` 4 MiB, names through the font round trip and 24 characters, reserved `MAPnn`, exact file sizes, `MapData::from_files` validation, original-file guard |
| P7 | PNG art | `content/png_decode.cpp`, `content/replacements.cpp` | signature, CRC per chunk, exactly one IHDR (first), sides ≤ 4096, the caller's expected size or pixel budget checked at the header (before any inflate or allocation), colour types 0/2/3/6 (2/6 HD art only), exactly one PLTE before IDAT, tRNS ≤ palette, exact inflate size with an output buffer that grows with the data, policy checks (size, palette, index range) |
| P8 | WAV / FLAC sounds | `formats/wav.cpp`, `content/flac.cpp` | chunk bounds, PCM 8/16 bit, 1–2 channels; FLAC: CD format, frame CRCs + MD5, decoding stops at 10 minutes + 1 s |
| P9 | Lua scripts | `scripting/sandbox.cpp`, `library.cpp`, `api_bind.cpp`, `lua_hooks.cpp`, `mods_ui.cpp` | one state per mod and context, allowlisted library, text chunks only, mod-local `require`, instruction budget (also charged for C functions, every pattern-matching step, every byte that string and utf8 functions read, every new string and every long-string compare), 64 MiB memory cap, strings ≤ 1 MiB, error policy D5, transactional effects with per-call and per-flush limits, bounded ui queues (≤ 64 player commands per call, ≤ 16 dialogs in a row from `on_close`), specs read without metamethods, window texts cut and cleaned, platform-dependent `string.pack` options refused in the sim context |
| P10 | effects into the sim | `sim/mod_hooks.cpp` | every effect range-checked, transaction all-or-nothing, ≤ 256 effects / 16 emits / 4 messages per call, ≤ 4096 events per flush, ≤ 32 waiting messages, emit depth 8 |
| P11 | texts into the original-font windows | `app/texts.cpp`, `ui/canvas.cpp`, `ui/message.cpp`, `app/windows/mods.cpp` | mod texts pass the font round trip; script strings have control characters replaced and are cut at 4096 bytes; the glyph drawers stop at a control code and at the clip; message boxes wrap to their line count; list names are truncated |
| P12 | `oa4.storage` (both directions) | `scripting/storage.cpp` | write: 64 KiB strings and keys, 1 MiB total, depth 16, no metatables, key count checked before copying; read: size, parser limits, types, depth |
| P13 | `OPENA4.JSON` of a foreign save | `save/save_set.cpp`, `save/json.cpp`, `save/sidecar.cpp` | ≤ 64 MiB or not read, linear-time object parsing, depth 64, ≤ 256 mod records, ≤ 1024 pending events (known event hooks only, names ≤ 128), ≤ 256 unknown keys per object, dropped records quoted short; storage text goes through P12; settings through the manifest's types and ranges |
| P14 | "open mods folder" | `platform/platform.cpp` | path from the game's own configuration, percent-encoded `file://` URL, created if missing, refused unless it is a folder |
| P15 | log output of mods | `core/log.cpp` (`log::untrusted`), sandbox print/log/errors, package and JSON errors | control characters escaped, lines cut (1024 / 4096 bytes) |
| P16 | **removed 2026-12-07 (ADR 0020)**: online mod index (post-1.0, [`mod-index.md`](mod-index.md)): `index.json`, its signature, downloaded packages | `mods/minisign.cpp`, `mods/mod_index.cpp`, `mods/index_client.cpp`, `mods/https_fetcher.cpp` | only on the player's click; HTTPS only (libcurl, TLS verified, size caps, timeouts); minisign signature (libsodium) checked before the index is parsed; rollback per signing key (outside the cache) and per URL, required expiry (≤ 366 days), optional `url:` binding in the signed trusted comment; package size + SHA-256 pinned by the index, then the full package path P1; `file://` packages only in a `file://` index; fuzz target `fuzz_mod_index` |

## 2. Review

Each path of 1.4 was read line by line against the checklist below, then attacked with regression tests (section 4)
and fuzzers (section 5).

Checklist per reader: bounds of every index and length; integer overflow in size arithmetic; work and memory per
input byte (amplification) and per call (C functions the count hook cannot see); recursion depth (C stack); data that
leaves the reader (messages, logs, windows, saves) and what it may contain; what an error leaves behind (partial
state); whether a limit is deterministic (sim context).

### 2.1 Findings

Severity: **High** = memory safety or a hang/crash that a single crafted file or script causes reliably; **Medium** =
resource exhaustion or a guard bypass with noticeable impact; **Low** = hardening, integrity of logs, cosmetic.

| # | Sev. | Path | Finding | Fix |
|---|---|---|---|---|
| F1 | High | P7 | A PNG with two `PLTE` chunks grew the palette past 256 entries; `check_indexed` then indexed the 256-entry original palette with entries 256..511 (out-of-bounds read, triggered by a cosmetic replacement file). | `decode_png` accepts exactly one PLTE before the image data and a tRNS no longer than the palette; `check_indexed` keeps a guard. Tests: `content_security_test.cpp`. |
| F2 | High | P9 | Lua pattern matching (`string.find/match/gmatch/gsub`) runs inside one C call: backtracking (`string.rep('a*', 30)..'b'`), `%b` scans, back-references and plain `find` with a long needle did work far beyond the instruction budget, so one line froze the game indefinitely. The wrapper only charged the subject length (the old code said so). | `lstrlib.c` patch in the Lua port (`cmake/vcpkg-ports/oa4-lua/lstrlib-match-steps.patch`, port-version 1): every match step, scanned character and compared byte is reported through `oa4_lua_set_step_function`; the sandbox charges them like instructions (deterministic: the counts depend only on pattern and subject). Tests: escape suite "pattern matching is charged". |
| F14 | High | P9 | C stack: Lua allows 200 nested C calls, but on Windows the main thread has a 1 MiB stack. `local function f() return select(2, pcall(f)) end f()` (each `pcall` level costs eight C++ frames with a `try` block) overflowed it in debug and ASan builds and killed the game instead of raising "C stack overflow". Found by the new escape test. | All executables link with an 8 MiB main-thread stack on Windows (`cmake/OpenA4Options.cmake`, as Linux and macOS already have); the escape suite runs every recursion path through C. |
| F3 | High | P10 | Emit fan-out: the budget is per handler call, so a handler emitting k events at each of the 8 allowed depths ran k^8 handler calls in one flush (game hang, reproduced on every load). | ≤ 16 emits and ≤ 256 effects per call, ≤ 4096 events per flush (later emits dropped deterministically, one ERROR per flush). Test: `mod_hooks_test.cpp` "emit fan-out". |
| F4 | Medium | P8 | FLAC "bomb": constant subframes describe minutes of samples in a few bytes; the decoder appended without a limit before the 10-minute check (gigabytes from a small file). | `decode_flac(bytes, max_frames)` aborts at the cap; replacements pass 601 s. Test: `content_security_test.cpp`. |
| F5 | Medium | P3–P6, P12 | JSON parser: duplicate-key check was linear per key (quadratic objects: 100,000 keys = minutes) and there was no value cap (≈ 100 bytes per value: a 128 MiB rule file of `[0,0,...]` = gigabytes). Rule, text and map files had only the 128 MiB per-file limit. | Hash-set duplicate check from 16 keys on, ≤ 500,000 values per document, data files ≤ 4 MiB. Tests: `mods_security_test.cpp`. |
| F6 | Medium | P13 | Foreign save: `Json::set` searched keys linearly (quadratic sidecar objects), the file size was unbounded, and mod records, pending events and unknown keys were unbounded (each pending event runs every subscribed handler at the next flush). | Linear-time object parsing, ≤ 64 MiB file, ≤ 256 records, ≤ 1024 events, names ≤ 128, ≤ 256 unknown keys, short quotes in problems. Tests: `sidecar_security_test.cpp`. |
| F7 | Medium | P9, P11 | Host-side queues outside the Lua memory cap: `oa4.ui.message`, `extras_entry`, `dialog` and the effect list had no count limits; `format_text("%1%1...", long)` and `arg_text` copied unbounded strings (gigabytes of C++ memory from a 64 MiB state); dialog lists were walked before their size was checked; message effects could fill the player's screen with boxes. | ≤ 32 waiting ui messages, 16 Extras entries and 4 open dialogs per mod, list sizes checked first, ids ≤ 32, texts ≤ 4096 bytes (`kMaxTextBytes`), effects refused at the 257th push, ≤ 4 message effects per call and ≤ 32 waiting. Tests: `scripting_security_test.cpp`, `mod_hooks_test.cpp`. |
| F8 | Medium | P9 | Missing-text fallback `"[key]"` used the whole key (any length) and remembered every key in a set for one WARN each (unbounded growth with generated keys). | Keys ≤ 64 characters (as `oa4.messages.show`), ≤ 256 remembered warnings. |
| F9 | Low | P12 | Storage writer copied string keys (up to 64 MiB) and all keys of a table before its size check, then escaped them up to 6 times longer. | Key length checked first, key count checked during the walk. Test: `scripting_security_test.cpp`. |
| F10 | Low | P1, P2, P3, P9, P15 | Log and message injection: zip entry names, folder names, JSON error excerpts, Lua error messages, `print` and `oa4.log` text reached the log (and the mods window) with raw control characters (forged log lines, terminal escapes) and without length limits (`error(string.rep('x', 1e8))`). | `printable_path` for package paths, escaped bytes in JSON errors, `log::untrusted` (control characters as `\xNN`, cut at a UTF-8 boundary) for script errors (1024 bytes), print/log (4096) and mod messages. Tests: `mods_security_test.cpp`, escape suite, `scripting_security_test.cpp`. |
| F11 | Low | P4, P5 | A rule or texts file with thousands of bad entries wrote thousands of WARN lines. | ≤ 50 problems listed per file, then one summary line. |
| F12 | Low | P11 | Glyph drawers walked the whole string even past the clip (pen position `int32` could overflow for strings beyond 268 M characters). | `draw_text16/8` stop at the text clip. |
| F13 | Low | P14 | "Open mods folder" passed the configured path to `SDL_OpenURL` without checking it; had it been a file, the system would have opened it with its program. The path is not mod-controlled. | Creates the folder if missing and opens only a folder. |

Checked and found sound (no change): zip path rules and case collisions, ratio checks, lying headers (read stops
at the declared size), symlink and special-file detection (zip and folder), original-file guard by content hash
(renamed copies too, also in mod maps), hash re-check on every VFS read (time-of-check/time-of-use between scan and
read cannot change content), manifest validator limits, semver parsing (≤ 9 digits), resolver (cycles are errors,
deterministic order), `require` (mod-local, text only, name allowlist, cycle detection), binary chunks refused,
`load`/`dofile`/`string.dump`/`debug`/`io`/`os`/`package` absent, hidden string and userdata metatables, `__gc` and
weak tables refused or inert, budget re-armed on every instruction after an abort (pcall, xpcall handlers, coroutines),
memory cap with emergency-GC retry, error objects turned into text without metamethods, sol2 bindings with range-checked
conversions, storage reader (types, depth, prefixes), WAV chunk bounds, PNG CRC/inflate exactness, message box wrap
limits, mod texts (control characters fail the font round trip), the mods window (names truncated, details wrapped).
The original font drawers treat every byte below 0x20 as the end of the string, so control characters can cut a text
but never select glyphs, colours or positions.

### 2.2 Lua escape suite

`tests/scripting/sandbox_escape_test.cpp` was re-run on Windows (MSVC debug, ASan) and extended with:

- pattern backtracking, `%b` and back-reference scans and plain `find`, also inside `pcall` loops (F2);
- `string.format` with `%n`, three-digit widths and precisions, length modifiers (Lua refuses all of them);
- error objects with endless `__tostring`, `__index` and `__concat` (never called by the host), a 1 MB error message
  and one with a newline (cut and escaped, F10);
- deep recursion: plain Lua, through `tostring`/`__tostring`, `__index`, `gsub` callbacks, `pcall`, coroutines and
  nested `table.sort`: always a Lua error ("stack overflow" / "C stack overflow"), no crash, also with the 1 MiB main
  thread stack of Windows debug builds;
- a walk over every table reachable from `_G` for `load`, `loadstring`, `dofile`, `debug`, `io`, `os`, `package`,
  `collectgarbage`, `dump`; `_ENV` replacement; a required module's environment;
- a coroutine created in one call and resumed in a later one stays budgeted.

## 3. Fixes (summary)

Code: `content/png_decode.cpp`, `content/flac.{hpp,cpp}`, `content/replacements.cpp`, `mods/json_value.{hpp,cpp}`,
`mods/rule_patch.cpp`, `mods/mod_texts.cpp`, `mods/mod_maps.cpp`, `mods/zip_reader.{hpp,cpp}`, `mods/package.cpp`,
`sim/mod_hooks.{hpp,cpp}`, `scripting/{sandbox,library,api_bind,mods_ui,mod_info,lua_hooks,storage}.cpp`,
`save/json.{hpp,cpp}`, `save/sidecar.{hpp,cpp}`, `save/save_set.cpp`, `core/log.{hpp,cpp}` (`log::untrusted`),
`ui/canvas.cpp`, `platform/platform.cpp`, `app/game_app.cpp` (mod message log line), the Lua port
(`lstrlib-match-steps.patch`, `oa4_lua.h`, `oa4_lua_user.h`, `oa4_lua_det.c`). Player-facing limits are documented in
[`../modding/scripting.md`](../modding/scripting.md), [`../modding/packages.md`](../modding/packages.md) and
[`../modding/assets.md`](../modding/assets.md).

Regression tests: `tests/content/content_security_test.cpp`, `tests/mods/mods_security_test.cpp`,
`tests/scripting/scripting_security_test.cpp`, `tests/save/sidecar_security_test.cpp`, new cases in
`tests/scripting/sandbox_escape_test.cpp` and `tests/sim/mod_hooks_test.cpp` (all tagged `[security]` or
`[escape]`).

## 4. Fuzzing

Targets (`tests/CMakeLists.txt`, `-DOPENA4_BUILD_FUZZERS=ON`, clang with `-fsanitize=fuzzer,address,undefined`):

| Target | Input | Invariants |
|---|---|---|
| `fuzz_manifest` (M8.4) | `mod.json` text | a manifest exists exactly when there are no errors |
| `fuzz_zip_package` (M8.4) | zip bytes | accepted packages respect every limit and path rule and have a hash |
| `fuzz_png` (new) | PNG bytes | accepted: pixels = width × height (indexed) or RGBA = 4 × width × height (true colour), palette ≤ 256, alpha ≤ palette; a pixel budget and the decoded size as expectation accept exactly when they fit (R7) |
| `fuzz_wav` (new) | WAV bytes | accepted: 1–2 channels, a sample rate, whole frames |
| `fuzz_sidecar` (new) | `OPENA4.JSON` text | accepted: list bounds hold; what it writes reads back to the same mod records |
| `fuzz_storage` (new) | storage text | accepted text comes back canonical and stable on a second round trip |
| `fuzz_lua_lint` (M8.16) | Lua source | findings in source order with valid lines, one per rule and line; sim and ui context |
| `fuzz_mux` (MUX videos) | MUX bytes | no crash; an accepted file decodes every frame or throws `FormatError`, the picture keeps its size |
| `fuzz_flic` (news animations) | FLI/FLC bytes | no crash; every frame record applied with both chunk sets, the canvas keeps its size |
| `fuzz_mod_index` (D4) | `index.json` and minisign files | no crash in the index and signature-file parsers |
| `fuzz_editor_commands` (M9.12) | editor command sequences on the blank template | every editor invariant holds (`tests/editor/command_fuzz.hpp`) |

Local runs (WSL Ubuntu, clang 21.1.8, RelWithDebInfo + ASan/UBSan, 2026-12-05): section 4.1. The full project needs
SDL3 and ImGui; for the runs only the modules the targets use were built (same sources and flags).

### 4.1 Runs

Six targets in parallel, 300 s each, seeded with small synthetic inputs (the manifest samples of
`tests/mods/manifests`, two zips, three PNGs, two WAVs, one sidecar, two storage texts), `-max_len=65536 -timeout=10
-rss_limit_mb=2560`, the modules instrumented with `-fsanitize=fuzzer-no-link` (a first 240 s run without it reached
only the targets' own files and is not counted):

| Target | Executions | exec/s | Coverage (edges / features) | Corpus | Peak RSS | Result |
|---|---|---|---|---|---|---|
| `fuzz_manifest` | 1,164,674 | 3,869 | 1767 / 6562 | 1108 inputs | 457 MB | no finding |
| `fuzz_zip_package` | 13,006,999 | 43,212 | 1353 / 2803 | 80 inputs | 406 MB | no finding |
| `fuzz_png` | 9,840,911 | 32,694 | 299 / 565 | 83 inputs | 565 MB | no finding |
| `fuzz_wav` | 8,832,463 | 29,343 | 128 / 241 | 75 inputs | 495 MB | no finding |
| `fuzz_sidecar` | 1,059,188 | 3,518 | 1270 / 5184 | 647 inputs | 475 MB | no finding |
| `fuzz_storage` | 1,062,101 | 3,528 | 1064 / 3983 | 844 inputs | 480 MB | no finding |

No crash, leak, sanitizer report, timeout or invariant violation. The PNG fix (F1) was found by review, not by
`fuzz_png`: the out-of-bounds read sat in the replacement check, which the target does not call; its invariant
(palette ≤ 256) now guards the decoder. Corpora and artifacts stay local (`local/tmp`), as they are generated data.

**Smoke runs in CI (M8.16):** every target is also a ctest `fuzz-smoke.<target>` (label `fuzz-smoke`): 5 s with
`-seed=1`, seeded from the repository's samples (manifests, sample and test mod scripts), new inputs only in the build
tree. The `linux-clang-sanitize` preset turns them on (`OPENA4_BUILD_FUZZERS`, `OPENA4_FUZZERS_REQUIRED`: no silent
skip when libFuzzer is missing) with light module coverage (`OPENA4_FUZZ_MODULE_COVERAGE=light`: edge counters only,
so the unit tests of that build stay fast; `full` = `-fsanitize=fuzzer-no-link` for long campaigns), so they run in
the CI job of every code change. They catch regressions that crash on the seeds or on their first mutations; finding
new bugs stays the job of long local runs like those above.

## 5. Residual risks

| Risk | Why it stays | Mitigation / follow-up |
|---|---|---|
| CPU per tick: the budget is per call (10 M instructions), not per tick; a mod with handlers or filters on frequent hooks can make every tick slow (up to budget × calls), without ever being suspended. | A per-tick aggregate budget needs a design decision (what to suspend, determinism across save/load). | "Slow mod" timing in the log (ADR 0003); owner decision for a per-tick budget before 1.0. |
| Single VM instructions that touch long strings still do O(length) work: hashing a new long string (once per string object, which was charged when it was made) and the growth of a C buffer (`table.concat`, `string.rep`, `string.pack`) up to the memory cap before a result longer than 1 MiB is refused. | Lua's internals; the buffer is not a string until it is finished. | Bounded: ≤ 1 MiB per string; creation and compares are charged (re-review R1, section 6); the buffer is bounded by the 64 MiB cap and charged by its pieces. |
| Pointer-based values: `tostring` of tables/functions and `string.format('%p')` show addresses (ASLR information to scripts) and `pairs` over table keys runs in address order. | Upstream Lua behaviour; documented for authors (scripting.md "Writing deterministic scripts"). | Scripts cannot use addresses for anything; a mod that relies on them only desyncs itself. |
| Lua and libzip, zlib and libFLAC are C code parsing untrusted input. | Third-party; pinned versions through vcpkg. | Fuzzers above cover our use; update the ports with upstream security releases. |
| A mod can still show up to 32 message boxes and 4 dialogs at a time, emit 4096 events per flush and write WARN/ERROR lines on every failing call until it is suspended (3 errors, D5). | Legitimate mods need these channels. | The limits keep it bounded; suspension stops a failing mod; the player can disable it in the mod manager. |
| Mod maps: a package may have many map folders; each map file is read whole (≤ 128 MiB per file, 512 MiB per package) and every read of a zip file re-opens and re-checks the zip directory (O(entries) per read). | Map files are validated by exact size only after reading. | Bounded by the package limits; a cap on map folders per mod and a cached zip directory are possible follow-ups. |
| Foreign saves: mod `settings` and `storage` of a save are applied to the installed mod (types and ranges checked). A save can make a mod behave as any of its valid states allow. | By design (the save is the game). | The load dialog lists missing and changed mods. |

## 6. Re-review

An independent review agent repeated sections 1.4 and 2 on 2026-12-06 against `feat-mod-dialogs` (with the mod
index of `feat-mod-index`): 0 Critical, 1 High, 1 Medium, 10 Low, 6 Info; no sandbox escape and no memory-safety
bug. Its proof-of-concept inputs stay local; each fixed finding has a small synthetic regression test (tags
`[security]` / `[escape]`). Fixes of this branch (`fix-mod-security-a`):

| # | Sev. | Path | Finding | Fix |
|---|---|---|---|---|
| R1 | High | P9 | The utf8 library was opened unwrapped and only `rep` and the pattern functions were charged: `utf8.len` (or `codepoint`, `offset`, `string.byte`, `upper`, `sub`, `format('%s')`, `print`, ...) on a 24 MiB string in a loop ran one C call per instruction and froze the game for hours. Comparing two equal long strings did the same inside the VM. | Every string is at most `Limits::max_string` (1 MiB) long: the allocator refuses longer ones (memory abort, the message names the limit). Every new string of 1 KiB or more is charged 1 instruction per 16 bytes in the allocator (covers concatenation and all string results; the string header size is measured at setup, so the charge is the same on every platform; shorter strings are free because host libraries such as sol2 create type-name strings whose length depends on the compiler, which made the count differ under Clang, fixed in batch 14). `utf8.len/codepoint/offset`, the `utf8.codes` iterator, `string.byte` and `string.unpack` ('z') are charged for the bytes they read before they run. Long-string `==`, `<` and table-key compares report their bytes through a second Lua patch (`lvm-compare-bytes.patch`, port-version 2); compares of 1 KiB or more are charged (shorter ones include sol2's registry lookups by type name). Tests: escape suite "string and utf8 functions are charged by length", "a string longer than max_string". |
| R2 | Medium | P9 | A ui script could submit unlimited player commands (300,000 from one main chunk), each queued for the next tick and logged at INFO. | ≤ 64 commands per ui call (the 65th is a Lua error), ≤ 256 mod commands per tick in the game's sink (one WARN per tick when it drops), mod commands logged at DEBUG. Test: `scripting_security_test.cpp`. |
| R3 | Low | P9, P11 | `oa4.ui.dialog` read the spec through `__index`/`__len`, so a script could open dialogs while the first was not yet counted (150 instead of 4); a mod could answer every close with a new dialog and keep the player in its dialogs. | Specs read with raw access, the limit checked again right before the insert; ≤ 16 dialogs in a row from `on_close` (then a Lua error; three errors suspend the mod, and the player can disable it in the mod manager). Decided by Claude, pending owner review: a Lua error instead of an extra "disable this mod?" prompt. |
| R4 | Low | P4, P5, P15 | Rule keys and text keys/values reached the log and the `mod check` report with raw control characters (forged log lines). | `log::untrusted` for keys (128 bytes) and quoted texts in rule-patch problems and text rejections. Test: `mods_security_test.cpp`. |
| R5 | Low | P9 | `string.pack/unpack/packsize` with `l`, `L`, `T` or a bare `!` gave different results on Windows and Linux in the deterministic sim context. | Refused in the sim context (sized options work); lint rule `sim-pack`. |
| R6 | Low | `mod check` | The lint was quadratic on crafted files (a table constructor with many `key = value` pairs, deep nesting, function headers without parentheses, many findings). | One forward pass with a bracket stack, counters for shadowing, a (rule, line) set for de-duplication, ≤ 1 MiB of source and ≤ 500 findings per file (lint rule `check-limit`). |
| R11 | Low | support bundle | The bundle did not say that it holds personal data. | The window, `scripting.md` and `crash.hpp` say it: paths in the logs can show the user name, the logs name the mod index address the player set, crash dumps (`.dmp`) hold game memory; the text files of the bundle (logs, reports, manifest) write the home folder as `~`. |
| I3 | Info | P1, P2 | `Package::label()` and the installed-mods list of the support bundle printed package names unescaped. | `printable_location` / `printable_path`. |
| I4 | Info | P1, P2 | `CONIN$` and `CONOUT$` were missing from the device names. | Added. |

The other findings are fixed on their own branches: R7, R12 (PNG) on `fix-mod-security-png`; R8–R10, I1, I2, I5 (mod
index) on `fix-mod-security-index`. I6 (address-dependent Lua values) is the residual risk of section 5.

### 6.1 Follow-up fixes: PNG decoder (re-review M8.13, R7 and R12)

Decided by Claude (owner asleep, 2026-12-06), pending owner review.

| # | Sev. | Path | Finding | Fix |
|---|---|---|---|---|
| R7 | Medium | P7 | `decode_png` allocated `(row bytes + 1) × height` for the inflate and `width × height × 4` for RGBA from the header alone, before any caller compared the size: a 4096 × 4096 RGBA header with a few bytes of data cost 64 MiB, a valid 65 KB all-transparent file 128 MiB, per replacement file (HD art was decoded before its size was compared with original × *k*). | `decode_png(bytes, what, PngExpect)`: every caller passes the expected size (pictures, sprites, fonts, HD art = original × *k*) or a pixel budget (palettes 1 M pixels, `mod validate` 640 × 480 × *k*²), checked at the IHDR before anything is inflated; the inflate buffer now grows with the data actually produced (64 KiB, doubling). Tests: `content_security_test.cpp` "expected size and pixel budget", `art_check_test.cpp` "pixel budget". |
| R12 | Low | P7 | A second `IHDR` replaced width, height, depth and colour type after `PLTE` / `tRNS` had been checked against the first. | A second `IHDR` is refused. Test: `content_security_test.cpp` "second IHDR". |

`fuzz_png` now also checks true-colour images (its old invariant would have trapped on every accepted RGB/RGBA file)
and that the budget and the expected size decide acceptance exactly; it decodes with its own 1 M pixel budget (a
valid 4096 × 4096 RGBA seed took over 10 s per run under the sanitizers). Local run 2026-12-06 (WSL, clang 21,
ASan/UBSan, seeded with the three review PoC files): 3.09 million inputs in 120 s, no finding.

### 6.2 Follow-up fixes: online mod index (re-review M8.13, R8–R10, I1, I2, I5)

Decided by Claude (owner asleep, 2026-12-06), pending owner review.

| # | Sev. | Path | Finding | Fix |
|---|---|---|---|---|
| R8 | Medium | P16 | An install deleted every other zip of the same id, also a newer version the player had copied in, without saying so. | Only zips with a lower version are deleted, each read again first; equal or newer ones stay (`InstallResult::kept`). The UPDATE details name the zips that will go, the status line what went and what stayed. Tests: `mod_index_test.cpp` "removes only older zips", `mod_index_page_test.cpp` "names the older zips". |
| R9 | Medium | P16 | No freeze protection by default (`expires` optional), and the rollback state lived in the cache per URL: a new address or a deleted cache folder accepted an older signed index again. | `expires` is required and at most 366 days after `generated` (CLI: default 30 days, refuses > 365). The highest sequence and its SHA-256 are kept per signing key in `<user data>/mod-index-keys.json`, outside the cache; a cached index older than that is refused on load. Tests: "every index expires", "rollback state is kept per signing key". |
| R10 | Medium | P16 | Closing the Online page waited for work that could not be cancelled (`FileFetcher` ignored the flag, the package reader and the install steps had none) and every job rescanned the whole mods folder. | `FileFetcher` checks the flag per 64 KiB chunk, `PackageOptions::cancel` stops the package reader between zip entries, the install checks it between steps; no scan after a check, the install uses the page's catalog and `update_catalog`. Test: "index work stops when it is cancelled". |
| I1 | Low | P16 | An index signed for one channel could be served as another channel of the same key. | Optional `url:<address>` field in the signed trusted comment, checked when present (also from the cache). Test: "a url: field … binds the index". |
| I2 | Low | P16 | An unreadable cached `index.json` silently passed the equal-sequence comparison. | Explicit "no cache" branch with a log line; the key state still compares the bytes. Test: "unreadable cached copy". |
| I5 | Low | P16 | A pasted key or address was taken without showing what it was. | The key field shows `ID <key id>`; a new key is confirmed with its id and a warning, a new address with a warning. Test: "a new key or address is named". |
