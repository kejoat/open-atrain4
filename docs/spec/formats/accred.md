# ACCRED.EXE: the identification form of the launcher

After the first video list (`MUXS1.CFG`, the publisher and title clips) the launcher `__.EXE` runs `ACCRED.EXE`, which
shows a one-page form on a 640×480 screen, and only then plays the second list (`MUXS2H*.CFG`). This text is our own
description from reverse engineering (ADR 0009) of the program, `ACCRED.LBM` and `SWITCH.VSC`, checked against the
original running headless in DOSBox (raw captures; the fields, text and sprites below match them pixel for pixel).
Marks: *(verified)* = checked in the running original; *(code)* = read from the program's code; *(hypothesis)* =
not checked.

## When it runs *(verified)*

- **At every start**, not only the first one (the form also appears with `NAME.DAT` present): `A4.BAT` → `__ /VO|/VF`
  → `NETMUX @MUXS1.CFG`, then `%c:ACCRED` (`__.EXE` string at 0x4928: the drive letter of the CD, so the program is
  taken from the CD and runs with the game folder `C:\INFOGRAM\A4` as current directory), then `NETMUX @MUXS2…`.
  The last frames of the first list's last video morph into the form picture, so the two fit together.
- It cannot be skipped: there is no Esc, no right click, no timeout; only the OK button leaves it (Ctrl-Break
  aside). OK only exists after the Mr / Mrs choice **and** a pass through the code field (see below).
- Files: reads `ACCRED.LBM` (picture + palette) and `SWITCH.VSC` (sprites) from the current directory, the font is in
  the program itself; writes `NAME.DAT` when OK is pressed. It opens nothing else. If `NAME.DAT` cannot be created it
  prints `can't open name.dat` *(code)*.
- Program: DOS/4GW Professional (Watcom C/C++32), 231,037 bytes, identical in the German, US and French CD
  editions. 640×480 with 256 colours; the form's palette is `ACCRED.LBM`'s CMAP (8-bit values, written to the DAC
  as `v >> 2`, shown as `round((v >> 2) × 255 / 63)`, as for the videos).

## The screen *(verified)*

`ACCRED.LBM` (PBM, 640×480, ByteRun1) is the whole static picture: the "IDENTIFICATION" tag, the labels *Mr*, *Mrs*,
*Name:*, *Forename:*, *Address:*, *Personal save file* (English in every edition), the five empty text fields (palette
index 0x20, dark grey), the rings of the Mr / Mrs choice and the pipe lines. The program adds, on top of it:

| What | When | Where | Colours |
|---|---|---|---|
| fill of a field | the field has been edited once | the region rectangle below (inclusive) | idle 0x20; being edited 0x22 (lighter grey) |
| text | same | pen x = field x + 8, baseline y = field y + 20 | being edited 0x29; after Enter 0x2C (white) |
| edit cursor | field being edited | a block character appended to the text, blinking | as the text |
| Mr / Mrs sprite | after the choice | (33, 167), opaque, 20×90 | – |
| OK column sprite | when OK appears | (565, 183), opaque, 64×100 | – |
| mouse arrow | always | the mouse driver's | – |

The text fills the rectangle of the region (inclusive on all sides), so the second address line, whose region is one
pixel wider (x 221..542), gets a one-pixel column at x = 542 that the picture does not have, once it has been edited.

### Regions *(code, verified by clicks)*

Created at the start (`0x10bda`, ids 0..7); a hit is inclusive on all four sides; the lowest id wins (they do not
overlap). Rectangles x1,y1 – x2,y2:

| id | What | Rectangle |
|---|---|---|
| 0 | Mr | 23,160 – 100,195 |
| 1 | Mrs | 29,231 – 105,265 |
| 2 | name | 221,163 – 541,188 |
| 3 | forename | 221,202 – 541,227 |
| 4 | address, line 1 | 221,241 – 541,266 |
| 5 | address, line 2 | 221,272 – 542,297 |
| 6 | personal save file | 359,362 – 541,387 |
| 7 | OK | 565,225 – 630,253 |

## Behaviour *(code, verified headless)*

The main loop polls the mouse and the BIOS keyboard buffer without waiting. An **activation** is the left mouse
button, Enter (scan code 0x1C) or Space (0x39) with the pointer inside a region:

- **Arrow keys** move the pointer by 10 pixels (the program draws no pointer of its own; the mouse driver's arrow
  follows): left and up always (down to 0), right only while x < 0x275 (629), down only while y < 0x1D5 (469).
- **Mr / Mrs (0, 1):** the choice is made; sprite 0 (Mr) or 1 (Mrs) of `SWITCH.VSC` is drawn at (33,167); it holds both
  rings, so the other choice is switched off. If the code field has been left once, OK appears (below).
- **Fields (2..6):** edit mode, see below. Clicking another field during an edit does nothing.
- **OK (7):** leaves the program if OK is shown, else nothing.
- Esc and the right button do nothing; Tab is ignored.

**Chain:** Enter ends the edit of a field and starts the next one at once (name → forename → address 1 → address 2 →
code); the code field is the last. Starting at any field runs the rest of the chain. When the code field ends, the
program remembers that fact; if a gender has been chosen OK appears (sprite 2 at (565,183): it also lights the lamps on
both rails) and **the pointer jumps onto OK (594,235)**; without a choice the pointer jumps to Mr (44,178). A later
choice of Mr / Mrs makes OK appear the same way (pointer to OK again).

### Edit mode (`0x10185`)

- Keys: a character with ASCII 0x20..0xA5 is appended; a to z become capitals; refused while the text is already at
  least **285** pixels wide (code field: **150**), so a line can end up slightly wider; the width is the sum of the
  glyph advances plus 1 pixel per glyph, minus the last spacing. Backspace deletes the last character, **Esc empties
  the field and stays in it**, Enter ends the edit. Everything else (Tab, arrows, function keys) is ignored.
- The field is refilled 0x22 and the text redrawn every pass; the block character 0xDB (8×8, a glyph of the font) is
  appended and swapped for a blank every 5 passes, starting visible. The pass is not timed (the original's speed
  depends on the CPU); the remake blinks every 71.4 ms (5 frames at 70 Hz). Backspace additionally flashes the field in
  colour 1 for one pass (not reproduced).

### NAME.DAT *(verified)*

Written when OK is pressed, in the current directory (the game folder): the gender word of the last choice, the code
field's text, one NUL byte, no newline:

```
masculin <code>\0        (Mr)         e.g. 6d 61 73 63 75 6c 69 6e 20 53 45 43 52 45 54 00
feminin <code>\0         (Mrs)
```

`masculin ` is 9 characters, `feminin ` 8. Name, forename and the two address lines are never stored (the manual's
"personal save file" code was cancelled for legal reasons, README of the US edition). The game reads `NAME.DAT` once
at start (`113c:00ae`): the word `masculin` selects the male dialogue texts `DIALH.TXT`, anything else `DIALF.TXT`
(identical files in the German edition; see `texts.md`).

## SWITCH.VSC (the sprite library) *(verified)*

12,264 bytes, identical in all CD editions. Layout:

```
0x00 u32 0x18            offset of a small table with the sprite placement/list data (not needed)
0x04 u32 T = 0x42        offset of the sprite offset table
0x08 u32 0               0x0C u32 0
0x10 u32 P = 0x2CE8      start of the palette (768 bytes, 8-bit, equals ACCRED.LBM's CMAP)   0x14 u32 end of file
T:   u32 offset[n]       relative to T; the first value (0x0E) is the table size incl. 2 padding bytes: n = 3
sprite: u16 width, u16 height, then height rows of  4 framing bytes (01 00 05 00 or 01 00 10 00), width pixels, 1 byte 0
        (stride width + 5); pixels are palette indices, drawn opaque
```

Sprites: 0 = 20×90, Mr chosen (rings of Mr and Mrs, one lit); 1 = 20×90, Mrs chosen; 2 = 64×100, the OK column
(lamp, OK button, lamp). The framing bytes are not interpreted by us. The sprite blitter (`0x131e6`, `0x13150`) is
a plain rectangle copy; a sprite that is drawn replaces its whole rectangle.

## The font *(verified)*

A proportional serif font in the program's second object (file offset 0x33454, the same in all editions), used for
all text of the form:

```
header: 01 00, u8 first (0x20), u8 last (0xFF), u16 0x0510, u16 0
records: (last - first + 1) × 10 bytes: u32 data offset (from the header, 0 = no picture), u8 width, u8 height,
         u8 left (pixels the glyph reaches left of the pen), u8 top (rows above the baseline), u8 advance, u8 0
data:    height rows of width bytes per glyph; 0 = transparent, 2 = ink (the text colour slot)
```

A glyph is drawn with its top-left at (pen x − left, baseline − top); then the pen moves by `advance + 1` (the
spacing 1 was measured against the original's screen; the program sets it with `0x117e2`). Pixel value 2 is mapped
through a 256-byte colour table that the form sets to 0x29 (editing) or 0x2C (done); other values would pass through
unchanged (the font has only 0 and 2). Code 0xDB is the 8×8 block used as the edit cursor.

## Where the program's data sits (for readers of the code)

LE header at file offset 0x290A4; object pages start at 0x2B454 (three objects: 0x10000 code and the string/value
helpers, 0x20000 the font, 0x30000 data with the strings `switch.vsc`, `accred.lbm`, `masculin `, `feminin `,
`name.dat`). Event loop at 0x105a4, the case table at 0x10424; field edit loop 0x10185; text blit 0x1153a; hit test
0x10cd1.

## In the remake

`src/app/accred_form.*` (the form), `src/formats/accred.*` (SWITCH.VSC and the font, read from the player's own
`SWITCH.VSC` and `ACCRED.EXE` at run time; `ACCRED.LBM` through the LBM reader). The form is one step of the start
sequence (`resolve_stages`): MUXS1, form, MUXS2. Classic is exact (only OK leaves it); Modern may skip it with Esc or a
right click while no field is edited, and with Optionen VIDEOS off the whole intro, form included, is skipped. The
pointer is the game's own arrow (the original shows the DOS mouse driver's); `NAME.DAT` goes to the player's data
folder (the remake never reads it).
