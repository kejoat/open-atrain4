# Larger and true-colour replacement art (D6 (b))

Status 2026-12-06: **engine support built, shown in the game window** (section 5.1); the choices below (true
colour via anchor + residual, section 4; no new manifest keys and the layer rule, section 3; the game window, section
5.1) are **decided by Claude, pending owner review** (package D6, post-1.0; owner decision 2026-12-05 that D6 work may
start). Binding: D6 in [`mod-api.md`](mod-api.md) section 10 (keep pixel-perfect presentation: whole-number scaling,
exact output in the Classic mode), ADR 0007 (scaling), ADR 0009 (vanilla bit-exact). Player documentation:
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
- `MapRenderer::record_hd(rec)` / `replay_hd`: the same HD writes recorded as operations (a sprite or a terrain half
  with everything that decides its pixels) and drawn later, only where needed; `render::HdMap` keeps the HD map
  between frames with it (section 5.2). Cost: one extra plane write per pixel with `set_hd`, a list entry per sprite
  or terrain half with `record_hd`; nothing when HD is off.

**Where it is wired:** the map renderer, `openA4-cli map render --scale k --mods-dir <dir>` (headless HD render
of a map for mod authors), `openA4-cli mod validate` (layout and PNG checks), the content layer
(`Replacements::hd_picture`, `hd_sprite`) and the game window (section 5.1).

### 5.1 In the game window

Status 2026-12-06: built; the choices below are **decided by Claude, pending owner review**.

- **Cosmetic mods in the game** (`app::GameArt`): the enabled mods (the mod manager's selection and load order, D3
  (c)) are mounted with `kCosmeticContent` on a VFS of their own; palettes, pictures and the `MapGraphics` sprites are
  replaced *in place* (the UI and the renderer keep their pointers), the originals are kept for switching back. The
  selection is applied at start and again when the mod manager closes with a change, also in a running game; the
  screen is then rebuilt (`GameApp::art_changed`). Cosmetic mods are not recorded in saves (design mod-api.md 9.1:
  only game-affecting mods are). Not yet in the game: fonts, sounds, texts (viewer only).
- **When:** HD layers exist only when the presentation scale *s* (ADR 0007) is a whole number ≥ 2, the Classic
  canvas extra is off and a mod has HD files (`hd/<k>x/sprites/`, `hd/<k>x/pictures/`). The title screen, always
  640 × 480, may show HD pictures (it is not the Classic extra).
- **Layers under the canvas**: the HD map (k_map = `choose_art_scale(s·m, …)` at full size, *m* = magnifier; the
  half-size view draws the originals) and one picture layer for the whole canvas (k_ui = `choose_art_scale(s, …)`).
  The 8-bit canvas lies on top with alpha 0 where a layer shows. So the canvas stays the authority, and the cursor and
  everything drawn over the art stay exact. Chosen over drawing the HD map *over* the canvas, which would cover the
  cursor, tool previews, windows and the bottom bar. The stack is presented as **one opaque window picture**
  (`HdComposer::flatten`, section 5.2) uploaded only where it changed (`platform::Window::present(..., changed)`),
  pixel for pixel what drawing the layers and blending the canvas over them gives (tested against that model).
- **Which pixels show a layer** (`ui::LayerPlane`): a tag per canvas pixel, written by the `ui::Canvas` primitives
  (0), by picture blits (a placement id: picture, position, lengthening of the frame pictures) and by the map view
  after drawing (`kMapTag`); the background stack saves and restores tags with the pixels. A tagged pixel shows its
  layer only while the canvas still holds exactly what that layer drew there (the map's 8-bit snapshot, the picture's
  pixel), which also catches the writers that bypass `Canvas` (software cursor, hover inversion).
- **HD map picture:** recorded in the same renderer pass as the 8-bit map (`MapPainter::map_renderer`,
  `MapRenderer::record_hd`), so the map is drawn once per frame as before and the renderer's carried state (the water
  flag) is untouched; only the tiles whose operations changed are drawn into the kept HD picture (section 5.2).
  Partial repaints under a closed window redraw that part of the HD canvas directly (`set_hd`, with the repaint's own
  clip) and mark it for the next frame. A painter without a renderer (tests) draws the whole HD picture with `set_hd`.
- **Conversion** (`app::HdComposer`): the canvas with `render::to_rgba32` as before (bit-identical without HD art),
  then the alpha pass; the map layer is converted again only where the HD map changed (moved along when the view
  scrolled, all of it when its palette changed), the picture layer only where a tag changed (all of it when the
  palettes, the art or the plane's placements change). Palettes are the canvas's: the screen palette, the window
  palette inside its areas (Börse) and the dimmed screen around it, true colour through `hd_pixel_colour` (or its
  table form `render::TrueColourLookup`, the same results) with the picture's or the sprites' reference palette.
- **Not drawn in HD:** the composed System menu (the remake writes its own entries into `MENUSYS2`), the A4.FMT tile
  pictures (composed from sprites), the frame gaps filled from one picture column.

Measured with `openA4 --bench-frames 600` (headless, software renderer, release, new game on map 1 at speed 40; art
for all 320 sprites and 20 pictures, true colour; ms per frame, average; the same machine and run for each pair):

| Setup | Without HD mods | HD art before 5.2 | HD art with 5.2 (map / convert / present) |
|---|---|---|---|
| 1080p, canvas 960×540 at 2×, 2× art | 4.6 | 53 (map 19.5, convert 14.4, present 19.0) | 4.5 (2.6 / 1.1 / 0.5) |
| 4K, canvas 1280×720 at 3×, 3× art | 9.7 | 173 (61 / 45 / 68) | 11.8 (6.0 / 3.2 / 2.3) |
| 4K, canvas 960×540 at 4×, 4× art | 9.0 | 169 (56 / 46 / 67) | 10.3 (4.7 / 2.9 / 2.3) |

Continuous smooth scrolling at 1080p (every frame moves the view): about 11 ms with HD art, 3-4.5 ms without. A
palette change (every game hour) converts and composes everything once. Option D (palette texture + anchor plane on
the GPU) stays possible for later.

### 5.2 Only what changed (performance)

Status 2026-12-06: built; **decided by Claude, pending owner review** (the result on screen is unchanged; only the work
per frame is).

- **HD map tiles** (`render::HdMap`): the HD map is split into tiles of 32 × 32 logical pixels. Each frame the
  renderer records its HD writes (`HdMapOp`: sprite id, rows, mirroring, livery model; terrain mask, rows, wall, the
  two surface colours, the visible 8-pixel columns; the position and the clipped box). A tile's signature is a 64-bit
  hash over the operations touching it, in draw order, with positions and clipped boxes relative to the tile. A tile
  is drawn again (cleared, then its operations replayed clipped to it) only when its signature differs from the last
  frame's. The picture of a tile is a pure function of that list, so the result is exactly a full draw (tested with
  random map changes, vehicles, liveries, cut levels, mesh, scrolling and partial repaints, `tests/render/hd_map_test.cpp`).
- **Scrolling:** the move between two views is the difference of one cell's screen position. The kept picture is
  moved by it (`HdCanvas::shift`), the old operations are signed again moved the same way, and only tiles that changed
  or were not covered by the old picture are drawn. A new art scale, view area, sprite set or art generation, the
  half-size view or the 180° view start a new picture.
- **Partial repaints** (a window closed over the map) draw their part directly with their own clip; terrain clips in
  8-pixel columns and may reach 7 pixels left of the part, so that strip counts as drawn too (`HdMap::drawn_directly`;
  with the Modern per-pixel clip, #185, it stays inside the part and the strip is only drawn again).
- **Conversion:** `HdMap::changes_since(version)` gives the move and the redrawn rectangles since a version (the last
  8 versions are kept, else "everything"); the composer moves its RGBA copy (`render::shift`) and converts only those
  rectangles with `to_rgba32_part`. The palette it was converted with is remembered: a new palette converts all.
- **Window picture** (`HdComposer::flatten`): the canvas RGBA is compared with the last frame's in tiles of 16 × 16
  canvas pixels; those tiles, and the canvas pixels of changed map or picture-layer pixels, are composed again at the
  window scale (canvas pixel opaque: its colour; transparent: the picture layer where it has a picture, else the map
  layer, else black, exactly what the GPU blend gave). `Window::present` uploads only those rectangles of its one
  streaming texture and draws it 1:1 without blending. Chosen over blended layer textures because the software
  renderer (headless, VMs, machines without a GPU driver) blends a full-screen layer stack at 15-80 ms per frame;
  on a GPU both are cheap, and a GPU path for the palette (option D) can still replace the CPU conversion later.
- **Picture layer:** rebuilt only for pixels whose tag changed since the last build (the bottom bar draws text over
  its pictures every frame, so the plane's dirty rectangle alone is large); true colour through one table per palette
  pair.

## 6. Limits

- *k* ≤ 4, PNG side ≤ 4096 (`kMaxPngSide`; a 4× full-screen picture is 2560 × 1920). The decoder gets the expected
  size (original × *k*) and refuses another header size before it inflates anything; `mod validate`, which has no
  original at hand, passes a pixel budget instead (`hd_art_pixel_budget`: 640 × 480 × *k*², so 2560 × 1920 at 4×).
- Anchors are found once per distinct colour at load (exact nearest entry, memoised).
- The 8-bit output of a game with HD mods is unchanged, so saves, replays and comparison tests do not see HD art.
