# Remake plan (proposal)

Status: **2026-12-04: all planning decisions taken** (`docs/decisions/` 0001-0014; 0015 from work package M2.7; 0016 website; 0017 license). Accepted decisions move to
`docs/decisions/` (one file each) and this page is updated.

Goal: a modern reimplementation for **Windows and Linux** (macOS optional) of *A IV Network$* (A-Train IV international, 1995) that is **identical to the DOS
original** in look, UI, rules and behaviour, runs on the player's own original game data (nothing is shipped; an installer imports it once from CD, image or folder), and adds
widescreen/scaling, an in-game mod system with optional rule changes, and a map editor.

## 1. Language and technology

**Decided (ADR [0001](decisions/0001-language-cpp.md)): C++20 + SDL3, CMake + vcpkg, no game engine, own software
renderer.** Libraries: SDL3, Lua 5.4 + sol2, spdlog + cpptrace, Catch2, Dear ImGui (editor/debug tools only).

Why no engine (Godot, Unity): an engine brings float transforms, its own UI scaling and timing; a pixel-exact 640×480
replica is easiest when we draw exactly like the original did: sprites into an 8-bit indexed framebuffer with a
256-colour palette. SDL3 only provides window, input, audio device and the final GPU scaling.

Why C++ (owner's choice): small native executable, no garbage collector, long-term stability, same stack as
OpenTTD/OpenRCT2/OpenLoco, best Lua integration (sol2). The planning review had recommended C#/.NET because AI-written
C++ can contain silent memory/undefined-behaviour bugs; this is countered by a mandatory safety net: modern C++ without
raw ownership, fixed-width integers with explicit wrap-around helpers, no floats in the simulation, warnings as errors,
clang-tidy, and every test also running under AddressSanitizer + UndefinedBehaviorSanitizer. The comparison tests
against the original (section 6) catch any remaining silent miscalculation.

Precedents: OpenTTD, OpenRCT2, OpenLoco (C++, run on original data, replay/desync tooling), OpenRA (data rules + Lua,
in-game mod chooser), OpenXcom (rule files + mods folder).

## 2. Architecture

Strictly layered CMake library targets; lower layers never link higher ones (checked in CI):

| Module | Role |
|---|---|
| `Core` | fixed-width math, port of the original random number generator, hashing, logging interfaces |
| `Formats` | pure readers/writers for every original format (images, palettes, fonts, maps/saves, CD image) |
| `Sim` | the game: plain-data state mirroring the original layout, rules, commands, fixed tick in the original's order; no I/O, no clock, no floats |
| `Content` | importer (CD drive, CD image or folder → finished installation, ADR [0004](decisions/0004-installer-and-data-import.md)), edition detection by file hashes, virtual file system over the imported data with mod overlays |
| `Render` | indexed framebuffer, palette (incl. palette animation), isometric renderer, text |
| `UI` | small widget toolkit drawing the original bitmaps at the original coordinates, one file per screen |
| `Audio` | speech/sound (VOC), CD audio read directly from the image |
| `Mods` | manifests, validation, load order, rule patches |
| `Editor` | map editor mode in the same executable |
| `Platform.Sdl` | the only place that talks to SDL3 (`src/platform`: window, events, raw mouse, audio device, frame pacing, presentation via SDL_Renderer + ImGui backends, ADR 0015) |
| `App`, `Headless` | the game executable; a command-line tool for tests, dumps and comparisons (`openA4-cli`); tools such as the asset viewer (`openA4-viewer`, `src/viewer`) sit at the same level |

Key principles: every player action is a recorded **command** (gives replays, undo in the editor, and comparisons);
every number a mod or option may change lives in a **rule set** whose vanilla values come from the player's own EXE;
original save and map files are read **and written** in the original format, remake-only data goes into a small sidecar
file (`OPENA4.JSON`) next to it.

## 3. Widescreen and scaling

The original is 640×480 with square pixels, so no aspect correction is needed.

- **Default (ADR [0007](decisions/0007-display-and-input.md)):** the monitor's resolution and aspect ratio,
  whole-number zoom `k = max(1, floor(screen height / 540))` (1080p → 2, 1440p → 2, 2160p → 4), logical canvas =
  screen / k. Pixels stay sharp; on 16:9 and wider the map shows more in both directions. Aspect ratio (e.g. 4:3),
  resolution and zoom are adjustable.
- **UI is never stretched:** the top bar keeps the title left, centres the System button and puts the date right, the bottom
  button bar is centred,
  windows and dialogs open in a centred 640×480 area, gaps are filled by repeating the original bar background.
- **Classic** (exactly 640×480, used by the comparison tests) and **Fit** (smooth scaling like a DOSBox window) are options.
- Must be checked early: whether the original simulates or animates only what is visible. If so, widescreen would
  change the game, and the remake keeps a vanilla-exact mode.

## 4. Mods, options and vanilla

1. **Rule options (built in):** an own in-game menu with the owner's tweaks as individually selectable options:
   bank/stock exchange always open, no tax, monthly payment, cash floor, later e.g. higher loan limit. All **off by
   default**, chosen per new game, stored in the save and shown as "modified rules".
2. **Data mods:** a folder or zip in `mods/` with a `mod.json` manifest (id, version, author, dependencies,
   conflicts). Mods can change rule values (validated against a published schema), replace graphics/sounds/texts and
   add maps. Mods may never contain original game files (the validator checks known file hashes).
3. **Lua script mods** (ADR [0002](decisions/0002-mods-data-and-lua.md)), planned from the start: Lua 5.4 via sol2 in a
   sandbox (only the game's API, no file/network access, instruction budget), called only at defined hook points
   (month start, tax calculation, vehicle arrival, ...). Native code plugins are never supported.

**Mod browser** in the original's style: list with status, details (what a mod changes), enable/disable, load order,
"open mods folder", validation errors shown instead of crashes. Changes apply at the next new game or load.
**Vanilla guarantee:** with no options and no mods the effective rules equal the original's; an automated test checks
this by hash. Player documentation goes to `docs/modding/`.

## 5. Logging, error handling, crash reports

ADR [0003](decisions/0003-logging-and-crash-reports.md): levels TRACE..FATAL (release INFO, development DEBUG),
per-module levels changeable without rebuild (config, command line, in-game diagnostics menu); every line carries the
function and file:line; errors always log the values involved; RAII scopes record the active functions and key values
so a crash report shows where it happened and with which data; a crash handler writes stack trace, scopes, the last log
lines and a game-state summary (plus a minidump on Windows); a "support bundle" zips logs and config for bug reports.

## 5b. Map editor

A mode of the game executable that reuses renderer and UI and edits a map through editor commands (undo/redo for
free). It saves original-format map folders that also load in the original game. It requires all map files to be
decoded first (milestone M9).

## 6. Proving "identical"

1. **Format round-trips:** read and write every map, save and image byte-identically.
2. **Routine comparisons (Unicorn x86 emulator):** each ported routine (e.g. the tax calculation) is run against the
   original machine code with thousands of random inputs. No GUI needed, many tests in parallel.
3. **Lock-step comparison with DOSBox:** a small optional EXE patch ("tick gate") lets the original advance one
   simulation step at a time under script control; after each step the state is compared with the remake.
4. **Save comparison:** both games save after the same steps; the files must be equal.
5. **Screenshots by palette index** at Classic 640×480.

Only hashes and metadata go into git; screenshots, memory dumps and test vectors stay local (they contain game data).
CI on GitHub runs everything that needs no game data, plus a guard that rejects game files.

Target: vanilla simulation **bit-exact**. If the original turns out to depend on timing, "identical" is defined as
"identical for the same sequence of steps" and documented in `docs/deviations.md`.

## 7. Roadmap

| # | Milestone | Done when |
|---|---|---|
| M0 | Project skeleton (CMake/vcpkg, CI with sanitizers), logging + crash handler, importer core (CD drive/image/folder → data folder, edition by hash) | CI green on Windows + Linux; a forced test crash produces a full report; importing the German CD image yields a verified data folder |
| M1 | Comparison tooling (tick gate, full memory snapshots, Unicorn runner, Ghidra export) | the original can be stepped by script; the tax routine matches on 10,000 random inputs |
| M2 | Asset viewer (images, palettes, fonts, sprites, texts, sounds) | every original image renders identically to a DOSBox capture |
| M3 | **Vertical slice A:** load a map, isometric rendering, camera, widescreen, minimap | identical to DOSBox for 3 maps × 3 positions; widescreen shows more |
| M4 | **Vertical slice B:** clock, speed, balance, taxes, bank/loans, windows, messages, rule options | one in-game year identical to the original; you can play the slice |
| M5 | Full save/load in the original format | all maps/saves round-trip; remake saves run in DOSBox |
| M6 | Transport: rails/roads, stations, trains/buses, schedules, passengers/freight | multi-month runs identical to the original |
| M7 | City growth, land, branches, stock market, news, win/lose | multi-year runs identical on all maps |
| M8 | Mod system: data mods + Lua hooks, mod browser, modding docs (rule options already from M4) | sample data and Lua mods work; vanilla test green |
| M9 | Map editor | an editor map plays in the remake and in DOSBox |
| M10 | Audio/video completeness, release installers (Windows setup, Linux package) with the import step, polish (Lua 5.5 re-checked: 5.4 stays for 1.0, ADR 0019) → 1.0 | parity list ([`roadmap/parity-1.0.md`](roadmap/parity-1.0.md)) closed; fresh install from CD/image/folder works on Windows and Linux |

Reverse engineering is the bottleneck: about 1011 functions, and the large blocks (vehicle movement, demand, city
growth, isometric drawing order, the sprite formats) are still undecoded. The plan therefore ports routine by routine,
each with a written behaviour spec (`docs/spec/`) and a comparison test. Expect a long project (many months); the
vertical slice (M3 + M4) is the first point where you can play something.

## 8. Main risks

| Risk | Mitigation |
|---|---|
| Amount of reverse engineering | routine-level comparison tests, separate research and implementation work, slice-first priorities |
| Hidden timing/randomness in the original | find in M1; otherwise define "identical" per step sequence |
| Simulation depends on the visible area | check in M1/M3; vanilla-exact mode if needed |
| EMS memory paging complicates snapshots | capture EMS pages via DOSBox, emulate EMS in the Unicorn harness |
| Legal (derived code, trademark) | behaviour specs first, never commit decompiler output, no assets, neutral product name |
| Plausible but wrong AI code | comparison evidence required for every change, small changes, independent review agents |

## 9. Decisions

All planning decisions of 2026-12-04 are recorded in [`decisions/`](decisions/):

| # | Topic | Decision |
|---|---|---|
| 0001 | Language | C++20 + SDL3, CMake + vcpkg, no engine, sanitizer/warning safety net |
| 0002 | Mods | rule options + data mods + sandboxed Lua from the start, never code plugins |
| 0003 | Logging | levels, per-module config, location + values in every error, scopes, crash reports, support bundle |
| 0004 | Installation | installer imports CD/image/folder once into a finished installation |
| 0005 | Platforms | Windows + Linux; macOS optional |
| 0006 | Saves | original format + sidecar, old saves never break, newer-save warning |
| 0007 | Display/input | native ratio with readable whole-number zoom, 4:3 and any resolution selectable, centred bottom bar, raw mouse without acceleration |
| 0008 | Mod packages | zip (or folder while developing) + `mod.json`; extra options entry in the System menu, all off after install |
| 0009 | Fidelity/clean room | bit-exact vanilla; decompiler output local only; addresses/names/formats public |
| 0010 | Scope | personal project, `src/` + `tests/`, name OpenA4, videos after 1.0, game-data CI later |

| 0011 | Editions | German CD = reference; English editions must work; content of other editions merged, differences as options |
| 0012 | Language, player data | German + English menus (switchable in the System menu); per-user data folder, optional portable mode |
| 0014 | Random numbers | reproducible in-game counter instead of the BIOS clock by default; original real-time behaviour as an option |
| 0013 | Releases | semver; local builds only until the owner approves 1.0; GitHub Releases from then; update check optional, off |
| 0015 | Presentation | SDL_Renderer (software fallback for headless/CI) + ImGui SDL3/SDL_Renderer backends; own scaling math; CPU palette conversion |
| 0016 | Website | Astro Starlight in `website/`, EN + DE with flag switch, GitHub Pages via Actions, no game data, own CSS look |
| 0017 | License | AGPL-3.0-only + commercial licenses on request + simple CLA (replaces GPL-3.0 from 2026-12-04) |
| 0018 | Release packages | Inno Setup 7 (Windows, per-user, portable task), AppImage (Linux); import screen in the game on first start; one version in CMake; CI artifacts only |
| 0019 | Lua for 1.0 | stay on Lua 5.4 (update to 5.4.9); Lua 5.5 after 1.0 as a new major Lua API (proposed, owner confirms) |

Installer details (FLAC music, OPL synth for floppy music, fully scriptable silent mode) are in 0004, the package
formats and the first-run import in 0018.
No planning decisions are open; next is milestone M0.
