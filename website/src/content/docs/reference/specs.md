---
title: Technical specifications
description: Links to the detailed reverse-engineering reference and format specifications in the repository.
sidebar:
  order: 1
---

This site explains; the repository holds the full technical detail (addresses, offsets, open questions). All
documents are in English.

## The original game

| Document | Content |
| --- | --- |
| [Reference of the original](https://github.com/kejoat/open-atrain4/blob/main/original/README.md) | the complete findings: launch chain, mechanics, money, taxes, bank, map and save format, memory map, code addresses, patches, trainer, save editor, DOSBox automation |
| [Main loop and time](https://github.com/kejoat/open-atrain4/blob/main/docs/spec/main-loop.md) | the tick, its order of work, hourly and daily jobs, game end, timers, EMS, the tick-gate test patch |
| [Random numbers](https://github.com/kejoat/open-atrain4/blob/main/docs/spec/rng.md) | the generator, the dice routine, every call site, determinism |
| [Rules from the manuals](https://github.com/kejoat/open-atrain4/blob/main/docs/spec/manual-rules.md) | all game rules of the manuals and release notes in our own words, compared with the code, plus open questions |
| [Editions](https://github.com/kejoat/open-atrain4/blob/main/docs/editions.md) | comparison of eight editions: files, maps, texts, program code |
| [Names of functions and variables](https://github.com/kejoat/open-atrain4/blob/main/docs/re/labels.csv) | address, name and comment for everything we named |

## File formats

| Document | Formats |
| --- | --- |
| [Images and sound](https://github.com/kejoat/open-atrain4/blob/main/docs/spec/formats/images-and-sound.md) | `.256` pictures, `.PAL`, `.COL`, IFF `.LBM`, Creative Voice `.VOC` and the `.CD` speech files |
| [Palettes](https://github.com/kejoat/open-atrain4/blob/main/docs/spec/formats/palettes.md) | which palette each screen uses, day and night banks, fades |
| [Fonts](https://github.com/kejoat/open-atrain4/blob/main/docs/spec/formats/fonts.md) | `.M16` / `.M08` bitmap fonts, character set, text drawing |
| [Map sprites](https://github.com/kejoat/open-atrain4/blob/main/docs/spec/formats/sprites.md) | `T0n.X32` sprite sheets, `TILE.DAT`, half-size view, masks |
| [Texts](https://github.com/kejoat/open-atrain4/blob/main/docs/spec/formats/texts.md) | `A4.FMT` window layouts, `DIALH`/`DIALF` messages, `PNAME` speakers, encoding, strings in the program |

## The remake

| Document | Content |
| --- | --- |
| [Plan](https://github.com/kejoat/open-atrain4/blob/main/docs/plan.md) | architecture, widescreen, mods, verification, roadmap, risks |
| [Decision records](https://github.com/kejoat/open-atrain4/tree/main/docs/decisions) | one file per decision (language, mods, logging, installer, platforms, saves, display, fidelity, editions, website, ...) |
| [Building](https://github.com/kejoat/open-atrain4/blob/main/docs/building.md) | how to build and test OpenA4 on Windows and Linux |
| [Installer](https://github.com/kejoat/open-atrain4/blob/main/docs/installer.md) | importing your own copy of the game |
