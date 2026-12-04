# Map sprites: `T0n.X32`, `TILE.DAT`, `MT.X32/X16` (German CD build)

The isometric map graphics. Own description from reverse engineering (ADR 0009). Addresses as in
[`palettes.md`](palettes.md). *(code)* = read from the code, *(data)* = checked against all files, *(verified)* =
checked against the running game.

## Sprite sheets `T01.X32` … `T08.X32`

Raw 8-bit pixels, **32 pixels per row**, no header; one file holds up to 64 sprites stored one after another *(data)*.
Loaded at start (`113c:00ae`) as `T0n.X32` (n = 1..8); each file's handle goes to the table at `DS:0x1AF0 + (n−1)×4`
and the data lives in EMS *(code)*.

**Sprite number** `id` = 0..511: sheet = `id div 64` (0 → `T01`), entry within the sheet = `id mod 64` *(code)*.

## `TILE.DAT` (4096 bytes): sprite directory *(code, data)*

| File offset | Content | Memory |
|---|---|---|
| `0x000` | 512 × u32 LE: byte offset of sprite `id` inside its sheet | far pointer `DS:0x1B34` |
| `0x800` | 512 × u16 LE: vertical offset (rows) added to the screen y when drawing | far pointer `DS:0x1B30` |
| `0xC00` | 512 × u16 LE: height in rows (0 = empty sprite) | far pointer `DS:0x1D38` |

Checked against all eight sheets: every sprite fits inside its file, consecutive sprites follow without gaps, and the
last sprite ends exactly at the end of the file. 320 of the 512 numbers are non-empty. Offsets go up to 31, heights
up to 32 (no sprite image is larger than 32 × 32).

## Drawing *(code)*

- Normal view: sprite `id` is copied to screen position (x, y + offset[id]), 32 pixels wide and height[id] rows
  (`2965:4b3d`). A variant (`31c9:1996`) copies a sprite mirrored left-right.
- Animated sprites: ids 0x70–0x77 and ids 0x14C–0x18B with `id mod 16 ≥ 12` pick one of 4 frames from the **cell's `MH` bits 6–7**, not from a timer *(code, emulated, verified; maps.md)*; the frame offsets come from a table at `DS:0x3094` (4 entries per id).
- Sprite 0x1F is a composite: first sprite 1, then sprite 0x1F 8 rows lower, then sprite 0x1F at its normal place.
- Transparent colour: index 0 is not drawn (also for the terrain masks) *(verified, maps.md)*.

### Zoomed-out view (half size) *(code, emulated)* **[changed 2026-12-05]**

The half-size sprite is computed from the full-size one (`152e:2728`, result cached for the last id in a buffer at
`DS:0x9B74`) and drawn 16 pixels wide with offset `(offset[id] + 1) div 2` and height `height[id] div 2` (the blitter
`2965:4ceb` draws at most 16 rows):

1. Rows: every second row, starting with row 1 (row 0 when bit 0 of the caller's parity argument is set). The parity
   argument is **`WIDE.DAT[id]`** (512 bytes, values 0–11; only bit 0 is used).
2. In a row whose **source** row number (in the full-size sprite) is a multiple of 4: take the pixels at x = 0, 2, 4, …, 30.
3. In any other row: for each pair (x, x+1) take the right pixel if its index is one of
   0x2E, 0x2F, 0x3E, 0x3F, 0x4E, 0x4F, 0x5E, 0x5F, 0xE6, 0xE7, otherwise the left pixel. (These indices are probably
   lit windows and lights, which would otherwise vanish when shrinking.)
4. Mirrored sprites (`TV.DAT`) shrink the source sprite with its own parity, then mirror the 16-pixel rows; car
   recolouring is applied to the shrunken pixels. Position, water and composite rules of the half-size view:
   [`maps.md`](maps.md) *Half-size view*. Check: 41,878 half sprites made by the original code in the emulator
   (Berlin, Seattle, Wien, 10 views) equal this rule byte for byte (cars: position and size only).

## `MT.X32` / `MT.X16`

18 masks of 32×32 (`MT.X32`, 18,432 bytes, loaded to `6a1a:0000`) and the same 18 masks at 16×16 (`MT.X16`, 4,608
bytes, loaded to `6a1a:4B4A`) *(data, code)*. Index 1 on index 0: triangles and diamond halves, probably the shapes of
slopes and terrain edges. **[changed 2026-12-05]** Both are the terrain slope masks of the map view (values 1/2
recoloured per cell): `MT.X32` at full size, `MT.X16` (256 bytes per mask) in the half-size view, see
[`maps.md`](maps.md) *Terrain* and *Half-size view* *(code, emulated)*.

## Open

- Which sprite number is which building/terrain/track piece (needs the map renderer, M3).
- Draw order of the isometric view: solved, see `maps.md`.
- Use of `MT.X32` / `MT.X16`: solved, see `maps.md`.

## Reader check *(data)*

The C++ reader (`src/formats/sprites.cpp`, `openA4-viewer --selftest-load-all`) loads all 512 directory entries of the
German game folder (320 non-empty) from the eight sheets with the validation above, and `shrink_half` runs on every
one of them for both parities, without a violation. The multiple-of-4 test uses the *source* row number *(code)*:
with the default start row 1 (rows 1, 3, 5, …) it never applies, with start row 0 every second chosen row uses it.
