# Maps and saves: map layers and the isometric view (German CD build)

Own description from reverse engineering (ADR 0009), work package M3.1/M3.2 (in progress). Addresses as in
[`palettes.md`](palettes.md); `5c31:` is the game's second data segment. *(code)* = read from the code,
*(data)* = checked against map files, *(prototype)* = a local test renderer built from this description draws
recognisable maps, *(verified)* = pixel-checked against the running game.

## Files of a map / save folder *(code, data)*

The loader `4917:069e` reads the files of `MAPnn\` (or `SAVnn\`) straight into these buffers (saving uses the same
table, `4917:0a60`):

| File | Size | Buffer | Content |
|---|---|---|---|
| `MB.DAT` | 16,384 | far pointer `DS:0xD71C` | 128 × 128 bytes, cell index `y × 128 + x`: low 8 bits of the **cell type** |
| `MR.DAT` | 32,768 | far pointer `DS:0x9718` | 128 × 128 × u16 LE: bits 0–9 = **track/road entry** (index into `DR.DAT`), bits 12–13 = bits 8–9 of the cell type |
| `MH.DAT` | 16,384 | far pointer `DS:0xD720` | 128 × 128 bytes, **transposed** (index `x × 128 + y`): height of the cell's corner point, see below |
| `MA.DAT` | 16,384 | `5c31:971C` | 128 × 128 bytes (meaning open) |
| `DB.DAT` | 8,192 | `5c31:1D46` | 512 cell types × 16 levels: **sprite id per level** (`0xFF` = nothing) |
| `DR.DAT` | 12,288 | `5c31:4946` | 1024 track/road entries × 12 levels: sprite id per level (`0xFF` = nothing) |
| `DC.DAT` | 3,072 | `5c31:3D46` | meaning open |
| `AP.DAT` | 700 | `5c31:794C` | (trains/stations, open) |

So a map carries its own catalogue (`DB`, `DR`); the cells only point into it.

Accessors: cell type = `MB[i] + (((MR[i] >> 12) & 3) << 8)` (`1f6e:02b4`); sprite at a level =
`DB[type × 16 + level]` (`1f6e:0294`); track/road sprite at a level (levels 0–11 only) = `DR[(MR[i] & 0x3FF) × 12 +
level]` (`1f6e:0536`). When the view is rotated by 180° (`DS:0x0ED2` ≠ 0) every accessor mirrors the coordinates to
`(127 − x, 127 − y)`.

## Heights *(code, data)*

`MH.DAT` values: bits 2–5 = height level 0–15 (`(v >> 2) & 15`), bits 0–1 = quarter steps, bits 6–7 = flags (open).
On the Berlin map almost every value is 12 (level 3, the normal ground); 9–11 occur at the river. Levels 0–2 lie below
the ground (underground view). The terrain drawer takes the four corner heights of a cell (`31c9:0008`: the cell's own
value and three neighbours, depending on whether the row is even or odd).

## The isometric view *(code, prototype)*

- The 128 × 128 grid is a **staggered** isometric layout: rows are 8 pixels apart, odd rows are shifted right by 16
  pixels, cells are 32 pixels wide (the sprite width).
- Screen position of cell (x, y) in a map window with top-left cell (vx, vy) and window origin (ox, oy)
  (`152e:0330`): `X = (x − vx) × 32 + (y & 1) × 16 + ox − 16`, `Y = (y − vy − 1) × 8 + oy`. Each level raises the
  position by 16 pixels; the sprite's own y offset from `TILE.DAT` is added.
- Per map window `w` (several windows can exist): top-left cell `DS:0x0E94 + 2w` (x) and `DS:0x0E98 + 2w` (y), zoom
  factor `DS:0x0ECA + 2w` (1 = full size, 2 = half size, see `sprites.md`), deepest visible level `DS:0x0ED4 + 2w`
  (15 = above ground; smaller values cut the view for the underground mode).
- **Draw order:** rows from top to bottom, within a row cells from left to right, within a cell levels from bottom to
  top (painter's algorithm).
- Per cell (`152e:057c`): for each level the terrain part is drawn first (procedural, see below), then the cell-type
  sprite and the track/road sprite of that level; sprite ids below 2 are shifted by `DS:0x0EE2` (season-dependent
  ground, *hypothesis*); several special cases (ids 0x34/0x35, 0x36, levels below 3) are still open.

## Sprite selection and camera *(code, data)*

- Underground sprites: `0x36` (soil, levels 0–2 under normal ground) is not drawn in the normal view; `0x34`/`0x35`
  are water surfaces (special handling with the underground view).
- **Variants** (`152e:2a00`, *code, prototype*): ids `0xA8`–`0xBF` and `0x30`–`0x32` are replaced before drawing.
  The mode per id is a word table at `DS:0x35DC` (0 = keep, 1 = scatter, 2 = multi-cell building).
  - Scatter (`152e:2bb0`, ids `0x30`–`0x32` use kind 0x1E, mode-1 ids use kind `id − 0xB2`): with C integer
    division, `h = ((y & 3) + 1) × x / 3 + (18 × y + (y & x)) / 7`; kind 1 → `0x18C + h % 4`; kind 6 → `0x198 + v` with
    `v = MR >> 14` if `v ≠ 3`, else `0x19B + h % 3`; kind 10 → `0x1B0 + h % 5`; kind 11 → `0x1A6 + 8 × ((h % 4) / 2) + h % 2`;
    kind 0x1E → `0x30 + h % 3`. So fields, forests and similar areas get a fixed pseudo-random look per position.
  - Multi-cell building (`152e:2b36`, `k = id − 0xA8`): the byte table `DS:0x3714[k]` holds the footprint (low nibble
    w, high nibble h, 15 means 16); with `y' = y − 2 × level`, `p = x + y' − y'/2`, `q = y' − p`, then
    `p = (p + 1000w) % w`, `q = (q + 1000h) % h`; the sprite is the word at `DS:0x355C + 2 × (Σ_{i<k} w_i h_i + w × q + p)`.
- **Mirrored sprites** (`152e:2066`, *code, prototype*): `TV.DAT` (512 bytes, one per sprite id): if `TV[id] ≠ 0xFF`
  the game draws sprite `(id / 64) × 64 + TV[id]` mirrored left-right (copied by `31c9:1996`), with that sprite's own
  y offset and height. 83 ids use this.
- Ids `0x96`–`0xA7` are empty in `T03.X32` (height 0 in `TILE.DAT`); the cells using them (e.g. the office towers of
  Berlin) must be drawn from sprites the game builds at runtime (*hypothesis*; candidates `31c9:13be`/`16aa`).
- Prototype status: the Berlin start view (window 0 at cell 8, 0) matches a raw capture in 64.5 % of the map area's
  pixels with the rules above (terrain walls, runtime sprites and the remaining special cases still missing).
- Further tables loaded with `TILE.DAT` (`1177:25e6`): `WIDE.DAT` (512 bytes → `6a1a:61D0`) and `HENKOU.DAT` (1536
  bytes → `5c31:D7A4`): role open.
- Camera *(verified in memory, Berlin at the start)*: the game keeps two map windows; window `w` has its top-left
  cell at `DGROUP:0x0E94 + 2w` / `0x0E98 + 2w`, zoom `0x0ECA + 2w`, deepest level `0x0ED4 + 2w`. The main view's
  screen origin is (32, 16) (`[seg 0x6274]:0xA0CC` x, `0xA0CA` y; the segment comes from `DGROUP:0x6274`). At the start
  of Berlin window 0 shows cell (8, 0); a test render from that position matches the capture's layout (river,
  bridges, empty area).
- The map layers live in EMS: at the start of Berlin `MB` is mapped at `E000:0000`, `MR` at `E400:0000`, `MH` at
  `EC00:0000` (the far pointers above); they equal the map files except for the game's own changes *(verified)*.

## Terrain *(code, in progress)*

The ground surface and its side walls are drawn procedurally from the four corner heights (`31c9:014a`, half size
`31c9:06f0`), clipped against 8-pixel-wide columns, with lookup tables at `DS:0x4524` (5 × 5 corner combinations),
`DS:0x441E`, `0x444C`, `0x4456`, `0x4460`, `0x44DC`. Rule set: open (M3.2).

## Open

- Meaning of `MA.DAT`, `DC.DAT`, the `MH` flag bits; terrain polygon rules; special sprite cases; the minimap.
- Camera variables of the main window for the comparison with captures (M3.8).
