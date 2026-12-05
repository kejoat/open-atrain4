# User interface layer (German CD build)

Work package M4 RE "window system, messages, input" ([`../roadmap/dependencies.md`](../roadmap/dependencies.md)).
Behaviour description in our own words (clean-room rule, ADR 0009): screen layout, `A4.FMT` window rendering, message
boxes, mouse and keyboard, title and System menu flow. Source: static analysis of `_.EXE.orig` (Ghidra 12.1.4 export +
capstone), the snapshot `m3-berlin-start` and raw DOSBox captures of the title, the *Neues Spiel* / *Spiel laden* windows
and the Berlin map screen with a message box.

Marks: *(code)* read from the code, *(data)* seen in files or memory, *(verified)* checked pixel by pixel against a raw
capture (palette index recovered from the RGB value; indices 0 and 10 are both black in every palette, so they cannot be
told apart in a capture), *(hypothesis)* interpretation. Address conventions as in [`main-loop.md`](main-loop.md).
Ghidra segments are written as in the export (`1822:0376`); far calls in the raw EXE carry the segment minus 0x1000.

**Segmented variables.** The code reaches most globals through the segment table `DS:0x6100…0x6DFF`. Variables
named `DS:` below resolve to DGROUP; those in other segments are written with their Ghidra segment: `6a1a:` (runtime
`DGROUP − 0x0A2A`, e.g. the text scratch buffer `6a1a:74DC`, *not* DGROUP as [`formats/texts.md`](formats/texts.md)
says) and `5c31:` *(data, snapshot)*.

Colours are palette indices. Their look in `PLTI.COL` / `PLT1.COL` bank 3 *(data)*: 0x0B grey 162, 0x0C grey 166/170,
0x0F light grey 206/210, 0x90 dark green (PLTI) / black (PLT1), 0xB7 yellow (255,202,0), 0xBB near black (4,4,4),
0xBF near white (255,243,247), 0xFF white, 0xF4 yellow-orange (PLT1).

## 1. Screen layout of the map screen

### Regions (640 × 480) *(code; positions verified for the pictures, see `formats/palettes.md`)*

| Region | x | y | Content |
|---|---|---|---|
| title bar left | 0–247 | 0–15 | `MENUTTL1.256` (248×16), "A4 NETWORKS" |
| System button | 248–391 | 0–15 | `MENUSYS1.256` (144×16); hit box 250–389 × 4–12 |
| date bar | 392–639 | 0–15 | `MENUDAY.256` (248×16, static labels such as JAHR) + the clock text drawn on top |
| left panel, upper | 0–31 | 16–231 | `MENUC1A.256` (32×216), or `MENUC1B.256` (128×216) when its sub-menu is open |
| left panel, lower | 0–31 | 232–447 | `MENUC3A` / `MENUC3B` / `MENUC4A` / `MENUC4B` (32 or 128 × 216), see below |
| quick panel (option) | 0–31 | 16–447 | `MENUQK.256` (32×432) instead of both left panels when option `DS:0x0EE4` ≠ 0 |
| map view | 32 … satellite x − 1 | 16–447 | isometric map ([`main-loop.md`](main-loop.md), M3 specs) |
| satellite panel | x_sat–639 | 16–231 | `MENUSAT1/2/3.256` (48 / 96 / 160 × 216) by stage 1/2/3 |
| train panel | x_sat–639 | 232–447 | `MENUSATA/B/C.256` (same widths), number grid and buttons drawn on top |
| bottom bar | 0–639 | 448–479 | `MENURPT.256` (640×32), six buttons |
| message box | 224–591 | 336–447 | `A4.FMT` window 24, only while a message is shown (section 3) |

- **Map view bounds** *(code)*: set in the `main_loop` setup (`1177:0004`): left `5c31:1B1C` = `5c31:1B1E` = 32, top
  `5c31:1B18` = 16 (**[changed 2026-12-05]** segment `5c31`, i.e. DGROUP − 0x1813, not `6a1a`: the code reaches them
  through slots that hold that segment, and the Berlin snapshot has 32/16 there and 0 at `6a1a:1B18`),
  right/satellite x `6a1a:4B26` = `6a1a:4B28` = 592, bottom `6a1a:4B24` = `6a1a:74D6` = 448. `3df6:1ef0` recomputes
  them after every panel or camera change (x_sat from the stage, bottom 0x60/0x110/0x118/0x100/0x1A0 while certain
  windows are open, left 128 when both left sub-menus are open).
  Satellite stage per map window `DS:0x0EAC` / `DS:0x0EAE` (1..3) gives x_sat = 640 − 48/96/160 (592/544/480;
  the Berlin snapshot has stage 3, x_sat = 480 *(data)*). A second map window (dual mode, `DS:0x0EAA` ≠ 0) uses the
  `…[1]` entries (`DS:0x0EAE`, `6a1a:4B28`) and its own hit table.
- **Left panel picture choice** (`ui_draw_left_panels` `1177:1276`) *(code)*: upper = `MENUC1A`, or `MENUC1B` when
  `DS:0x0EF0` or `DS:0x0EF2` (upper sub-menu open). Lower = `MENUC3A` (`DS:0x0EEE` = 0) or `MENUC4A` (`DS:0x0EEE` ≠ 0),
  the `B` variant when `DS:0x0EF4` or `DS:0x0EF6` (lower sub-menu open); then `5c31:DDBC` = 128, else 0 (left offset
  used to clip the sales bar). Each half is redrawn only when its state changed (cache `DS:0x0EF8…0x0F00`).
- **Bottom buttons** (static hit table `DS:0x2AB6`) *(data)*: Umsatz 16–110, Bericht 119–213, Filialen 222–316,
  Wachstum 325–420, Börse 428–522, Bank 531–625, all y 451–476; events 0x89…0x8E.
- **Left panel buttons** (`DS:0x3102`) *(data)*: Züge & Busse x 2–15 y 16–230 → 0x80; Bauen y 232–335 → 0x82;
  Projekt y 337–447 → 0x83. System (`DS:0x2A8A`) → 0x88.

### Drawing order *(code)*

`ui_draw_frame(full)` (`1177:1152`, called by the System menu after a new or loaded game): cursor off →
`MENUTTL1` at (0,0) → `MENUSYS1` at (248,0) → `MENUDAY` at (392,0) → left panels (`1177:1276`) → map windows 0 and 1
(`3df6:0096`, which also draws the satellite/train panel `3df6:034e`: `MENUSAT<stage>` at (x_sat,16),
`MENUSAT<A|B|C>` at (x_sat,232), then the number grid `1822:1ada` and panel widgets) → `MENURPT` at (0,448) →
`draw_status_clock(0, full=1)` → cursor on. All pictures are opaque (`2965:3d7f`, drawn in horizontal strips of at
most 0x5FE0 bytes). Windows opened later are drawn on top with their background saved (section 2.5).

### Date and time (`draw_status_clock` `1177:2154`) *(code; look verified)*

Arguments: y origin (0 on the map screen) and *full*. Every character is a 16-pixel `ASC16S` glyph drawn **black on
index 12**, only the top 10 glyph rows, at y = origin + 2 (`glyph16_draw_inverse` `2965:42cf`); numbers use the
right-aligned printer `28ad:0150` with the same style. The capture shows rows 2–11 of the bar as black text on 12
*(verified)*.

| Field | x | Redrawn when |
|---|---|---|
| weekday, 3 letters from the table at far `DS:0x1ED4` + weekday × 3 | 402, 410, 418 | full, or hour = 0 |
| day, 2 digits right-aligned | 446 | every call (hourly) |
| month, 3 letters from far `DS:0x1F04` + (month − 1) × 3 | 464, 472, 480 | full, or day = 1 |
| year, 3 digits right-aligned | 570 | full, or month = 1 (only with full or day = 1) |
| hour = hour mod `DS:0x0EE8`, 2 digits | 597 | every call |
| suffix | 604, 612, 620 | full: 24-h mode (`DS:0x0EE8` = 24) writes ":00", 12-h mode " AM"/" PM"; in 12-h mode the A/P cell (612) is rewritten every call |

The cursor is hidden while the weekday is drawn if it is in x 553–583, y < 16. `DS:0x0EE8` (12 or 24) comes from
the settings file `DIP.DAT` (default 24) *(code)*.

## 2. `A4.FMT` window rendering (`fmt_draw_window` `1822:0376`)

Grammar, record types and the loader are in [`formats/texts.md`](formats/texts.md). This section gives the pixels.
Several statements there are corrected here (see 2.7).

### 2.1 Call and set-up *(code)*

`fmt_draw_window(id, X, Y, ox, oy, hit_table far)` returns the number of hit boxes.

1. Saves the cursor state (`DS:0x0DCA`) and hides the cursor; removes a pending hover highlight (`2965:0f5b`).
2. **Re-reads the record from disk**: the bytes of record `id` (offset table `6a1a:6454`) are read from `A4.FMT`
   (name at `DS:0x3830`) into the record buffer each time a window is drawn; the read pointer is `5c31:DE76`.
3. Reads id (ignored), width W → `DS:0xA5B8`, height H → `DS:0xA5BA`.
4. **Clip rectangle**: windows 70–72 (the *Umsatz* sales bar) are clipped to the strip below the map view:
   x from `DS:0x0E88` (or `DS:0x0E86` when that is 0) to `DS:0x0E8A` − 1, y from `6a1a:4B24` to `6a1a:74D6` − 1, and
   text to x ≥ `5c31:DDBC`, width `6a1a:9B70` − `5c31:DDBC`. All other windows clip to the screen 0,0–639,479.
5. Saves the screen under (X, Y, W, H) in the background stack, keyed by `id` (2.5).

### 2.2 Frame *(code; verified on windows 0, 1 and 24)*

The 10-entry table `DS:0x375C` (12 bytes each: dx1, dy1, dx2, dy2, colour, mode) is drawn in order as rectangles
(X+dx1, Y+dy1) – (X+W+dx2, Y+H+dy2), clipped. Entry 0 is a 1-pixel outline in 0xBB around the whole window; entries
1–8 are outlines and entry 9 a filled box, all in 0x0F, which together fill the whole interior. Result: **interior
x 1…W−2, y 1…H−2 solid 0x0F, border 0xBB**. The table is never written at run time (same in EXE and snapshot).

Then single **corner pixels** in colour 0x90 at the inner corners:

- (X+1, Y+1) always.
- (X+W−2, Y+1) when the window is not 70–72 and a local flag is set. The flag is set when the satellite stage
  (`DS:0x0EAE` if non-zero, else `DS:0x0EAC`) is ≥ 2, but it is **never cleared** otherwise (uninitialised stack word),
  so with stage 1 the pixel depends on old stack contents *(code; looks like a bug)*.
- Windows 6, 7, 9 and 70–84: a filled 0x0F box (X+2, Y+H−7)–(X+W−3, Y+H−2), i.e. no bottom corner pixels.
  All others: (X+1, Y+H−2) and (X+W−2, Y+H−2).

The capture of window 0 at (240,32) shows all four 0x90 pixels; the message box on the map shows them too (0x90 is
black in `PLT1`) *(verified)*.

### 2.3 Records (positions relative to (X, Y)) *(code; B/b, D, 6, L and message box verified)*

Primitive drawing modes of the rectangle routine `2965:3c8f`: **0 = line** (Bresenham), **1 = outline**, **2 = filled
box**; the routine always adds the clip flag. Text is drawn **transparently** (only glyph pixels are written).

**Boxes `A B C D E I J` and the left-aligned forms `b c d e`** (fields x, y, w, h, then text, or 3 numbers + data for
`I`/`J`):

- A lower-case letter means left-aligned text (offset 0) and is otherwise treated as its upper-case form. Upper case
  centres: offset = ((w − 8 × len − 1) div 2) − 1, computed unsigned, len = string length including leading spaces.
- Fill colour 0xBF for `D`/`E`, else 0x0B. Bevel b = 0 for `A`, `B`, `I`; b = 1 for `C`, `D`, `E`, `J`.
- Drawn only if the box overlaps the clip horizontally (right edge ≥ clip left and left edge < clip right); the hit
  box is registered even when the drawing is skipped.
- Fill (not for `A` and `J`): filled box (x+b, y+b)–(x+w−1−b, y+h−1−b) in the fill colour.
- If b = 1: outline (x, y)–(x+w−1, y+h−1) in 0x0B.
- `I`/`J`: instead of text, a small picture from the three numbers and the following data (`2282:3422`; first number
  ≥ 512 selects a built-in tile picture, the rest looks like a 6 × 6 grid of tile codes with 255 = empty,
  *hypothesis*).
- Text (all except `I`/`J`): `ASC16L`, colour 0xBB, cell advance 8, glyph top-left at
  (X + x + offset + 1, Y + y + b + 3) (the drawer `2965:1c7d` adds 2 to the y it is given). Each glyph is skipped when
  it does not fit the text clip (default x 0–639).
- Hit box for `A`, `B`, `C`, `I` (and `b`, `c`) when w > 0: section 2.4. `D`, `E`, `J` register none.

Verified: list button `b,064,026,199,018, PLAN` of window 0 at (240,32) fills 304–502 × 58–75 with 0x0B and starts
the glyph `P` at (313,61) (leading space, 8 px); title bar `D,008,009,256,013` = outline 0x0B 248–503 × 41–53 with
0xBF inside.

**Lines and boxes by corners `L`, `l`** (x1, y1, x2, y2, colour, mode): primitive with corners (X+x1, Y+y1),
(X+x2, Y+y2), the given mode (0 line, 1 outline, 2 filled). Colour codes 0–15 are mapped 0 → 0x0B, 1 → 0xC1,
4 → 0x90, 5 → 0xBB, 7 → 0x90, 8 → 0x0F, 10 → 0x0B, 11 → 0xCB, 12 → 0xCC, 13 → 0x0F, 14 → 0xB7, 15 → 0xBF; 2, 3, 6, 9
and values > 15 are used as palette index. (The message box's four `L …,000,000` rules are 1-pixel lines in 0x0B
*(verified)*.)

**Invisible hit box `M`** (x, y, w, h): registers a hit box with flags 0 (no hover highlight); draws nothing.

**Texts** (x, y, text):

| Type | Font | Advance | Glyph top-left | Notes |
|---|---|---|---|---|
| `0`, `1` | `ASC16L` | 8 | (X+x, Y+y+2) | identical: the extra parameter is ignored; whole string skipped when outside the clip horizontally, glyphs clipped like box text |
| `3` | `ASC16S` | 8 | (X+x, Y+y) | pictogram codes of the 16-px fonts; stops at a code < 0x20 or at `p` |
| `4` | `ASC16L` | 8 | (X+x, Y+y) | same |
| `5` | `ASC08S` | 6 (space 3) | (X+x, Y+y) | 8×8 cells |
| `6` | `ASC08L` | 9 (space 4) | (X+x, Y+y) | window captions; verified: " NEUES SPIEL" at (264,44), `N` at x 268 |
| `7` | `ASC08S` | none | (X+x, Y+y) | every character at the same x (font flag 6); not used in the German file |

All in colour 0xBB, transparent.

**Widgets `P`** (x, y, n) (`1822:16e8`): n selects a built-in control drawn at (X+x, Y+y), most of them adding grid
hit boxes (2.4): 0/1 a 5 × 6 number grid (kind 60), 2/3 a 10 × 3 grid, 6, 7 and 9 special controls, 10–13 tab rows
(kinds 210/220/230, 240–242/247, 252; flags 0x1007), 20 a 12-cell grid, 73–82 report graphs (`1822:2568`) *(code;
visual details not traced)*.

### 2.4 Hit boxes *(code)*

The window's table (far pointer, also stored in `DS:0xA5BC`) receives 20-byte entries; the counter `DS:0x0E90` starts
at the base `DS:0x0E92` (normally 0). A box record gives: +0 kind = 2, +2 id = 1000 + index, +4 x1 = X + x − ox,
+6 y1 = Y + y − oy, +8 x2 = x1 + w − 1, +0xA y2 = y1 + h − 1, +0x12 flags (0x2000 for `A B C`, 0 for `I` and `M`).
After the last record an entry with kind 0 ends the table. Callers usually pass ox = X, oy = Y (window-relative boxes)
and give the same X, Y to the event routine as offset.

Entry kinds understood by the hit test (2.6):

| Kind | Meaning |
|---|---|
| 0 | end of table |
| < 0 | disabled entry, skipped |
| 1 | box in absolute coordinates (+4 x1, +6 y1, +8 x2, +0xA y2, inclusive), id at +2 |
| 2 | same, plus the event call's offset (dx, dy) |
| 9 | sets an origin (+2, +4) added to all following entries of all later tables of this call |
| ≥ 10 | grid: +2 columns, +4 cell width, +6 gap x, +8 rows, +0xA cell height, +0xC gap y, +0xE x0, +0x10 y0 (x0/y0 ≥ 1000: minus 1000 and the call offset is not added); id = kind + 246 + row × columns + column; clicks in a gap miss |

Flags +0x12: bits 12–13 choose the hover highlight (2.6); bit 6 inverts the caller's "report on press" mode for
that entry.

### 2.5 Background stack, closing *(code)*

- `winbg_save(id, x, y, w, h)` (`2965:14b7`) takes the first free of **20 slots** (ids at `6a1a:63F4`, free =
  0x7FFF; far pointers at `5c31:0000 + 4 × slot`) and copies the screen rectangle into EMS (`2965:2f3a`, in strips
  of at most 0xFFE0 bytes). No free slot: nothing is saved; allocation failure: fatal error `MEMORY-01`.
- `fmt_close_window(id, x, y)` (`1822:11fe`) hides the cursor, restores the first slot with that id at (x, y)
  (`2965:154f`) and frees it. For ids 30–54 (the info windows over the map) it also shrinks the map dirty rectangle to
  the window and redraws that part of the map (`152e:02e4`, *hypothesis for the purpose*).
- `fmt_window_discard(id)` (`1822:11f0`) frees the slot without drawing (used when a window is redrawn in place,
  e.g. the sales bar stages 70–72). `2965:1457` restores and frees all slots (new game).
- There is no window manager: each modal routine draws its window, runs its own event loop inside the current tick
  ([`main-loop.md`](main-loop.md)) and closes it again, so windows close in reverse order of opening. The System menu
  picture uses the same stack with id 1014 (0x3F6).

### 2.6 Hover highlight *(code)*

When the hit test finds an entry with non-zero flags while the cursor is visible, that entry's rectangle is stored
(`DS:0x0DCE…0x0DD4`, flags `DS:0x0DD6`) and highlighted; it is restored as soon as the cursor leaves the rectangle,
when an event is reported (if flag bit 6 and the caller's press mode match), and before any window is drawn. Style = (flags >> 12) & 3:

| Style | Used by | Effect (applied again with swapped colours to restore) |
|---|---|---|
| 2 (0x2000) | `A4.FMT` buttons, System menu items, panel grids | every pixel 0x0B in the rectangle becomes 0xB7 (grey → yellow) |
| 1 (0x1xxx) | `P` tab widgets (0x1007) | XOR outline of the rectangle with the low byte (7) |
| 0 or 3 | bottom bar, left panels, satellite buttons (flags 11/12) | every pixel index i becomes 255 − i (e.g. 0x0B grey → 0xF4 yellow-orange, 0 black → 0xFF white) |

### 2.7 Corrections to `formats/texts.md`

The clip rule for windows 70–72 is the other way round (they are the clipped ones); the last field of `L`/`l` is the
draw mode; `3`/`4` are the 16-px fonts S/L and `0`/`1` are identical; the text buffer is `6a1a:74DC`; the record is
re-read from the file on every draw; box texts are transparent, not opaque.

## 3. Message boxes (`show_message` `403b:00e6`)

`show_message(speaker, dialog)`; `403b:04d6(speaker, dialog, text)` copies a prepared text to `6a1a:5D5A` and calls
it with speaker + 1000 and dialog + 10. *(code; layout verified on two captures)*

1. Returns at once when messages are switched off (`DS:0x0EE0` = 0, option from `DIP.DAT`, default on) or dialog =
   0xA0.
2. speaker ≥ 1000 → own text (`6a1a:5D5A`), speaker −= 1000; then ≥ 100 → speaker −= 100 and variant 1, else 0.
   Otherwise text = `DIAL*` record `dialog` and variant = its second prefix digit.
3. Cursor off. Box = window 24 (368 × 112) at **X = `DS:0x0EA4` − 416, Y = 336**; `DS:0x0EA4` is the screen width
   640, so X = 224 (right edge 591, left of the narrowest satellite panel). Hit table `5c31:0330`, origin = (X, Y).
   Window content: title bar `D` 326–584 × 347–359, caption "NACHRICHT" (type 6) at (342,350), four rules (0x0B
   lines) at y 379, 398, 417, 436 from x 326 to 584.
4. Portrait number from `PNAME` (see texts.md); remaps 0x11 → 0x1F, 0x13 → 0x14, 0x1C → 0x12, 0x1E → 0x0C when the
   flags `DS:0x2557`, `DS:0x2559`, `DS:0x2558`, `DS:0x2556` are set; **a remapped portrait plays no voice** (the
   first character of the clip name is overwritten).
5. Portrait picture `F<nn><v>.256` (100 × 100; nn = portrait number, v = variant) opaque at **(X+2, Y+6)** = (226,342).
6. Speaker title (`PNAME` text, `ASC16L`, 0xBB, transparent) with glyph top at (X+104, Y+28) = (328,364).
7. Message text: runs of spaces are collapsed to one; up to **4 lines** of at most 32 characters
   (`wrap_text_line` `403b:0004`: a line ends before the word that would pass column 32; a word ending in
   `, . : ; ! ? )` may end exactly in column 33); one leading space of a line is dropped. Line *i* glyph top at
   (X+104, Y+47 + 19 i) = y 383, 402, 421, 440. Text beyond 4 lines is not shown.
8. **Voice**: clip name `1%02i%i.CD` (portrait number, dialog index; for own texts dialog + 990). If the file exists
   and digital sound is on (`DS:0x255E`), it is played **to the end before the box waits for input**
   (`voice_play` `1000:0190`); the right mouse button or Esc stops it early (`1000:0000`).
9. Wait: `wait_any_event` (`2965:006d`) polls until any event, using only the table `DS:0x0DDE` = one box
   0,0–639,399 (id 32). So **a left click above y 400, any key, or a right click (= Esc)** closes the box; a left
   click at y ≥ 400, which includes the lower part of the box itself, does nothing *(code; check in game)*. Then
   `2965:00fd` waits until the buttons are released.
10. Window closed (background restored), event `DS:0x0DBA` = 0, cursor state restored.

There is **no timer**: the box (and with it the simulation, see [`main-loop.md`](main-loop.md)) waits for the player.
The newspaper after *Neues Spiel* is not opened by a right click: the new-game routine always shows the secretary's
message "HABEN SIE DIE HEUTIGE PRESSE GELESEN ?" (speaker 135, text from the EXE) and then news event 0x38
(`4d31:0852`), which first runs the picture show with `NEWS0056` and then its own message *(code)*. News events
put the cursor at (320,200) before the picture.

## 4. Mouse and keyboard

### 4.1 Mouse set-up and cursor *(code; cursor verified)*

- `mouse_init` (`2965:10b6`): INT 33h reset; no driver → fatal error `MOUSE-00: MAUSTREIBER NICHT KOMPATIBEL`.
  Installs the cursor (`2f8a:0471`): interrupt rate function 1Ch (BX = 3), movement handler (function 0Ch, mask 1) =
  `2f8a:0a1b`, which redraws the cursor on every movement.
- `main` then sets the range x 1–638, y 1–462 (functions 7/8), the mickey ratio 8/8 in both axes (function 0Fh:
  **1 mickey = 1 pixel, same speed on x and y**), and the position (420,300). The game adds no acceleration or
  smoothing of its own; the driver's speed-doubling threshold is not changed. The `main_loop` set-up moves the
  cursor to (420,20) before the title.
- **Cursor**: 16 × 16 image in the code segment (`2f8a:1657`: a mask plane, 0 = cursor pixel, then a colour plane):
  an arrow 11 pixels wide and 16 high, outline index 0, inside index 0xFF. It is drawn by the game (saved
  background, software cursor), top-left corner at **(mouse x − 1, mouse y − 1)**, i.e. hotspot (1,1) of the image =
  the first white pixel. The title capture shows the pointer's top-left at (419,19) for mouse (420,20) *(verified)*.
- Cursor show/hide: `2965:1107(on)` with state `DS:0x0DCA`; mouse present flag `DS:0x0DBC`. Every drawing routine
  hides the cursor and restores the previous state.

### 4.2 Event poll (`ui_get_event` `2965:0136` → `2965:0341`) *(code)*

Arguments: offset dx, dy (added to kind-2 boxes and grids), flags (bit 0: report on press, else while held; bit 7:
right click is *not* turned into Esc), number of tables (≤ 8), far pointers to the tables. Returns an event code;
the main loop stores it in `DS:0x0DBA`.

1. Key (`kbd_read` `2965:0019`, BIOS INT 16h): a character key gives (modifiers << 8) | ASCII, an extended key
   0x8000 | (modifiers << 8) | scan code; modifiers = BIOS shift-flag bits 0–3 (0x100 right Shift, 0x200 left Shift,
   0x400 Ctrl, 0x800 Alt).
2. Codes 0x20–0x7A (unmodified characters, incl. Space and lower-case letters) are returned as they are; Backspace
   returns 8. A character typed with Shift is outside this range and ignored.
3. Enter, Esc, Space, Insert, Delete set `DS:0x0DC0` = 1.
4. Arrow keys without modifiers (8 directions: cursor keys plus Home/PgUp/End/PgDn) move the cursor by **8 pixels**
   (up while y > 3, down while y < 469, left while x > 3; the right step tests y < 629 instead of x, a bug, the
   driver range clamps it) and set the driver position.
5. **Right Shift** + the same 8 keys scroll the map: `DS:0x0DBA` = End 0xD3, Down 0xD4, PgDn 0xD5, Left 0xD6,
   Right 0xD8, Home 0xD9, Up 0xDA, PgUp 0xDB, handled at once by `1e19:0104` for **window 0**; the call returns 0.
   Left Shift gives other codes and does nothing. Step sizes and the digit keys: 4.4 **[changed 2026-12-05]**.
6. Unless fast-forward is on (`DS:0x0EC8` ≠ 0): Alt-1 → 0x80, Alt-2 → 0x82, Alt-3 → 0x83, Alt-4…Alt-9 → 0x89…0x8E,
   Alt-S → 0x88, Ctrl-S → 0x94 (returned at once).
7. No mouse and no key → 0. Mouse: button press counts since the last call (INT 33h function 5, left and right),
   current position (function 3) → `DS:0x0DC6`/`0x0DC8` and `DS:0x0DC2`/`0x0DC4`.
8. Enter and Insert mean "left button" (`DS:0x0DBE` = 1); Delete and Esc return 0x1B. A right press sets
   `DS:0x0DBE` = 2, a left press 1 (left wins); with bit 7 clear a right press returns **0x1B** (right click = cancel).
9. Hit test at the cursor: tables in the given order, entries in order, the **first hit wins** (kinds in 2.4);
   `DS:0x0DCC` = the entry's flags. Hover highlight update (2.6).
10. Press mode: no press → 0 (cursor variables set to −1); else the hit id (0 when nothing was hit). Held mode: id
    while a button is held, else 0.

`wait_any_event` (`2965:006d`) and `wait_release` (`2965:00fd`) wrap this for modal boxes.

### 4.3 Routing on the map screen (`main_loop` tick, image 0x18E0) *(code)*

Normal play, press mode, right click = Esc. Table choice by cursor position: y < 16 → top bar (`DS:0x2A8A`);
y ≥ 448 → bottom bar (`DS:0x2AB6`); x ≥ x_sat → satellite/train panel (`DS:0x2B30`, kind-9 origin 480/592; dual
mode: second panel `DS:0x2DEE`); otherwise five tables: left panel (`DS:0x3102`, or `DS:0x3140` for `MENUQK`), upper
sub-menu grid (`DS:0x30AC` when open), lower sub-menu grid (`DS:0x30C2` / `DS:0x30D8`), the sales bar
(`6a1a:9F88`) and the map view box (`DS:0x2AA0`: 32–592 × 16–448 → event 0xA0). In fast-forward only the empty table
`DS:0x0DF4` is used and Esc ends fast-forward. Event codes then go to the dispatch in [`main-loop.md`](main-loop.md)
(0x80…0x8E command buttons, 0x88 System, 0x100… tool grids = kind + 246 + index, 0xA0 map).

After the event poll the tick calls the panel handler `3df6:13c4` with the event in `DS:0x0DBA` every time (also for
keyboard codes), and event 0x42 (the BMP button) first runs the picture export `4ccc:0324` **[new 2026-12-05]**.

### 4.4 Scrolling, right panel and map-window buttons **[new 2026-12-05]** *(code, emulated where stated)*

**Scroll step** (`1e19:0104(w)`, the event code in `DS:0x0DBA`): with s = the window's **movement index**
`DS:0x1F0C + 2w` (1..99) the top-left cell moves by

| Codes (window 0 / window 1) | Keys | Δx | Δy (rows) |
|---|---|---|---|
| 0x31 / 0xD3 | `1`, Right Shift + End | −s | +2s |
| 0x32 / 0xD4 | `2`, Right Shift + Down | 0 | +2s |
| 0x33 / 0xD5 | `3`, Right Shift + PgDn | +s | +2s |
| 0x34 / 0xD6 | `4`, Right Shift + Left | −s | 0 |
| 0x35 / 0xD7 | `5` | 0 | 0 (only clamp and redraw) |
| 0x36 / 0xD8 | `6`, Right Shift + Right | +s | 0 |
| 0x37 / 0xD9 | `7`, Right Shift + Home | −s | −2s |
| 0x38 / 0xDA | `8`, Right Shift + Up | 0 | −2s |
| 0x39 / 0xDB | `9`, Right Shift + PgUp | +s | −2s |

The routine itself treats both code sets alike for the window it is given; the callers decide the window: the
keyboard path (4.2 step 5) always passes window 0, and the panel handler `3df6:13c4` passes window 0 for
0x31..0x39 and window 1 for 0xD3..0xDB (only in dual mode, where they are the second panel's pad buttons). So the
digit keys `1`–`9` (unmodified characters, also the number pad with Num Lock) scroll window 0 like the pad
(*code*). Rows always move in pairs, so the stagger parity of the view stays; a diagonal moves along the isometric
grid. Then `DS:0x7AC8` (`6a1a`) is cleared, the view bounds are recomputed and the camera is clamped
([`formats/maps.md`](formats/maps.md) *Camera limits*), and the window is redrawn completely. The pad path also
moves the satellite marker (`3df6:1e36`, `2844:05be`, `3df6:1092`); the keyboard path does not. There is no
speed-up while a key is held and no smooth scrolling: each key repeat or click is one step. Check: the 18 codes
with s = 1 and s = 3 give exactly these offsets in the emulated routine *(emulated)*.

**Movement index** (`1e19:0004`): events 0xE6 (+) and 0xE7 (−) for window 0, 0xE8/0xE9 for window 1, change
`DS:0x1F0C + 2w` by one within 1..99; the value is printed right-aligned at (`DS:0x0EA4 + 2w` − 20, 299) on a box
(`1e19:0094`). The Berlin snapshot has 1 in both windows.

**Right panel hit table** (`DS:0x2B30`, window 1 at `+0x2BE`; boxes are kind 1, relative to the kind-9 origins)
*(data, Berlin snapshot)*. The first origin is x_sat (patched per stage), the second is always 592, so the pad and
the buttons below it stay in the right 48-pixel column at every stage:

| Event | Box (x, y, relative) | Function |
|---|---|---|
| 0x93 | 2–16 × 22–44 (origin x_sat) | satellite smaller (stage − 1, minimum 1) |
| 0x94 | 2–16 × 45–130 | the "SATELLIT" label: from stage 1 back to the last stage set with the arrows (`DS:0x0EB0 + 2w`, 3 if that is 1), from any other stage to 1 |
| 0x95 | 2–16 × 131–153 | satellite larger (stage + 1, maximum 3) |
| 0x9D | 18–x2 × 23–143 | satellite map (x2 = 35/75/138 by stage): hover rectangle, click moves the view |
| 0x9E | 18–x2 × 145–152 | satellite scroll bar: hover thumb, click sets the scroll offset |
| 0xDC / 0xDD | 8–56 / 58–106 × 167–184 | TRAIN / BUS choice for the number grid (only stage ≥ 2 resp. 3) |
| 0x164… | grids 1 × 6 cells (19 × 15, gap 1) at x 8, 28, 48, 68, 88, y 188 | vehicle numbers 1–30 (follow a vehicle, `1177:2f66`) |
| 0xDF | 58–106 × 289–306 | not traced (a disabled grid entry sits next to it) |
| 0x37 0x38 0x39 | 7–16, 19–28, 32–41 × 184–206 (origin 592) | pad: up-left, up, up-right |
| 0x34 0x36 | 7–16, 32–41 × 209–230 | pad: left, right (the centre has no box) |
| 0x31 0x32 0x33 | 7–16, 19–28, 32–41 × 233–253 | pad: down-left, down, down-right |
| 0xE6 / 0xE7 | 6–21 / 25–40 × 280–294 | movement index + / − |
| 0x42 | 6–40 × 329–343 | BMP: save the shown map area as a picture |
| 0x96 | 6–22 × 358–374 | display set: window 20, NORMAL (zoom 1) / WIDE (zoom 2) |
| 0x97 | 6–22 × 376–392 | 180° view: window 21 (modal, see maps.md *180° view*) |
| 0x98 | 6–22 × 394–410 | level: window 22, deepest visible level D = 0..15 |
| 0x99 | 6–22 × 412–428 | `3c42:0574` (the telephone/ID code window of the manual, *hypothesis*) |
| 0x9A / 0x9B | 26–40 × 367–383 / 385–401 | two map windows on / off (dual mode) |
| 0x9C | 25–40 × 403–419 | fast-forward (`DS:0x0EC8`, window 27) |

The per-stage patch (`3df6:0096`, 20 (word index, value) pairs per stage at `DS:0x4850`) changes the map and bar
width, enables 0xDC/0xDD and the grid columns (stage 1: none, stage 2: two columns, stage 3: five), and the first
origin becomes the new x_sat. The zoom change (0x96) redraws the marker and calls `1e19:0104` with 0x35; the level
change (0x98) the same without marker. Hit boxes and event numbers: *(data)*; button functions: *(code)*.

**Satellite interaction** (picture and formulas: [`formats/maps.md`](formats/maps.md) *Satellite map*): while the
cursor is inside the satellite map box (x range `DS:0x9F74 + 2w` .. `DS:0x9B70 + 2w`, y 23..143) the panel handler
draws an XOR rectangle of the view's size at the cursor every tick; inside the bar (y 145..152) an XOR thumb; leaving
both erases it. A press on the map (0x9D) moves the view, a press on the bar (0x9E) scrolls the satellite. The
manual's "arrows next to the word" are 0x93/0x95; the stages are 48, 96 and 160 pixels wide.

## 5. Title and System menu

*(code; title, windows 0 and 1 verified on captures)*

1. `main_loop` set-up (`1177:0004`): default panel/satellite state, map-view bounds, `fmt_load_index`, settings
   `DIP.DAT` (`270c:041a`), cursor off, `OVER05.256` opaque at (0,0) (palette `PLTI.COL` bank 3), cursor on at
   (420,20). No game loaded (`DS:0x0FA4` < 1) → every tick turns into event 0x88.
2. **System menu** (`2ef4:000e`): `MENUSYS2.256` (144 × 192) at (`DS:0x4402`, `DS:0x4404`) = (248,0) with saved
   background (id 1014). Items are kind-2 boxes x 8–135, 20 px apart from y 13 (ids 0xA0 Neues Spiel, 0xA1 Spiel
   laden, 0xA2 Sichern, 0xA3 Optionen, 0xA4 Spielinfo, 0xA5 Spieltakt, 0xA6 Pause Prog., 0xA7 Beenden; flags 0x2000).
   Without a game only A0, A1, A3, A5, A7 exist (`DS:0x439C`) and the menu cannot be left; with a game
   (`DS:0x42D2`) also the SYSTEM caption boxes (id 0x88) and A2, A4, A6, and Esc / right click / Alt-S / SYSTEM close it.
3. Sub-windows open at x = ((menu x − 1) div 16) × 16 = 240 and y = ((item id × 20 + menu y − 3156) div 16) × 16,
   i.e. 32, 64, 80, 96, 112, 144, 160, 176 for items A0…A7 (Neues Spiel window at (240,32), Spiel laden at (240,64)).
4. **Neues Spiel / Spiel laden** (`4917:000c(x, y, new)`): window 0 (new) or 1 (load), 272 × 230, hit table
   `6a1a:777E`. Id 1000 = the drive box (cycles the drive; new game starts at the drive in `DS:0x255C`, load at C:),
   ids 1001–1010 = the ten list rows; the entry names are drawn by the window hook (`4917:0fe0`, `4917:0cf8`).
   Choosing an entry loads the map/save; Esc or right click closes the window.
5. After a new game: fade to black, all saved backgrounds dropped, optional intro picture and the secretary message
   + newspaper (section 3); the System menu then gets event 0xFE/0xFD, draws the map screen (`ui_draw_frame(1)`), the
   map windows and the hourly palette.

## 6. Code addresses (proposed names)

| Address | Name | What |
|---|---|---|
| `1177:1152` | `ui_draw_frame` | map screen pictures, panels, clock |
| `1177:1276` | `ui_draw_left_panels` | `MENUC1*`, `MENUC3*/C4*`, `MENUQK` |
| `1822:11f0` | `fmt_window_discard` | frees a saved background without drawing |
| `1822:11fe` | `fmt_close_window` | restores the background of a window |
| `1822:16e8` | `fmt_widget` | `P` record widgets |
| `1822:19ec` | `hitbox_add_grid` | appends a grid hit entry |
| `2965:0019` | `kbd_read` | BIOS key + modifier nibble |
| `2965:006d` | `wait_any_event` | loops until an event, full-screen table `DS:0x0DDE` |
| `2965:00fd` | `wait_release` | loops until no event and no button |
| `2965:0136` | `ui_get_event` | event poll wrapper |
| `2965:0341` | `ui_poll_hit_test` | keys, mouse, hit test, hover |
| `2965:0f5b` / `0fa0` | `hover_clear` / `hover_draw` | hover highlight |
| `2965:10b6` | `mouse_init` | driver check and cursor install |
| `2965:1107` | `cursor_set_visible` | `DS:0x0DCA` |
| `2965:115d` / `11da` / `1219` | `mouse_get_pos` / `mouse_set_pos` / `mouse_button_info` | INT 33h 3 / 4 / 5–6 |
| `2965:12e4` / `1323` | `mouse_set_ratio` / `mouse_set_range` | INT 33h 0Fh / 7+8 |
| `2965:1407` | `text_clip_x_set` | `DS:0x1F08`, `DS:0x1F0A` |
| `2965:1427` / `1457` | `winbg_init` / `winbg_restore_all` | background stack |
| `2965:14b7` / `154f` / `15c1` | `winbg_save` / `winbg_restore` / `winbg_discard` | background stack |
| `2965:1c7d` | `text16_draw_clipped` | transparent 16-px string, glyph y + 2 |
| `2965:2f3a` / `331c` | `screen_rect_save` / `screen_rect_restore` | EMS-backed |
| `2965:3784` / `3918` | `rect_invert` / `rect_swap_colour` | hover styles |
| `2965:3ab9` | `pixel_put` | |
| `2965:3bb2` | `clip_set` | clip `DS:0xA140…0xA146` |
| `2965:3c49` / `3c8f` | `rect_draw` / `rect_draw_clipped` | mode 0 line, 1 outline, 2 box |
| `2965:3d7f` | `picture_draw` | opaque `.256` in strips |
| `2965:442f` | `glyph16_draw_transparent` | |
| `2f8a:0471` / `0a1b` | `cursor_install` / `mouse_move_handler` | software cursor |
| `2f8a:1c02` | `image_blit_transparent` | index 0 skipped |
| `2ef4:000e` / `022c` / `029e` | `system_menu` / `system_menu_draw` / `system_menu_close` | |
| `3df6:034e` | `satellite_panel_draw` | `MENUSAT*` |
| `1e19:0004` / `0094` | `move_index_step` / `move_index_draw` | movement index 1..99 **[new 2026-12-05]** |
| `1e19:0104` | `map_scroll` | step by event code, clamp, redraw |
| `1e19:0248` | `map_camera_clamp` | camera limits of one window |
| `3df6:0096` | `right_panel_stage` | stage buttons, per-stage hit patch, panel redraw |
| `3df6:05a6` / `0594` | `satellite_draw_rows` / `satellite_draw` | satellite map rows (y0, y1) / all rows |
| `3df6:09c0` / `0fa0` | `satellite_draw_group` / `satellite_cell_colour` | 4 cells → 8 pixels; colour rule |
| `3df6:1092` | `satellite_marker_draw` | XOR view rectangle |
| `3df6:13c4` | `right_panel_handler` | pad, stage, grid, hover rubber bands |
| `3df6:1a6a` / `1d02` | `satellite_click` / `satellite_bar_click` | hover rectangle and click |
| `3df6:1e36` | `satellite_hover_begin` | sets the rubber-band clip |
| `3df6:1ef0` | `view_bounds_update` | view rectangles, overlay rectangle, then clamp |
| `2844:0008` … `05be` | `rubberband_*` | XOR polygons (marker, hover box, thumb) |
| `1177:0844` | `map_window_buttons` | events 0x96–0x9C |
| `1177:0ea6` | `rotated_view_draw` | one 180° picture |
| `1177:2650` | `level_window` | deepest level D |
| `1177:2f66` | `follow_vehicle` | centre window on a vehicle |
| `403b:04d6` | `show_message_text` | message with a prepared text |
| `4917:000c` | `game_list_window` | Neues Spiel / Spiel laden |
| `4d31:0852` | `news_event` | picture show + message |
| `4e91:0000` | `sales_bar_draw` | windows 70–72 |
| `1000:0190` / `1000:0000` | `voice_play` / `voice_abort_check` | |
| `270c:041a` | `settings_load` | `DIP.DAT` → `DS:0x0E08`, `0x0EDE…0x0EEC` |

Variables (DGROUP unless noted): `0x0DBC` mouse present, `0x0DBE` button (1 left, 2 right), `0x0DC0` input flag,
`0x0DC2/0DC4` last cursor, `0x0DC6/0DC8` cursor, `0x0DCA` cursor visible, `0x0DCC` hit flags, `0x0DCE…0DD4` hover
rectangle, `0x0DD6` hover flags, `0x0DDA/0DDC` hit origin, `0x0DDE` full-screen table, `0x0DF4` empty table,
`0x0E90/0E92` hit count/base, `0x0EA4` screen width, `0x0EA8/0EAA` map window on, `0x0EAC/0EAE` satellite stage,
`0x0EE0` messages on, `0x0EE4` quick panel, `0x0EE8` 12/24-h clock, `0x375C` frame table, `0x4402/4404` System menu
position, `0xA5B8/A5BA` window size, `0xA5BC` hit table pointer; `6a1a:63F4` background slot ids, `6a1a:74DC` text
buffer, `6a1a:5D5A` prepared message text.

## 7. Open points and in-game checks

- Hover colours (0x0B → 0xB7 on buttons and System items, index inversion on the bottom bar) and the top-right corner
  pixel with satellite stage 1: need captures with the cursor over a button.
- Message box: does a left click at y ≥ 400 really not close it? Does the voice play before the click wait?
- Keyboard: Space returns 0x20 (no click), Shift + letter ignored, only right Shift scrolls, the x bug of the right
  arrow step; **[new 2026-12-05]** the digit keys 1–9 scroll window 0 like the pad, and the satellite marker is not
  moved by Right-Shift scrolling (both read from the code).
- **[new 2026-12-05]** Right panel: what 0xDF and 0x99 do; the follow-vehicle centring (`1177:2f66`) and dual-mode
  split events 0xCF/0xD0 (`DS:0x0EA6` ± 32 within 320..448) are only read, not checked.
- `I`/`J` picture data and the `P` widgets' look; windows 30–54 map redraw on close.
- **[new 2026-12-05]** Game windows, panels, tools, sound: the open points are listed in sections 8–18; the window
  captures of the original (taken locally, one per window and state) are the reference for each of them.

## 8. Game windows: inventory and common parts **[new 2026-12-05]**

Sections 8–19 cover the in-game windows, panels and tools the remake does not have yet, plus sound and music (package
plan: [`../roadmap/game-ui.md`](../roadmap/game-ui.md)). Source: static analysis (Ghidra + capstone on the Berlin
snapshot); the number formatting was run in the Unicorn oracle. **Caller search:** Ghidra lists 32 calls of
`fmt_draw_window`; a byte search for the far call in the whole EXE finds **45**. The other 13 lie in code Ghidra has
not disassembled (the Bericht, Filialen, Wachstum and Bank routines and parts of `1177:0844`). A window without any of
these 45 callers is marked *unused* below: no direct call reaches it (a call through a pointer table cannot be ruled
out).

### 8.1 Window list (`A4.FMT` index → purpose, opener, remake state)

| Index | Size | Title / content | Opened by | Remake (2026-12-05) |
|---|---|---|---|---|
| 0, 1, 2 | 272×230, 272×225 | NEUES SPIEL, SPIEL LADEN, SPIEL SICHERN (drive box + 10 rows) | System menu (`4917:000c`, `4917:0890`), section 5 | drawn from `A4.FMT` |
| 5 | 144×96 | INFORMATION: GESAMTPLAN, LINIEN, FAHRPLÄNE | System > Spielinfo (`4a2b:0002`) | own window (rule options) |
| 6, 7, 8, 9 | 560×316, 560×316, 560×352, 560×36 | overview map (scale 1/8, 1/4); line map (ZÜGE, BUSSE, BMP-ABZUG); schedule diagram (ZUGTYP, KURSBUCH, widget 83); name bar (STADT, BAHN-NAME) | the buttons of window 5 (`4a2b:0c56`, window ids from `DS:0x4B2E` / `0x4B32`) | missing |
| 10 | 240×64 | GESCHWINDIGKEIT (slider LANGSAM … SCHNELL) | System > Spieltakt (`586a:000a`) | own window |
| 11 | 200×120 | PROGRAMMIERUNG PAUSE (AUS/EIN, T/M/J, + / −) | System > Pause Prog. (`586a:023e`) | own window |
| 13 | 192×64 | BEENDEN, `<OK>` | System > Beenden (`586a:0736`) | missing (the remake quits at once) |
| 15 | 448×40 | "ZEITGEBER-PAUSE AKTIVIERT; MIT MAUSKLICK WEITER" | `sim_hourly`, when the programmed pause fires | missing |
| 19 | 240×136 | EDIT: on-screen keyboard (8.3) | name buttons (`5560:000c`) | missing |
| 20, 21, 22, 27 | | ANZEIGE normal/breit, 180° view, EBENE, SCHNELLGANG banner | right panel (4.4) | map function only, windows missing |
| 23 | 360×120 | FAHRPLAN (caption only, content drawn by code) | schedule tools (`36bd:0004`) | missing |
| 24 | 368×112 | NACHRICHT | section 3 | done |
| 28 | 304×64 | SPEZIAL: FÄHRT / NICHT × 12 months | schedule windows (`36bd:36a2`) | missing |
| 29 | 153×80 | NAME, SICHER?, BESTÄT / ABBRECH | BMP export (`4ccc:0324`) | missing |
| 30–54 | 112 × 180…412 | construction and vehicle tool windows: tool k → window k + 30 (section 16) | left sub-menus (section 9) | missing |
| 55, 56 | 272×352 | Super Projects HGV / SCHWEBEBAHN (route plan, cost estimate, ANNEHMEN) | tools 25, 26 (`5051`) | missing |
| 59, 92 | | disk write error, ".BMP FILE WRITE ERROR!" | BMP export (`4ccc`) | missing |
| 70–72 | 560 × 32 / 96 / 144 | Umsatz sales bar, three stages (section 11) | bottom bar 0x89 | missing |
| 73–77 | 280 × 100…232 | Bericht: AKTIVA, AUSLAGEN, VERBINDLICHKEITEN, KAPITAL, ERTRÄGE (section 12) | bottom bar 0x8A; annual report in `sim_daily` | own one-page window |
| 78, 79 | 560×200, 560×168 | Filialen: detail and list (section 13) | bottom bar 0x8B | missing |
| 80 | 560×176 | Wachstum: SZENE, GESELLSCHAFT, VERTEILUNG (section 14) | bottom bar 0x8C | missing |
| 81, 82 | 272×192, 288×192 | Börse: company list, INFO / trade (section 15.1) | bottom bar 0x8D | missing |
| 83, 84 | 288×176, 272×176 | Bank: due loans, new loan (section 15.2) | bottom bar 0x8E | logic done, own window instead of these |
| 86, 87 | 256×160, 256×88 | station (VERKL / VERGR), bus stop | map click (section 16.6) | missing |
| 93 | 408×200 | options: ZEITANZEIGE, MUSIK, RASTER, SYMBOLLEISTE, NACHRICHT, TAG/NACHT | System > Optionen (`270c:0000`) | own window |

Empty records: 3, 4, 12, 25, 26, 61–69, 94, 95. *Unused:* 14 (the manual's share-price question, a copy check), 16–18
(game-over banners; the game end runs news pictures instead, `1177:1b0e`), 57, 58, 60 (disk errors), 85 (a station
window without the stage buttons), 88 (an empty 304×112 frame), 89 (BRAVO, one billion capital), 90, 91 (Super Project
in service) *(code; 89–91 may be drawn by the news code through another path, open)*.

Besides the windows, two panels are missing in the remake: the **open left sub-menus** (section 9) and the **vehicle
number grid and vehicle info** of the right panel (section 10).

### 8.2 Number fields `number_print` `28ad:0150` *(code; output verified: oracle)*

Every money and count field of these windows and panels is drawn by one routine through five wrappers. Arguments:
value (i32), x, y, field width w (cells), plus style words set by the wrapper. Each character is one 16-pixel cell
(`28ad:000a`, cell code = character − 0x20), drawn **right to left**: the first cell at x, each further one 8 pixels to
the left.

- **Money is kept in units of 10 DM and shown in DM:** in mode 0 the printer writes a `0` cell first (the units digit),
  then the digits of the value. 1234 units appear as `12,340`.
- Mode 0 writes a `,` cell after every 3 digits (`DS:0x0EEA` = 3 in every observed state).
- The field holds w − 1 cells for w > 1; digits beyond it are **cut off on the left without warning** (1,234,567 units
  with w = 4 → `5,670`, with w = 10 → `12,345,670`). A minus sign is drawn only by the signed wrappers and only if a
  cell is left for it.
- Oracle results (Berlin snapshot, x = 300; empty cells as spaces, the field is right-aligned):

| Wrapper | Style | 0 | −7 | 1234 (w 10) | 1,234,567 (w 10) | 2,147,483,647 (w 10) |
|---|---|---|---|---|---|---|
| `28ad:00a0` | grey, sign | `0` | `-70` | `12,340` | `12,345,670` | `74,836,470` |
| `28ad:00c4` | grey, no sign | `0` | `70` | `12,340` | `12,345,670` | `74,836,470` |
| `28ad:00e6` | grey, no sign, no separator | `0` | `70` | `12340` | `12345670` | `1474836470` |
| `28ad:0108` | white box, sign | `0` | `-70` | `12,340` | `12,345,670` | `74,836,470` |
| `28ad:012e` | white box, no sign | `0` | `70` | `12,340` | `12,345,670` | `74,836,470` |

- Style *(code)*: the grey wrappers draw background 0x0F with foreground 8 in the inverse 16-pixel glyph mode
  (`2965:42cf`, as the clock in section 1), the white-box wrappers background 0xBF with foreground 0x0A. Mode 0 uses the
  font pointer `5c31:1B20` (8 px advance, 14 rows), mode 2 the one at `5c31:1B24` (9 px advance, 10 rows); mode 1 has
  no units cell and no separators. The cursor is hidden only when it is within −24…+40 px of the row.
- Callers with counts either use mode 1 or scale first (the vehicle info multiplies cost and income by 10 itself when
  `DS:0x0EEA` = 3, section 10). *(open: compare every field with a capture.)*

### 8.3 Text input `text_input` `5560:000c` (window 19) *(code)*

Name buttons (station, city, company, BMP file) call `text_input(x, y, buffer, max)`, max ≤ 20 (clamped). It draws
window 19 (an on-screen keyboard: a character grid widget, ⏎, BS, DEL) at (x, y), copies the old text into a work
buffer and runs its own event loop: typed letters (either case) and digits are translated to the grid ids
0x100…0x140, Backspace to button 0x3E9, Space to 0x11A; a grid click inserts its character, 0x3EC… move the text cursor,
button 0x3E8 accepts, Esc cancels (the old text stays). On accept the work buffer replaces the name. Only characters
0x20…0x5A exist (upper case, digits, some punctuation; umlauts are the font codes of
[`formats/texts.md`](formats/texts.md)).

### 8.4 Simulation effects of opening a window *(code)*

Some windows change game state just by being opened. The remake must issue these as commands (so journals and replays
stay identical) instead of treating the windows as pure views:

| Window | Effect when opened |
|---|---|
| Bericht | `balance_sheet_update` (`1177:2a52`, [`economy.md`](economy.md) 5) runs once more: AKTIVA, taxes, profit and the minimum-cash tracker `0x117C` of the current column are recomputed mid-day. So the bank's loan limit (AKTIVA × 0.7) follows the current cash after the report was looked at *(quirk)* |
| Filialen | the market list `5388:1002` is **rebuilt on every opening**: about 18,400 `random_range` draws ([`city-and-market.md`](city-and-market.md) 3.5), so opening Filialen shifts the RNG of everything that follows |
| Wachstum | `city_blocks_rebuild` `1bba:0182` (city-and-market.md 1.9): block nibbles, city size and population index with sums starting at 0 (the hourly update starts at 1), city type, distribution percentages, station and vehicle counts. This answers the open point of city-and-market.md 1.9: the window does recompute them |
| Bank | the opening check fixes the visit's interest rate (command `bank_open` exists) |
| Börse | the same opening check as the bank; on closing, news 0x26 can run (`518d:0795`, condition not traced) |

Proposed commands without fields: `report_open`, `subsidiary_market_open`, `growth_open`. *(To verify in the lock-step
harness: open the window at a fixed tick in the original and compare the following days.)*

## 9. Left panel and its sub-menus (events 0x80, 0x82, 0x83) **[new 2026-12-05]** *(code; tables: data, Berlin snapshot)*

`command_button_dispatch` `1177:0580` handles the events 0x80…0x8E of the main loop (jump table at `1177:0798`):

| Event | Button | Action |
|---|---|---|
| 0x80 | BUSSE & ZÜGE (2–15 × 16–230) | toggle the upper sub-menu `DS:0x0EF0` (and clear `0x0EF2`) |
| 0x82 | BAUEN (2–15 × 232–335) | lower panel = `MENUC3*` (`0x0EEE` = 0), clear `0x0EF6`, toggle `0x0EF4` |
| 0x83 | PROJEKT (2–15 × 337–447) | lower panel = `MENUC4*` (`0x0EEE` = 1), clear `0x0EF4`, toggle `0x0EF6` |
| 0x81, 0x84…0x88 | – | nothing here (0x88 = System, section 5) |

With the quick panel option (`DS:0x0EE4` ≠ 0) the events 0x80…0x83 are ignored. Opening or closing the lower menu also
saves / restores the sales bar's hit table (`6a1a:9F88` ↔ `DS:0x1EBC`) and redraws the bar (`4e91:0000(2, …)`), because
the bar's left edge moves to x 128 (section 11). After every toggle: cursor off, view bounds recomputed (`3df6:1ef0`),
satellite markers of both map windows redrawn, left panels redrawn (`1177:1276`; pictures `MENUC1B`, `MENUC3B`,
`MENUC4B`, 128 px wide), the map redrawn (`152e:0000`), event cleared, cursor on. The tool names are part of these
pictures. Their grids (kinds of 2.4, flags 0x2000 = yellow hover):

| Table | Panel | Grid | Events |
|---|---|---|---|
| `DS:0x30AC` | upper (`MENUC1B`) | kind 10: 1 × 10 cells of 101 × 18, gap 1, at (21, 26) | 0x100…0x109 = tools 0…9 |
| `DS:0x30C2` | lower BAUEN (`MENUC3B`) | kind 20: 1 × 10 cells of 101 × 18, gap 1, at (21, 249) | 0x10A…0x113 = tools 10…19 |
| `DS:0x30D8` | lower PROJEKT (`MENUC4B`) | kind 30: 1 × 5 cells of 101 × 18, gap 3, at (21, 249); kind 35: 1 × 2, gap 3, at (21, 376) | 0x114…0x118 = tools 20…24; 0x119, 0x11A = tools 25, 26 |
| `DS:0x3140` | quick panel (`MENUQK`) | kinds 10 / 15 / 20 / 30: columns of 15 / 14 × 17 px cells at x 1 / 16, y 73 / 77 / 178 / 183 (5, 5, 10, 7 rows), flags 11 (inverted hover) | tools 0…4, 5…9, 10…19, 20…26 |

Tool numbers and windows: section 16. The sub-menus stay open while a tool runs; the tool window lies over them.

## 10. Right panel: vehicle number grid and vehicle info **[new 2026-12-05]** *(code)*

At satellite stage ≥ 2 the lower right panel (`MENUSATB` / `MENUSATC`) holds the TRAIN / BUS choice (0xDC / 0xDD,
4.4), the **vehicle number grid** and, at stage 3, the **info of the chosen vehicle** (a capture of Berlin shows
TYP: KI21000, KM/H: HOCH, ST: IN BEWG, PASSAGIERE 10, KOST 120, ERTRAG 1,280).

- Number grid `1822:1ada(x, y, columns, rows, kind, clip)`: for kinds < 2 a title box (0x0B outline, 0xBF fill, title
  from the far-pointer table `DS:0x0BB8`); then per cell (pitch 20 × 16) the number 1…30 (or 1…20 for buses) in the
  cell font `5c31:1B28`, colour **0xBB when the slot's record has bit 0 of byte +0x18 set, else 0x0F** (bit 0 is
  set by placing and cleared by removing, transport.md 6.2: the vehicle is on the map), cells right of the clip x are skipped. Event ids 0x164… follow vehicle n
  (`1177:2f66`, 4.4).
- Vehicle info `1822:2026(kind, x, y, slot, …)`: labels from `DS:0x0BD4` (TYP:, KM/H:, ST:, PASSAGIERE:, GÜTER:,
  KOST:, ERTRAG:) with row offsets `DS:0x3840`, x offsets `DS:0x3838`, widths `DS:0x3848`; values from the AT record
  (`5c31:0x8A00 + 0x40 · slot`, [`transport.md`](transport.md) 4.1): model name (table `DS:0x0A3C` by model), speed class
  (`DS:0x038C` by byte +0x35: 0 / 1 / 2), state (`DS:0x034E` by byte +0x34), passengers (+0x2F), freight (+0x30, × 10
  and × 2), cost (+0x39/+0x3A, big-endian) and income (+0x37/+0x38), cost and income × 10 when `DS:0x0EEA` = 3; numbers
  through `number_print` mode 1 (8.2), colours 0x0C (0x0F for kind 0x0D).
- Open: when the info is redrawn (hourly with the clock, or per tick), which slot is shown before a number is chosen,
  and the event 0xDF.

## 11. Umsatz: the sales bar (event 0x89, windows 70–72) **[new 2026-12-05]** *(code)*

- **Not modal:** the bar stays on the map screen while the game runs. Each click on UMSATZ plays `TURNPAGE.VOC` (so do
  0x8A…0x8C) and steps `DS:0x10AC` 0 → 1 → 2 → 3 → 0. Stage s > 0 draws window 69 + s (70: 560 × 32, 71: 560 × 96,
  72: 560 × 144) at **x 32, y = map view bottom** (`6a1a:4B24`, recomputed first so the map view ends above the bar)
  with its hit boxes in `6a1a:9F88` (routed with the map screen tables, 4.3). Stage 0 closes it (`4e91:038a`: drop the
  saved backgrounds of 70–72, redraw the right panel and the map, clear the table).
- Clip: windows 70–72 are clipped horizontally to the map view(s) (`DS:0x0E86…0x0E8C`, 2.1); with a lower left
  sub-menu open the left clip is 128, and the text clip starts at `5c31:DDBC` (128 or 0).
- Buttons (record order): 70: BAR (1000); 71: BAR, ZÜGE − =, BUSSE − =, ANDER − = (1000…1009); 72: the same plus
  GESAMT − = (1010…1012) and HEUTE, 1 MONAT, 1 JAHR (1013…1015). A click on 1000…1012 selects the chart series
  `DS:0x10AE` (stage 1 accepts only 1000, stage 2 only up to 1009) and marks the button (colour 0 / 9 / 0x0C for stage
  1 / 2 / 3); 1013…1015 select the period `DS:0x10B0` (today, one month, one year) and mark that button. Then the
  content is redrawn: `4e91:0542` (cash, SOLL = loans `0x13B4`, STEU = tax due), at stage ≥ 2 `4e91:066a` (per
  category: income, "−" costs, "=" result; *the meaning of − and = is a hypothesis*), at stage 3 `4e91:08ac` (totals for
  the period) and the graph `4e91:1126`.
- Refresh: the main loop calls `4e91:03c8` instead of `sim_daily`; it runs `sim_daily` and then redraws the bar's content
  when the bar is open, so **once per game day**.
- Open: exact field positions, number widths and the graph's scale (`4e91:1126`, `4e91:066a`, `4e91:08ac`).

## 12. Bericht: the report (event 0x8A, windows 73–77) **[new 2026-12-05]** *(code)*

`report_window` `52c6:0006` sets `DS:0x1142` = 1 (the view bounds leave the map less room), runs
`balance_sheet_update` (8.4) and draws five windows (hit origin (32, 16)):

| Window | At | Rows (records) | Values (DGROUP, units of 10 DM) |
|---|---|---|---|
| 73 AKTIVA | (32, 16) | BAR, LIEGENSCH., BAUTEN, FAHRZEUGE, FILIALEN, AKTIEN | total `0x1148[col]`; rows `0x1178`, `0x1180`, `0x1184`, `0x1188`, `0x118C`, `0x1190` (signed printer) |
| 74 AUSLAGEN | (32, 216) | EISENBAHNEN, BUSSE, FILIALEN, INFRASTRUKTUR, PROVISIONEN, ZINSZAHLUNGEN, KURZFRISTIGE GEWINN | total `0x1194[col]`; rows `0x1224`, `0x12B4`, `0x1344`, `0x1374`, `0x1378`, `0x137C` (unsigned), `0x1380` (signed) |
| 75 VERBINDLICHKEITEN | (312, 16) | KREDITE, ERTRAGSTEUER, VERMÖGENSSTEUER | total `0x1384[col]`; rows `0x13B4`, `0x13B8`, `0x13BC` |
| 76 KAPITAL | (312, 156) | STAMMKAPITAL, GEWINN | total `0x13C4[col]`; rows from `0x13F4` |
| 77 ERTRÄGE GST | (312, 256) | ZÜGE, BUSSE, FILIALEN, LIQUIDATIONEN, ZINSEN U. DIVIDENDEN | (same scheme; rows not yet listed) |

col = fiscal column of the month `DS:0x0FAE` (`1177:2a26`). Each window has a content hook in `52c6` (presumably
called through its `P` widget 73…77, `1822:2568`) that draws a **12-month bar chart** of the column array
(`month_bar_chart` `1822:26e0` at (x + 228, y + 20), series 3, 4, 5, 6, …), the current total in the title line at
(x + 200, y + 13) with a white-box printer and the rows right-aligned at x + 200 with a grey printer (8.2), width 14,
at y offsets 0x23, 0x3F, 0x52, 0x65, 0x94, 0xA7 (73; the other windows by their record lines). Then the routine waits
with `wait_any_event` (`2965:00cc`) until the event is **0x1B** (Esc or right click; other clicks do nothing), clears
`0x1142`, closes the five windows in reverse order and redraws the map. The annual report on 1 April (`sim_daily`)
draws the same five windows (`408a:0337…03af`). Remake: replace the own one-page window (`GameApp::open_report`) with
these five. Open: the bar chart's pixels and scale.

## 13. Filialen: subsidiaries (event 0x8B, windows 78, 79) **[new 2026-12-05]** *(code)*

`subsidiary_window` `5388:0002` sets `DS:0x0ECA` = `DS:0x15F2` = 1 (map view shrinks), resets the sub-mode `0x15FA`
2 → 0, **rebuilds the market list** (8.4), draws window 79 (list, 560 × 168) at (32, 280) and window 78 (detail,
560 × 200) at (32, 80), hit origin (32, 80). Window 78's boxes follow window 79's (the hit base `DS:0x0E92` is set to
79's box count, so 78's buttons are 1027…1033). Event loop (press mode):

- 1000 VERK / 1001 KAUF: mode `DS:0x15F8` (0 sell, 1 buy); marks the button, redraws the list (`5388:04ec`) and the
  detail (`5388:0d9c`).
- 1002…1022: the 21 category rows (`b` records, "21 FILIALEN") → `DS:0x15F4`; in buy mode the rows 0x3F5 and 0x3FE
  are refused with message (0x23, 0xCF) *(which categories: open)*.
- 1023…1026 (`M` boxes) and 1027…1033 (window 78: offer box, LAGE, PUNKT, ZU STANDORT = show the site on the map):
  traced only up to the dispatch; buy and sell bookings follow city-and-market.md 3.5.
- Esc closes both windows.

There are **no sim commands for subsidiary trading yet**; package G6 adds `subsidiary_buy` / `subsidiary_sell` after the
remaining RE of `5388` (price, fee, the map placement of a bought business, the 21 × 64 and 512 byte tables).

## 14. Wachstum: growth (event 0x8C, window 80) **[new 2026-12-05]** *(code)*

`growth_window` `531f:000c`: `DS:0x1646` = 1 (view bounds), `city_blocks_rebuild` (8.4), window 80 (560 × 176) at
(32, 272), hit origin (32, 192). Loop: 1000 NAME → `text_input` for the **city name** (`DS:0x1648`, 17 characters) at
(104, 222), then the name is redrawn at (110, 283); 1001 → the **company name** (`DS:0x165E`, 16 characters) at
(272, 241), redrawn at (278, 302); Esc closes. Content `531f:0132`: an 18-year graph (`1822:26e0`, "18 JAHRE"); four
distribution bars outlined in 0xCB and filled in 0xCC from `DS:0x16B0…0x16B6` (VERTEILUNG: ROHSTOFFE, WOHNBAU,
INDUSTRIE, DIENSTLEISTUNG); city size and type texts by `DS:0x1674` / `DS:0x1676` (`2965:1c7d`, colour 0xBB on 0x0F);
the population index `DS:0x1678` times a factor; the counts `0x169C…0x16A4` (GESELLSCHAFT: BAHNHÖFE, ZÜGE, SCHIENEN,
BUSSTATIONEN, BUSSE, ABSCHNITTE; SZENE: TUNNELS, BRÜCKEN, FLUGHAFEN, HÄFEN) with the grey printer, width 5. Open: the
population factor and each field's position.

## 15. Börse and Bank (events 0x8D, 0x8E) **[new 2026-12-05]** *(code)*

### 15.1 Börse `stock_window` `518d:0278`

1. Same opening check as the bank ([`economy.md`](economy.md) 9.1); refused → message, nothing else.
2. `STOCK.VOC`; the whole screen (640 × 480) is saved (`winbg_save`, id 0x1800), palette `PLTJ.COL` loaded, picture
   `STOCK.256` drawn opaque at (0, 0) over the whole screen, the palette faded in.
3. Window 81 (company list, 272 × 192) at (32, 100) and window 82 (INFO / trade, 288 × 192) at (304, 100), hit origin
   (32, 176).
4. Events: 1000…1002 (window 81's company box and its two arrows: list paging), 1003…1008 the six visible rows, 1009
   KAUF / 1010 VERK (mode), 1011…1014 the quantity digit cursor and digit up / down (like the bank's amount),
   1015 `<OK>` ("TRANSAKTION OK?") → `stock_buy` `518d:0f24` / `stock_sell` `518d:11ee` (city-and-market.md 4.6;
   the commands `shares_buy` / `shares_sell` exist); 0x40 and Esc close.
5. Close: both windows and then the screen restored, the map palette reloaded (`1177:259a`, `1177:1f9a`), possibly
   news 0x26.

Open: the exact id → function map of 1000…1015 (the jumps at `518d:043b…0660`), the list paging, the INFO fields
(13-week chart "13 WOCHEN", BAR, ANZ. AKTIEN, WERT, GEBÜHR, "36 AKTIEN AUF DEM MARKT").

### 15.2 Bank `bank_window` `58ff:0002`

Opening check and `ENTRBANK.VOC` (`58ff:0060`), then window 83 (FÄLLIGE KREDITE: the 5 loan slots with due date,
interest, total; SUMME) at (32, 272) and window 84 (DIESER KREDIT: 1 / 2 / 3 JAHRE, digit cursor arrows, + / −,
KREDIT, ZINSEN, FÄLLIG, MAX. = AKTIVA × 70 %, `<OK>`) at (320, 272), hit origin (32, 192). Button behaviour:
[`economy.md`](economy.md) 9.2–9.3 (ids 0x3E8…0x3EF are window 84's records). Remake: the logic exists
(`GameApp::open_bank`); only the look must change to these two windows.

## 16. Construction and vehicle tools (events 0x100 + k) **[new 2026-12-05]**

### 16.1 Tool session `tool_session` `2142:000a` *(code)*

Event 0x100 + k (k = 0…26, from the sub-menus of section 9) runs one tool session:

1. `DS:0x0E8E` = k; view bounds recomputed; cursor off.
2. Tools 1 and 6 clear the reversal marks (`42b4:07c6`, transport.md 6.2).
3. **Window k + 30** is drawn at **(16, 16)** with absolute hit boxes into `6a1a:777E`; cursor restored. All tools except
   4 and 9 then draw their initial state (`2142:0a9c`).
4. Loop: poll with the tables window (`6a1a:777E`), right panel (`DS:0x2B30`) and map view (`DS:0x2AA0`, in dual mode
   `DS:0x2DEE`); the poll mode is **press** for the dialog tools 2, 4, 7, 9, 25, 26 and **held** for the map tools, so
   a drag reports while the button is down.
5. Map tools (all except 2, 4, 7, 9, 25, 26): the map cursor is erased and redrawn at the cell under the mouse (16.3);
   the right-panel handler `3df6:13c4` keeps running (scrolling with the pad works during a tool).
6. The tool's handler (table `2142:064a`, transport.md 3.8.1) gets the event: 0x3E8 / 0x3E9 set the mode byte
   `DS:0x1002 + k` (0 build / place, 1 remove), other ids are the tool's own buttons, 0xA0 is a map click.
7. Esc (0x1B, also a right click) ends the session: cursor erased, tools 1 / 6 apply the reversal marks (`42b4:07e2`),
   window k + 30 closed (`1822:11fe`), the right panel redrawn (`3df6:04ee`), event cleared.

### 16.2 Tool windows (layout from `A4.FMT`) *(data; behaviour: code, transport.md)*

| k | Window | Title | Buttons / content | Commands (src/sim) |
|---|---|---|---|---|
| 0 | 30 | GLEIS | VERLEGEN / ENTFERNEN; 5 `I` icons = straight drag + 4 slope variants (`DS:0x107A`) | `track_drag` (tool 0), `track_slope` |
| 1 | 31 | INVENTAR | EINRICHTEN / ENTFERNEN; train number grid (`P` 0, 0x132…), `P` 6 / 7, fee box `E` | `vehicle_place`, `vehicle_remove`, `vehicle_reverse` |
| 2 | 32 | ZUGAUSWAHL | KAUF / VERK; slot grid `P` 0; model tabs `P` 10 / 11 / 12 (0x1C8…); WAGENANZAHL 2…5; TECHNISCHE ANGABEN (KAPAZITÄT, GRUNDTARIF); OK | `vehicle_buy`, `vehicle_sell` |
| 3 | 33 | BAHNHOF | EINRICHTEN / ENTFERNEN; 8 `I` icons = type T 0…7 (`DS:0x108A`) | `station_tool` |
| 4 | 34 | ZUG-FAHRPLAN | train grid `P` 2, stop list, hour grid, DURCH / NACH / UMKEHR / AB, SETZEN / ALLE SET, SPEZIAL (window 28), VERLÄNGERN, LÖSCHEN, BAHNHOF statistics | `schedule_set`, `schedule_months` |
| 5 | 35 | FAHRBAHN | as 0 for roads (`DS:0x107C`) | `track_drag` (tool 1), `track_slope` (road) |
| 6 | 36 | FAHRZEUGE | as 1 for buses (`P` 1, ids 0x132…0x145) | as 1 |
| 7 | 37 | BUSAUSWAHL | KAUF / VERK; bus grid `P` 1; models `P` 13; data | `vehicle_buy`, `vehicle_sell` |
| 8 | 38 | HALTESTELLE | EINRICHTEN / ENTFERNEN; 8 `I` icons (`DS:0x1092`) | `station_tool` (bus) |
| 9 | 39 | BUS-FAHRPLAN | as 4 for buses (`P` 3) | as 4 |
| 10–17 | 40–47 | FABRIK; VERGNÜGUNG / STADION / AQUARIUM; HOTEL / PENSION / MOTEL; KAUFHAUS / RESTAURANT; GOLFCLUB / SKIORT / JACHTHAFEN; STADTPARK / WALD / KIRCH-SCHUL; WAHRZEICHEN / MESSEHALLE; WOHNUNGEN / HÄUSER / VILLEN | BAUEN / ENTFERNEN; `I` icons = variants (`DS:0x103C + 2k`, buttons 0x3EA…) | `building_place`, `building_remove` |
| 18 | 48 | BÜROHAUS | BAUEN / ENTFERNEN; five storey rows (`M` + `b` + rules), MITTEL / HOCH / GROSS (group `DS:0x0FDC`, buttons 0x3F4…0x3F6) | `building_place` (group, storeys) |
| 19 | 49 | BAULAND | KAUF / VERK; legend EIGEN, OFFEN, HÜGEL, AGRAR | `land_buy`, `land_sell` |
| 20, 21 | 50, 51 | TUNNEL, BRÜCKE | BAUEN / ENTFERNEN; rail / road icons (`DS:0x107E` / `0x1080`) | `track_drag` (tools 2–5) |
| 22, 23 | 52, 53 | FLUGHAFEN, HAFEN | BAUEN / ENTFERNEN; one icon | `building_place` (tools 22, 23) |
| 24 | 54 | S-BAHN | BAUEN / ENTFERNEN; one icon | `track_drag` (tool 6, monorail) |
| 25, 26 | 55, 56 | HGV, SCHWEBEBAHN | ROUTENPLAN (direction buttons), KOSTENSCHÄTZUNG (rights of way, R&D, foundations, infrastructure, other, total), BUDGETPLAN, ANNEHMEN | none yet (transport.md 6.3; a `super_project` command is needed) |

`I` records draw a small tile picture (the variant icons, `2282:3422`, not yet specified) and register a hit box; `P`
widgets 0–13 and 20 are the number grids and tabs of 2.3. Both are prerequisites (package G0).

### 16.3 Map cursor and preview *(code; pixels open)*

During a map tool the cursor is a **footprint outline** on the map, drawn by `tool_cursor_draw` `1e54:0818` and erased by
`1e54:0972`; it is redrawn only when the cell under the mouse changed (`6a1a:7B58/7B5A` against `6a1a:76CE/76D4`;
`5c31:1B14` = moved). Footprint (w, h) and shape word per tool (`2142:01a8…0590`):

- default 1 × 1, shape 0;
- tools 0 / 5 with a slope variant v (`DS:0x107A` / `0x107C` ≠ 0): 1 × 4 or 4 × 1 by the variant's direction
  (`5c31:DE6A` bit 0), shape v · 32 − 12;
- tool 3 (station): 5 × 1 or 1 × 5 by the type (T mod 4 in {0, 3} → 5 × 1), shape `DS:0x3DFA[T mod 4] << 12`;
  tool 8 (bus stop): 1 × 1 with the same shape + 0x100;
- buildings 10…23: the footprint from the size table (`DS:0x3B8E`, per tool and variant); tool 14 variants 2 / 3
  (ski slope, marina) shapes 0x18 / 0x78;
- tools 0, 5, 18 and 3 pass an extra (1, 1) pair *(meaning open)*.

A drag tool keeps the start cell while the button is held and the handler extends the line (transport.md 3.8.2). The
tool window's `E` box shows the price; the station tool's status line shows its validation code (transport.md 3.8.4b).
Open: the exact XOR outline of `1e54:0818` and the status texts per code.

### 16.4 Vehicle tools (1, 2, 6, 7) and schedules (4, 9) *(code; data: transport.md 6.1, 6.2, 4.6)*

Purchase (32 / 37): slot grid → slot, model grid / tabs → model, WAGENANZAHL 2…5, KAUF / VERK mode, OK → buy or sell
(prices and messages: transport.md 6.1). Placement (31 / 36): slot grid → selected vehicle, EINRICHTEN / ENTFERNEN
mode, the fee box shows `vehicle_place_fee` / 4; a map click places or removes (6.2). Schedules (34 / 39, `36bd:0178` /
`36bd:1afe`): vehicle grid 0x132…0x150, stop rows, hour buttons (0x100…0x107); the button ids 0x3E9…0x3FA are traced
to their handlers but not yet described (package G3 finishes the RE); SPEZIAL opens window 28 (12 month toggles →
`schedule_months`); the name button uses `text_input`.

### 16.5 Super Projects (25, 26)

Windows 55 / 56 at (16, 16); dialog logic in transport.md 6.3. A sim command is needed before the UI (package G2c).

### 16.6 Station window (map click, windows 86 / 87) *(code)*

A left click on the map without a tool (`map_click` `1177:3902`) opens the station window when the cell holds a train
station (platform lookup `1f6e:1a4e`) or a bus stop: `station_window` `3c1f:0f8a`, at **(128, 198)** when the cursor
is above y 198, else at **(128, 16)**, so the window never covers the clicked cell. Window 86 (train station: name
button, PASSAGIERE / FRACHT / UMSATZRANG per month, KOST, VERKL 0x3E9, VERGR 0x3EA) or 87 (bus stop: name,
passengers, rank). Values: transport.md 3.8.4 (passengers = AS/SB `+6` × 10, freight `+0xA` × 2, rank). 0x3E8 = name
(`text_input` at (x + 16, y + 31), 17 characters, into the record's name field), 0x3E9 / 0x3EA = reduce / expand
(`station_stage`), Esc closes.

## 17. System-menu windows in `A4.FMT` look **[new 2026-12-05]**

The remake draws its own windows for Optionen, Spieltakt, Pause Prog., Spielinfo, Beenden and the bank
(`app_window.hpp`). The original's are windows 93, 10, 11, 5–9, 13 and 83 / 84, at the positions of section 5 step 3
(x 240, y by item). They are rebuilt from their records; the remake-only options (Extras, rule pages) keep their own
windows but use the same renderer and look. Spielinfo (window 5) plays **music track 7** while open (`4a2b:002d`) and
opens 6–9 from its buttons.

## 18. Sound and music triggers **[new 2026-12-05]** *(code)*

### 18.1 Digital sounds (`voice_play` `1000:0190`, only with digital sound on, `DS:0x255E`)

| Trigger | File |
|---|---|
| UMSATZ, BERICHT, FILIALEN, WACHSTUM button | `TURNPAGE.VOC` (`1177:05c0`) |
| Börse opened | `STOCK.VOC` (`518d:02c2`) |
| Bank opened | `ENTRBANK.VOC` (`58ff:0060`) |
| news picture show | `NEWS.VOC` (`2767:0424`, `2767:0b33`) |
| message box | the speaker's clip `1nnd.CD` (section 3 step 8) |
| a number spoken digit by digit (`speak_number` `4c42:043a`, called by `4c42:0574` from the game end) | `DIGIT0…9.VOC`; music paused meanwhile, Esc aborts |

**There are no construction, purchase or placement sounds in the CD build:** the sound-effect routines
`4820:02fa…043c` (called by the track, station, vehicle and building code) only call `4820:02f4`, which is an empty
`retf`. "A sound is played" in transport.md refers to these silent hooks.

### 18.2 Music (`music_play(n)` `4820:0196`, CD track n + 1)

`DS:0x0E08` holds the current number (0 = off). `music_play(n)` does nothing when music is off and n = 0; otherwise it
stops the CD; n = 0 leaves it off; at speed `DS:0x0FAA` > 61 the numbers 6, 8, 9 and 11 are **ignored** (the current
track keeps playing); else `0x0E08` = n and track n + 1 starts (on failure `0x0E08` = 0). `music_loop_check`
`4820:0214`, called from every event poll, restarts the track when the DOS clock passes its end time (endless loop).

| n | When |
|---|---|
| 1…4 | season + 1: season change (`sim_clock_advance`), load, Monday 0:00 after weekend music, after windows that stopped the music |
| 6 | Friday 19:00, weekend (`sim_hourly`) |
| 7 | Spielinfo window |
| 8 | holiday (day type 2, `calendar_day_type`) |
| 10 | game end (`check_game_end`) |
| 9, 11 | set from variables in the new-game and picture-show code *(open)* |
| 0 | stop: list windows (new, load, save), news picture show, `speak_number` |

The options window's MUSIK buttons set the `DIP.DAT` music value 0…4 ([`economy.md`](economy.md) 13.1). The remake
plays the imported FLAC tracks (`audio/trackNN.flac`, [`../installer.md`](../installer.md)); floppy editions would map
the same numbers to their synthesizer songs. The remake has no audio in the game app yet.

## 19. Code addresses of sections 8–18 (proposed names)

| Address | Name | What |
|---|---|---|
| `1177:0580` | `command_button_dispatch` | events 0x80…0x8E |
| `1177:3902` | `map_click` | event 0xA0 without a tool: station window |
| `28ad:0150` (+ `00a0`, `00c4`, `00e6`, `0108`, `012e`) | `number_print` (+ wrappers) | 8.2 |
| `28ad:000a` | `number_cell_draw` | one cell |
| `5560:000c` | `text_input` | window 19 |
| `1822:1ada` / `2026` | `vehicle_grid_draw` / `vehicle_info_draw` | section 10 |
| `1822:26e0` | `month_bar_chart` | 12-month bars of a far i32 array |
| `4e91:0000` / `017a` / `0342` / `038a` / `03c8` | `sales_bar_draw` / `sales_bar_click` / `sales_bar_series_mark` / `sales_bar_close` / `daily_and_sales_refresh` | section 11 |
| `52c6:0006` | `report_window` | section 12 |
| `5388:0002` | `subsidiary_window` | section 13 |
| `531f:000c` / `0132` | `growth_window` / `growth_window_draw` | section 14 |
| `518d:0278` | `stock_window` | 15.1 |
| `2142:000a` | `tool_session` | 16.1 |
| `1e54:0818` / `0972` | `tool_cursor_draw` / `tool_cursor_erase` | 16.3 |
| `36bd:0004` / `0178` / `1afe` / `36a2` | schedule windows | 16.4 |
| `4a2b:0002` / `0c56` | `info_window` / `info_subwindow` | 17 |
| `586a:000a` / `023e` / `0736` | speed / pause-program / quit windows | 17 |
| `4820:0196` / `0214` / `02f4` | `music_play` / `music_loop_check` / `sound_effect_stub` | 18 |
| `4c42:043a` | `speak_number` | 18.1 |
