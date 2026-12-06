---
title: HD art and palette colours
description: How larger and true-colour art follows night, seasons and dimmed areas in OpenA4, and step-by-step examples for true-colour PNG art and for palette-indexed art, with the commands to check the result.
sidebar:
  order: 5.4
  label: "HD art and colours"
---

The original game has 256 colours and changes the look of the whole screen by **swapping the palette**: a different
palette for every hour of the day, for every season, for the stock exchange screen, and when the screen fades. The
pictures themselves never change. This page explains how art you make for the remake, at 2, 3 or 4 times the original
size, takes part in that, and shows both ways to make it. The file rules (sizes, alpha, load order) are in
[HD art](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/hd-art.md); this page is the practical
guide.

## The two ways at a glance

| | True-colour PNG | Palette-indexed PNG |
|---|---|---|
| What you draw | any colours (RGB or RGBA) | only the colours of the game's palette |
| Daylight | exactly your colours | exactly the palette colours |
| Night, seasons, fades, dimmed areas | follows the palette **approximately** (the anchor formula below) | follows **exactly**, like the original art |
| Effort | draw, export, done | needs one extra step: index to the game palette |
| Choose it for | most art: buildings, vehicles, pictures with many colours | art that must look right at every hour and season, or that must match the original look |

You can mix both in one mod, per file.

## How true-colour art follows the palette (the anchor formula)

A true-colour pixel has no palette index, so the game gives it one. When it loads your PNG, **every pixel remembers
the colour of the game's daylight palette that is nearest to it**: its *anchor*. (For map sprites that is `PLT1.COL`
number 3, for pictures the picture's own palette; sprites never use index 0, which is transparent.) The pixel also
keeps its **detail**: how far your colour is from the anchor's colour.

What you see on screen is then:

- **Daylight:** the anchor's colour plus the detail, which is exactly the colour you drew.
- **Palette changes:** the anchor takes whatever colour the current palette gives that index (night blue, autumn
  brown, winter white, the stock exchange palette, a fade to black). The pixel **moves with its anchor**.
- **Darker anchor** (night, fade, the dimmed map around the stock exchange): the detail is darkened by the same
  ratio, so your fine details stay visible but never glow in the dark, and a black screen stays black.
- **Brighter or other-coloured anchor** (winter snow, morning light): the detail is added unchanged.

<details>
<summary>The exact formula</summary>

For a pixel with colour *c* and anchor *a*, with *P* the palette shown now, *Pref* the daylight reference palette and
*Y* the brightness (0.299 R + 0.587 G + 0.114 B):

`shown = P[a] + (c - Pref[a]) * min(1, Y(P[a]) / Y(Pref[a]))`

With *P* = *Pref* this gives back *c*.
</details>

**The limitation, in plain words:** the detail keeps its **hue**. If your roof is a reddish detail on a green anchor,
it stays reddish when winter turns the anchor white; it does not turn blue at night the way an indexed red would. A
colour far from every palette entry drifts more away from the original look than a colour close to one. Tips:

- Use colours **near the game's own colours** for the main surfaces (a roof the colour of the original roof), and
  keep strong deviations to small details.
- Test at night and in winter (see [checking](#check-the-result)).
- If a file must be exactly right at every hour, make it palette-indexed (way 2).

## Way 1: true-colour PNG art, step by step

Example: a 2× replacement for map sprite 0 of sheet `T01.X32` (use the size of your game's sprite, which the
[asset viewer](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md) shows; this example assumes 32 × 16).

1. **Folder and name.** Inside your mod folder:

   ```
   my_art/
     mod.json
     hd/2x/sprites/T01.X32/0.png      <- sprite 0 of sheet T01.X32 at 2x
     hd/2x/pictures/OVER05.256.png    <- a picture at 2x (1280 x 960)
   ```

   `hd/<k>x/` with *k* = 2, 3 or 4. Sprite id `s` is number `s mod 64` in sheet `T0(s div 64 + 1).X32`. Pictures are
   named like the original file plus `.png`. `mod.json` needs nothing special; add the tag `"graphics"`.
2. **Size = original × k.** A sprite that is 32 × 16 in the original is 64 × 32 at 2×, 96 × 48 at 3×. A picture
   (e.g. 640 × 480) is 1280 × 960 at 2×. A wrong size is refused when the game loads the file.
3. **Draw in any program**, in your own colours. Do not trace or copy original game art into your mod: make your own.
4. **Export as PNG, 8 bits per channel, RGB or RGBA, not interlaced.**
   - **Sprites:** use RGBA. Transparent parts have alpha **0**, solid parts alpha **255**. Nothing in between: turn
     off anti-aliasing against transparency, or "threshold alpha" in your program. (GIMP: *Layer > Transparency >
     Threshold Alpha*. Aseprite: draw without semi-transparent colours.)
   - **Pictures:** fully opaque (RGB, or RGBA with alpha 255 everywhere).
5. **Check** as described [below](#check-the-result).

A small example mod with a synthetic sprite is in the repository:
[`examples/mods/hd_colours`](https://github.com/kejoat/open-atrain4/tree/main/examples/mods/hd_colours) (its sprite is
made by `examples/tools/make_hd_example_art.py`).

## Way 2: palette-indexed art, step by step

An indexed PNG stores a number per pixel and a palette of 256 colours. If that palette **is the game's palette**,
your art uses the game's colour numbers and the game's palette swaps change it exactly like the original art.

1. **Export the game palette** from your own game folder with the helper script of this project (needs only
   Python 3):

   ```
   py -3 examples/tools/hd_art_index.py --col "<game folder>/PLT1.COL" --bank 3 --export-palette palette.png
   ```

   `palette.png` is a 16 × 16 image of the 256 colours of `PLT1.COL` number 3 (bank 3 is daylight). Which palette
   a file uses: map sprites and most pictures `PLT1.COL` number 3; title and menu pictures `PLTI.COL` number 3; the
   stock exchange `PLTJ.COL` number 2; the `NEWS*` pictures their own `NEWS*.PAL` file. Keep `palette.png` for
   yourself; it comes from your game, so do not publish it.
2. **Draw or convert your art** in your program, at the final size (original × k), in any colours.
3. **Index it to the game palette.** Either let the script do it (nearest colour, all in one step):

   ```
   py -3 examples/tools/hd_art_index.py art.png hd/2x/sprites/T01.X32/0.png --col "<game folder>/PLT1.COL" --bank 3 --kind sprite
   ```

   `--kind sprite` makes pixels with alpha below 128 transparent (index 0) and never uses index 0 for solid pixels;
   `--kind picture` (default) uses all colours. Or index it in your program, for example with dithering:
   - **GIMP:** *Windows > Dockable Dialogs > Palettes*, then *Import Palette* from the image `palette.png`; then
     *Image > Mode > Indexed* with *Use custom palette* set to it, dithering off (or Floyd-Steinberg for photos).
   - **Aseprite:** load `palette.png` as palette (*Palette options > Load Palette*), then *Sprite > Color Mode >
     Indexed*. Keep colour 0 for transparency in sprites.
   - **ImageMagick:** `magick art.png -dither FloydSteinberg -remap palette.png PNG8:art_indexed.png`, then run the
     script over the result so the colour numbers are the game's.
4. **Place it** in the same folders as true-colour art (`hd/2x/sprites/...`, `hd/2x/pictures/...`).
5. **Check** as described below.

Rules the game checks (indexed PNG): the palette entries must match the game palette (compared at the VGA's 6 bits
per channel); the PNG may have fewer entries if no pixel uses a missing one; in sprites only index 0 is transparent.

**Duplicate colours:** if two palette entries have the same colour in daylight, the script picks the first. They may
look different in other banks (a window that should light up at night); then set that part to the right index in your
program by hand.

### What is not supported yet: one file per palette

The design also considered shipping one PNG per hour or season (for example a night version), but the game does
**not** do that: there is no `night/` folder and no per-bank variant of a file. Today you have three means to control
the look in other palettes:

- ship the art **indexed** (exact at every hour and season),
- ship it true-colour (the anchor formula, approximate), or
- change what an index *looks like* with a **palette replacement**
  (`palettes/PLT1.COL/<number>.png`, see [Replacing assets](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md)),
  which changes every pixel with that index in that bank, in art of the game and of your mod.

## Which scale is used

The game uses the largest scale of your art that divides the screen's zoom: with 2× and 4× art, a 1080p screen
(zoom 2) shows 2×; zoomed in once more (4×) it shows 4×; 3× art needs a zoom of 3 or 6. The half-size map view always
uses the original sprites. Art is never scaled by uneven factors.

## Check the result

1. **Format check** (needs no game data):

   ```
   openA4-cli mod check my_art
   ```

   The stage `art` lists every file below `hd/` with a bad path, a PNG the game cannot use (not RGB, RGBA or
   indexed, interlaced, partial alpha in true colour) or a size that is not a multiple of the scale. The exact size
   and the palette are checked when the game loads the art, against your game data; the log then names the file and
   the expected values and the original art is shown instead. `mod validate` runs the same quick check.
2. **See it on a map** at 2× in daylight (the default is `PLT1.COL` number 3), at night and in winter:

   ```
   openA4-cli map render <map folder> --exe <game folder>/_.EXE --game <game folder> \
       --out day.png --scale 2 --mods-dir <folder containing my_art>
   openA4-cli map render ... --out night.png   --scale 2 --mods-dir ... --bank 0
   openA4-cli map render ... --out winter.png  --scale 2 --mods-dir ... --palette <game folder>/PLT3.COL --bank 3
   openA4-cli map render ... --out winter_night.png --scale 2 --mods-dir ... --palette <game folder>/PLT3.COL --bank 7
   ```

   `--scale 2..4` draws at that size (use the scale of your art), `--mods-dir` applies the sprite art of the mods in
   that folder (`--enable <id>` limits it to named mods), `--bank 0..7` picks the palette bank (3 daylight; 0 and 7
   night; 1, 2 morning; 4, 5, 6 evening) and `--palette` a palette file: `PLT1.COL` spring and summer, `PLT2.COL`
   autumn, `PLT3.COL` winter. Compare the four pictures: indexed art changes like the original sprites; true-colour art
   follows its anchor. `map render` shows map sprites only; pictures are checked in the game.
3. **In the game:** HD art shows when the screen is at least 2× (see [HD art](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/hd-art.md#in-the-game)); in the game you also see the dimmed map around the stock
   exchange and the fades.

## See also

- [HD art (file rules, load order)](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/hd-art.md) and
  [Replacing assets](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md)
- [Checking a mod](/open-atrain4/modding/mod-check/) and [Mod limits](/open-atrain4/modding/mod-limits/)
- [Getting started with mods](/open-atrain4/modding/getting-started/)
