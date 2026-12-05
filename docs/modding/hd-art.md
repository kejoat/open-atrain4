# Larger and true-colour art (HD art)

Besides art at the original size ([Replacing assets](assets.md)), a mod can ship pictures and map sprites at **2, 3 or
4 times the original's pixel size**, as an indexed PNG with the game's colours or as a **true-colour** PNG. The game
draws such art where the screen shows that part of the picture at least that large, and the original (or your 1× art)
everywhere else. In the Classic look and at the original size nothing changes. Background and trade-offs:
[`../design/hd-art.md`](../design/hd-art.md).

## Where the files go

The path of the 1× replacement, below `hd/<k>x/` (k = 2, 3 or 4):

| Replaces | File in your mod | Size |
|---|---|---|
| a picture (`.256`, `.LBM`) | `hd/<k>x/pictures/<FILE>.png` | k × the original, e.g. `hd/2x/pictures/OVER05.256.png` = 1280 × 960 |
| a map sprite | `hd/<k>x/sprites/<SHEET>/<n>.png` | k × the original sprite, e.g. `hd/3x/sprites/T01.X32/5.png` = 96 × (3 × its height) |

You may ship several scales of the same asset. Palettes, fonts and sounds have no HD form. No entry in `mod.json` is
needed: the folder names say everything.

## When which scale is used

The game uses art of scale k for a part of the screen that is shown at a whole multiple of k (window pixels per game
pixel), the largest such k you ship. Example: on a 1080p screen the picture is shown at 2×, so 2× art is used; with
the map zoomed in once more (4×) 4× art is used if you ship it, otherwise 2×. 3× art needs 3× or 6×. Art is never
scaled by uneven factors, so it stays crisp.

In the map view HD sprites are drawn at full size; the half-size view (WIDE) uses the original sprites.

If a mod higher in the load order replaces the same asset at the original size, its 1× art wins over HD art of mods
below it (your HD art never shows over someone else's newer 1× art). HD art from the same mod or a higher one is used.

## What the files must look like

- **Indexed** (palette PNG): the same palette rule as 1× art (the palette the original is drawn with, compared at the
  VGA's 6 bits per channel; [Replacing assets](assets.md#what-the-files-must-look-like)). In sprites only index 0 is
  transparent. Indexed art follows night, seasons and fades exactly like the original.
- **True colour**: RGB or RGBA with 8 bits per channel. Alpha must be 0 (transparent, sprites only) or 255; there are no
  half-transparent pixels (the game screen has no blending). Pictures are fully opaque. Use RGBA for transparency, not
  an RGB colour key.
- Both sides a multiple of k and exactly k × the original; sprites are 32 × k pixels wide. Not interlaced, at most
  4096 pixels per side.

A file that breaks a rule is not used: the log names the mod, the file and the values, and the next lower mod's art (or
the original) is drawn instead.

## True colour at night and in other seasons

The game changes colours by switching palettes (every hour on the map, per season, the stock exchange screen, fades).
Each pixel of true-colour art is tied to the **nearest colour of the reference palette** (for map sprites the daylight
palette `PLT1.COL` number 3) and keeps its exact difference to it:

- In daylight your colours are shown exactly.
- At night, in a fade or in the dimmed map around the stock exchange the pixel follows its palette colour, and your
  detail darkens with it.
- When a season makes the palette colour brighter or changes its hue (snow), your detail is added on top unchanged; a
  reddish detail on grass stays reddish on snow.
- Vehicle liveries work: the livery colours are swapped on the tied palette colour.

If an asset must look exactly right at every hour and season, ship it indexed.

## Checking

- `openA4-cli mod validate my_mod` checks the paths below `hd/`, the PNG format, alpha and that the size is a multiple
  of the scale (the exact size and the palette are checked when the game loads the art, against your game data).
- `openA4-cli map render <map folder> --exe <_.EXE> --out view.png --scale 2 --mods-dir <folder with my_mod>` draws a
  map at 2× with your sprites; add `--bank 0` (night) or `--palette PLT3.COL` (winter) to see the palette effects.

## Status

The engine parts (loading, checks, the map renderer, `map render`) are in place. The game window shows HD art once it
applies cosmetic mods in the game itself (a following step; today mod pictures and sprites are shown in the asset
viewer and by `map render`).
