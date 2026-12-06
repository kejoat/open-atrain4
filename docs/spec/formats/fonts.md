# Fonts (German CD build)

Bitmap fonts of the original and how text is drawn. Own description from reverse engineering (ADR 0009).
Addresses as in [`palettes.md`](palettes.md). *(code)* = read from the code, *(data)* = seen in the files,
*(verified)* = checked against the running game.

## Files

| File | Size | Glyphs | Cell | Far pointer | Layout |
|---|---|---|---|---|---|
| `ASC16L.M16` | 2048 | 128 (codes 0x20–0x9F) | 8 × 16 | `DS:0x1B20` | glyph pairs |
| `ASC16S.M16` | 2048 | 128 | 8 × 16 | `DS:0x1B24` | glyph pairs |
| `ASC08L.M08` | 544 | 68 (codes 0x20–0x63) | 8 × 8 | `DS:0x1B28` | sequential |
| `ASC08S.M08` | 544 | 68 | 8 × 8 | `DS:0x1B2C` | sequential |

All four are loaded at start (`1177:3afe`, via `file_read_retry`) into buffers whose far pointers are listed above.
"L" = large/bold variant, "S" = small/thin variant *(data)*.

**Bits:** 1 bit per pixel, most significant bit = leftmost pixel, bit set = text pixel *(code)*.

**Glyph number** = character code − 0x20 *(code)*.

**Sequential layout (`.M08`):** glyph *g* = 8 bytes at offset `g × 8`, one byte per row, top row first *(code, data)*.

**Pair layout (`.M16`):** glyphs are stored as 16-pixel-wide pairs. Pair *p* = glyphs `2p` and `2p+1` = 32 bytes at
offset `p × 32`: 16 rows of 2 bytes, the first byte of each row belongs to the even glyph, the second to the odd one.
So row *r* of glyph *g* is the byte at `(g div 2) × 32 + r × 2 + (g mod 2)` *(code, data)*.

## Character set *(data)*

Codes 0x20–0x5F are ASCII (space, punctuation, digits, upper-case letters). The 16-pixel fonts have no lower-case
letters: the lower-case codes hold special characters, e.g. `f` = Ä, `g` = Ö, `h` = Ü, `i` = ß, `b` = ¿, `c` = ¡,
`j` = a filled triangle, `e` = a small per-cent sign in the lower rows (the Bank's interest rate, ui.md 15.2). So the game's own text encoding differs from code page 437; the
converter between game text and Unicode is defined in [`texts.md`](texts.md). The 8-pixel fonts cover only
0x20–0x63 (digits, upper case, a few symbols).

Empty glyphs in `ASC16L.M16`: 0x20, 0x21, 0x60, 0x6C–0x6F, 0x73, 0x75, 0x88–0x8B, 0x8F, 0x92.

## Drawing *(code)*

Every glyph is drawn as an **opaque** cell (this applies to the drawers below; window texts of `A4.FMT` and the message box use the **transparent** glyph drawers `2965:442f` / `47d1` instead, see ui.md 2.7): the glyph is expanded into a temporary 8-pixel-wide image (same 32-byte
header as `.256` files) and copied to the screen without a transparent colour (`2f8a:1bcb`).

| Routine | Font | Cell height | Text pixel | Background pixel |
|---|---|---|---|---|
| `2965:418f` | 16-pixel | given (13 + font flag: 14 for L); all 16 glyph rows are expanded, but only the top 13/14 are copied to the screen | text colour | index 11 |
| `2965:42cf` | 16-pixel | given | index 0 (black) | text colour (the colour argument) |
| `2965:46ad` | 8-pixel | 8 | text colour | index 11 |

`2965:42cf` (black text on a coloured cell, e.g. the date and time in the status bar with colour 12) draws glyph 0x4A
(code `j`, the triangle) upside down, so the same glyph serves as up and down marker.

String drawers (each character advances the pen to the right; a character below 0x20 ends the string):

- `28ad:046c`: 16-pixel string, advance 8 pixels; also stops at code 0x70 (`p`). Font L when the font flag is 1, else S.
- `28ad:0560`: 8-pixel string; advance 9 pixels with `ASC08L` (4 for a space), 6 pixels with `ASC08S` (3 for a
  space); font flag 6 = no advance.
- `28ad:0150`: right-aligned number printer (up to 20 digits, optional sign and digit grouping), 16-pixel fonts,
  line height 14 (L) or 10 (S).

## Open

- Meaning of codes 0x80–0x9F in the 16-pixel fonts (check against `A4.FMT` and the strings in the EXE).
- Whether index 11 and 12 are the same colour in every palette (they are in all 24 map banks).
- Verify a rendered string against a DOSBox capture (M2.9).

## Reader check *(data)*

The C++ reader (`src/formats/font.cpp`) loads all four fonts of the German game folder. A glyph cell is always 8
pixels wide and opaque; with the 6-pixel advance of `ASC08S` the next cell overwrites the two right columns of the
previous one (the viewer draws it that way; on the real glyphs those columns are empty *(data)*, not verified against a
capture).
