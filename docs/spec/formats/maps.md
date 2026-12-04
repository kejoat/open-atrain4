# Maps and saves: map layers and the isometric view (German CD build)

Own description from reverse engineering (ADR 0009), work package M3.1/M3.2 (in progress). Addresses as in
[`palettes.md`](palettes.md); `5c31:` is the game's second data segment, `DS:` is DGROUP. *(code)* = read from the
code, *(data)* = checked against map files, *(prototype)* = a local test renderer built from this description draws
recognisable maps, *(emulated)* = the description produces exactly the same draw calls as the game's own routine run
in a CPU emulator on a memory snapshot, *(verified)* = pixel-checked against the running game.

Changes of 2026-12-04 (M3.2) are marked **[changed]** or **[new]**; everything else keeps its earlier meaning.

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
  factor `DS:0x0ECA + 2w` (1 = full size, 2 = half size, see `sprites.md`), deepest visible level `DS:0x0ED4 + 2w`
  (15 = above ground; smaller values cut the view for the underground mode).
- **Redraw of a screen rectangle** **[new]** (`152e:0330`, arguments window, x0, y0, x1, y1; the full main view is
  (32, 16)–(480, 448)): rows `vy + y0/8 − 3` up to (excluding) `min(127, vy + zoom × (y1/8) + 30)`, columns
  `vx + x0/32 − 1` up to (excluding) `min(127, vx + zoom × (x1/32) + 1)` (C division). So row/column 127 is never drawn
  and the first row can be −1 (the original then reads outside the map; a remake should skip negative rows). The clip
  rectangle is x0..x1−1 (sprites), y0..y1−1. For the main view this is x 32..479, y 16..447 *(verified)*.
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
3. Terrain part (details in *Terrain*): flat cells (all corners equal, quarter 0) get terrain only if empty (id 0xFF)
   at L ≥ 3 with all corners ≤ 12, or empty below level 3, or if id is one of the 14 ids at `DS:0x3382`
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

**Sprite filter** (`152e:1cfe`, used for every sprite above) *(code, emulated)*: unless L == D, skip 0x36 (soil),
skip anything when L > D, skip 0x34/0x35 while the flag `DS:0x74DA` is set (cleared at the start of a level
when *water3* holds, set again when the sprite part starts – so water surfaces only come from the terrain part). Sprite 0x0F only when L ≥ D. When L == D: 0xBD → 9,
0xBC → 6, 0xB3 → 0xA (and 0x101–0x110 at the deepest level → 2 under a condition on the corners, open). Then the
**variant** replacement (below), then `152e:2066` with `Yc − 16`. A check "level < 3 → skip" exists in the code but
can never be reached (the condition before it is always true), so underground sprites of levels 0–2 are drawn in the
normal view and covered by the levels above.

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
    exactly the 220 words `DS:0x355C`–`0x3713` *(data)*.
  - Coordinates **[answer to M3.4]**: the variants use the coordinates the view loop passes in (`DS:0x645A`/`0x6460`,
    set at the start of `152e:057c`) and the current level (`DS:0x644E`), i.e. the **view** coordinates, not the
    mirrored map coordinates. In the 180° view the pattern therefore changes; scatter kind 6 even reads `MR` at the
    unmirrored position (its accessor `1f6e:0008` does not mirror) – a quirk to reproduce only if the rotated view is
    rebuilt exactly.
- **Special ids and mirroring** (`152e:2066`, *code, emulated, verified*) **[extended]**, in this order (full size,
  no rotation; the rotated view first remaps ids through `DS:0x3454` and others, open):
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
  of Berlin window 0 shows cell (8, 0), window 1 cell (1, 42).
- The map layers live in EMS: at the start of Berlin `MB` is mapped at `E000:0000`, `MR` at `E400:0000`, `MH` at
  `EC00:0000` (the far pointers above); they equal the map files except for the game's own changes *(verified)*.
- `DS:0x0EE2` (added to sprite ids 0 and 1, and passed to the terrain colours) is 4 in the EXE and at the Berlin
  start; that it changes with the season is a *hypothesis*.
- Further tables loaded with `TILE.DAT` (`1177:25e6`): `WIDE.DAT` (512 bytes → `6a1a:61D0`, used by the half-size
  drawer) and `HENKOU.DAT` (1536 bytes → `5c31:D7A4`): role open. They are not used for the office towers.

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
- Bit 7 of `a` is used by the partial (underground) view (`152e:1002`, open). In Berlin the tower cells have
  `a` = 0x80 (1 storey), 0x91 (2) or 0xA2 (3).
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
   `DS:0xDDB8`/`0xDDBA`/`0xDE66`/`0xDE68` can split the clip into two; 0 in the normal view.)
7. Drawing one half (`2f1f:0002`): a "season" flag = `DS:0x0EE2`, forced to 1 once a colour 0x67 occurs in this
   cell. Colour 7 means 0x78. Surface (if height ≥ 1 and colour ≠ 0): the 32 × 32 mask number s is copied and its
   pixel values replaced – value 1 → colour, value 2 → colour, except colour 1 (value 2 → 0x1E if the flag ≠ 0 else 0x1F,
   value 1 → 0x1F), colour 0x67 (2 → 0x6B, 1 → 0x67), and other colours with flag 1 or 4 (value 2 → 0x77); the left
   half uses mask columns 0–15 at x, the right half columns 16–31 at x + 16; rows 0..w−1 at the half's top y. Wall
   (if height ≥ 1 and colour ≠ 0; 1 → 0x1F, 0x11 → 0x67): a filled rectangle 16 pixels wide directly below the
   surface, e rows high.
8. The half-size drawer `31c9:06f0` does the same with `MT.X16` (open in detail).

## Prototype status

The local prototype (reimplementation of `152e:0330`/`057c`/`1cfe`/`2066`/`2a00`, the tower and terrain rules above)
renders the Berlin start view (window 0 at cell 8, 0) **identical to the raw capture in 100 % of the map pixels not
covered by the message box** (164,864 of 164,864; 85.2 % of the whole map area x 32..479, y 16..447 because the
newspaper box covers the rest). Before this work package: 54.5 % (earlier quoted 64.5 % with a different count).
Its draw lists (sprite ids with positions, terrain calls with all parameters) are identical to those of the game's
routine run in an emulator on the same snapshot for six view positions ((8,0), (40,60), (60,10), (90,90), (20,100),
(100,30); 6,968 sprite calls, 1,086 terrain calls) when the runtime map layers and vehicle table are used.

## Open

- Meaning of `DC.DAT`; `MH` bits 6–7 beyond the water/animation use; `MA` bits 4–6 ("target storeys"?) and bit 7.
- The partial/underground view (`152e:1002`, levels other than 0..15, D < 3), the 180° view remaps in `152e:2066`,
  the half-size zoom (`152e:2728`, `31c9:06f0`, `WIDE.DAT`), `HENKOU.DAT`.
- The overlay clip rectangle.
- The minimap/satellite view (top right).
