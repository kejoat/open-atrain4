---
title: Display presets
description: "How a mod ships parameter presets for the screen effects of OpenA4: file format, starting with --shader, checking with mod check."
sidebar:
  order: 5.5
  label: "Display presets"
---

A mod can ship **display presets**: small JSON files that pick values for the screen effects OpenA4 already has
(scanlines, colour-stripe mask, curvature, vignette). A preset contains no shader code, so it cannot change rules,
saves or the simulation; it only changes how the picture is shown. German version: the German wiki page.
Sample mod: [`examples/mods/display_presets`](https://github.com/kejoat/open-atrain4/tree/main/examples/mods/display_presets) (CC0).

## The file

`assets/display/presets/<id>.json` inside the mod. The id is 1 to 32 characters `a-z`, `0-9`, `_` and `-`.

```json
{
  "name": { "en": "Soft CRT", "de": "Weiches CRT" },
  "effect": "crt",
  "strength": 80,
  "scanlines": 35,
  "vignette": 20
}
```

| Key | Meaning |
|---|---|
| `effect` (required) | a built-in effect to start from: `off`, `scanlines-light`, `scanlines`, `crt-cheap`, `crt`, `crt-curved` |
| `name` | optional display name per language (`en`, `de`) |
| `strength` | master strength 0..100 (default 100), scales the parts of the effect |
| `scanlines`, `mask`, `curvature`, `vignette` | set one part to a value 0..100, replacing the effect's own value (0 turns it off) |

All numbers are whole numbers. **Unknown keys are errors**, as are unknown effect names and values outside 0..100.

A preset that sets `scanlines`, `mask` or `vignette` explicitly (e.g. `soft-crt`) is not changed by `--effect-strength`; use the individual parameters instead.

## Using a preset

Presets are chosen only by start parameter or config, there is no menu entry:

```
openA4 --shader <mod>:<preset>          e.g.  openA4 --shader display_presets:soft-crt
```

or in `openA4.json`: `"display_effect": "display_presets:soft-crt"`. The mod must be installed and enabled; if the
mod, the preset or the file is wrong, the game logs one line saying why and runs without an effect. Parts you give on
the command line (`--scanlines 50` ...) win over the preset's values. Like every effect it needs the GPU renderer and
is off unless you ask for it.

**Classic** (the pixel-exact original look) ignores `display_effect` in `openA4.json`, so a preset from the config never
applies there; `--shader <mod>:<preset>` on the command line does, because you asked for it explicitly.

## Checking

`openA4-cli mod check <mod>` has a `presets` stage: every file below `assets/display/presets/` must be `<id>.json` and
valid. Errors name the file and the JSON pointer, for example
`assets/display/presets/soft.json /gloss: is an unknown property (allowed: effect, name, strength, scanlines, mask, curvature, vignette)`.
See [mod-check.md](/open-atrain4/modding/mod-check/).
