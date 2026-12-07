---
title: Modding OpenA4
description: The kinds of mods the OpenA4 remake supports, where each is documented, what may not be in a mod, and which licence your mod can have.
sidebar:
  order: 5.1
  label: "Modding OpenA4 (overview)"
---

OpenA4 can be changed with **mods**: folders or zip files you put into the `mods` folder. A mod can change the
numbers of the game rules, replace pictures, sounds and texts, add new maps and run small **Lua** scripts that react
to what happens in the game. German version: [Deutsch](/open-atrain4/de/modding/mods-overview/).

New here? Start with **[Getting started](/open-atrain4/modding/getting-started/)**: it builds both sample mods step by step.

## Kinds of mods

| Kind | What it changes | Needs code? | Pages |
|---|---|---|---|
| Rule patch | prices, fares, upkeep, taxes, loan limits, stock market, news timers ... | no | [rule-patches.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/rule-patches.md), [rules.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/rules.md) |
| Assets and texts | pictures, sprites, palettes, fonts, sounds, music, the game's and the remake's texts, your own texts | no | [assets.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md) |
| Maps | new maps for the new-game list | no (the map editor makes them) | [assets.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md#new-maps), [map-rules.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/map-rules.md) |
| Lua script (sim) | reacts to game events (a month starts, a tax is paid ...) and changes money, the bank, news, town growth | Lua | [scripting.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/scripting.md), [lua-api.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/lua-api.md), [determinism.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/determinism.md) |
| Lua script (ui) | messages, entries in the Extras menu, simple dialogs, player commands | Lua | [scripting.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/scripting.md), [lua-api.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/lua-api.md) |

One mod may combine all of them. Rule patches, maps and sim scripts change the game itself, so a game keeps the ones
it was started with (they are saved with it); pictures, sounds, texts and ui scripts follow the mods you have
installed now.

## All pages

| Page | What it is |
|---|---|
| [Getting started](/open-atrain4/modding/getting-started/) | your first data mod and your first Lua mod, step by step |
| [manifest.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/manifest.md) | reference of `mod.json` (every field; the JSON Schema is [`data/schema/mod.schema.json`](https://github.com/kejoat/open-atrain4/blob/main/data/schema/mod.schema.json)) |
| [packages.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/packages.md) | folders and zips, the mods folder, load order, the mod manager in the game |
| [rule-patches.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/rule-patches.md) | how rule patch files work |
| [rules.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/rules.md) | every rule key with its range (generated from the code) |
| [assets.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md) | replacing pictures, sounds and texts; adding maps |
| [map-rules.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/map-rules.md) | the map validator's rules (generated) |
| [scripting.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/scripting.md) | the Lua sandbox: libraries, limits, errors and the log, storage, randomness |
| [lua-api.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/lua-api.md) | every Lua function and hook (generated from the code) |
| [determinism.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/determinism.md) | the rules a sim script must follow so games stay the same on every PC and after a load |
| [Checking a mod](/open-atrain4/modding/mod-check/) | checking and packaging a mod: `openA4-cli mod check` |
| [example-monthly-subsidy.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/example-monthly-subsidy.md) | a Lua mod explained line by line |

The sample mods are in [`examples/mods`](https://github.com/kejoat/open-atrain4/blob/main/examples/mods/README.md): `cheap_stations` (rule patch and texts),
`loyalty_bonus` (Lua), `hd_colours` (HD art) and `sound_and_type` (font, sounds, music, texts). All are CC0: copy them as the start of your own mod.

## What may not be in a mod

A mod contains **only your own work**. It must never contain files of the original game or anything taken from them:
no pictures, sprites, palettes, fonts, sounds, music, maps, saves, texts, EXE files or parts of them, not even
converted to another format. OpenA4 loads the player's own copy of the game; your mod only adds to it.

OpenA4 enforces part of this: a package that contains a file equal to a known original game file (same size and
SHA-256, from the edition lists in `data/editions`) is rejected, and so is a map file equal to an original map file.
Replacement pictures must be drawn by you, in the size and palette of the original ([assets.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md)).

Rule patches are fine: they contain only the key names and your own numbers, never the original values.

## Licence of your mod

The Lua API and the mod file formats are an **interface** to OpenA4. Mods you write (scripts and data) are your own
work and **may use any licence you choose**, open or closed; they do not have to use OpenA4's licence (AGPL-3.0)
(owner decision D8 of the [mod design](https://github.com/kejoat/open-atrain4/blob/main/docs/design/mod-api.md)). Put the licence in `mod.json` (`"license"`, an SPDX
expression such as `"MIT"` or `"CC-BY-4.0"`) and, if you like, a licence file into the package.

The sample mods in `examples/mods` are CC0 (public domain): take them without any condition. Changes to OpenA4
itself (the program, these docs) follow [CONTRIBUTING.md](https://github.com/kejoat/open-atrain4/blob/main/CONTRIBUTING.md).

## See also

- [Getting started](/open-atrain4/modding/getting-started/): both sample mods, step by step.
- [Checking a mod](/open-atrain4/modding/mod-check/): `openA4-cli mod check` and zip packaging.
- [Mod limits](/open-atrain4/modding/mod-limits/): every limit a mod runs into.
- [Make your own map](/open-atrain4/modding/map-editor/) and the [unlimited catalogue](/open-atrain4/modding/unlimited-catalogue/).
- [Mods in the remake](/open-atrain4/modding/remake-mods/): the plan behind the mod system.
