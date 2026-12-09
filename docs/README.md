# docs

Project documentation for the modernized version.

- [`plan.md`](plan.md): the remake plan (language, architecture, widescreen, mods, map editor, verification, roadmap,
  decisions).
- [`decisions/`](decisions/): accepted decisions, one file each (date, context, choice, consequences): 0001 C++20 +
  SDL3, 0002 mods (options + data + Lua), 0003 logging and crash reports, 0004 installer/data import, 0005 platforms, 0006 saves,
  0007 display/input, 0008 mod packages/options menu, 0009 fidelity/clean room, 0010 project scope,
  0011 editions/content, 0012 menu language/player data, 0013 releases, 0014 random numbers, 0015 presentation,
  0016 website, 0017 license (AGPL-3.0 + commercial), 0018 release packages (Inno Setup, AppImage, first-run import).
- [`roadmap/m0-m1.md`](roadmap/m0-m1.md): work packages of the first two milestones.
- [`roadmap/m2.md`](roadmap/m2.md): work packages of M2 (asset viewer).
- [`roadmap/m3.md`](roadmap/m3.md): work packages of M3 (map rendering, vertical slice A).
- [`modding/README.md`](modding/README.md): modding docs for mod authors (getting started, references, `mod check`).
- [`roadmap/m8.md`](roadmap/m8.md): work packages of M8 (rule options, data mods, Lua, mod browser, modding docs).
- [`roadmap/m9.md`](roadmap/m9.md): work packages of M9 (map editor: terrain, catalogue, towers, tracks, stations,
  vehicles, scenario settings, validator, `MAPnn` and mod package export, DOSBox acceptance).
- [`roadmap/dependencies.md`](roadmap/dependencies.md): dependency map and parallel tracks of all milestones.
- [`roadmap/parity-1.0.md`](roadmap/parity-1.0.md): every known difference between Classic mode and the original,
  how parity was verified, and the blockers for 1.0.
- [`design/`](design/): design proposals before they are built:
  [`design/mod-api.md`](design/mod-api.md) (mod system and Lua API: layers, sandbox, determinism, hooks, `mod.json`
  schema, open decisions), [`design/map-editor.md`](design/map-editor.md) (map editor: architecture, data flow,
  validity rules per object type, limits of the original format, UI sketch, open decisions),
  [`design/gpu-presentation-and-shaders.md`](design/gpu-presentation-and-shaders.md) (GPU presentation, palette
  lookup on the GPU, optional display shaders and scaling presets, CPU fallback).
- [`reference/glossary-de-en.md`](reference/glossary-de-en.md): German <-> English in-game names and UI terms (for the English website).
- [`spec/`](spec/): behaviour specifications of the original (own words, addresses, formulas; clean room).
  Formats: [`spec/formats/images-and-sound.md`](spec/formats/images-and-sound.md) (`.256`, `.PAL`, `.COL`, `.LBM`,
  VOC), [`spec/formats/palettes.md`](spec/formats/palettes.md) (which palette each screen uses, fades),
  [`spec/formats/fonts.md`](spec/formats/fonts.md), [`spec/formats/sprites.md`](spec/formats/sprites.md) (map sprites, `TILE.DAT`),
  [`spec/formats/texts.md`](spec/formats/texts.md) (`A4.FMT` windows, messages, encoding),
  [`spec/formats/maps.md`](spec/formats/maps.md) (map layers, isometric view; in progress),
  [`spec/formats/exe-layouts.md`](spec/formats/exe-layouts.md) (where the tables, texts and cursor lie in each
  edition's `_.EXE`).
- [`re/labels.csv`](re/labels.csv): names we gave to functions and variables of the original (address, name, comment).
- [`background/a-train-series.md`](background/a-train-series.md): overview of the A-Train series and where A IV
  Network$ fits (owner-supplied, unverified).
- [`editions.md`](editions.md): comparison of the known editions (files, maps, texts, EXE builds, candidate options,
  importer merge rules).
- [`building.md`](building.md): how to build and test OpenA4 on Windows and Linux.
- [`release.md`](release.md): release checklist (version bump, release notes, tag, draft release, signing, website).
- [`ci-timings.md`](ci-timings.md): where the build, test and CI minutes go, before and after the speed-up of #59.
- [`installer.md`](installer.md): installing OpenA4 and importing the player's original game (setup, AppImage,
  first-run import screen, sources, editions, data folder layout, verification, merge rules,
  `openA4 --import`, `openA4-cli import`/`identify`).
- [`tooling.md`](tooling.md): reverse-engineering toolchain (Ghidra, JDK, GhidraMCP) and how to install it.

The reference of the original game itself (formats, memory, code, mechanics) is [`../original/README.md`](../original/README.md).
