# Maps and saves: map layers and the isometric view (German CD build)

Own description from reverse engineering (ADR 0009), work package M3.1/M3.2 (in progress). Addresses as in
[`palettes.md`](palettes.md); `5c31:` is the game's second data segment, `DS:` is DGROUP. *(code)* = read from the
code, *(data)* = checked against map files, *(prototype)* = a local test renderer built from this description draws
recognisable maps, *(emulated)* = the description produces exactly the same draw calls as the game's own routine run
in a CPU emulator on a memory snapshot, *(verified)* = pixel-checked against the running game.

Changes of 2026-12-04 (M3.2) are marked **[changed]** or **[new]**; changes of 2026-12-05 (remaining M3 points:
camera clamp, half size, deepest level, 180° view, mesh option, satellite map) are marked **[changed 12-05]** or
**[new 12-05]**; everything else keeps its earlier meaning. *(emulated)* counts below come from local tools that run
the game's routines in a CPU emulator on memory snapshots of Berlin, Seattle and Wien and compare them with this text.

## Files of a map / save folder *(code, data)*

The loader `4917:069e` reads the files of `MAPnn\` (or `SAVnn\`) straight into these buffers (saving uses the same
table, `4917:0a60`):

| File | Size | Buffer | Content |
|---|---|---|---|
| `MB.DAT` | 16,384 | far pointer `5c31:D71C` | 128 × 128 bytes, cell index `y × 128 + x`: low 8 bits of the **cell type** |
| `MR.DAT` | 32,768 | far pointer `5c31:9718` | 128 × 128 × u16 LE: bits 0–9 = **track/road entry** (index into `DR.DAT`), bits 12–13 = bits 8–9 of the cell type, bits 14–15 = a small per-cell value used by scatter kind 6 (see Variants) |
| `MH.DAT` | 16,384 | far pointer `5c31:D720` | 128 × 128 bytes, index `y × 128 + x` **[changed: not transposed]**: height of the cell's corner point, see below |
| `MA.DAT` | 16,384 | `5c31:971C` | 128 × 128 bytes, index `y × 128 + x` **[new]**: office tower storeys and roof, see *Office towers* |
| `DB.DAT` | 8,192 | `5c31:1D46` | 512 cell types × 16 levels: **sprite id per level** (`0xFF` = nothing) |
| `DR.DAT` | 12,288 | `5c31:4946` | 1024 track/road entries × 12 levels: sprite id per level (`0xFF` = nothing) |
| `DC.DAT` | 3,072 | `5c31:3D46` | usage counts per catalogue entry, u16[512+1024] (see saves.md) |
| `AP.DAT` | 700 | `5c31:794C` | 100 x 7 train route choices at rail junctions (see saves.md) |

So a map carries its own catalogue (`DB`, `DR`); the cells only point into it.

Accessors: cell type = `MB[i] + (((MR[i] >> 12) & 3) << 8)` (`1f6e:02b4`); sprite at a level =
`DB[type × 16 + level]` (`1f6e:0294`); track/road sprite at a level = `DR[(MR[i] & 0x3FF) × 12 + level]` for levels
0–11, `0xFF` above (`1f6e:0536`); track index = `MR[i] & 0x3FF` (`1f6e:0566`). When the view is rotated by 180°
(`DS:0x0ED2` ≠ 0) every accessor mirrors the coordinates to `(127 − x, 127 − y)`.

**[changed]** `MH` and `MA` use the same `y × 128 + x` order as `MB` *(code, data)*: their accessors (`1f6e:1c2e`,
`1f6e:1ce0`) take the arguments in the order (y, x), which made them look transposed. Data check: with this order the
river cells of Berlin have heights 10–12, the tower cells have their `MA` storey values; with the transposed order
both are noise.

The game changes the layers while running: in the Berlin start snapshot 12 cells already differ from `MB.DAT` (built
sites cleared to type 1) and one `MR` word *(emulated)*.

## Heights *(code, data)*

`MH.DAT` values: bits 2–5 = height level 0–15 (`(v >> 2) & 15`), bits 0–1 = quarter steps, bits 6–7 = a small
per-cell value (water/animation phase, see *Special sprites*). The low 6 bits are the corner height in **quarter
levels** (4 quarters = 1 level = 16 pixels). On the Berlin map almost every value is 12 (level 3, the normal ground);
9–11 occur at the river. Levels 0–2 lie below the ground (underground view).

**Corner heights** (`31c9:0008`) **[new]** *(code, emulated)*: a cell is a diamond whose four corners are the corner
points of four cells; each value is `MH & 0x3F` of:

| Corner | Cell |
|---|---|
| top | (x + (y & 1), y − 1) |
| left | (x, y) (the cell's own value) |
| right | (x + 1, y) |
| bottom | (x + (y & 1), y + 1) |

Each coordinate is clamped to 0..127 first. The routine returns the four values (order top, left, right, bottom) and
the **lowest corner level** = `min / 4` (C division).

## The isometric view *(code, emulated, verified)*

- The 128 × 128 grid is a **staggered** isometric layout: rows are 8 pixels apart, odd rows are shifted right by 16
  pixels, cells are 32 pixels wide (the sprite width).
- Screen position of cell (x, y) in a map window with top-left cell (vx, vy) and window origin (ox, oy)
  (`152e:0330`): `X = (x − vx) × 32 + (y & 1) × 16 + ox − 16`, `Y = (y − vy − 1) × 8 + oy`. A sprite of level L is drawn
  with its top-left corner at `(X, Y − 16 − 16 L + offset[id])` (`offset` from `TILE.DAT`).
- Per map window `w` (several windows can exist): top-left cell `DS:0x0E94 + 2w` (x) and `DS:0x0E98 + 2w` (y), zoom
  factor `DS:0x0ECA + 2w` (1 = full size, 2 = half size, see *Half-size view*), deepest visible level
  `DS:0x0ED4 + 2w` (15 = above ground; smaller values cut the view, see *Deepest level D < 15*), 180° flag
  `DS:0x0ED2` (global, see *180° view*) **[changed 12-05]**. The formulas in this section are for zoom 1.
- **Redraw of a screen rectangle** **[new]** (`152e:0330`, arguments window, x0, y0, x1, y1; the full main view is
  (32, 16)–(480, 448)): rows `vy + y0/8 − 3` up to (excluding) `min(127, vy + zoom × (y1/8) + 30)`, columns
  `vx + x0/32 − 1` up to (excluding) `min(127, vx + zoom × (x1/32) + 1)` (C division). So row/column 127 is never drawn
  and the first row can be −1 (the original then reads outside the map; a remake should skip negative rows). The clip
  rectangle is x0..x1−1 (sprites), y0..y1−1. For the main view this is x 32..479, y 16..447 *(verified)*. The
  original only ever uses the origin (32, 16), so its absolute x0, y0, x1, y1 are measured from that origin; the remake
  takes them relative to (32, 16) − (ox, oy) so that a view moved with its origin (the widescreen Filialen preview,
  ui.md 13) visits the cells under its rectangle. For the origin (32, 16) nothing changes. **[new 12-06]** The redraw
  does not clear the rectangle first: pixels that no cell covers keep the previous picture (e.g. two pixels at the top
  corner of house sprite 0x1AF next to transparent neighbours); with vy = 0 the cells of row −1 come from outside the
  map and change the top line y = 16 *(verified: DOSBox captures of M9.13, map-editor.md 9)*.
- **Mouse cursor** **[new]** *(code, emulated)*: the redraw does nothing while `DS:0x0EC8` ≠ 0. Otherwise it first
  hides the game's software mouse cursor (`2965:1107(0)`, only if the cursor is enabled, `DS:0x0DBC` ≠ 0: the
  driver at `2f8a` puts back the 16 × 16 background it saved under the cursor) and at the end restores the earlier
  visibility `DS:0x0DCA` (if it was visible, the cursor is drawn again at the position from INT 33h function 3).
  These pixels belong to the cursor, not to the map: a remake draws the cursor as its own layer on top, and map
  reference frames must not contain it.
- **Draw order:** rows from top to bottom, within a row cells from left to right, within a cell levels from bottom to
  top (painter's algorithm). Per cell the routine `152e:057c` runs levels 0..15 (see *Per-cell procedure*).
- **Transparency:** sprite pixels with index 0 are not drawn (also for the terrain masks) *(verified)*.

## Per-cell procedure (`152e:057c`) **[new]** *(code, emulated)*

Inputs: cell (x, y), its screen position (X, Y), deepest visible level D (15 normally). For each level L = 0..15
(running screen y `Yc = Y − 16 L`, but see the tower quirk):

1. Read `id = DB(L)`, the track sprite `t = DR(L)` and, if the cell has a track index and L < 12, the **track kind**
   `k` = signed byte `DS:0x1D32[t]` (else k = −1). Read the cell's corners and lowest level `m` (capped to D).
   Flag *water3*: `DB(3) == 0x34` and D = 15.
2. **Terrain part** if (k ≠ −3, id ≠ 0x36, m ≤ L, and – only when D < 3 – the corners are flat or D ≥ m) or L < 3,
   and additionally L == m (or L == 3 with *water3*). Otherwise go to step 4.
3. Terrain part (details in *Terrain*): flat cells (all four corners equal and quarter 0 **after capping each corner
   to 4 × D**) get terrain only if empty (id 0xFF) at L ≥ 3 with **at least one uncapped corner above 12**
   **[changed 12-05]** (the earlier text said "all corners ≤ 12"; that reading is wrong but gives the same result at
   D = 15, where capping never happens; with D < 15 a cell above the cut becomes "flat" by capping and then gets a
   terrain part), or empty below level 3, or if id is one of the 14 ids at `DS:0x3382`
   (0x0D, 0x0E, 0x2E, 0x2F, 0x10, 0x11, 0xC0–0xC5, 0x34, 0x35); other flat cells go to step 4.
   - If at least three corners share one value with quarter 0 and the raw lowest level ≤ L: if the level's sprite
     exists (id < 0xFF, the cell type is not 0, and not (own height level > L == D with id 0xFF)), draw the sprite
     first (ids < 2 shifted by `DS:0x0EE2`), then the terrain (p7 = 0). Water ids 0x34/0x35: with D = 15 the water
     sprite, then the terrain with p8 = 2, and the level continues with step 4; with D < 15 only the terrain (p11 = 1).
     If there is no sprite, only the terrain.
   - Otherwise: water ids with *water3* → sprite, then terrain (p7 = 1, p8 = 2), continue with step 4; else terrain
     (p7 = 1, p8 = 0; skipped below level 3 for empty levels unless `DB(3)` is one of the 14 ids).
     Then continue with step 4 if `DS:0x3374[k]` = 1 or 0x20 ≤ id < 0x30.
   - In all other cases step 4 is skipped for this level unless k is 5 or 7.
4. **Sprite part:** if D ≥ 3 and 0x96 ≤ id ≤ 0xA7 → *Office towers*. Otherwise stop the cell if `Yc < clipTop − 16`;
   skip the level if `Yc ≥ clipBottom + 16`; draw `id` (if the cell type ≠ 0 and id < 0xFF; ids < 2 + `DS:0x0EE2`).
   Then, for L < 12 with a track index and k ≠ 0, the track sprite t:
   - below ground (L < 3 and D > L) with k = 4 or 8 (tunnel pieces), first 0x3A (t & 3 ≤ 1) or
     0x39; then, if `MH` bits 6–7 = 3: 0x39 for t & 3 = 0, 0x3A for t & 3 = 2; if bits 6–7 = 0: sprite 3 for t & 3 = 1,
     sprite 7 for t & 3 = 3;
   - for k in {5, 7, 9, 10, 12, 13} the piece is split: draw t − 1, then the vehicles, then t on top;
   - otherwise draw t, then the vehicles.
   **Vehicles** (`1f6e:0b88`, runtime data): 52 records of 64 bytes at `5c31:8A18`; a record is active if bit 0 of
   byte 0 is set; byte 0x17 & 15 = number of cars; car j stands at x = byte 2+3j, y = byte 3+3j, level = byte 4+3j & 15;
   its sprite is `0x140 + byte[0x27 + j]` (only 0x140–0x19F), recoloured with the colour code `DS:0x42[byte 1]`
   (segment from slot `0x629A`, DGROUP in practice; see *Vehicle recolouring* below); sprites < 0x18C with
   id % 16 ≥ 12 are raised by `(t % 4) × 4` pixels *(code, emulated)*.
5. Next level.

**Sprite filter** (`152e:1cfe`, used for every sprite above) *(code, emulated)* **[changed 12-05]**: three independent
skips – 0x36 (soil) unless L == D; anything while the "above the cut" flag `DS:0x5D58` is set (D < level, see below);
0x34/0x35 while the flag `DS:0x74DA` is set (cleared at the start of a level when *water3* holds, set again when the
sprite part starts – so water surfaces only come from the terrain part). Only the soil skip depends on L == D (the
earlier wording "unless L == D" for all three was wrong; it only matters for D < 15). Sprite 0x0F only when L ≥ D.
When L == D: 0xBD → 9, 0xBC → 6, 0xB3 → 0xA, and **[new 12-05]** an office tower storey 0x101–0x110 becomes sprite 2
if the cell's lowest corner level (`31c9:0008`) equals D (so with D = 3 a tower on level-3 ground shows as ground
sprite 2; no `DS:0x0EE2` offset is added to this 2). Then the **variant** replacement (below), then `152e:2066` with
`Yc − 16`. A check "level < 3 → skip" exists in the code but can never be reached (the condition before it is always
true), so underground sprites of levels 0–2 are drawn in the normal view and covered by the levels above.

The level used by the filter is the global level counter `DS:0x644E`; `DS:0x5D58` = (D < that level) is set at the
start of every level of the cell loop and before every tower storey (storey i has level L + i), but **not** before the
tower roof, which therefore uses the flag of the last storey: a roof one level above D is still drawn *(emulated)*.

## Sprite selection and camera *(code, data)*

- Underground sprites: `0x36` (soil, levels 0–2 under normal ground) is not drawn in the normal view; `0x34`/`0x35`
  are water surfaces (special handling with the underground view).
- **Variants** (`152e:2a00`, *code, emulated*): ids `0xA8`–`0xBF` and `0x30`–`0x32` are replaced before drawing,
  **after** the filter above and **before** the special ids and mirroring of `152e:2066` **[answer to M3.4]**.
  - Mode word for id `0xA8`–`0xBF`: `DS:0x35DC + 2 × id` (so the live words are `DS:0x372C`–`0x375A`; 0 = keep,
    1 = scatter, 2 = multi-cell building). Ids `0x30`–`0x32` have no mode entry: they always use scatter kind 0x1E.
    In the German build mode 1 is set for 0xB3, 0xB8, 0xBC, 0xBD (kinds 1, 6, 10, 11), mode 2 for 0xAA–0xAC,
    0xAE, 0xAF, 0xB2, 0xBE, 0xBF *(data)*.
  - Scatter (`152e:2bb0`, ids `0x30`–`0x32` use kind 0x1E, mode-1 ids use kind `id − 0xB2`): with C integer
    division, `h = ((y & 3) + 1) × x / 3 + (18 × y + (y & x)) / 7`; kind 1 → `0x18C + h % 4`; kind 6 → `0x198 + v` with
    `v = MR >> 14` if `v ≠ 3`, else `0x19B + h % 3`; kind 10 → `0x1B0 + h % 5`; kind 11 → `0x1A6 + 8 × ((h % 4) / 2) + h % 2`;
    kind 0x1E → `0x30 + h % 3`. Other kinds return an undefined value in the original; with the shipped table they
    cannot occur (only kinds 1, 6, 10, 11, 0x1E are reachable).
  - Multi-cell building (`152e:2b36`, `k = id − 0xA8`): the byte table `DS:0x3714[k]` holds the footprint (low nibble
    w, high nibble h; only 15 means 16, 0 stays 0 – it occurs only for ids that are not mode 2, which would divide by
    zero); with `y' = y − 2 × level`, `p = x + y' − y'/2`, `q = y' − p`, then `p = (p + 1000w) % w`, `q = (q + 1000h) % h`;
    the sprite is the word at `DS:0x355C + 2 × (Σ_{i<k} w_i h_i + w × q + p)`. The footprints of all 24 ids sum to 220,
    exactly the 220 words `DS:0x355C`–`0x3713` *(data)*. So a building whose cells all hold its id is whole only when
    its anchor has p = q = 0; the building tools snap their cursor to that (ui.md 16.3) **[new 2026-12-07]**. The
    piece-built ids (factories, the airport, tool-15 objects) hold their pieces in the cells and are mode 0.
  - Coordinates **[answer to M3.4]**: the variants use the coordinates the view loop passes in (`DS:0x645A`/`0x6460`,
    set at the start of `152e:057c`) and the current level (`DS:0x644E`), i.e. the **view** coordinates, not the
    mirrored map coordinates. In the 180° view the pattern therefore changes; scatter kind 6 even reads `MR` at the
    unmirrored position (its accessor `1f6e:0008` does not mirror) – a quirk to reproduce only if the rotated view is
    rebuilt exactly.
- **Special ids and mirroring** (`152e:2066`, *code, emulated, verified*) **[extended]**, in this order (full size,
  no rotation; the rotated view first skips or remaps ids, see *180° view* **[changed 12-05]**; half size see
  *Half-size view*):
  1. 0x38 and 0x3B → 0x0C; 0xC7 → the word at `DS:0x61B4` (0 at the Berlin start).
  2. Ids 0x14C–0x18B with `id % 16 ≥ 12`: with `f = MH(cell) >> 6`, the sprite moves down by `(id % 16 − f − 12) × 4`
     pixels.
  3. Ids 0x70–0x77 (water): first the first `height[0x3F] − r` rows of sprite 0x3F at `y + offset[0x3F] + r`, with
     `r` = word `DS:0x3094 + 2 × (4 id + f)`; then the id itself `4 f` pixels higher. The frame source is the cell's
     `MH` bits 6–7, not a timer (this corrects `sprites.md`).
  4. **Mirroring**: `TV.DAT` (512 bytes, one per sprite id): if `TV[id] ≠ 0xFF` the game draws sprite
     `(id / 64) × 64 + TV[id]` mirrored left-right (copied by `31c9:1996`), with that sprite's own y offset and height.
     83 ids use this.
  5. If a colour code is set (`DS:0x0328`, only for vehicles) the sprite is recoloured, see *Vehicle recolouring*.
  6. Sprite 0x1F is a composite: sprite 1 (at its own offset), then 0x1F eight rows lower, then 0x1F at its place.
- Camera *(verified in memory, Berlin at the start)*: the game keeps two map windows; window `w` has its top-left
  cell at `DGROUP:0x0E94 + 2w` / `0x0E98 + 2w`, zoom `0x0ECA + 2w`, deepest level `0x0ED4 + 2w`. The main view's
  screen origin is (32, 16) (`[seg 0x6274]:0xA0CC` x, `0xA0CA` y; the segment comes from `DGROUP:0x6274`). At the start
  of Berlin window 0 shows cell (8, 0), window 1 cell (1, 42). Limits and movement: *Camera limits* below
  **[new 12-05]**.
- The map layers live in EMS: at the start of Berlin `MB` is mapped at `E000:0000`, `MR` at `E400:0000`, `MH` at
  `EC00:0000` (the far pointers above); they equal the map files except for the game's own changes *(verified)*.
- `DS:0x0EE2` **[changed 12-05]** *(code, emulated)* is the **mesh (grid) option**, not a season value: the Options
  window (`270c:0000`, A4.FMT window 0x5D) sets it from its two radio items 1007/1008 to `(item − 1007) × 4` = 0 (no
  mesh) or 4 (mesh), stores it in `DIP.DAT` (4th setting word, default 4, loaded by `270c:041a`) and redraws both map
  windows when it changed. With 4 the ground sprites 0/1 become 4/5 (the variants with mesh lines) and the terrain
  primitive draws mask value 2 as 0x1E instead of 0x1F (and 0x77 for other colours). Rendering the Berlin start view
  with 0 instead of 4 changes 2,322 pixels, all 0x1E ↔ 0x1F and 0x1D ↔ 0x1E, and removes the visible grid on bare
  ground *(emulated)*. The picture routine `4b7c:015e` forces 0 and D = 15 while it renders and restores both after.
- Further tables loaded with `TILE.DAT` (`1177:25e6`): `WIDE.DAT` (512 bytes → `6a1a:61D0`) **[changed 12-05]** is
  the per-sprite row parity of the half-size shrink (only bit 0 is used, see *Half-size view*); `HENKOU.DAT`
  (1536 bytes → `5c31:D7A4`) is read only by the map-picture module `4b7c` (the BMP export that renders the view
  with `152e:0330`): `4b7c:0a5c` passes `5c31:D7A4 + 256 × mode` to `4b7c:0b30`, so it is six 256-byte pixel
  translation tables (*code*; what each mode is for is open). The map view itself never reads it.

## Office towers (ids 0x96–0xA7) **[new]** *(code, emulated, verified)*

The ids 0x96–0xA7 are empty in `T03.X32`; a cell whose level sprite is one of them (normally at level 3) is built
from storeys (`152e:0e0e`, only when D ≥ 3 and levels 0–15 are drawn):

- `k = id − 0x96`, `a = MA[y × 128 + x]`, number of storeys `n = (a & 7) + 1`.
- Static table `DS:0x01FE`, 9 bytes per k: byte 0 = a variant flag, bytes 1–8 = storey sprites (sprite
  `0x100 + byte[1 + i]` for storey i). E.g. k = 2 (0x98) uses 0x101 for every storey; 0x96/0x97 are 5- and 3-storey
  special buildings (0x120–0x127).
- Storey i (i = 0..n−1) is drawn at level L + i (16 pixels higher each); before storey 0 the ground sprite 0x0B is
  drawn at the same place. Clip checks as in step 4 (stop the cell above the clip, skip below it).
- Roof at level L + n (only if the deepest level is not the cell's lowest corner level and D > n + 1): with
  `lo = a & 7`, `hi = (a >> 4) & 7`: if `lo < hi` (still growing) the roof is the word `DS:0x3328 + 2k` (0xFF, 0x100 or
  0x115; 0x115 becomes 0x100 when `(x + y) % 9 == 2`); else, if bit 3 of `a` is set, the word `DS:0x334C + 2k`
  (0x116 or 0x117; 0x117 becomes 0x116 when `(x + y) % 11 == 6`; for k = 5 with variant flag 7 the roof is one level
  lower). Otherwise no roof.
- Bit 7 of `a` is read only by `152e:1002` **[changed 12-05]** *(code)*: that branch of `152e:057c` runs when the
  routine is asked for a level range other than 0..15 (single-cell repaints through `152e:1444`/`1468` after building
  or when vehicles move, which save and restore screen rectangles); it finds the tower's base level in the cell and
  repaints only the storeys inside the range. The full redraw (`152e:0330`, range 0..15) never reaches it, so a
  remake that redraws whole frames does not need it. In Berlin the tower cells have `a` = 0x80 (1 storey), 0x91 (2)
  or 0xA2 (3).
- Quirk: after the roof the level counter advances once more without moving the screen y, so any `DB` sprites above
  a tower would be drawn 16 pixels too low (none exist in the shipped maps as far as checked).

## Vehicle recolouring **[new]** *(code, emulated)*

Car sprites (0x140–0x19F) exist once per shape; the train's livery is applied while drawing (`31c9:13be`, and
`31c9:16aa` in the half-size drawer, same rule):

- The per-cell procedure sets the colour code `c = DS:0x0328` right before it draws a car and clears it to 0 right
  after that car (step 4). `c` is the byte `DS:0x42 + model`, model = vehicle record byte 1. The table at `DS:0x42`
  has meaningful entries for models 0–53 (static, identical in the EXE and all snapshots); entry 0 is 0. `c = 0`
  means no recolouring.
- `c` selects a colour class:

  | c     | 0xDB | 0xCE | 0xE3 | 0xAE | 0xDD | 0xC4 | 0xE4 | 0xBD | 0xD4 | 0xD9 | 0x9C | 0xD3 |
  |-------|------|------|------|------|------|------|------|------|------|------|------|------|
  | class | 0    | 1    | 2    | 3    | 4    | 5    | 6    | 7    | 8    | 9    | 10   | 11   |

  Any other non-zero code leaves the class undefined in the original (an uninitialised local); with the shipped
  table models 0–53 only produce the codes above.
- Every pixel of the sprite with value `v` in 0x10–0x13 becomes the byte `DS:0x4680 + 4 × class + (v − 0x10)`;
  `v` in 0xEC–0xEF becomes `DS:0x46B0 + 4 × class + (v − 0xEC)` (two static 48-byte tables). All other values,
  including 0 (transparent), stay. Example: class 5 maps 0x10–0x13 and 0xEC–0xEF both to 0xE8–0xEB.
- It is a pure per-pixel substitution of the sprite as drawn, so it does not matter whether it is done before or
  after the TV mirroring (the game recolours the mirrored copy); the height shift of step 2 in `152e:2066` and the
  clipping are unchanged.

Check: applied to the remake's output at the pixels whose last write in the oracle run came from a car sprite, this
rule turns all 34 differing pixels of Seattle (cell 45, 89, car sprite 0x142, code 0xC4) into the original's 0xEB
and changes nothing else (251 car pixels in 20 frames).

## Terrain **[new, replaces "in progress"]** *(code, emulated, verified)*

The ground is drawn per cell as two halves (left 16 and right 16 pixels), each a coloured **slope mask** from
`MT.X32` plus a vertical **wall** rectangle below it (`31c9:014a`, colours `31c9:0ce8`, primitive `2f1f:0002`). The
caller passes the four corner heights c = (top, left, right, bottom) in quarter levels (each capped to 4 × D), the
screen x, `Y − 17`, and flags: *p7* (0 = flat-style call from the "three equal corners" branch, 1 = slope call), *p8*
(2 = water variant, else 0), *p11* (2 when D = 15, 1 for the water case below the surface), *p12* (0 if a corner was
capped by D, else 1), *p13* (1 if the raw lowest corner level < 3).

1. If the cell has *water3* (`DB(3) == 0x34`, D = 15) and all four corners are below 12: nothing.
2. `mn`, `mx` = min/max of c; if `mx − mn > 4` nothing. `d = c − mn`.
3. Mask (shape) per half: left `sL = S[d_left × 5 + d_top]`, right `sR = S[d_right × 5 + d_top]` with the 5 × 5 word
   table `S` at `DS:0x4524` (values 0–8 = mask number in `MT.X32`).
4. Top y of each half: `y = Y − 17 − yoff[s] − 4 c_top + 17` (= `Y − yoff[s] − 4 c_top`), `yoff` = `DS:0x44DC`.
   Surface height `w = H[s]` (`DS:0x441E`). Wall height of the left half
   `e = 4 (mx − mn − 4) − w + max(B[d_bottom], WL[d_left])`, right half the same with `WR[d_right]`
   (`WL` = `DS:0x444C`, `WR` = `DS:0x4456`, both 24, 20, 16, 12, 8; `B` = `DS:0x4460` = 32, 28, 24, 20, 16).
5. Colours (`31c9:0ce8`) → left surface, right surface, left wall, right wall:
   - base colour `u = ((p12 == 0) × 6 + p7) × (p8 == 0) + (p7 == 0)` (so normally 1);
   - shade row `r` from the average level `((Σc)/4)/4`: < 2 → 3, < 10 → 2, else 0; slope colour
     `C(i) = word DS:0x4556[17 r + word DS:0x462E[i]]` (the index i can be negative);
   - by corner pattern of c: all equal → all four u; top = left = right → surfaces u, walls `C(9 d3 − d1 + d2)`;
     left = right = bottom → surfaces `C(d2 − d1 − 9 d0)`, walls u; top = left = bottom → left u, right
     `C(9 (d3 − d0) + d2)`; top = right = bottom → left `C(9 (d3 − d0) − d1)`, right u; else all `C(9 (d3 − d0) − d1 + d2)`;
   - if p13 = 1 (cell reaches below level 3): mark sides – all four if p11 = 1 or if 2–4 corners are below 12; if
     exactly one corner is below 12: top → left/right surfaces, left → left surface+wall, right → right surface+wall,
     bottom → both walls; marked entries become 0x67 (soil) when p8 = 0, else 0 (not drawn).
6. Clipping (`31c9:00b8`, `31c9:1016`): one clip rectangle, x0 rounded down and x1 + 1 rounded down to multiples of 8
   (minus 1), y as the view. A cell that sticks out left/right keeps only its visible 8-pixel columns; a cell cut at
   the top or bottom loses rows of the surface first (top) or of the wall first (bottom). (An extra overlay rectangle
   `DS:0xDDB8`/`0xDDBA`/`0xDE66`/`0xDE68` can split the clip into two; 0 in the normal view.) The original's views
   have their edges on the 8-pixel grid; a clip that is not (Modern: a canvas width that is not a multiple of 8, the
   dual view's movable divider, a partial repaint) would let terrain reach up to 7 pixels left of the clip and stop up
   to 7 pixels short of its right edge. **Remake (Modern, #185):** `MapViewport::pixel_clip` clips terrain per pixel
   at the clip's left and right edge (full and half size); Classic keeps the columns.
7. Drawing one half (`2f1f:0002`): a flag = `DS:0x0EE2` (the Mesh option, 0 or 4 from `DIP.DAT`, see below),
   forced to 1 once a colour 0x67 occurs in this cell. Colour 7 means 0x78. Surface (if height ≥ 1 and colour ≠ 0): the 32 × 32 mask number s is copied and its
   pixel values replaced – value 1 → colour, value 2 → colour, except colour 1 (value 2 → 0x1E if the flag ≠ 0 else 0x1F,
   value 1 → 0x1F), colour 0x67 (2 → 0x6B, 1 → 0x67), and other colours with flag 1 or 4 (value 2 → 0x77); the left
   half uses mask columns 0–15 at x, the right half columns 16–31 at x + 16; rows 0..w−1 at the half's top y. Wall
   (if height ≥ 1 and colour ≠ 0; 1 → 0x1F, 0x11 → 0x67): a filled rectangle 16 pixels wide directly below the
   surface, e rows high.
8. The half-size drawer `31c9:06f0` does the same with `MT.X16`, see *Half-size view* **[changed 12-05]**.

## Camera limits (`1e19:0248`) **[new 12-05]** *(code, emulated)*

Every camera change of window w (scroll keys and pad, satellite click, vehicle follow, zoom or level change) ends in
`1e19:0104`, which recomputes the view rectangles (`3df6:1ef0`), clamps the top-left cell of both windows
(`1e19:0248`) and redraws. With the view rectangle left l = `5c31:1B1C + 2w`, right r = `6a1a:4B26 + 2w` (the
satellite panel's x), top t = `5c31:1B18`, bottom b = `6a1a:4B24` (shared by both windows), zoom z and C division:

- x: from 1 to `(l − r) / (32 / z) + 125`. If the left edge is 128 (both left sub-menus open, see *Overlay
  rectangle*) and the window is the only one (window 0 with `DS:0x0EAA` = 0, or window 1 in dual mode) the range
  becomes `1 − 3z` .. max − 3z. In dual mode window 0 additionally shifts both limits by
  `−z × ((DS:0x2E46 + 6a1a:4B28) / 32)` (C division). **Remake (Modern, three views, #187):** window 1, which then
  starts right of window 2's panel but still draws from x 32, shifts both limits by `−z × ((l − 32) / 32)` the same
  way; window 2 starts at x 32 and needs no shift.
- y: from 0 to `((t − b) / 8) × z − ((b − t) mod 8 ≠ 0) + 115`; afterwards bit 0 of y is cleared, so the top row is
  always even and the stagger of the view never changes.
- Main view 448 × 432 with the satellite at stage 3: x 1..111 and y 0..60 at full size, x 1..97 and y 0..6 at half
  size. Column 0 is never the left column; the clamp is applied after the move, so a step that would leave the
  range stops at the limit.

Check: 220 clamp cases (zoom 1 and 2, values inside and outside the range) run through the original routine give
exactly these results *(emulated)*. A widescreen remake keeps the formula with its own l, r, t, b.

**What can ever be seen [new 2026-12-07, #132]:** at both zooms the limits stop the view at map pixels x 32 … 3999
and y 0 … 911 (map pixel = (cell x · 32 + stagger, row · 8)): column 0 and columns 126/127 never show, nor the rows
below the middle of row 114 (camera 1 … 125 − w/32 and 0 … 115 − h/8 plus the view, e.g. 111 + 14 columns and 60 + 54
rows at 448 × 432). A view larger than that part (widescreen at half size) gets the minimum camera and shows the
never-shown border: in the shipped maps those rows hold cut water and walls, which looked like stray pixels below
the map. Remake, Modern (`MapViewport::world_edge`, `render::kWorldPixels`): only that part is drawn, on the cleared
background, with a 24-pixel (12 at half size) earth band below its front edge (the bare-ground wall colours 0x1E,
the last 4 rows 0x1D) that takes the water sprite's colour under columns whose edge cell has water on its ground
level; the view's bottom for the limits ends at the bottom bar, so the last rows are never behind the centred bar.
**[new 2026-12-07, #217]** The same earth slab continues along the left and right edge (12 pixels, 6 at half size, the
outermost 4 / 2 in 0x1D, water colour where the edge cell of that row has water) and everything outside the slab is
filled with the neutral dark grey 0x20 (a dark entry of the daylight palettes) instead of black, so the finished
edge stays visible when the view is larger than the world (half size, tall canvases, the dual view).
Classic: unchanged (its 640 × 480 view never reaches past that part).

Movement: one step moves the top-left cell by (±s, 0) columns or (0, ±2s) rows, the diagonals by (±s, ±2s), where
s = the window's movement index `DS:0x1F0C + 2w` (1..99); details of the input in [`../ui.md`](../ui.md) section 4.4.
On screen a column step is 32 pixels (16 at half size) and a row-pair step 16 pixels (8), so a diagonal step moves
along the slope of the isometric grid.

Vehicle follow (`1177:2f66`, a number in the right panel's grid) **(verified: DOSBox, #225)**: if vehicle record n
(`5c31:8A18 + 64n`, n = the grid number − 1) is active, `vx = ((32 − l)/32) × z + x_v − (((r − l)/32) × z)/2 − 1` and
`vy = y_v − 2 × (level_v & 15) − (((b − t)/8) × z)/2` with x_v, y_v, level_v = record bytes 2, 3, 4 (the first
car), with l, r and z of window w but t = `5c31:1B18` and b = `6a1a:4B24` shared (window 0's); if that differs from
the camera, the window is clamped and redrawn as for code 0x35 and the marker moves. Checked with the tick gate on
Berlin: zoom 1 (vehicle (109, 92) → (101, 63), camera 101, 60 after the clamp), zoom 2 ((92, 34) → (77, −22),
camera 77, 0; (21, 57) → (6, 1), camera 6, 0 with bit 0 cleared) and window 0 in the dual view (l 352: (21, 57) →
camera 8, 28 at zoom 1; (106, 87) → (81, 31), camera 81, 6 at zoom 2). Window 1's own grid needs its panel at stage
2 or 3 and was not clicked; it differs only in l, r and z.

**Overlay rectangle** *(code)*: `3df6:1ef0` also sets `DS:0xDE68`, `0xDDBA` (x 32..128) and `0xDE66`, `0xDDB8`
(top and bottom) to the area covered by an open 128-pixel left sub-menu (`MENUC1B` and/or `MENUC3B`/`MENUC4B`;
bottom = the view bottom, 0xE8, or the height of a submenu list), and to 0 when none is open; the sprite and
terrain clipping (`152e:1cfe`, `31c9:1016`) leave this rectangle untouched. When both sub-menus are open the view's
left edge itself moves to x = 128 instead. Exact split rules of the clip are not needed for the normal view (all 0).

## Half-size view (zoom 2, "DISPLAY SET: WIDE") **[new 12-05]** *(code, emulated)*

Zoom `DS:0x0ECA + 2w` = 2 is chosen in the display window of the train panel (button event 0x96, A4.FMT window 20,
items 1000/1001 → zoom 1/2, see [`../ui.md`](../ui.md) 4.4); this is the manual's "DISPLAY SET: NORMAL / WIDE". It
shows twice as many columns and rows at half size:

1. **Cells** (`152e:0330`): rows from `vy + y0/8 − 3` (this start is not scaled) up to (excluding)
   `min(127, vy + 2 × (y1/8) + 30)`, columns from `vx + x0/32 − 1` up to (excluding) `min(127, vx + 2 × (x1/32) + 1)`;
   full main view: rows vy − 1 .. vy + 141 (at most 126), columns vx .. vx + 30.
2. The per-cell procedure runs **unchanged in virtual full-size coordinates**: cell positions as at zoom 1, and the
   clip rectangle scaled about the view origin, `x' = 2 (x − ox) + ox`, `y' = 2 (y − 16) + 16` (ox = 32, 16 = top);
   for the main view the per-cell clip tests use x 32..927, y 16..879.
3. **Sprites** (`152e:1cfe`): after the filter and variant the position and clip are mapped back,
   `x = (X − ox) / 2 + ox`, `y = (Yc − 16 − 16) / 2 + 16` (C division; all values are multiples of 8, so exact).
   `152e:2066` then draws the half-size sprite: 0x38/0x3B/0xC7 as at full size; ids 0x14C–0x18B with id % 16 ≥ 12
   move down by `2 × (id % 16 − f − 12)`; water 0x70–0x77 draws the shrunken 0x3F through the partial drawer
   `31c9:1392` with height `height[0x3F] / 2` and frame offset `r / 2` (r from `DS:0x3094` as at full size) at
   `y + (offset[0x3F] + 1) / 2`, then moves y up by `2f`; mirrored ids (`TV.DAT`) shrink the source sprite with
   *its own* parity and then mirror the 16-pixel rows (`31c9:1aa0`); cars are recoloured on the shrunken pixels
   (`31c9:16aa`, same rule); 0x1F = half sprite 1 at `y + (offset[1] + 1) / 2`, half 0x1F at
   `y + (offset[0x1F] + 1) / 2 + 4`, then 0x1F at its place. Every half sprite is 16 pixels wide,
   `height / 2` rows (at most 16), at `(x, y + (offset + 1) / 2)`, index 0 transparent, clip inclusive
   (`2965:4ceb`).
4. **Shrink** (`152e:2728`, rule in [`sprites.md`](sprites.md)): the row parity is bit 0 of `WIDE.DAT[id]`
   (1 = rows 0, 2, 4 …, 0 = rows 1, 3, 5 …); the other bits of `WIDE.DAT` are not used. The last shrunken id is
   cached (`DS:0x1E8C`), which does not change the result.
5. **Terrain** (`31c9:0104` → `31c9:06f0` when the zoom argument is 2): inputs as at full size (virtual X and
   `Y − 17`). Water and steepness exits as at full size; `x = (X − ox) / 2 + ox`, `y = (Y − 17 − 16) / 2 + 16`;
   masks s from `DS:0x4524` as at full size; top of each half `y − yoffH[s] − 2 c_top + 9` with `yoffH` = word
   table `DS:0x4500`; surface height `(H[s] + 1) / 2`, wall height `(e + 1) / 2` (e and colours as at full size).
   Horizontal clip by whole 8-pixel halves: if x < L then nothing if x + 15 < L, else only the right half; else if
   R < x + 15 then nothing if R < x, else only the left half; else both. Vertical clip of each half exactly as at
   full size with T and B. For the main view L, R, T, B = 32, 479, 16, **448** (`31c9:1016` at zoom 2).
6. **Terrain primitive** (`2f1f:0002` in half mode): left half at x, right half at x + 8; the 16 × 16 mask s of
   `MT.X16` is recoloured like the 32 × 32 one (in half mode value 2 becomes 0x77 for any non-zero flag, which is
   the same for the flags 0, 1, 4 that occur) and drawn 16 wide at x (left) or x − 8 (right) from row `clipdy`, with
   the clip `x .. x + 7`, `top .. top + height` **inclusive** – one mask row more than the surface height. The wall
   is a filled rectangle `x .. x + 7`, `top + height .. top + height + wall` **inclusive** (wall + 1 rows; it covers
   that extra mask row). Both off-by-one rows are part of the original look.

Check *(emulated)*: for Berlin, Seattle and Wien at cameras (40, 4), (90, 6), (1, 2) plus Berlin (8, 0) the
per-cell draw lists of the original equal this description in all 38,564 cells (41,878 sprite and 12,103 terrain
calls); replaying only the original's blits and fills with the stated semantics gives exactly its frame
(1,931,379 map pixels written, 0 different); every sprite call produces the stated half sprite and position
(41,878 of 41,878), every terrain-primitive call the stated mask and rectangle (12,571 of 12,571) and every terrain
call the stated primitive arguments (14,764 of 14,764). No DOSBox capture at half size exists yet, so this is not
*(verified)*. The redraw leaves 683 of 193,536 view pixels unwritten at Berlin (8, 0) (gaps between half sprites;
they keep the previous screen content).

## Deepest level D < 15 (cut and underground view) **[new 12-05]** *(code, emulated)*

D = `DS:0x0ED4 + 2w` is chosen in the level window (train-panel button 0x98, A4.FMT window 22, `1177:2650`): its 16
buttons send 0x22C..0x23B and set D = 0x23B − event (0..15); closing redraws the window if D changed. All effects
are in the per-cell procedure above: corners capped to 4D (p12 = 0 when any corner is above 4D), lowest level
capped to D, *water3* and p11 = 2 only at D = 15, levels above D skipped by the filter (except the tower roof
quirk), soil only at L == D, 0xBD/0xBC/0xB3 and tower storeys replaced at L == D, towers only for D ≥ 3, tunnel
pieces below ground only for L < D.

Check *(emulated)*: per-cell lists of the original equal this description for 3 maps × 4 cameras × D in
{15, 14, 12, 9, 6, 5, 4, 3, 2, 1, 0}: 132 runs, 116,160 cells, 89,078 sprite and 20,082 terrain calls, 0
different (with the two corrections of 12-05 in step 3 and the filter). Rendering those lists with the full-size
drawers matches the original frame pixel for pixel: 3 maps × 3 cameras × D in {12, 6, 3, 2, 1, 0}, 54 frames,
9,124,470 written map pixels, 0 different.
The original also visits row −1 (outside the map, reading the bytes before the layers); at D = 0 this gives soil
sprites in row −1 (16 cells per view at vy = 0). A remake skips row −1; whether any of those pixels can show at the
top edge is not checked.

## 180° view **[new 12-05]** *(code, emulated)*

Train-panel button 0x97 opens A4.FMT window 21; its items set `DS:0x0ECE + 2w` to 0/1 (1002 toggles). While the
value is 1, `1177:0ea6` draws one rotated picture: it saves the camera, replaces it with the mirrored camera
`vx' = 2 (64 − z × l/32) − vx − z × (r − l)/32`, `vy' = 118 − vy − H` with H = z × (b − t)/8 (if `vy' + H > 114`
then `vy' = 114 − H`), sets `DS:0x0ED2` = 1, redraws through `1e19:0104` (so the clamp of *Camera limits* applies),
then sets `DS:0x0ED2` = 0 and restores the camera. The picture stays until the window is closed (Esc resets the
value to 0 and redraws normally); nothing can be built meanwhile. With `DS:0x0ED2` = 1:

- **Accessors** mirror the cell: type, track/road index, `DB`/`DR` sprites and `MA` are read at
  (127 − x, 127 − y). The height accessor `1f6e:1c2e` combines two cells: bits 0–5 (the corner height) from the
  linear index `(127 − y) × 128 + 128 − x` (the right neighbour of the mirrored cell; for x = 0 the first cell of the
  next row, for (0, 0) the byte after the layer), bits 6–7 (animation phase) from (127 − x, 127 − y). (A cell stores
  its left corner point; after the turn the view cell's left corner is the mirrored cell's right corner.) Writing
  heights (`1f6e:1d16`) does nothing.
- Variants keep using view coordinates and scatter kind 6 reads `MR` unmirrored, as described above (now checked).
- **`152e:2066`** first applies 0x38/0x3B/0xC7, then drops ids 0x12–0x1B, 0x1D, 0xC6, 0x140–0x18B (all cars),
  0x190–0x196 and 0x1A5, and remaps: id < 0xE0 → byte `DS:0x3454 + id`; 0x128–0x133 → 0x100 + byte
  `DS:0x340C + id`; 0x1D0–0x1D3 → 0x100 + byte `DS:0x3370 + id`; 0x1EC–0x1EF → 0x100 + byte `DS:0x3358 + id`
  (four static tables, together `DS:0x3454..0x3547`); all other ids stay. Then steps 2–6 as usual.

Check *(emulated)*: per-cell lists equal for 3 maps × 3 cameras (9,216 cells, 8,948 sprite and 2,859 terrain
calls); replaying the traced calls with this remap and the full-size drawers reproduces the original frame for
4 snapshots × 4 cameras plus Berlin (40, 60) (17 frames, 2,473,885 written map pixels, 0 different). The drop list
was not exercised (no such ids in those views).

## Satellite map (minimap) **[new 12-05]** *(code, emulated)*

The top part of the right panel of every open map window (`DS:0x0EA8 + 2w` ≠ 0). Layout and controls of the panel
are in [`../ui.md`](../ui.md) 4.4; this section is the picture.

- **Geometry**: stage s = `DS:0x0EAC + 2w` (1..3), panel width P = byte `DS:0x489C + s` (48, 96, 160), panel x
  `x_sat = DS:0x0EA4 + 2w − P` (640 − P for window 0). Map box X1 = x_sat + 18 .. X2 = x_sat + 35 / 75 / 138
  (stage 1/2/3; from the per-stage hit-table patch `DS:0x4850`), y 23..143.
- **Pixels** (`3df6:05a6` → `3df6:09c0`): map rows 6..126, row r at y = r + 17, one pixel per row. Columns from the
  scroll offset e = `DS:0x0EB4 + 2w`, in groups of four, two pixels per column; group g starts at
  x = X1 + 8g; columns e .. e + n − 1 with n = `(x2 − 18) / 2`, plus 4 at stage 1 (x2 = 35/75/138), i.e.
  n = 12 / 28 / 60 for stage 1 / 2 / 3. An even row draws `c0 c0 c1 c1 c2 c2 c3 c3`, an odd row
  `p c0 c0 c1 c1 c2 c2 c3` with p = the last colour of the previous group (odd rows are shifted one pixel right).
  The first two pixels of every row are the frame colours 0xBF, 0xBB instead. At stage 1 the last group is
  `c0 c0` (even) or `p c0` (odd) followed by `0xBB 0xBF 0xBF 0xBF 0xBB 0xBB` (right frame).
  Never shown: rows 0–5 and 127, and columns past e + count − 1 (e ≤ 58 / 86 / 78 for stage 3 / 2 / 1, so
  columns 118..127 never appear at stage 3).
- **Colour per cell** (`3df6:0fa0`), T = the 256-byte table `DS:0x499E` (sprite id → palette index, 0 = none):
  if the cell has a track/road index, the first level L from 11 down to 0 whose `DR` sprite is not 0xFF and has
  T ≠ 0 gives T[sprite]; otherwise, if the cell type is not 0, T[`DB(type, max(3, lowest corner level))`] if ≠ 0;
  otherwise 0xC3. Examples: water 0x34/0x35 → 0xD3, office towers → 0xA8, grass ids 0–2 → 0x94.
- **Scroll bar** (y 145..152): track `X1..X2` filled with 0x0F; thumb with k = byte `DS:0x4898 + s` (12, 4, 2),
  A = byte `DS:0x4890 + s` (1, 7, 31), B = byte `DS:0x4894 + s` (3, 7, 31): centre `c = 2e / k + A + X1`, box
  `c − A .. c + B`, shifted to lie inside X1..X2, outline 0x90 and inside 0xBF; then e is recomputed as
  `((c − A − X1) × k) / 2`. So e is a multiple of 6 at stage 1 and of 2 at stage 2, and at most 78 / 86 / 58.
- **View marker** (`3df6:1092`): centre `cx = X1 + 2 (vx − e) + z × Wc + 2z × (l/32 − 1)`,
  `cy = vy + 23 + z × Hh` with Wc = (r − l)/32 (14) and Hh = ((b − t)/8)/2 (27); rectangle `cx ± z Wc`,
  `cy ± z Hh`, drawn as four lines that **XOR** the screen with 0x0F (the four corner pixels are hit twice and keep
  their colour), clipped – not shifted – to X1..X2 × 23..143. The previous marker is erased by XOR-ing it again.
  Berlin start: x 514..542, y 23..77.
- **Click** (`3df6:1a6a`): while the cursor is over the map box a second XOR rectangle of the same size follows it
  (shifted to stay inside the box); a click (event 0x9D) sets `vx = (cx − X1 − z Wc) / 2 + e`,
  `vy = cy − 23 − z Hh` from that rectangle's centre (minus 3z when both left sub-menus are open in single-window
  mode, minus `z × (DS:0x9B72 / 32)` for window 0 in dual mode), then clamps and redraws (`1e19:0104` with code 0x35).
  The shift keeps the rectangle inside: `cx` in `X1 + z Wc .. X2 − z Wc`, `cy` in `23 + z Hh .. 143 − z Hh`
  (C division by 2 for vx). Check: 168 clicks (zoom 1/2, e = 0/30, 7 × 6 cursor positions incl. the box edges) run
  through `3df6:1e36` + `3df6:1a6a` in the emulator give exactly this camera *(emulated)*.
- **Redraw timing**: the whole map part (`3df6:0594` = `05a6(w, 6, 127)`, rows 6..126) when the panel is drawn (frame, stage change,
  dual-mode changes) and after a thumb move; single rows `05a6(w, y, y + 1)` for both windows after each
  construction step on row y (`454e:1570`). Nothing else refreshes it, so changes made by the simulation (town
  growth, cleared sites) stay stale until then: compared with the map in memory the captures differ in 6 (Berlin
  start), 56 (Berlin-1) and 136 (Wien) panel pixels, always pairs of one cell.
  The marker is redrawn after pad scrolling, satellite click, vehicle follow, zoom and stage changes, but **not**
  after the Right-Shift keyboard scroll (no call on that path; to be confirmed in the game).

Check *(emulated)*: the drawer run in the emulator equals this rule for Berlin, Seattle and Wien at stages 3, 2, 1
with four scroll offsets each plus the rotated accessors (39 runs, 326,216 pixels, 0 different); with the marker the
emulated panel equals the raw captures except the stale cells named above (Berlin start: 6 of 34,560 panel pixels).

## Remake: map overlays (Modern, issue #261) *(remake)*

A drawing layer that is not in the original: after the map picture of a view is finished (all of the above, the HD map
layer's 8-bit snapshot included) the cells with an overlay level are tinted. Each tinted cell is its **surface
diamond** (`render::cell_diamond`: corners at their heights from MH, the 180 degree view mirrored, half size scaled
about the view origin; row and column 127 are never drawn). The cells are visited in the reverse of the draw order
(rows from the bottom, in the 180 degree view in view coordinates) and every pixel of the clip is tinted at most once,
so where a high cell covers a low one only the visible cell's level shows; a cell without a level also claims its
pixels. A pixel becomes the palette entry nearest to `45 % tint + 55 % pixel` in RGB (the same 8-bit rule as the
disabled look of #209 and the ghost preview), so the 8-bit picture stays the authority: picking, screenshots and the
Classic picture are unchanged, and the tint is applied after `end_hd_map` takes its snapshot so that the HD layer does
not show through the tinted pixels. What the levels mean is in [`../ui.md`](../ui.md) 20.

## Prototype status

The local prototype (reimplementation of `152e:0330`/`057c`/`1cfe`/`2066`/`2a00`, the tower and terrain rules above)
renders the Berlin start view (window 0 at cell 8, 0) **identical to the raw capture in 100 % of the map pixels not
covered by the message box** (164,864 of 164,864; 85.2 % of the whole map area x 32..479, y 16..447 because the
newspaper box covers the rest). Before this work package: 54.5 % (earlier quoted 64.5 % with a different count).
Its draw lists (sprite ids with positions, terrain calls with all parameters) are identical to those of the game's
routine run in an emulator on the same snapshot for six view positions ((8,0), (40,60), (60,10), (90,90), (20,100),
(100,30); 6,968 sprite calls, 1,086 terrain calls) when the runtime map layers and vehicle table are used.
**[new 12-05]** A local extension of it with zoom, deepest level and rotation (plus local checkers for the half-size
drawers and the satellite) produced the *(emulated)* counts of the new sections above.

## Open

- Meaning of `DC.DAT`; `MH` bits 6–7 beyond the water/animation use; `MA` bits 4–6 ("target storeys"?).
- **[changed 12-05]** Closed: `152e:1002` (partial level ranges only), D < 15, the 180° view, the half-size zoom,
  `WIDE.DAT`, the mesh option `DS:0x0EE2`, the satellite map. Still open: the six translation tables of
  `HENKOU.DAT` (picture export, not the view); the exact split rules of the overlay rectangle (only used while a
  left sub-menu is open); the 180° drop list (no example seen); row −1 at D ≤ 2 near the top edge.
- Not yet compared with DOSBox captures (only with the original code in the emulator): half size, D < 15, the
  180° view, satellite stages 1/2 and scrolled satellite. Captures with these settings would make them *(verified)*.
