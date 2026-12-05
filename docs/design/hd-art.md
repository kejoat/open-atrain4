# Larger and true-colour replacement art (D6 (b))

Status 2026-12-05: **engine support built**; the choices below (true colour via anchor + residual, section 4; no new
manifest keys and the layer rule, section 3) are **decided by Claude, pending owner review** (package D6, post-1.0;
owner decision 2026-12-05 that D6 work may start). Binding: D6 in [`mod-api.md`](mod-api.md) section 10 (keep pixel-perfect presentation: whole-number
scaling, exact output in the Classic mode), ADR 0007 (scaling), ADR 0009 (vanilla bit-exact). Player documentation:
[`../modding/hd-art.md`](../modding/hd-art.md).

## 1. Goal and constraints

A mod may ship art at 2×, 3× or 4× the original pixel size, as an indexed PNG with the game's palette ("limited
palette") or as a true-colour PNG. The renderer draws it where the screen shows that part of the picture at least that
large, and the original 8-bit art (or a 1× replacement) everywhere else.

- **Vanilla stays pixel-exact.** Without HD art nothing changes: the 8-bit framebuffer is drawn and converted as
  before. The HD path is a second, parallel target; the 8-bit framebuffer stays the authority for picking, the tool
  cursor, the Classic mode and the comparison tests.
- **Whole numbers only.** Art at scale *k* is used for an element shown at output density *d* (window pixels per
  canvas pixel) only when *k* divides *d*; the rest of the way is nearest-neighbour scaling. No filtering, no 1.5×.
- **The game's palette effects keep working:** season and hour banks (`PLT1/2/3.COL` banks 0..7), the Börse's own
  palette in its region (`PLTJ.COL` bank 2) with the dimmed map around it, fades.

## 2. When HD art is drawn

| Element | Output density *d* | Art scale used |
|---|---|---|
| UI, pictures | presentation scale *s* (ADR 0007, e.g. 2 at 1080p) | largest available *k* with *k* ∣ *s* |
| map view, full size | *s* · *m* (*m* = magnifier 1..3) | largest available *k* with *k* ∣ *s·m* |
| map view, half size | — | originals (the half-size sprites are shrunk from the 1× art, `WIDE.DAT`) |

`render::choose_art_scale(d, available)` implements the rule. Example: 1080p (*s* = 2), magnifier 3: *d* = 6, a mod
with 2× and 4× art gets 2× (4 does not divide 6).

## 3. Package format

The HD file sits at the 1× replacement path below `hd/<k>x/`:

| Asset | Path | Size |
|---|---|---|
| picture (`.256`, `.LBM`) | `hd/<k>x/pictures/<FILE>.png` | *k* × the original |
| map sprite | `hd/<k>x/sprites/T0<n>.X32/<i>.png` | *k* × the original (width 32 *k*) |

*k* is 2, 3 or 4. Palettes, fonts and sounds have no HD form (palettes are what HD art is drawn with; the font grid is
the UI layout).

**No new manifest keys** (decided here): the path names the asset and the scale, so a manifest list would only repeat
it and could disagree with the files. A mod that ships only HD art declares nothing special; the `graphics` tag is
enough for the mod browser.

**Who owns an asset:** the topmost layer that replaces it at *any* scale. HD art from a layer below the layer whose 1×
replacement is in use is ignored (otherwise a lower mod's HD art would show the original's look over a higher mod's 1×
replacement). Same-layer and higher-layer HD art is used.

**Pixel formats:**

| PNG | Rules |
|---|---|
| indexed (colour type 3) | the palette rule of 1× art (each entry matches the reference palette at 6-bit precision); sprites: only index 0 transparent |
| RGB / RGBA, 8 bit (colour types 2, 6) | alpha 0 or 255 only (crisp edges; there is no alpha blending into an indexed screen); pictures fully opaque; sprites: alpha 0 = transparent. 16-bit channels, grey, interlacing and RGB colour keys (`tRNS`) are rejected |

The **reference palette** is the palette the 1× art is checked against: `PLT1.COL` bank 3 (daylight, season 0) for
sprites and most pictures, `PLTI.COL` bank 3 for title and menu pictures, `PLTJ.COL` bank 2 for `STOCK`, own `.PAL`
for `NEWS*`.

## 4. True colour and palette effects

The game changes colours by swapping palettes, not pixels: the map screen picks one of 8 banks of a season file every
hour, the Börse shows its own palette in its region while the remake dims the map around it, screens fade.
Indexed HD art follows all of that for free. True-colour art has no index, so something has to say how a true-colour
pixel looks at night.

| Option | How | Pro | Con |
|---|---|---|---|
| A. Quantise at load | every pixel becomes its nearest palette index | exact palette behaviour, nothing new in the renderer | the true colours are gone: it is limited-palette art with extra steps |
| B. Per-palette variants | the mod ships one PNG per bank/season (`…/night/…`) | the author controls every look | up to 3 × 8 files per asset; a fade still needs a rule; missing variants need a fallback anyway |
| C. Anchor + residual (**chosen**) | each pixel keeps its colour *c* and an anchor index *a* = the nearest reference-palette entry (never 0 in a sprite); drawn as `P'[a] + (c − Pref[a]) · min(1, Y(P'[a]) / Y(Pref[a]))` | exact in daylight; follows season, hour, Börse region, dimming and fades; no extra files | an approximation away from daylight (below) |
| D. GPU LUT shader | option C on the GPU (palette texture + anchor plane) | free per-pixel cost | needs the SDL GPU path; the math is the same, so C can move there later |

*P* = palette shown now, *Pref* = reference palette, *Y* = luma (0.299 R + 0.587 G + 0.114 B). With *P* = *Pref*
the formula returns *c* exactly. When the anchor gets darker (night, fade, the dimmed map outside the Börse) the detail
*c − Pref[a]* fades with it, so a black screen stays black; when it gets brighter or changes hue (winter) the detail
is added unscaled.

**Trade-off (documented for authors):** the residual is not hue-shifted. A reddish detail on a green anchor stays
reddish when the season turns the anchor white, and a detail far from every palette colour drifts more at night than
indexed art would. Authors who need exact night/season looks for an asset ship it indexed (limited palette); options B
and D remain possible later without changing the package format (B would add paths, D only moves the math).

Vehicle liveries recolour palette indices `0x10-0x13`/`0xEC-0xEF` (maps.md "Vehicle recolouring"): the remap applies
to indexed HD pixels and to the anchor of true-colour pixels (the residual is kept), so liveries keep working.

## 5. Rendering

- `render::HdCanvas`: an index plane at *k* × a logical rectangle plus a true-colour plane (allocated with the first
  true-colour pixel; colour + flag per pixel). `put` writes a *k* × *k* block, `blit` draws an HD image (mirroring,
  row limit, index-0 transparency, index remap for liveries), `upscale` copies a framebuffer rectangle as blocks.
- `render::to_rgba32(HdCanvas, palette, reference, regions, out)`: the conversion of section 4, with the same
  palette regions as the 8-bit conversion (in canvas coordinates).
- `MapRenderer::set_hd(canvas, sprites)`: while set, every pixel the renderer writes into the 8-bit framebuffer is
  also written to the canvas as a block, except sprites with HD art at the canvas scale, which are drawn from the HD
  image. So the HD picture equals the nearest-neighbour upscale of the 8-bit picture wherever no HD art is drawn
  (tested), draw order and occlusion are the original's, and terrain (drawn from masks, not sprites) stays as is.
- Cost: one extra plane write per pixel while HD is active; nothing when it is not.

**Where it is wired now:** the map renderer, `openA4-cli map render --scale k --mods-dir <dir>` (headless HD render
of a map for mod authors), `openA4-cli mod validate` (layout and PNG checks) and the content layer
(`Replacements::hd_picture`, `hd_sprite`).

**Still open (follow-up package):** the game executable does not apply cosmetic mod art yet (not even 1× art, M8.5
wired it into the asset viewer only). Showing HD art in the game needs (1) cosmetic mods mounted in the game, (2) an
HD canvas for the map view when `choose_art_scale` finds a scale, (3) a second texture in `platform::Window` drawn over
the map view rectangle at the presentation scale, (4) HD pictures for UI blits. The render and content pieces above
are what those steps call.

## 6. Limits

- *k* ≤ 4, PNG side ≤ 4096 (`kMaxPngSide`; a 4× full-screen picture is 2560 × 1920).
- Anchors are found once per distinct colour at load (exact nearest entry, memoised).
- The 8-bit output of a game with HD mods is unchanged, so saves, replays and comparison tests do not see HD art.
