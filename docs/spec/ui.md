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
| System button | 248–391 | 0–15 | `MENUSYS1.256` (144×16); hit box 250–389 × 4–12 *(verified headless 2026-12-06, see below)* |
| date bar | 392–639 | 0–15 | `MENUDAY.256` (248×16, static labels such as JAHR) + the clock text drawn on top |
| left panel, upper | 0–31 | 16–231 | `MENUC1A.256` (32×216), or `MENUC1B.256` (128×216) when its sub-menu is open |
| left panel, lower | 0–31 | 232–447 | `MENUC3A` / `MENUC3B` / `MENUC4A` / `MENUC4B` (32 or 128 × 216), see below |
| quick panel (option) | 0–31 | 16–447 | `MENUQK.256` (32×432) instead of both left panels with SYMBOLLEISTE EIN (`DS:0x0EE4` ≠ 0, section 9) |
| map view | 32 … satellite x − 1 | 16–447 | isometric map ([`main-loop.md`](main-loop.md), M3 specs) |
| satellite panel | x_sat–639 | 16–231 | `MENUSAT1/2/3.256` (48 / 96 / 160 × 216) by stage 1/2/3 |
| satellite panel, medium only | right edge of the 96-wide picture | 16–231 | the vertical "COPYRIGHT 1994 BY ARTDINK" strip is part of `MENUSAT2.256` alone (stage 2); the stage 1 and 3 pictures have none and the original shows it nowhere else (checked in the pictures and the stage 1 / 2 / 3 captures); the remake draws the pictures unchanged, so it shows the strip in exactly that stage (#122) |
| satellite panel, stage 3, Modern only (#358, #359) | x_sat + 139–144 (box), x_sat + 147–159 (strip) | 16–231 | the picture's grey box and bar run to x_sat + 144 (frame 145–146), 6 pixels past the original's X2 = x_sat + 138: Modern uses them (map box and bar x 18–144, 63 columns plus half a column cut at 144, hit boxes 0x9D / 0x9E likewise, largest scroll 64 instead of 58, window 1 and 2 panels too); the plain strip x_sat + 147–159 gets the vertical credit "OPENA4 BY KEJO.AT" in ASC08S rotated 90 degrees counter-clockwise (reads bottom to top), colour 0xF2, glyph rows on x_sat + 150–154, centred on rows 23–152 like the Artdink copyright of stage 2 (picture x 86–90 there, +64 for stage 3). The two features do not collide: the box takes the grey leftover, the credit the lettering strip. Classic: unchanged. |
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
- **System button hit box** *(data + verified headless 2026-12-06)*: `DS:0x2A8A` = kind 1, id 0x88, 250, 4, 389, 12
  (read live); clicks at mouse y 1–3 or 13–15 and at x 248–249 / 390–391 do nothing, so the top rows of the screen
  never open the System menu (the mouse driver's y never goes below 1). **Remake (Modern only; until #99 the Optionen
  comfort option RANDZONEN GANZ / FULL EDGE AREAS, whose stored key `full_system_button` is now ignored with a log
  line; Classic keeps the original's boxes)**: a second box with the same id covers the whole picture 248–391 × 0–15 (on a wide map screen
  relative to the centred button) without a highlight of its own, so the original box keeps its hover look. Modern also extends the left boxes to the first pixel column: the toggle strips 0x80/0x82/0x83 (original x 2–15, here
  0–15, also those of the open sub-menus); the tool bar MENUQK grid (x0 1) already reacts at x 0 in the original's
  hit logic, so it needs nothing. The panels are anchored at x 0 on every canvas, so this holds on widescreen too *(decided by Claude for the owner's
  requests 2026-12-06, issue 83)*.
- **Bottom buttons** (static hit table `DS:0x2AB6`) *(data)*: Umsatz 16–110, Bericht 119–213, Filialen 222–316,
  Wachstum 325–420, Börse 428–522, Bank 531–625, all y 451–476; events 0x89…0x8E.
  **Remake (Modern only, full edge hit areas, #311)**: a second box per button, same id and x range, without a
  highlight, reaches the bar's last row down to the window's bottom edge (y 451–479; the original ends at 476; on a
  640x480 canvas the driver range of the original, y 1..462, still keeps the pointer inside the buttons). Umsatz extends to the window's left edge and Bank to the right edge where the bar touches them (the corners;
  on a widescreen the bar's gap fill belongs to the outer button, beside an open panel the panel keeps its own boxes).
  The right panel's column boxes (pad, movement index, dual, fast, BMP, overlay, turbo) are **not** extended: they react
  only on their own boxes, the window's right edge stays dead (owner, #357). Classic keeps the original boxes.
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

**English builds** (US CD `1178:2158`, English floppy `11c1:2276`; issue #280): same routine, other x so the fields fit
their top bar picture (`YEAR 1 APR 2 (WED) 3 AM`): year last digit 465, month 481, day last digit 520, weekday 538;
the hour and suffix as above *(code; verified: headless captures of both builds)*. OpenA4 takes the English order
for the US and floppy layouts (`ClockNames::english_order`). The shared date printer `28ad:0768` (pause window, bank
due dates, save list) likewise writes `Y JJJ MMM TT` in the English builds instead of `TT MMM J JJJ` *(code)*;
OpenA4's English windows use that order.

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
- `I`/`J`: instead of text, a small map picture drawn from the record's numbers (section 2.10).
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
hit entries (2.4). Full table in section 2.9.

### 2.4 Hit boxes *(code)*

The window's table (far pointer, also stored in `DS:0xA5BC`) receives 20-byte entries; the counter `DS:0x0E90` starts
at the base `DS:0x0E92` (normally 0). A box record gives: +0 kind = 2, +2 id = 1000 + index, +4 x1 = X + x − ox,
+6 y1 = Y + y − oy, +8 x2 = x1 + w − 1, +0xA y2 = y1 + h − 1, +0x12 flags (0x2000 for `A B C`, 0 for `I` and `M`).
The index counts **every** entry of the table, also the grid entries that `P` widgets and window hooks add (2.8,
2.9), so a grid before the first box shifts the box ids: window 34 starts with the grid of `P` 2, and its first box is
1001 *(verified: oracle, hit table dump of windows 34 and 39)*. After the last record an entry with kind 0 ends the
table. Callers usually pass ox = X, oy = Y (window-relative boxes)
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
re-read from the file on every draw; box texts are transparent, not opaque; `I` pictures hold 35 tile codes (7 × 5),
not 36, and the German file has no `J` record.

### 2.8 Window content hooks **[new 2026-12-05]** *(code; drawing verified: oracle)*

After the last record `fmt_draw_window` calls a per-window hook (switch on the window id, `1822:0d80…1088`), so the
caller does not draw the dynamic content itself. Every drawing of a window, also a redraw, runs its hook:

| Window | Hook |
|---|---|
| 0; 1, 2; 3, 8 | `1822:0cca`; `1822:0ce8`; `1822:0cf8` (not traced) |
| 30, 35, 50, 51, 54 (track tools) | `454e:21c2` (button state of the track tool) |
| 31, 36; 33, 38; 32, 37, 34, 39 | `42b4:0890`; `3c1f:0a0a`; `1822:0d64` → `33d2:03ac`, `0d6c` → `3465:033e`, `0d74` → `36bd:10d2`, `0d7c` → `36bd:27ee` (pictures: 16.4.1; 34 and 39 add the stop-list grid, kind 10: 1 × 8 rows of 280 × 18 at (40, 205) → ids 0x100…0x107) |
| 40–49, 52, 53 (buildings, land) | `1822:0d9a`: variant and storey state of the tool (`2282:1618`, `2282:166e`); window 49 first `2282:1916`; tools 11–17 also a 0xCB frame (`2965:3918`); 48 first resets `DS:0x382E` |
| 55, 56 | Super Project dialogs `5051:03c0`, `5051:0ba4` |
| 70 / 71 / 72 | sales bar: graph `4e91:09ac(stage − 1)`, cash row `4e91:04b2`; from 71 the category rows `4e91:05d2`; 72 also the totals `4e91:07fa` (section 11) |
| 73–77 | Bericht columns `52c6:0124`, `0230`, `0358`, `0410`, `04ac` |
| 78, 79 | Filialen `5388:04bc`, `5388:0b78`; 80: Wachstum `531f:0132` |
| 81, 82 | Börse `518d:079e` (list), `518d:0b5e` (INFO / trade) |
| 83, 84 | Bank `58ff:031c`, `58ff:0522` |
| 85–87 | station window: 86 `3c1f:0e26` then `3c1f:0bf6`; 85 and 87 `3c1f:0bf6` |
| 88 | `58e8:0054` and the text at `DS:0x5D5A` centred (38 cells) at (X, Y + 40) in the 16-px font |
| 89 / 90, 91 | `58e8:0054` at (X + 8, Y + 8) / (X + 24, Y + 8) |
| all others | none |

`58e8:0054` is an empty routine (`retf`) in the CD build.

### 2.9 `P` widgets (`1822:16e8`) **[new 2026-12-05]** *(code; look verified: oracle renders of windows 22, 31, 32, 34, 37, 73–77, 81, 82)*

The widget gets (n, X + x, Y + y). Grid entries are added with flags 0x2000 (yellow hover) unless noted; "kind k,
c × r of w × h" means a kind-k grid (2.4) of c columns and r rows, cells w × h with 1-pixel gaps, ids k + 246 + index.

| n | Used in | Drawing | Hit entries |
|---|---|---|---|
| 0 / 1 | 31, 32, 36, 37 | vehicle number grid `1822:1ada` (section 10) for trains / buses: 5 columns × 6 rows | kind 60 at (x, y + 22): 5 × 6 of 19 × 15 → 0x132… |
| 2 / 3 | 34 / 39 | the same grid with 10 columns × 3 rows | kind 60 at (x, y + 22): 10 × 3 of 19 × 15 → 0x132… |
| 6 | 31, 34, 36, 39 | `1822:1e9c`: one framed name field (dashed placeholder) | none |
| 7 | 31, 36 | `1822:1ee2`: the frame lines of the vehicle info block (TYP … ERTRAG) | none |
| 9 | 22 (EBENE) | `1822:2dca(x, y, 16)`: the 16-cell level column (filled 0x0B, x … x + 24); the labels are record texts | kind 310 at (x, y + 1): 1 × 16 of 25 × 7 → 0x22C + level row |
| 10 / 11 / 12 | 32 | `33d2:05a0(n − 10, x, y)`: the picture `SYARYO<n − 9>.256` (16.4.1) | 10: kinds 210, 220, 230 at x + 1, x + 137, x + 273: 1 × 10 of 135 (135, 134) × 18 *(the second column's hover outline ends at x 295 in captures catalog/trains/02 and 04, #90)*; 11: none; 12: kinds 240 / 241 (1 × 1 of 123 / 122 × 18 at x + 1 / x + 125) and 242 / 247 (1 × 5 of 123 / 122 × 18 at x + 1 / x + 125, y + 21; as the monorail row, captures catalog/trains/23, 24) |
| 13 | 37 | the same: `SYARYO4.256` | kind 252 at (x + 1, y): 1 × 10 of 102 × 18 |
| 20 | not used in the German file | `1822:2dca(x, y, 12)` (12 cells) | kind 310: 1 × 12 of 25 × 7 |
| 73–77 | 73–77 | chart grid `1822:2568(x + 8, y, n − 70, 0)` (2.11) | none |
| 78–82 | 78, 34 / 39, 80, 81, 82 | the same at (x, y), series n − 70: 78, 79 and 81 are the dotted scroll-bar tracks between the ▲ / ▼ buttons, 80 and 82 the Wachstum and Börse charts | none |
| 83 | 8 | nothing (the window hook draws the diagram) | none |

The model-list grids (n 10, 12, 13) get flags **0x1007** instead (XOR outline in colour 7 as hover, 2.6). All other n
draw nothing. The content of the chart grids comes from the window hooks (2.8), not from the widget.

### 2.10 `I` / `J` pictures (`2282:3422`) **[new 2026-12-05]** *(code; look verified: oracle renders of windows 30, 33, 41, 42, 44; pixels verified against the captures of windows 30, 33, 35, 38, 40–54 and the office rows, 2026-12-05)*

Record: `I,x,y,w,h,p0,p1,p2[,35 tile codes]`. `I` registers a hit box for (x, y, w, h) with flags 0 (2.4); then:

1. **Work image.** The picture is composed **off screen** in the video memory below the visible screen (rows 480 and
   down) and then copied into the box. The work image is (columns + rows) × 16 pixels wide and (columns − 1) · sx +
   (rows − 1) · sy + 32 high (192 × 112 for 7 × 5, 32 × 32 for a single tile), filled with 0x0B first; sx = sy = 8
   except for draw modes 1 (sy = 24) and 2 (sx = 24).
2. **Ground cover** (not for a single tile). With xb = (columns − 1) · 16, box width w and height h: r0 = the
   smallest n with 15 − 16 n < 0 (1), r1 = the number of n ≥ 0 with 16 n < h − 1, c0 = the smallest n with
   xb + 31 − 32 n < 0 (4 for 7 columns), c1 = the number of n ≥ 0 with 32 n + xb < w − 1. Then (r0 + r1 + 2) · 2
   rows × (c0 + c1) · 2 columns of ground tile 0x33 are drawn, row i, column j at x = (i & 1) · 16 + 32 j + xb − 32 c0,
   y = 8 i − 16 r0, clipped to the work image. So the cover depends on the box, not on the work image: a tall work
   image in a flat box keeps grey 0x0B rows at its bottom. Tile 0x34 replaces 0x33 for j < i / 2 + 1 in modes 9 and
   10 and for j < (20 − i) / 2 (C division) in mode 13.
3. **Content.** p0 < 512: one tile p0 alone (1 × 1 grid, mode 0). p0 ≥ 512: k = p0 − 512 selects a draw mode
   (k 6 → 2, 7 → 1, 8 → 13, 20 → 12, 21 / 26 → 3, 22 / 27 → 6, 23 / 28 → 5, 24 / 29 → 4, 30 → 9, 31 → 10,
   32 → 11, else 0) and the grid is **7 columns × 5 rows** of tile codes, index = row · 7 + column: the 35 numbers
   after p2 for k < 60; for k ≥ 60 the built-in cells below. 255 = empty cell.
4. **Cells**, row r = 0…4 outer, column c = 0…6 inner: position x = (r − c) · 16 + xb, y = r · sy + c · sx. All
   sprites go through the map's sprite routine `152e:2066` (special ids, mirror table, the shifts of sprites
   0x70–0x77 and 0x14C–0x18B by bits 6–7 of a height byte, the sprite's own y offset), clipped to the work image.
   - **k < 20:** codes < 700 are sprites; 700…799 mean sprite code − 450; ≥ 800 draw sprite 0x0B and then sprite
     code − 550 at the same position.
   - **k ≥ 20 (buildings, `2282:3aaa` → `2282:4072`):** the code becomes a list of sprites at the cell position:
     modes 3–6: the code alone; modes 9 / 10: sprites 0x73 − 6 · mode and 74 · mode − 599 (61 + 67, or 55 + 141)
     16 px higher, the code is ignored; mode 11: 0x3F, 0x3F 16 px higher, the code 32 px higher; else code 0x46 /
     0x7A: the code and code + 1 at the same position; 0x120: 0x120…0x124 stacked 16 px apart; 0x125: 0x125…0x127
     stacked; 0x100…0x10F: the code three times stacked; 0x110…0x114: code…code + 3 stacked; any other code alone.
     Before the list, sprite 4 is drawn at the cell position unless the mode is 12 or the first sprite is one of
     0x37, 0x3D, 0x53, 0x57, 0x63, 0x121–0x124, 0x126, 0x127. For modes 3–6 the routine first writes (−1 − r) << 6
     (mode 3), (c − 1) << 6 (6), r << 6 (5) or −c << 6 (4) into the height byte of the map cell the sprite routine
     reads and restores it after the cell, so the elevated track sprites 0x70–0x77 show the four slope steps; other
     modes leave the real byte (the remake uses 0 there, *hypothesis*: no code of the German file depends on it).
5. **Copy.** The work image is copied opaque, centred in the box, (box w − work w) / 2 and (box h − work h) / 2 with
   division towards zero, then shifted by (p1, p2), where a value ≥ 100 means −(value − 100): e.g. tool 0's first
   picture (w 99 × h 48, p1 112, p2 4; box corner (22, 48) on screen): work image corner at (22 − 46 − 12,
   48 − 32 + 4) = (−36, 20), clipped to the box *(verified: oracle trace of the copy)*.

**Built-in cells** (`2282:36e2`, k ≥ 60; used by code only, the records' p0 are 512…571): every cell empty except,
for e = k − 60 and the byte v = DS:0x0215 + 9 e (the tile code is 0x100 + v): e < 10: cell 34; e 10 and 12: cells 34
and 33; e 11: 34 and 27; e 13: 34, 27 and 20; e 14: cell 26 = 0x100 + v, cells 33 and 27 = 0x100 + the next byte.
The office tool's storey rows (`2282:361e`, window 48 at (16, 16)) are e = 5 G + i for group G and row i: box (x, y,
w, h) from the words at DS:0x3E78 + 8 i, shifts (p1, p2) from DS:0x3EA0 + 4 e, drawn only when the group differs from
`DS:0x382E` (the window hook of 48 resets it, so a fresh window draws them) and before the button marks, so the
selected row's grey turns green like the variant icons.

`J` is the same with a bevel (2.3) and no hit box; the German file has no `J` record. The remake draws these with its
own sprite renderer into an off-screen image of the same size and uses the same rules and offsets
(`src/ui/src/tile_picture.cpp`; cached per record).

### 2.11 Bar charts (`1822:26e0`, grid `1822:2568`, backdrop `1822:2b74`) **[new 2026-12-05]** *(verified: oracle, 3,600 random cases call for call; look verified: capture of the annual report)*

All charts of the game (Bericht 12 months, Umsatz 12 days / months / years, Wachstum, Börse 13 weeks) use one routine
`month_bar_chart(x, y, s, values far)`; values are i32, s selects a row of the **series table** `DS:0x1E32` (5 signed
bytes: n bars, h height in 4-pixel units, g major column step, label mode, bar colour mode):

| s | n | h | g | labels | used by |
|---|---|---|---|---|---|
| 0, 1, 2 | 12 | 4, 20, 28 | 6 | 1 | sales bar stage 1, 2, 3 |
| 3, 4, 5, 6, 7 | 12 | 43, 51, 28, 18, 41 | 6 | 1 | Bericht 73…77 |
| 8, 9, 11, 13 | 3 | 22, 28, 18, 62 | 3 | 0 | **scroll-bar tracks**, not charts: `P` 78 (Filialen list), `P` 79 (stop list of 34 / 39), `P` 81 (Börse company list); 13 unused |
| 10 | 18 | 26 | 6 | 1 | Wachstum (18 years) |
| 12 | 13 | 35 | 5 | 2 | Börse (13 weeks) |

All rows have colour mode 0. Coordinates: x = left edge, y = top; the bottom line is yb = y + 4h. Index i of the
array is drawn at column x + 4 · (n − 1 − i), so **index 0 is the rightmost bar** (for the balance-sheet columns,
index 11 = April is the left end and March the right end; for the history arrays, age 0 = the running period is at
the right).

**Scale.** M = max(0, max value), m = −min(0, min value). Start with step 1, base 1, phase 1, and repeat:
negative cells c = ((m div step) + 4) div 5 × 5 (rounded up to a multiple of 5; if m > 0 and that gives 0 while h > 6,
c = 5); accept if (M + 1) div step + c < h; otherwise phase 1 → step = 2 × base, phase 2; phase 2 → base × 10,
step = base, phase 1. So the steps run 1, 2, 10, 20, 100, 200, … (never 5). All divisions truncate towards zero;
products wrap at 32 bits and pixel values at 16 bits (only reachable near ±2 billion). The zero line is
z = yb − 4c.

**Bars** (rectangle primitive `2965:3c49`, mode 1 = 1-pixel **outline**, so a bar is a hollow 3-pixel column):
h_i = (value div step) × 4 pixels; for a value ≥ 0 an outline (x_i + 1, z − h_i)…(x_i + 3, z) in 0xBB (0xCC if the
colour mode is non-zero); for a negative value a 1-pixel 0xBB line at z and an outline (x_i + 1, z)…(x_i + 3,
z + |h_i|) in 0xCC. A y outside 0…640 is replaced by yb.

**Labels** (label mode ≠ 0): for every fifth grid line j = 0, 5, … ≤ h (from the bottom): v = (j − c) × phase,
divided by 10 when phase = 2; negative v is shown as |v| in 0xCC, else 0xBB. Two characters, tens and units of v
(label mode 1 uses v mod 100 when its tens digit is non-zero), in the 8-pixel font of `28ad:0560` at (x − 12,
yb − 4j − 2) on 0x0F, plus a 2-pixel tick (x − 2…x − 1, yb − 4j) in 0xBB. The labels therefore show only the mantissa
(00, 05, 10 … or 00, 01, 02 …); the power of ten is not shown anywhere.

**Grid** `1822:2568(x, y, s, phase)`: with G = max(g, 1): vertical lines at x + 4i (i = 0…n) from y to yb in 0x0B
(only where i mod G ≠ 0 when G > 3); horizontal lines at yb − 4j (j = 0…h) from x to x + 4n, in 0xCB when G > 3 and
(j − phase + 5) mod 5 = 0, else 0x0B; then, when G > 3, the major verticals (i mod G = 0, and i = n) in 0xCB. All
callers pass phase 0, so every fifth horizontal line is green, matching the label rows.

**Backdrop** `1822:2b74(x, y, s)`: a filled 0x0F box (x − dx, y − dy)…(x + 4n, yb + dy) with (dx, dy) = (0, 0),
(15, 3), (10, 3) for label mode 0, 1, 2. **Flicker-free redraw** `1822:2c1e`: backdrop, grid and bars are drawn at
y + 480 (off screen) and copied back in one block; the daily sales-bar refresh uses it.

The capture of the annual report (Erträge, year 2) shows the hollow bars, the 0xCB lines every 5 rows and 6 columns
and the labels 00…08 of phase 2 exactly like this.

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
   (`voice_play` `1000:0190`). Each turn its stop test `1000:0000` asks the mouse driver for the **held** buttons
   (INT 33 function 3, right button) and drains the keyboard (stop when one of the keys is Esc). So *(verified
   headless 2026-12-06, banker and news messages with voice)*: a **right click stops the clip and closes the box** in
   one go (the wait of step 9 still sees the held button, also for a 10 ms click); **Esc only stops the clip**, the
   box then waits for the next event; left clicks and all other keys during the clip are lost (a 3.5 s clip needed
   ten left clicks 0.25 s apart; the box closed on the first one after the clip).
   **Remake comfort option** NACHRICHT 1 KLICK / ONE CLICK MESSAGES (Optionen, `Extras::one_click_messages`, read by
   `TitleFlow::message_one_click` / `MessageBox::set_one_click`; on by default, off with the Classic canvas): any event
   of the wait table (left click, right click, any key) stops the clip and closes the box, and a left click on the
   lower part of the box itself (y ≥ 400, outside the original's table) counts too *(decided by Claude for the owner's
   request 2026-12-06)*.
9. Wait: `wait_any_event` (`2965:006d`) polls until any event, using only the table `DS:0x0DDE` = one box
   0,0–639,399 (id 32). So **a left click above y 400, any key, or a right click (= Esc)** closes the box; a left
   click at y ≥ 400, which includes the lower part of the box itself, does nothing **(verified headless, #225: the
   closed bank's message stayed after left clicks at y 400, 403 and 426 inside the box and closed at y 399; the
   game's mouse is the tool's position + 1)**. Then
   `2965:00fd` waits until the buttons are released.
10. Window closed (background restored), event `DS:0x0DBA` = 0, cursor state restored.

There is **no timer**: the box (and with it the simulation, see [`main-loop.md`](main-loop.md)) waits for the player.

**No dimming, no stuck box (#290, checked in code and on the capture of the low-cash box 0x35):** `show_message` changes
no palette; a "dimmed" screen around a box is the night palette of the game clock (the reference capture shows 3 AM).
Headless runs advance a fixed 16.7 ms per frame, but the voice clip drains in **wall-clock** time (SDL dummy device), so
thousands of frames pass in milliseconds and the clip still "plays": left clicks are dropped (step 8) and a click at
y >= 400 does nothing (step 9). A script must wait for the clip (seconds of real time) or use a right click, which
stops the clip and closes the box at once; a player's device drains the clip normally.
The newspaper after *Neues Spiel* is not opened by a right click: the **first** new game after the program start
shows the plain title picture with the secretary's greeting (own text `DS:0x52D3`, speaker 135 = secretary variant 1)
and then news event 0x38 (`4d31:0852`), which runs the picture show with `NEWS0056` (no message of its own); later
new games of the same run show neither (`DS:0x255A`, [`economy.md`](economy.md) 12 step 2; *verified in DOSBox*).
News events put the cursor at (320,200) before the picture.

**Message buffer overflow (*quirk*, issue #160)** *(code; verified in DOSBox 2026-12-07: memory and the saved AV.DAT
after the first new game on Moskau)*. The own-text buffer `6a1a:5D5A` holds **60 bytes**; the tool area word
`6a1a:5D96` ([`transport.md`](transport.md) 3.8.5) and the subsidiary x table `6a1a:5D98`
([`city-and-market.md`](city-and-market.md) 3.1) follow it. Every writer copies without a length check (`strcpy`
`59aa:1a24` or `sprintf` `59aa:1d06`), and it copies **also when messages are switched off** (the copy comes before
`show_message`'s step 1). A text of n ≥ 60 bytes writes bytes 60, 61 into the tool area word (low byte first) and
bytes 62…n − 1 plus the closing zero into x of subsidiary entries 0, 1, … The game then uses the changed x everywhere
(market list of the next opening, site preview, monthly result, sale) and the next save stores it (AV `0x0994`). The
writers (German CD; lengths with the text as printed):

| Code | Text | Length | Effect |
|---|---|---|---|
| `403b:04d6` from `4917:026a` | greeting after the first new game `DS:0x52D3` | 76 | tool area = "PR", x[0…13] = "ESSE GELESEN ?", x[14] = 0 (Moskau: factories x 86 / 118 → 69 / 83) |
| `518d:01c0` (Börse opened) | takeover offer `DS:0x58BB`, `%s` = company name | 69 + name | always past the buffer |
| `518d:0f24` (buy over the volume) | `DS:0x5922`, `%ld` | ≤ 53 | none |
| `58e8:0008` (milestones) | `DS:0x5B86` / `DS:0x5BBC`, `%ld` | ≤ 53 | none |
| `403b:04d6` from `518d:0059` | takeover warning `DS:0x5884` | 54 | none |
| `403b:04d6` from `1177:19e9` / `1177:1abd` | Christmas / New Year greeting `DS:0x3222` / `DS:0x3259` | 54 / 38 | none |
| `58ff:004a` / `58ff:0850` (bank) | bank closed `DS:0x5C26` / sixth loan `DS:0x5C69` | 53 / 45 | none (US C.E.O. EXE: the bank text has 81 bytes, *hypothesis*: overflows) |

Window 88's content hook (`1822:0f3a`) only reads the buffer. **Remake:** `sim::city::write_message_buffer` models the
bytes past the buffer, called through `GameSession::message_text` / `WindowContext::message_buffer` at each of these
points with the EXE's text (whatever the menu language; the greeting inside the new-game set-up, before the market
list of [`economy.md`](economy.md) 12 step 4, which compares the owned cells; the Christmas and New Year greetings
of 3.3 after the tick that fires them). **Remake fix** `fix.ui.message_overflow` (Patches page, on with *ALLES EIN*, off in
Classic) keeps the tool area and the table untouched.

### 3.1 Picture show (`2767:08ae`) *(code; first-game newspaper verified in DOSBox)*

The news picture show of [`city-and-market.md`](city-and-market.md) 6.8: cursor off, a fade to `PLTJ.COL` bank 3,
then `NEWS<nnnn>.256` opaque at (0,0) over the whole 640 × 480 screen with `NEWS<nnnn>.PAL` (8-bit, v >> 2), the music
stopped (`4820:0196(0)`), `NEWS.VOC` played to the end (`voice_play`; Esc / right click stop it and **skip the wait**,
`DS:0x2561`), then `wait_any_event` (`2965:006d`, the same table as the message box: any key, a right click or a left
click above y 400) and `2965:00fd` (buttons released); afterwards black, the season palette and hour bank again, the
cursor on and the music restored. **Remake:** the picture fills the centred 640 × 480 area of a wider screen with its
palette there (like the Börse, ADR 0007); on a wider screen the area outside it is **not** the dimmed map but covered like the title (see *Game start* below); the screen under it is restored from the
saved background; the cursor position is not changed. With video on, most news ids show the animated variant
(3.2) instead.

**English floppy** *(code of its picture show; page layout verified headless 2026-12-08, new game on Goteborg)*: the
build has no `NEWS<n>.256`. Its routine loads `PLTJ.COL` (all 8 banks) once, then draws `JOURNAL<k>.256` at (0, 0) with
k = bit 7 of the event's A byte (the second argument of the call; k > 1 draws nothing), the headline `TITRE<n>.256` at
(17, 111) and the photo `PHOTO<m>.256` at (17, 243) (m = n, but 8 for the events 0x1A, 0x3A and 0x79), all opaque,
and fades to bank k of `PLTJ.COL`. The newspaper of the first game is this page for news 0x38. **Remake** (#274):
`news_notices.hpp floppy_news_picture`, composed by `GameArt` when the data folder has `JOURNAL0.256` but no
`NEWS<n>.256`.

**Game start: what the original shows** *(verified headless 2026-12-06, vanilla EXE, German CD, NACHRICHT on)*. After the
map is chosen in *Neues Spiel* the title fades out; then the **first new game** of the run shows **only** `OVER05` over
the whole 640 × 480 screen (the picture's palette, no map, no bottom bar, no side panels) with the secretary's message
box; after the box a fade to black, then the newspaper `NEWS0056` (again the whole screen, the picture is black left and
right of x 135 / 495) and, after its click, the map screen is drawn for the first time (frame, map, bottom bar). With
NACHRICHT off there is no greeting and the title fades straight to the newspaper. *Loading a save* shows no picture at
all: title, fade to black, then the map screen is built in front of the player (frame and side panels first, the map
drawn row by row, the bottom bar last). **Remake, widescreen:** while the intro or a news picture is up, the whole canvas
uses the picture's palette and the area outside the centred 640 × 480 picture shows, for the intro, the title edge fill
(`render::fill_canvas_outside`, same mapping as the window bars of 5 at the canvas's pixel size; black in
Classic) and, for news pictures, black (their own edges are black). That black is true black: the presentation
converts the canvas outside the picture at 0 % brightness, whatever colour the cover's palette index has in the
picture's palette (issue #135: the animated airport news showed it bright green). The canvas outside the picture is saved before
it is covered and put back (pixels and HD layer tags) when the picture closes, before the secretary's message box of
step 5 opens, so the map screen, open windows (a tool window and its marks on the map) and the box come back exactly as
they were (issue #121: a deferred redraw painted over the box, which showed black and left a black bar when closed;
pixel test against a run that shows the message without a picture, closed by a left and a right click). **Modern**
shows the picture's 640 × 480 area (news pictures, the animated news with their clip, the intro picture) **alone at
the full window height** (issue #110; the focus view of 15.1: whole-number enlargement, the rest linear, black bars),
the intro's greeting over it at the original's (224, 336) of the picture, and the title edge
fill in the window's bars around the intro picture (the fill's formula with the stretched scale, `ScaleRatio`). Classic
(canvas = 640 × 480) is unchanged.

### 3.2 Animated news (`2767:08ae` video path, `2767:03b6`) **[new 2026-12-06]** *(code; verified in DOSBox: order, two waits, Esc, timing at four cycle settings, pixel-exact last frames of `RE_006`, `RE_013` (FLI, sound off) and `RE_132` (270 × 200))*

**When:** `RE_<nnn>.256` (nnn = n in decimal, three digits, `%c:RE_%03i.256` on the CD drive) opens, the video flag
`DS:0x255F` is set (default; the launcher switch `/NV` clears it) and **n ≠ 3**. 35 news ids qualify on the German
CD (list in [`formats/flic.md`](formats/flic.md); `RE_003` exists but is never used). Otherwise the newspaper (3.1).

**Order** (the steps before the picture are the same as in 3.1: cursor off, the tile wipe `2767:045e(2)`, `PLTJ.COL`
loaded, music stopped):

1. `RE_<nnn>.256` opaque at (0, 0) over the whole screen, **no `.PAL`**: the screen fades in to `PLTJ.COL` bank 3
   (`2965:1ea0`).
2. The first frame of `RE_<nnn>.FLC` is read and drawn (266 × 196 at (270, 90), the "Video On Line" window of the
   picture), still with `PLTJ.COL` bank 3.
3. **Digital sound on** (`DS:0x255E`): `voice_play("NEWS.VOC", 1)`; each turn of its play loop calls `2767:0376`, a
   four-step cycle (`DS:0x3F18`, kept between shows): apply the palette if the last frame had a palette chunk, decode
   the next frame, two idle turns. The frames stop after the header's count; **the show lasts as long as `NEWS.VOC`**
   (7.9 s), the last frame staying up. Esc / right click stop the clip and the frames and set `DS:0x2561`.
   **Sound off:** a loop of "apply the palette if the last frame changed it, then decode the next frame" until the
   frames end, Esc is read or the right button is held (`2965:1219(0x52, 1)`); no clip, `DS:0x2561` untouched.
4. The palette: the FLC's palette buffer (8-bit values, written as v >> 2) goes to **DAC entries 0…223 only**
   (`2962:000a(buffer, 0, 224)`); 224…255 keep `PLTJ.COL` bank 3. The pictures are drawn for this: the last frame and
   the whole `RE_` picture match the capture pixel for pixel with that palette.
5. Unless `DS:0x2561` is set: `wait_any_event` + `wait_release`, **and then the common wait of 3.1 again** — the
   player has to answer **twice** (*quirk*; verified with sound on and off). An Esc during the clip skips both
   (*verified*).
6. The rest as in 3.1 (palette, music, the secretary's message of the news id).

**Timing** *(code; measured 2026-12-06: BIOS ticks = emulated time, DOSBox Staging 0.83.1 headless, news 6 =
`RE_006`, 51 frames, digital sound on; issue #30)*: the files give no rate (header `speed` 0 in all 36,
[`formats/flic.md`](formats/flic.md)) and the player has no frame clock: no timer, vsync or sound wait. `2767:001e`
reads the next frame record from the CD with plain DOS reads, decodes it and returns; `voice_play`'s loop
(`1000:0190`) only polls the driver, refills its buffers from `NEWS.VOC` (on the hard disk) and calls `2767:0376`.
The frame rate is therefore the machine's. In DOSBox it scales with the CPU cycles (Staging's own ballpark CPU in
brackets):

| cycles | ms per frame | frames 1–50 |
|---|---|---|
| 3,000 (Staging's default for real-mode programs such as `_.EXE`; 386SX-20) | 139.5 | 7.0 s |
| 25,000 (the reference set-up of `original/`; 486DX/2-66) | ≈ 18 | 0.9 s |
| 50,000 (Pentium 90) | 8.8 | 0.44 s |
| max | as many cycles as the host gives, a few ms on a current PC (not measurable headless: the REST polling throttles it) | |

DOSBox reads a CD image without delay; a real drive delivered 150 KB/s per speed step and the frame records average
46 KB (26–53 KB per file), so a 1995 PC was bound by the drive: about 150 ms per frame from a double-speed drive and
75 ms from a quad-speed drive, plus the decode time above (6–12 frames per second). With sound on, the frames only
advance inside `voice_play`'s loop: when `NEWS.VOC` (7.9 s) ends first, the remaining frames are never shown (*code*;
with a double-speed drive the longer files were cut). The last frame otherwise stays up until `NEWS.VOC` ends. The tile
wipe, the load and the fade-in take about 1.4 s (25,000 cycles) before the first frame.

**Errors** *(code)*: a missing or unreadable `.FLC` (or a first frame that cannot be read) leaves the picture still,
**without** `NEWS.VOC`, followed by the two waits; too little EMS for the 64 KB frame buffer stops the game
(`MEMORY-01`).

**Remake** (`PictureShow` with `Options::animation`, `GameApp::queue_news`): the same order, waits, Esc rules and
palette split (the FLC palette is passed to the presentation as a live window palette), the original's chunk rules
([`formats/flic.md`](formats/flic.md), `FlicChunkSet::artdink`), **one frame every 125 ms** (8 per second, `kFrameUs`)
unless the file's header gives a speed (then that one, so modded files play as authored; FLC ms, FLI 1/70 s); the
frames follow the real-time clock, not the render frame rate (at most four frames are caught up after a stall). 8 per
second lies in the 1995 range (6–12 per second) and close to DOSBox's default (7 per second) and is the slowest
round rate at which every file (up to 61 frames, 7.5 s) still ends before `NEWS.VOC`, so no frame is cut and the last
one stays up as in the original. The palette of a frame applies one step later, before the next frame (the
original's four-step cycle is not modelled inside a frame). `NEWS.VOC` follows the effects volume; volume 0 is the
original's digital sound off and runs the frames alone. Not copied: the tile wipe and the fade-in (as for the
newspaper). `/NV` equivalent: Optionen NEWS-CLIPS / NEWS ANIMATIONS AUS (section 14, `Settings::news_videos`,
saved as `"news_videos"` in `openA4.json`; on by default like the original, the Classic canvas leaves it alone) or
`--no-news-anims` (this run). A missing or broken `.FLC` behaves like the original's error case (logged). The frame rate
(issue #30, replacing an earlier 18 ms that matched only DOSBox at 25,000 cycles), and the missing
transition effects were decided by Claude, pending owner review. **Verified
2026-12-06:** a save made in the original on 30 November 22:00 (Berlin) and loaded in the remake (headless, speed 40)
ends on the same screen as the original's capture after news 6: all 640 × 480 pixels identical, palette included.

### 3.3 Christmas and New Year greetings (`sim_hourly` `1177:19b1`) **[new 2026-12-07]** *(code; verified headless 2026-12-07, vanilla German CD EXE: both pictures, both boxes, the buffer copy with NACHRICHT off)*

`sim_hourly` (`1177:177e`) runs once per new game hour; after the weekend music checks it compares the date words
month `DS:0x0FAE`, day `DS:0x0FB0` and hour `DS:0x0FB2` (no year, no once-only mark: **every year**):

| When | Code | Steps |
|---|---|---|
| **25 December, 8:00** | `1177:19b1` | news 0x37 (`4d31:0852`, the picture "Frohe Weihnachten", no message of its own), then `403b:04d6(0x87, 2, DS:0x3222)`, then `music_play(6)` (18.2) |
| **1 January, 8:00** | `1177:1a6b` | the three news group counters `6a1a:4B46..4B48` = 0, news 0x73 (picture "Prosit Neujahr", no message of its own), then `403b:04d6(0x87, 3, DS:0x3259)` |

The greeting runs **whatever news_event did** (also when the news was cancelled). `403b:04d6` copies the text into
the message buffer `6a1a:5D5A` first (also with messages off; the overflow rules above) and calls
`show_message(0x87 + 1000, dialog + 10)`: speaker 0x87 = the **private secretary, variant 1** (`F301.256`, title
"PRIVATSEKRETÄR:"), the box of section 3 at (224, 336), the portrait remap of step 4 with the flags of that moment
(after the news effect), the voice `1301002.CD` / `1301003.CD` (dialog 12 / 13 + 990; both clips exist on the German
CD). The texts (German CD; 54 / 38 bytes, so the buffer never overflows):

| DS | Text |
|---|---|
| `0x3222` | `GESTATTEN SIE MIR, IHNEN FROHE WEIHNACHTEN ZU WÜNSCHEN` (lines "GESTATTEN SIE MIR, IHNEN FROHE" / "WEIHNACHTEN ZU WÜNSCHEN") |
| `0x3259` | `ICH WÜNSCHE IHNEN EIN GUTES NEUES JAHR` (lines "ICH WÜNSCHE IHNEN EIN GUTES" / "NEUES JAHR") |

So the player sees, at 8:00: the newspaper (its click), then the greeting box (its click), and on 25 December the
Christmas music starts after the box. With NACHRICHT off only the newspaper appears. *(verified headless: date poked
to 25 December 7:00 and 1 January 7:00 while the System menu was open; the buffer at `6a1a:5D5A` held the greeting
right after the newspaper's click, with NACHRICHT off as well.)*

**Remake:** `sim::city::news_hourly` pushes `EventKind::holiday_greeting` (a = dialog 2 / 3, b = the portrait flags
after the news effect) right after news 0x37 / 0x73 (and clears the group counters before news 0x73, like the
original); `GameApp::handle_events` reads the EXE text (`kChristmasText` / `kNewYearText`, text window
`DS:0x3222..0x3280`), writes the message buffer (`GameSession::message_text`) and queues the message
(`kGreetingSpeaker`, dialog + 10). Classic and Modern alike (no option); the Christmas music is the sound board's
(18.2). *(Tests: `tests/sim/city_news_test.cpp`, `tests/app/app_test.cpp` "holiday greetings".)*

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
- **Unexplained corner symbol** *(open, #91)*: the original's in-game captures from panels/03 on (and system/14, 15, the
  tools and bottom-bar captures; not panels/01, 02, system/01..13) show a small upright pill-shaped outline, 9 px wide
  and 13 tall (ink 0x00 around a light fill, x 4..12, y 5..17, drawn over the map frame's border line), in the top-left
  corner; a later window (the panels) covers its lower part. **Not reproducible headless**: a vanilla `_.EXE` run
  (new game, BUSSE & ZUEGE and UMSATZ opened by the same clicks, slowest game speed, also with the clock-pin loop of
  the capture session writing the hour and day every 0.3 s) never draws it, so it is probably an artefact of the
  Windows-sandbox capture session (the relative-mouse pointer moves from the top-left corner), not a game element. The
  remake draws nothing there.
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

**Keys of the remake** (outside Classic only; the original has none of them): in an open map tool **R** / **Shift+R**
step the variant (16.1, #115), **E** / **Q** move the view level one up / down (16.11, #198), a held **Ctrl** is the
remove mode (16.8, #120), a held **Shift** builds over (#78); everywhere F1 (diagnostics overlay) and F11 (fullscreen).
PgUp / PgDn stay the original's diagonal cursor steps (item 4) and, with Right Shift, map scrolling (item 5); Shift +
letter stays ignored (item 2, except Shift+R).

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
(`1e19:0094`). The Berlin snapshot has 1 in both windows. **[new 2026-12-07, #123]** The panel picture labels the box
"×", so the field reads "× 1", "× 2": it is the **scroll step** of the pad, the digit keys and Right Shift + arrows,
not a zoom; the map zoom is only NORMAL / BREIT of window 20 (0x96) *(verified in DOSBox, Berlin: + gave
`DS:0x1F0C` = 2, the pad's right arrow then moved the camera x 8 → 10, the key `4` back to 8, zoom `DS:0x0ECA`
stayed 1)*. Remake: the same; the Modern wheel zoom is a remake extra and does not touch the field.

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
| 0xDC / 0xDD | 8–56 (stage 2: 8–46) / 58–106 × 167–184 | TRAIN / BUS choice for the number grid (only stage ≥ 2 resp. 3) |
| 0x164… | grids 1 × 6 cells (19 × 15, gap 1) at x 8, 28, 48, 68, 88, y 188 | vehicle numbers 1–30 (follow a vehicle, `1177:2f66`) |
| 0xDF | 58–106 × 289–306 | the vehicle info box: a click only redraws the number grid and the info (section 10) |
| 0x37 0x38 0x39 | 7–16, 19–28, 32–41 × 184–206 (origin 592) | pad: up-left, up, up-right |
| 0x34 0x36 | 7–16, 32–41 × 209–230 | pad: left, right (the centre has no box) |
| 0x31 0x32 0x33 | 7–16, 19–28, 32–41 × 233–253 | pad: down-left, down, down-right |
| 0xE6 / 0xE7 | 6–21 / 25–40 × 280–294 | movement index + / − |
| 0x42 | 6–40 × 329–343 | BMP: save the whole screen as a picture (4.4.3) |
| 0x96 | 6–22 × 358–374 | display set: window 20, NORMAL (zoom 1) / WIDE (zoom 2) |
| 0x97 | 6–22 × 376–392 | 180° view: window 21 (modal, see maps.md *180° view*) |
| 0x98 | 6–22 × 394–410 | level: window 22, deepest visible level D = 0..15 |
| 0x99 | 6–22 × 412–428 | the CODES window `4c42:0574` (4.4.1; **[corrected 2026-12-06]** the segment is `4c42`, not `3c42`) |
| 0x9A / 0x9B | 26–40 × 367–383 / 385–401 | two map windows on / off (dual mode) |
| 0x9C | 25–40 × 403–419 | fast-forward (`DS:0x0EC8`, window 27) |

The per-stage patch (`3df6:0096`, 20 (word index, value) pairs per stage at `DS:0x4850 + 80 × stage`, i.e. stage 1 at
`DS:0x48A0` **[corrected 2026-12-06]**; word index = entry × 10 + word) changes the map and bar width (x2 = 35 / 75 /
138), enables TRAIN (stage 2: 8–46, stage 3: 8–56), BUS and the info box 0xDF (stage 3 only, 58–106) and the grid
columns (stage 1: none, stage 2: two columns, stage 3: five), and the first origin becomes the new x_sat *(data, live
dump of the original in DOSBox 2026-12-06)*. The vehicle grid is five kind-110..134 grids of one column × 6 rows each
(x 8, 28, … 88); the handler turns grid index k = column · 6 + row into the vehicle number row · 5 + column + 1.
Window 1's table (`DS:0x2DEE`) has the same layout with window-1 codes (0xC8…0xCA stages, 0xD2 map, 0xE5 bar, pad
0xD3…0xDB, 0xE8/0xE9, the map buttons 0xCB…0xD1 with **0xCF / 0xD0 on the two dual-view buttons**), the BMP box
disabled (id 0) and both origins = `DS:0x0EA6` − 48; the TRAIN / BUS / grid entries are disabled at stage 1.
Hover flags: 12 (style 0, index inversion) for the stage, pad and map buttons, 11 for BMP, 0 for the satellite map and
bar, 0x2000 for the TRAIN / BUS / grid entries *(data)*. The zoom change (0x96) redraws the marker and calls `1e19:0104` with 0x35; the level
change (0x98) the same without marker. Hit boxes and event numbers: *(data)*; button functions: *(code)*.

**Satellite interaction** (picture and formulas: [`formats/maps.md`](formats/maps.md) *Satellite map*): while the
cursor is inside the satellite map box (x range `DS:0x9F74 + 2w` .. `DS:0x9B70 + 2w`, y 23..143) the panel handler
draws an XOR rectangle of the view's size at the cursor every tick; inside the bar (y 145..152) an XOR thumb; leaving
both erases it. A press on the map (0x9D) moves the view, a press on the bar (0x9E) scrolls the satellite. The
manual's "arrows next to the word" are 0x93/0x95; the stages are 48, 96 and 160 pixels wide.
**[new 2026-12-06]** The rectangle is a rubber band (`2844:0102`, started by `3df6:1e36` when the box is entered):
a cursor that rests over the box after a stage change or a click shows **no** rectangle until it moves *(capture
panels/16 after the stage arrow at (602, 133): no rectangle; the "drawn only on motion" rule is a hypothesis)*. The
click formula of maps.md is *verified in DOSBox*: stage 3, scroll 54, camera (90, 56), a
click at (540, 80) gives the camera (68, 30) in the original and in the remake.
**[new 2026-12-06] Hover bands** (`3df6:13c4` → `3df6:1a6a` map box / `3df6:1d02` bar; set up by `3df6:1e36(w + 2·bar)`
through `2844:008c`, drawn by `2844:0102` → `029c`) *(code; verified in DOSBox, COMO stage 3: both bands
XOR-compared with the screen without them, palette PLT1)*: entering a box only sets the band up (`DS:0x488E`); from
the next tick the band follows the cursor (redrawn only when its corners change). Four lines, each XORed on its own
(corners keep their colour), clipped to the box:

- map box (rows 23…143): x c − z·Wc … c + z·Wc, y c − z·Hh … c + z·Hh (Wc, Hh of the marker, maps.md), first moved
  left by (x0 − X1) mod 2 (`DS:0x3FBA` = 2, `DS:0x3FB6` = X1), then shifted into the box (wider than the box: the box
  itself, centre its middle); **XOR 0xBF** (the marker is 0x0F). The click (0x9D) uses the moved cursor. Capture:
  cursor (561, 83), view bottom 416 → band 546…574 × 58…108.
- scroll bar (rows 145…152): x c − A … c + B with the thumb's A / B of the stage (`DS:0x4890`, `0x4894`), y c − 3 …
  c + 4 (`6a1a:752E` = 3), shifted into X1…X2 × 145…152, no x snap; **XOR 0x0F**. Capture: cursor (561, 150) →
  530…592 × 145…152.

**Stage events** (`3df6:0096(w, mode)`, events 0x93…0x95 / 0xC8…0xCA) *(code; pixels verified, captures panels/06,
16, 17 and the stage-3 frame of panels/02 equal the remake's frames in the satellite panel and the right column)*:
0x95 stage + 1 (at most 3), 0x94 the toggle of the table above, 0x93 stage − 1 (at least 1); the arrows also store
the new stage in `DS:0x0EB0 + 2w`, the toggle does not. Then the hit table is patched, the view bounds recomputed
(`3df6:1ef0`), and with mode 3 the panel (`3df6:034e`), the satellite rows and marker and the map are drawn again.
The panel routine draws `MENUSAT<stage>` at (x_sat, 16), `MENUSAT<A|B|C>` at (x_sat, 232), the TRAIN / BUS mark, the
grid and the info (stage ≥ 2), and then the movement index of **window `DS:0x0EAA`** (1 in dual mode, else 0) —
*quirk (verified in DOSBox)*: in dual mode a redraw of window 0's panel prints window 1's index at its own place and
leaves window 0's box at 612 empty.

**Movement index box** (`1e19:0094(w)`) *(code; pixels verified, capture panels/02)*: a filled 0x0C box
(E − 28, 300)…(E − 14, 312) with E = `DS:0x0EA4 + 2w`, then the value through `number_print` mode 1 with field width 2
and cell colour 0x0C: two 14-row cells (8 × 14, black digits, empty cells blank) right-aligned at E − 20, y 299. So
the visible box is x E − 28 … E − 13, y 299 … 312. 0xE6/0xE7 at the limits 1 / 99 return without printing.

### 4.4.1 Map-window windows (events 0x96…0x9C, `1177:0844`) **[new 2026-12-06]** *(code; pixels verified: captures panels/12, 13, 14, 20, 21 equal the remake's windows in every pixel)*

The handler starts with X0 = `DS:0x0EA4 + 2w` − 48 (the panel's right column) and jumps by event (table
`1177:0e6e`; window 1's 0xCB…0xD1 through `1177:0e8a`, where 0xCF / 0xD0 move the split instead of the dual buttons).

| Event | Window and place | Behaviour |
|---|---|---|
| 0x96 | A4.FMT 20 (240 × 48) at (X0 − 240, 320), boxes relative | The box 1000 + zoom − 1 is marked (`1822:1326`, boxes 0…1). Poll (press mode): 1000 NORMAL / 1001 BREIT sets the zoom `DS:0x0ECA + 2w` = event − 999, marks it and **closes at once**; Esc (also a right click) closes unchanged. After the close (`1822:11fe`), a changed zoom moves the marker (`3df6:1e36`, `2844:05be`, `3df6:1092`) and redraws through `1e19:0104` with 0x35. |
| 0x97 | A4.FMT 21 (224 × 48) at (X0 − 224, 320), boxes relative | Marks 1000 + `DS:0x0ECE + 2w` (all boxes). 1000 (▲) sets 0, 1001 (▼) sets 1, 1002 (turn icon) toggles; then the window is closed, the map drawn anew (value 1: the 180-degree picture `1177:0ea6`, 0: `1e19:0104` with 0x35), the window drawn again at the same place and the value marked. Esc closes it; if the value is 1 it is set to 0 and the normal view drawn (maps.md *180° view*). |
| 0x98 | A4.FMT 22 (96 × 176) at (X0 − 96, 272), **absolute** boxes (origin 0, 0) | `1177:2650`: the record's `P` 9 widget draws the level column (below), the indicator `1177:103a` the current level. Every row event 0x22C…0x23B sets D = `DS:0x0ED4 + 2w` = 0x23B − event and redraws the indicator only; Esc closes the window and, if D changed, redraws through `1e19:0104` with 0x35. During tools 1 / 6 the reversal marks are redrawn (`32b4:0a76`). The window is the original's **only** way to set D: no key changes it, also not inside the window or a tool (*verified 2026-12-07, headless, Berlin, vanilla: PgUp, PgDn, Q, E, −, =, [, ], Home, End, F1…F4 and the arrows leave `DS:0x0ED4` alone; a row click sets it, also while the station tool is open*). Remake: Modern's Q / E in the map tools (16.11). |
| 0x99 | the CODES picture (below) | `4c42:0574` |
| 0x9A / 0x9B | — | dual view on / off (4.4.2) |
| 0x9C | A4.FMT 27 (352 × 40) at (152, 208) | only without a tool (`DS:0x0E8E` = −1): SCHNELLGANG (below) |

**Level column** `P` 9 = `1822:2dca(x, y, 16)` at (X + 35, Y + 35) *(code; pixels verified: capture panels/13)*: a
0x0B box (x, y)…(x + 24, y + 128) with a 0xBB outline; for each row i = 0…15 (top = level 15): the height label at
(x − 24, y + 8i + 2) — "+" and (12 − i) × 4 for i < 12, "0" for i = 12, "−" and (i − 12) × 4 below, two digits with a
blank instead of a leading zero ("+48" … "+ 4", "0", "− 4" … "−12") — and the level label "L" + `1177:1100`(15 − i) at
(x + 32, y + 8i + 2), both in the small 8-pixel font (`5c31:1B2C`) in 0xBB; then 0x0B lines (x − 28…x − 4) and
(x + 28…x + 52) and a 0xBB line (x…x + 24) at y + 8(i + 1). `1177:1100`(L) gives two characters: L − 3 in two digits
for L ≥ 3 ("12" … "00"), else "−" and 3 − L ("−1" … "−3").
**Indicator** `1177:103a(w, X + 64, Y + 14, X + 35, Y + 35, 16)`: the label of D through `28ad:046c` (14-row cells,
black on 0x0C) at (X + 64, Y + 14); then in the column 0xCB → 0x0B from y to y + 8(16 − D − 1) and 0x0B → 0xCB from
there to the bottom, so the rows from the chosen level down are green (`2965:3918`).

**CODES** `4c42:0574` (also the ending screen after a won or lost game, economy.md 11) *(code; pixels verified:
capture panels/14)*: background slot 0x6C saved for (170, 150, 366 × 239); `ONLINE.256` at (170, 150); the I.D. as
"%05ld" at (337, 225) and, after `SELECT.256` at (253, 293), the end code as "%08ld" at (330, 297), both by
`2965:1c7d` in 0xBB with the 14-row font (the glyphs appear two rows below the ASC16L cell top). Its own hit table:
id 7 = 462–515 × 224–246 (telephone next to the I.D.), 8 = 462–515 × 292–314 (next to the code), 9 = OK 313–393 ×
356–377, flags 12. 7 speaks the I.D. with 5 digits, 8 the code with 8 digits (`4c42:043a`); 9 or Esc restore the
background.
- I.D. (`4c42:051e`): INT 21h AX = 6900h (get disk serial) for drive C:, (serial high word − low word) as an
  unsigned 16-bit value, modulo 99999. DOSBox reports 0x00001234 for a mounted folder: 60876, as in the capture.
- End code (`4c42:000c(DS:0x0FA6, lost, DS:0x0FAC year, majorities, profit)`): profit = aktiva − liabilities of the
  current month's table entry (index 11 − ((month + 8) mod 12), `0x1148` / `0x1384`), 0 when negative; lost = bit 0
  of `6a1a:61BE`; majorities = flags 1…15 of `61BE` plus 0…15 of `61BC`. With d = (`0x0FA6` low byte) mod 10:
  Y = year for year ≤ 20, else the first i (1…69) with (i + 2) × 10 ≥ year gives Y = i + 20, else the first i (1…5)
  with 710 + 50i ≥ year gives Y = 90 + i, 0 when lost; C = count for count ≤ 1, else 1 + min(8, count / 4);
  P = 1 below 2,500,000 units, else the first i (2…90) with i × 3,750,000 ≥ profit, else the first i (1…9) with
  1,350,000,000 + 70,000,000 i ≥ profit gives 90 + i, else 0. s = (P + C + Y + d) mod 10. The digits
  v = [P mod 10][s][d][Y div 10][P div 10][C][Y mod 10] (decimal) give **code = 7v + 30,000,003**. The capture's
  85,372,110 decodes to P 37, s 9, d 1, Y 1, C 0 (COMO in year 1).

**SCHNELLGANG** (`1177:0e0e`, main loop image 0x18E4) *(code; window pixels verified: capture panels/20)*:
`DS:0x0EC8` = speed + 1, speed `DS:0x0FAA` = 80, window 27 drawn at (152, 208). While `DS:0x0EC8` ≠ 0 the main loop
polls only the empty table `DS:0x0DF4` (no shortcuts), hides the cursor every tick and counts `6a1a:762C` up; Esc (or a
right click) restores the speed, clears `DS:0x0EC8`, closes window 27 and redraws both map windows (`152e:02e4`). The
game-end check also cancels it. Further clicks on the hourglass do nothing in the original (only the empty table is
polled); the Classic mode keeps that.

**Turbo (Modern only, #204).** The pointer is hidden for the whole phase as in Classic (#356; shown again when it ends), and the poll during fast-forward has the hourglass boxes of the
panels (0x9C, window 1's 0xD1; the hover starts at the button face as everywhere in Modern, #128) besides Esc and the
right click. Each further left click raises the time multiplier ×1 → ×1.5 → ×2 → ×3 → ×4 → ×5 (a click at ×5 does
nothing). #337: the click may be anywhere (the pointer can be hidden): a left click outside the boxes reports 0xFFFF and
raises too, and nothing underneath is touched since only this table is polled; Esc or a right click ends fast-forward at once at any step and resets it to ×1. The multiplier is shown in
a 56 × 40 box of the windows' look with a D field (8, 10, 40, 20) under the banner's middle, at banner + (148, 44)
("X1", "X1.5" ... in ASC16L; the banner text leaves no room: the English one has 38 characters in a 336-pixel field).
The box is saved and restored with the banner. How the multiplier drives the ticks: [`main-loop.md`](main-loop.md)
"The remake: ticks per frame".

### 4.4.2 Dual view (events 0x9A / 0x9B, 0xCF / 0xD0) **[new 2026-12-06]** *(code; DOSBox: variables read live, frames compared)*

Window 1 lies **left** of window 0: window 1 from x = 32 (`DS:0xA0CC`; 128 with both left sub-menus open) to
`6a1a:4B28` = `DS:0x0EA6` − its panel width, its panel from there to the split `DS:0x0EA6` (default 352, AV 0x66);
window 0 from the split (`5c31:1B1C` = `DS:0x0EA6`) to its own panel (`3df6:1ef0`). Both windows keep the screen
origin (32, 16): window 0's picture right of the split is exactly the one it had before (live: camera (90, 56) in both
windows, frames identical). The camera limits of window 0 move by −z × ((`DS:0x2E46` + `6a1a:4B28`) / 32), i.e. by
window 1's satellite box end (maps.md *Camera limits*); its satellite marker narrows to the shorter view.
- 0x9A (window 0, only when off): during tools 1 / 6 the reversal marks are hidden (`32b4:0cc2`); window 1 gets window
  0's camera, zoom and level (`DS:0x0E96`, `0x0E9A`, `0x0ECC`, `0x0ED6`; stage and satellite scroll stay as stored,
  stage 1 at a new game); `DS:0x0EAA` = 1; `3df6:0096(1, 3)` draws window 1's panel and both views, then window 0's
  marker is moved; `5c31:0326` = 1 (the active window for the city's level test, city-and-market.md 1.11); the Umsatz
  bar state is juggled (`0x9F88` / `0x1EBC`, not reproduced). Window 0's panel is **not** drawn again *(verified:
  its movement index stays)*.
- 0x9B (window 0, only when on): `DS:0x0EAA` = 0, `3df6:0096(0, 2)` (bounds, map; no panel, no satellite), the
  strip of window 1's panel is drawn as map, window 0's marker is moved, `5c31:0326` = 0.
- 0xCF / 0xD0 (window 1's two dual buttons): `DS:0x0EA6` −/+ 32 within 320…448, then `3df6:0096(1, 3)` and window
  0's marker. **[new 2026-12-07, #126]** Why two buttons: each panel has the same picture with a split icon (upper,
  y 367–383) and a single-view icon (lower, 385–401). In window 0's panel they switch the dual view on (0x9A, only
  when off: a second press does nothing) and off (0x9B, only when on). In window 1's panel the same two places are
  0xCF / 0xD0 and only **step the divider** 32 pixels left / right (5 positions 320…448), they never end the dual
  view; the split stays in `DS:0x0EA6` across off / on (and in the save, AV 0x66). So at 448 window 1's single-view
  button does nothing until the split button has moved the divider left *(verified in DOSBox, Berlin: window 1's
  upper button 352 → 320, the lower one 320 → 352 → … → 448, once more 448; window 0's lower button ended the view,
  the upper one restarted it at 448; window 0's upper button while on: no change)*. The main loop polls window 1's
  table only while the cursor is inside its panel (x `6a1a:4B28` … `DS:0x0EA6` − 1).
- **Remake, Modern [new 2026-12-07, #126, #127]:** window 1's panel is placed by its centre as a fraction of the map
  area (`GameApp::split()`; centred by default, so both views are equally wide on every canvas), its lower picture is
  lengthened down to the canvas bottom (#185; the bottom bar is drawn again over the column where it lies, so it stays
  on top), both views keep at least 128 pixels; the views clip their terrain per pixel at the divider (#185,
  maps.md *Terrain* step 6), so the map never draws into the column; its split button moves the
  panel 32 pixels left (where three views fit it opens the third, below), its single-view button is the overlay button
  (#320, section 20), and a left press on an empty part of
  the panel column (no button, box or grid) drags it (remembered for the session, not saved; AV 0x66 keeps the
  Classic value). Window 1 has no HD map (its pixels are untagged). Classic: exactly the original (`DS:0x0EA6`).
- **Remake, Modern: three views [new 2026-12-07, #187]:** where three views fit, window 1's split button opens a
  third map view, window 2, at the left edge: window 2 x 32 … its panel, window 1 from window 2's panel to its own,
  window 0 as before; each panel column is window 1's (same pictures, lengthened to the canvas bottom, the bottom bar on
  top). The three views are equally wide (`triple_split`, window 0 takes the remainder) and must each be at least
  **320 pixels** (`kTripleMinView`, ten 32-pixel columns, half the original screen) with the two split panels at their
  stages; below that the split button steps the divider as with two views. **TEILEN toggles per view
  (#321, Modern only; the square buttons never split, #320):** window 0's TEILEN (0x9A) adds the second view when there is
  one view and removes *every* other view at once when there are two or three (no memory of 2 vs 3: the next press adds
  a second view again); window 1's TEILEN (0xCF) adds the third view when there are two (where three fit; else it steps
  the divider) and removes the third when there are three; window 2's TEILEN (0x79A) removes the third. Classic keeps
  the original (0x9A only when off, 0x9B only when on, 0xCF / 0xD0 step the divider). The new view starts with window 1's camera, zoom and level, its panel
  at stage 1. Each view keeps its own camera, zoom, level, panel stage and movement index (window 2's panel prints its
  own); window 2 draws from x 32 like the others, so window 1 (like window 0 in the dual view) shows its picture from
  its left edge and its x limits move by −z × ((left − 32) / 32) (maps.md *Camera limits*). **Input (#187):** in
  Modern's dual and three-view layouts the view under the mouse is the current window (the original's `5c31:0326`
  for picking): map clicks, the tools' cursor, ghost, click and drag, the mouse wheel (zoom between full and half size
  without the magnifier, or scroll, as WHEEL says; not over panels or the bottom bar, as in #106 / #130) and the
  middle-button drag all act on it. A drag (left button held, or the middle-button map drag) stays in the view it
  started in, also when the mouse crosses a panel into the next view; the view changes only while no button is held
  and no window other than a map tool has the input. The simulation's view level still follows window 1 (city growth,
  1.11). Classic keeps the original: window 1 picks wherever the mouse is. Window 2's events are window 0's + 0x700 (0x793…0x79E, pad 0x731…0x739, movement index 0x7E6 / 0x7E7;
  vehicle grid 0x740… / 0x75E…, TRAIN / BUS / info 0x7DC / 0x7DD / 0x7DF), a range no other map-screen table uses. A
  canvas resize or a wider split panel that leaves no room for three closes the rightmost view and keeps the two
  leftmost (window 1's view and panel move into window 0, window 2's into window 1). The third view is remembered for
  the session only: AV.DAT keeps the original's two windows (dual flag set), a load starts with at most two.
  **Panel parity (#336, Modern):** every control of window 0's panel works in the other views' panels on that view:
  satellite and stage buttons, pad, movement index (each panel prints its own view's value, also window 0's in a split
  layout), ANZEIGE / 180 degrees / EBENE (the window opens left of that panel's column, kept on the screen), the
  overlay button with icon and menu (#320, #327), SCHNELLGANG, and the **BMP button** (code 0x42, one more box in
  windows 1 and 2; the Classic dual view keeps window 1 without it; the export window opens left of the panel that
  was pressed, the label shows the picture format like window 0's). Alt + wheel (#210) steps the level of the view
  under the mouse and shows the EBENE window; the tool panel accepts the codes of all three windows.
- **[changed 2026-12-06] Map clicks and tools work in window 1** *(code + verified in DOSBox, COMO)*: the cell under
  the mouse (`1e54:04a6`, and `1e54:05d4` back to the screen) uses the camera and zoom of window `5c31:0326`, which is
  1 in dual mode. The tool session polls window 1's panel table `DS:0x2DEE` in place of the empty table `DS:0x0DF4`
  (16.1), so window 1's pad scrolls during a tool. Checked: with the land tool the cursor outline and the cell
  (`6a1a:76CE/76D4`) follow the mouse over window 1 (after scrolling window 1 two columns the cell moves with it),
  over window 0 nothing is picked (76CE/76D4 = 0, no outline); a station opens its window from a click in window 1,
  three clicks on a station in window 0 open nothing. Remake: the map-view hit box covers window 1 and the windows'
  map viewport is window 1's in dual mode.
- **[new 2026-12-06] Window 1's vehicle grid** (`3df6:034e(1)` → `1822:1326`, `1822:1ada`, `3df6:1884`): drawn with its
  panel (dual on, its stage, the split) from window 1's own choice (`DS:0x0EBA` bus flag, `0x0EC2`, `0x0EC6`); its
  codes are TRAIN / BUS / info 0xE1 / 0xE2 / 0xE4 (`3df6:13c4` subtracts 5) and the grid 0x196… (+ 0x32); a number
  follows the vehicle in window 1 (`1177:2f66(1, n)`, maps.md *Vehicle follow* with window 1's l, r and zoom; the
  marker moves, `1177:30dc`).
- **[new 2026-12-06] Umsatz bar on dual on / off** *(code + verified in DOSBox, COMO, bar at stages 1–3)*: the bar keeps
  its clip 32 … x_sat(0) − 1 (`4e91:0000` with `DS:0x0E88` = window 1's left edge). Dual on draws window 1's panel over
  the bar's part x_sat(1) … split − 1 (the bar is not drawn again; capture: the panel cuts the bar); the map views end
  above the bar. Closing the bar in dual mode redraws window 1's panel with `3df6:034e(1)` only: its satellite box
  stays empty (frame and bar track, no rows, no thumb; capture) – a quirk the remake copies. Dual off draws the bar's
  strip where window 1's panel was again (`3df6:0096` → `4e91:0000(2, 6a1a:4B28, DS:0x0EA6)`). The bar's hit table
  `6a1a:9F88` is saved to `DS:0x1EBC` on dual on and restored on dual off when it was cleared; the bar's buttons work
  throughout.

### 4.4.3 BMP button (event 0x42, `1177:0004` → `4ccc:0324`) **[new 2026-12-07, #124]** *(code; verified in DOSBox)*

`4ccc:0324(window at (440, 232), rectangle (0, 0), size 640 × 480)`: the same window 29 as BMP-ABZUG (17.4, name
`A4`, NAME opens the text input at (x − 88, y + 80)), placed 152 left of the panel's right column. BESTÄTIGEN closes
window 29 first, so the file is the **whole screen without the window** (`<name>.BMP` in the game folder, 640 × 480,
308,278 bytes), then draws window 29 again: only ABBRECHEN or Esc close it (the same loop for the Spielinfo pages).
Verified (Berlin, vanilla): window 29 at (440, 232), `A4.BMP` 308,278 bytes, its pixels equal the screen capture
outside the window and show the map where the window was, the BMP button not inverted; after BESTÄTIGEN window 29
was still open. Remake (`GameApp::export_screen_bmp`): the screen is taken when the button is pressed (nothing moves
while the window is open) and written into the export folder of the user data; on a widescreen canvas the whole
canvas, window 29 left of the panel column. The BMP box of window 1's panel is disabled (id 0).

**Remake, Modern only (issue #125)**: two Optionen rows change the button; Classic ignores them (original 8-bit BMP,
the label stays the picture's "BMP"):

- *BILDER* / *PICTURES* (issue #181; until then the two rows BILDFORMAT and BESSERE BILDER): one row of four buttons in
  the Optionen window, `PictureMode` (`app/user_data.hpp`): **BMP (CLASSIC)** = the original's screen picture (the
  stored pair `extras.better_pictures` false, `extras.picture_format` `bmp`), **BMP**, **PNG**, **JPG** = the better
  pictures below in that format (`better_pictures` true, `picture_format` = the chosen one). The two keys are still
  what `openA4.json` holds (older files read as before: better pictures off is BMP (CLASSIC), a format stored with it
  is dropped; on is its format); `picture_mode()` / `set_picture_mode()` map between the pair and the button. The BMP button of the panel shows the chosen format
  (`GameApp::draw_picture_label`: a flat patch of the button's grey over the picture's "BMP", the label in ASC08L; also
  redrawn with every panel redraw and when the setting changes). With BMP (CLASSIC) the button does what the
  original does (window 29, the screen, the original's 8-bit BMP). **Right click (#364, Modern):** a right click on
  the panel's BMP box steps the mode BMP (CLASSIC) -> BMP -> PNG -> JPG -> ... (`GameApp::cycle_picture_mode`, stored
  like Optionen; the click is consumed, so it does not close a sub-menu). BMP (CLASSIC) is marked by a tiny "c" (3 x 4
  px, `.XX / X.. / X.. / .XX`) at the label's bottom right, 1 px after "BMP" (columns +31..+33 of the box's x0, rows
  336..339); the other modes show no mark. Classic has neither.
- *Better pictures* (`Extras::better_pictures`, `extras.better_pictures`, default off; the BMP / PNG / JPG buttons of BILDER): the button writes the
  **whole map** and opens no name window. `render::render_full_map` is the map renderer itself drawn into a
  4144 x 1272 framebuffer (cell (0, 0) at the left margin, zoom 1, level D = 15, not rotated, mesh as the view: every
  cell the original can draw, columns and rows 0..126), in the current screen palette, band by band (96 rows, the
  original's partial redraw; a band-wise draw equals one draw, tests/render/full_map_test.cpp, and the Berlin view is
  an exact part of it). With HD sprite art loaded the largest art scale whose picture stays within 64 million pixels
  is used (3x: 12432 x 3816). The work runs on a worker thread with its own renderer (`app/picture_job.hpp`; copies of
  the map, graphics, tables, palette and HD sprites), the game goes on; the button's label shows `NN%` until the file
  is written, then a plain message box (no speaker line, `GameApp::queue_plain_message`) names the file and its folder
  only (`PICTURE SAVED: <file> IN FOLDER <folder>`; values go through `to_message_value`, which keeps just glyphs the font
  has, so no backslash; the failure text shows a short reason); the full path is logged at INFO (#184). A click while one is running is ignored. The file is
  `A4MAP-<yyyymmdd>-<hhmmss>[-n].<EXT>` in the export folder (never overwritten). PNG and JPEG (quality 92) come from
  stb_image_write (header only, public domain), BMP is 24 bit; the formats module's own PNG writer stores
  uncompressed and is only for small pictures.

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
   The sub-window's loop runs inside the menu loop (`2965:0341` case 0x814e calls `4a2b:0002`, `586a:000a`,
   `586a:023e`, `586a:0736` and polls the menu again): **the menu stays drawn under its sub-windows and has the input
   again when one closes** *(verified headless 2026-12-06: Pause Prog. closed with a right click → the menu)*. The
   remake does the same (`TitleFlow::cover()` / `uncover()`, `SystemServices::cover_system_menu()`).
   **Remake rows** *(decided by Claude, pending owner review)*: the remake's items (PATCHES, SPIELREGELN, MODS, on the
   title KARTENEDITOR) sit after Optionen, so the later items move down 60–80 px. **Title menu of the remake** *(owner
   request 2026-12-06, issue #76)*: the original has no hit boxes for Spiel sichern (0xA2), Spielinfo (0xA4) and Pause
   Prog. (0xA6) without a game (`DS:0x439C`, see 2 above: they exist only with `DS:0x42D2`), so the rows are dead
   there; the remake leaves them out of the picture and the hit table (`TitleFlow::hidden_items`,
   `ui::menu_item_bit`) and the rows below move up. Top to bottom: Neues Spiel, Spiel laden, Optionen, Patches,
   Spielregeln, Mods, Karteneditor, Spieltakt, **KLASSISCH / CLASSIC** (0xAC, directly above Beenden:
   `MenuItem::before`), Beenden. The log, the vehicle list, the station list and the history (17.8, 17.9) are buttons of Spielinfo
   in Modern (17.10), not rows of this menu (since #314; the ids 0xAD..0xAF stay for `--press`). Classic and the System menu of a running game keep all original rows. **Wheel**
   (remake only, not in Classic): the mouse wheel over the Spieltakt row steps the game speed by 2 per notch (up =
   faster), like the arrows of window 10; so does the wheel anywhere over window 10 itself (the slider, #183).
   **Classic System menu** *(owner decisions 2026-12-06 and #87)*: with the Classic canvas the System menu, on the title
   screen **and in a running game**, shows **only the original's rows** (the 192 px picture, Spieltakt in row 5, Beenden in row 7): no PATCHES, SPIELREGELN, MODS,
   KARTENEDITOR or KLASSISCH, and their events are ignored there (`GameApp::classic_menu()`). So the sub-windows of a Classic
   game's System menu sit where the original puts them (no 48..80 px shift). A Classic launch also uses vanilla rules
   and no mods (docs/building.md, #87). **KLASSISCH** *(owner request 2026-12-06 "KLASSISCH STARTEN", renamed from KLASS. STARTEN on 2026-12-06; EN CLASSIC; id 0xAC)* exists only on the title screen of the remake (not in a running game, and not with the
   Classic canvas, which is Classic already): it ends the program and starts it again with the same arguments plus
   `--classic --no-intro`, without the one-shot start options (`app::classic_restart_arguments`; Windows
   `CreateProcessW` with the quoted command line, Linux and macOS `execv` of the executable or `$APPIMAGE`;
   `platform::restart_self`). Classic is not stored, so the next plain start is the remake; a failed restart shows a
   system message box with the reason (also in the log). Each sub-window keeps the original's rule **relative to its own
   item row** (the formula with the item's row index instead of its id), so it follows its item; a window that would
   reach below the screen (dialog area) moves up just enough to fit. Spielinfo's remake strip (the ORIGINALREGELN marker
   and the rule buttons) sits **below** window 5, so window 5 itself keeps the original's place relative to its row.
4. **Neues Spiel / Spiel laden** (`4917:000c(x, y, new)`): window 0 (new) or 1 (load), 272 × 230, hit table
   `6a1a:777E`; **Spiel sichern** (`4917:0890`) uses window 2 (SPIEL SICHERN, 272 × 225, same boxes; capture
   `system/04`). Id 1000 = the drive box (cycles the drive; new game starts at the drive in `DS:0x255C`, load at C:),
   ids 1001–1010 = the ten list rows; the entry names are drawn by the window hooks. Choosing an entry loads the
   map/save; Esc or right click closes the window. *(code `4917:0fe0`, `4917:0cf8`; pixels verified: captures
   `title/02`, `04`, `12`, `13`, `system/04`)*
   - **Drive box** (`4917:0fe0`): the drive index `DS:0x0FC8` (0 = A:) skips drives whose entry in `DS:0x0E3E` is
     ≤ 0 and wraps after Z:; the letter is the ASC16S glyph drawn as an opaque 10-row cell (black on the box grey) at
     window (14, 29), the colon is part of the window. The German CD cycles D: (CD, ten maps) → Y: (empty) → C:
     (the installed maps, e.g. COMO, VANCOUVER).
   - **New-game rows**: `PLAN ` + the AV.DAT name (ASC16L, first glyph at row box x + 9 = window x + 73, y + 3;
     *verified* against captures `title/02`, `04`, `system/04`, issue #53), a free place `PLAN --------` (eight
     dashes).
   - **Save rows** (load and save): `PL` (same place as `PLAN`), then three right-aligned printers: the map number (number printer
     `28ad:0150`, ending at window x 104), the date `TT MMM J JJJ` (`28ad:0768`, ending at 208) and the time `hh:mm`
     (`28ad:08a2`, ending at 256; minutes = word / 5). An empty slot prints `-`, `-- --- -----` and `--:--`.
   - **Remake** *(decided by Claude, pending owner review)*: the drive box maps the remake's sources to drives: the
     preferred edition's maps are **D:**, maps only another imported edition has are **C:** (where the original
     installs the floppy maps), further editions E:, F:, …, mod maps **M:**; drives without maps are skipped, the box
     cycles in letter order from D: with wrap-around, every opening starts at D:. Load and save show **C:** (the save
     folder) and the box does nothing. The English menus write `MAP ` instead of `PLAN ` and keep the manual's save
     row `MAPn Y 001 MON DD hh:mm` (no English capture). The rows are built by `GameApp::list_rows` (tab-separated
     save fields, drawn by `ui::draw_list_rows`), the letter by `ui::draw_list_drive`.

   **Remake extra: lists longer than ten rows** (`ui::TitleFlow`, `src/ui/src/title_flow.cpp`). The original shows
   the ten maps of one drive and needs no scrolling; the remake lists the maps of every imported edition plus mod
   maps (e.g. German CD + English floppy = 12). With at most ten entries the window is unchanged (pixel test). With
   more, the free strip left of the rows below the drive box gets a scroll column in the look of the original's list
   arrows (window 81: `C` boxes 13 × 21 with the arrow glyphs `vw` / `xy` at (x − 1, y + 2) / (x − 1, y + 3), the
   dotted track of `P` 78 / 81 with the white thumb edged 0x90), window relative: ▲ `C` (48, 70, 13, 21), track
   (48, 91) 13 × 103 (0x0B lines every 4 px on 0x0F), ▼ `C` (48, 194, 13, 21), its bottom on the last row's (214).
   The arrows have the ids 1100 ▲ and 1101 ▼ (after any row id; hover style 2 like `C` boxes); each click moves one
   entry, the mouse wheel one entry per notch. Thumb: rows / count of the track (at least 3 px), top at 91 + track
   height × first / count, at the bottom when the last entry is shown. **The mouse on the track** *(remake extra, issue
   #345, `ui::ScrollTrackDrag`; every remake scroll column, not only these lists: F1 help, message log, key table,
   vehicle / station lists, the rule pages, Optionen with its drop-down lists; Classic windows have no column and
   the original's own bars are untouched)*: a press on the thumb grabs it, and while the left button stays down the
   top entry follows the pointer's row in proportion to the thumb's travel, also when the pointer leaves the bar or
   the window (pointer capture); a press on the track beside the thumb pages one screen less one line toward the
   pointer, and repeats every 4 frames after 20 frames while held, until the thumb reaches the pointer; the arrows
   (one entry per click) and the wheel work as before. While the thumb is pressed and held its frame is drawn in the yellow of hovered controls (0xB7, #361, `ScrollTrackDrag::thumb_held`; same colour as the slider marker #319), normal again on release. Row 1001 + i is entry first + i; every new
   opening starts at the top. Classic's Spiel laden / Sichern lists keep their ten slots; Modern has more (below).

   **Remake extra: taller lists** *(owner request 2026-12-06; numbers decided by Claude)*. Outside the Classic canvas a
   list with more than ten entries **grows downward** instead of showing only ten: rows = min(entries, 30, 10 +
   (bottom − window y − 230) div 19) with bottom = canvas height − 32 (the bottom bar's rows stay free; the title is
   640 × 480, so the Neues Spiel window at y 32 shows **19 rows**, a 960 × 540 map screen 22, the cap is 30). The
   grown window is window 0 / 1 of `A4.FMT` with the height + 19 per extra row and its last `b` row record repeated
   19 px lower (`ui::grown_list_window`): same frame, row height, fonts and look; the rows keep the ids 1001, 1002, …
   The scroll column appears only when the entries still do not fit; its ▼ box ends on the last row and the track
   fills the space between the arrows (`ui::list_scroll_column`). Ten entries or fewer, and every list in Classic,
   show the original's window unchanged; a drive change that needs another size closes the window (background
   restored) and draws it again. `TitleFlow::list_max_rows` / `list_bottom` (set by `GameApp` when a list opens).
   **Remake extra: save slots in Modern** *(issues #260, #263; decided by Claude 2026-12-08)*. Outside Classic the Spiel
   laden / Spiel sichern lists have `kModernSaveSlots` = 40 player slots (SAV01..SAV40; the original sees only the first
   ten) and scroll like the taller lists above; **Spiel laden (#334) lists only slots that hold a save** (no empty ones), one kind at a time (#372): the **drive box** ("C:")
   is a switch, each click cycles C: (the player's saves), A: (the autosaves, newest `sequence` first) and Q: (S: in
   German; the quick save), and it shows the current letter (`GameApp::load_view_`, reset to C: on opening). There are
   no section headings. The autosaves and the quick save are not on the Spiel sichern list,
   which shows only a part of the 40 slots as targets (#367): ten at first, five more whenever fewer than five shown slots are free, never hiding a used slot (a used SAV23 shows 25), at most 40; Classic keeps ten. The window has **as many rows as entries** (the list hook returns no padding) (fewest `list_min_rows` = 4, the height of the frame's
   left strip with the drive box), grows with them and scrolls only when they do not fit; shorter than ten rows it is
   drawn like the grown windows, the other way round: the last row boxes and 19 px of height each are dropped
   (`ui::grown_list_window`, `TitleFlow::list_shrink`, set by `GameApp` for Spiel laden outside Classic). Spiel sichern grows with its used slots (#367, saves.md 16). Each row is one text field, not the original's tab fields: three
   blank characters (24 px) for the **map thumbnail** (`THUMB.PNG`, drawn 24 x 16 at row x + 4, y + 1 through the
   nearest colours of the screen's palette, `TitleFlow::list_decorate`), then the name (the player's name, else the
   map name; none for autosaves and the quick save, the drive box names them) cut with `..` where it does not fit, and
   the **time stamp `YYYY-MM-DD hh:mm:ss`** right-aligned: `SLOT.JSON` `saved_at` in local time (`local_timestamp()`, the
   one place that formats it; a save of the original shows its game date instead); no company value. The text starts 31 px
   into the row (a 3 px gap after the thumbnail). **Spiel laden and Spiel sichern use exactly this layout** (the same
   row text function, font, thumbnail spacing and window width); an empty slot of the save list shows `--` in the same
   layout. **Width (#372):** both windows are up to 160 px wider than the original's 272 (`TitleFlow::list_widen`:
   window, title bar and row boxes; the scroll column and the left strip stay), as far as the canvas allows
   (`list_right` = canvas width - 8; at 640 x 480 the window still fits); Classic keeps 272. A slot of the original's format has
   no thumbnail and no name (map name). **Spiel sichern asks for a name** after a click on a slot: window 19
   (text input, up to 17 characters, the old name preset); OK saves (an empty name keeps none), Esc leaves the slot
   untouched. `GameApp::save_slot(slot, label)` saves without asking (tests, scripts).
   **Quick save / load note** *(issue #331, Modern only)*: after F5 and F9 a message box in the style of the turbo
   box (#204; FMT window frame, white 16-row text field, 40 px high, #366) sits 8 px below the System menu bar (y 24,
   centred under the System button) with QUICK SAVED / QUICK LOADED / NO QUICK SAVE (SCHNELL GESPEICHERT /
   SCHNELL GELADEN / KEIN SCHNELLSPEICHERSTAND; failure of F9 without a quick save no longer opens a message box). It goes
   after 1.5 s of wall-clock time (`GameApp::quick_note_`, also while paused). Design rule (#316): it has no hit boxes, so
   it never takes a click; it is drawn by every map picture (`paint_map_view`, `paint_map_part`, split views) like the overlay
   legend and never saved as a background, and hiding it only asks for a map redraw, so a window or menu opened over it
   leaves no remnant. A window, menu or message that opens over it only covers it; hiding then redraws the map. Test: `app_test.cpp` `[note]`.
5. After a new game: fade to black, all saved backgrounds dropped, optional intro picture and the secretary message
   + newspaper (section 3); the System menu then gets event 0xFE/0xFD, draws the map screen (`ui_draw_frame(1)`), the
   map windows and the hourly palette.

**Remake: title edge fill** *(owner decision 2026-12-06, approach "A2 edge stretch" of the title mockups; always on in
Modern since #102, before the Optionen row TITELRAND FÜLLEN / FILL TITLE EDGES; a stored
`extras.title_edge_fill` is ignored with a log line)*. The title screen is the
fixed 640 × 480 canvas at a whole-number factor (ADR 0007), so wider or taller windows have bars. In Modern
(a Classic run, `--classic` or the title's KLASSISCH, has black bars) the bars show the title picture
`OVER05.256` itself: per axis every window column / row maps to one source column / row; in a bar the outer **179
columns / 96 rows** of the picture (they keep 10 px away from the logo, bbox x 191–450, y 175–373) are mirrored at the
picture edge, 1:1 at the canvas's pixel size at the seam and stretched more toward the window edge (quadratic, the band
ends exactly at the window edge; a bar no wider than the band is a plain mirror; when the bar is more than twice the
band the curve reaches the band before the edge and its last column / row repeats). Exact integer arithmetic,
`render/edge_fill.hpp`. The canvas is untouched: same factor, position and pixels (byte-identical), so the mouse
mapping and the menu hit areas are the same; the bars are not clickable. The fill uses the clean picture (not the
canvas), so the System menu, windows and the cursor are never mirrored into it, and it goes through the canvas's
screen palette every frame, so a palette change or fade changes both alike. It is shown on the title screen with the
System menu, its windows and message boxes over it; not while an intro / game-end video plays, not during a picture
show or a window with its own palette, and on the map screen only around the first game's intro picture, which Modern
shows alone at the window height (3.1, #110; the fill then uses that stretched scale); never in the Classic reference.
`openA4 --window-shot <png>` writes the composed window (canvas scaled plus bars) for checks.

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
| `2767:0002` | `flc_line_blit` | one decoded line to (270, 90 + line) |
| `2767:001e` | `flc_frame` | reads one frame, applies palette and BYTE_RUN chunks; Esc / right button = stop |
| `2767:024e` | `flc_open` | header, `oframe1`, first frame |
| `2767:0346` | `flc_close` | frees the name, closes the file |
| `2767:036a` | `wait_answer` | `wait_any_event` + `wait_release` |
| `2767:0376` | `flc_voice_tick` | four-step cycle inside `voice_play` (palette, frame, idle, idle) |
| `2767:03b6` | `news_flc_play` | the animated news (3.2) |
| `2767:045e` | `picture_tile_wipe` | 16 × 12 tiles of 40 pixels shrink/grow before the picture |
| `2823:000a` | `flc_byte_run_lines` | BYTE_RUN, fixed 196 lines of 266 pixels |
| `2823:01d6` | `flc_color_chunk` | palette packets into the 768-byte buffer |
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

Still open (2026-12-07 cleanup, #229): the message-box click and voice question, the follow-vehicle centring and the end code are #225; the hover colours, the digit-key scrolling and the Windows 30-54 redraw need captures (#243).

- Hover colours (0x0B → 0xB7 on buttons and System items, index inversion on the bottom bar) and the top-right corner
  pixel with satellite stage 1: need captures with the cursor over a button.
- Closed 2026-12-08 (#225): a left click at y ≥ 400 does not close a message box, the voice plays before the wait
  (section 3 steps 8, 9).
- Keyboard: Space returns 0x20 (no click), Shift + letter ignored, only right Shift scrolls, the x bug of the right
  arrow step; **[new 2026-12-05]** the digit keys 1–9 scroll window 0 like the pad, and the satellite marker is not
  moved by Right-Shift scrolling (both read from the code).
  **[changed 2026-12-06]** 0x99 (CODES), the split events and the windows 20, 21, 22, 27 are in 4.4.1 / 4.4.2.
  **[changed 2026-12-06]** The bar's thumb hover, the dual view's map clicks and tools, window 1's vehicle grid and
  the Umsatz bar on dual on / off are in 4.4, 4.4.2 and 11. Closed 2026-12-08 (#225): `DS:0x0FA6` is a per-map
  constant (economy.md 15); the follow centring at zoom 1 / 2 and window 0 in the dual view matches the original
  (maps.md *Vehicle follow*, DOSBox with the tick gate).
- Windows 30–54 map redraw on close (the `I`/`J` pictures and `P` widgets are in 2.9, 2.10).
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
| 5 | 144×96 (Modern: 144×172 and wider, 17.10) | INFORMATION: GESAMTPLAN, LINIEN, FAHRPLÄNE (Modern: + NACHRICHTEN-LOG, FAHRZEUGLISTE, STATIONSLISTE, VERLAUF) | System > Spielinfo (`4a2b:0002`) | own window (rule options) |
| 6, 7, 8, 9 | 560×316, 560×316, 560×352, 560×36 | overview map (scale 1/8, 1/4); line map (ZÜGE, BUSSE, BMP-ABZUG); schedule diagram (ZUGTYP, KURSBUCH, widget 83); name bar (STADT, BAHN-NAME) | the buttons of window 5 (`4a2b:0c56`, window ids from `DS:0x4B2E` / `0x4B32`) | **done (G11, 17.1–17.4)**: `windows/game_info.cpp` |
| 10 | 240×64 | GESCHWINDIGKEIT (slider LANGSAM … SCHNELL) | System > Spieltakt (`586a:000a`) | **done (G10)**: `windows/speed.cpp` |
| 11 | 200×120 | PROGRAMMIERUNG PAUSE (AUS/EIN, T/M/J, + / −) | System > Pause Prog. (`586a:023e`) | **done (G10)**: `windows/pause_program.cpp` |
| 13 | 192×64 | BEENDEN, `<OK>` | System > Beenden (`586a:0736`) | **done (G10)**: `windows/quit.cpp` |
| 15 | 448×40 | "ZEITGEBER-PAUSE AKTIVIERT; MIT MAUSKLICK WEITER" | `sim_hourly`, when the programmed pause fires | **done (G10)**: fires in `GameApp::run_ticks` |
| 19 | 240×136 | EDIT: on-screen keyboard (8.3) | name buttons (`5560:000c`) | **done (G10)**: `windows/text_input.cpp`, API `windows/text_input.hpp`; grid layout hypothesis |
| 20, 21, 22, 27 | 240×48, 224×48, 96×176, 352×40 | ANZEIGE normal/breit, 180° view, EBENE, SCHNELLGANG banner | right panel (4.4.1) | **done**: `windows/map_window_options.cpp` (also the CODES picture, no A4.FMT window) |
| 23 | 360×120 | FAHRPLAN (caption only, content drawn by code): the departure-time chooser of SETZEN / ALLE SET; returns the chosen value or 100 for cancel (16.4) | schedule tools (`36bd:0004`) | missing |
| 24 | 368×112 | NACHRICHT | section 3 | done |
| 28 | 304×64 | SPEZIAL: FÄHRT / NICHT × 12 months | schedule windows (`36bd:36a2`) | missing |
| 29 | 153×80 | NAME, SICHER?, BESTÄT / ABBRECH | BMP export (`4ccc:0324`) | **window done (G10)**: `windows/bmp_export.cpp` (the file writer is G11's) |
| 30–54 | 112 × 180…412 | construction and vehicle tool windows: tool k → window k + 30 (section 16) | left sub-menus (section 9) | missing |
| 55, 56 | 272×352 | Super Projects HGV / SCHWEBEBAHN (route plan, cost estimate, ANNEHMEN) | tools 25, 26 (`5051`) | missing |
| 59, 92 | | disk write error, ".BMP FILE WRITE ERROR!" | BMP export (`4ccc`) | banners done (G10; 92 on a failed write) |
| 70–72 | 560 × 32 / 96 / 144 | Umsatz sales bar, three stages (section 11) | bottom bar 0x89 | missing |
| 73–77 | 280 × 100…232 | Bericht: AKTIVA, AUSLAGEN, VERBINDLICHKEITEN, KAPITAL, ERTRÄGE (section 12) | bottom bar 0x8A; annual report in `sim_daily` | done (G5; the annual report's opening from `sim_daily` is not wired yet) |
| 78, 79 | 560×200, 560×168 | Filialen: detail and list (section 13) | bottom bar 0x8B | **windows done (G6)**: `windows/subsidiaries.cpp` |
| 80 | 560×176 | Wachstum: SZENE, GESELLSCHAFT, VERTEILUNG (section 14) | bottom bar 0x8C | missing |
| 81, 82 | 272×192, 288×192 | Börse: company list, INFO / trade (section 15.1) | bottom bar 0x8D | drawn from `A4.FMT` (G8) |
| 83, 84 | 288×176, 272×176 | Bank: due loans, new loan (section 15.2) | bottom bar 0x8E | logic done, own window instead of these |
| 85, 86, 87 | 256×112, 256×160, 256×88 | station without / with VERKL / VERGR (by station type), bus stop | map click (section 16.6) | missing |
| 93 | 408×200 | options: ZEITANZEIGE, MUSIK, RASTER, SYMBOLLEISTE, NACHRICHT, TAG/NACHT | System > Optionen (`270c:0000`) | **done (G10)**: `windows/options.cpp` |

Empty records: 3, 4, 12, 25, 26, 61–69, 94, 95. *Unused:* 14 (the manual's share-price question, a copy check), 16–18
(game-over banners; the game end runs news pictures instead, `1177:1b0e`), 57, 58, 60 (disk errors), 88 (an empty
304×112 frame), 89 (BRAVO, one billion capital), 90, 91 (Super Project
in service). **89–91 are not reachable** *(code)*: `fmt_draw_window` still has content hooks for 88–91 (2.8), but
they call an empty routine (`58e8:0054`), no direct call passes these ids and no caller computes them (all 45 call
sites checked: the computed ids are 69 + stage, 30 + tool, the Spielinfo sub-window table `DS:0x4B2E` / `0x4B32`, the
save-list id 0–2 and the station window 85 / 86 / 87). **Correction:** window 85 is not unused: `station_window`
draws it instead of 86 for a train station whose type nibble (AS record byte +3, high nibble) is below 4, so those
stations get the window without VERKL / VERGR *(code)*. The
milestones those windows were made for are shown as **message boxes** instead: `58e8:0008(kind, value)`, called nine
times from `1177:1cc9…1f56`, formats "GLÜCKWUNSCH: IHR KAPITAL BETRÄGT ÜBER %ld MILLIARDEN …" (kind 1) or "DIE LÄNGE
DER EISENBAHNSTRECKE BETRÄGT %ld EINHEITEN …" (kind 2; formats `DS:0x5B86` / `DS:0x5BBC`, the value is the billions
1/5/10/15/17 or the track threshold 200/500/1000/2000 just passed) into `6a1a:5D5A` and shows it with
`show_message(0x46F, 1)` (own text, secretary variant 1; section 3). *(code; remake: done 2026-12-05)*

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
- Digits beyond the field are **cut off on the left without warning** (1,234,567 units with w = 4 → `5,670`, with
  w = 10 → `12,345,670`). The loop that reproduces every oracle vector: after each digit the printer stops when the
  value is used up or w cells are written; a `,` after a third digit is written without that check, so a narrow field
  can end one cell wider than w (`5,670` for w = 4). A minus sign is drawn only by the signed wrappers and only if
  fewer than w cells are written. Remake: `oa4::ui::number_cells` / `draw_number` (`ui/number_print.hpp`), the
  table below is its unit test.
- **Remake, Modern only (issue #152):** values are 64-bit (cash with `tweak.cash_64bit`,
  [`economy.md`](economy.md) 11). A money field (mode 0) whose full number does not fit — the digits are cut, or a
  signed wrapper would drop the minus sign — shows whole thousand millions of DM with the suffix `MRD` (English `BN`)
  when that fits w, else whole million millions with `BIO` (`TN`), truncated towards zero, the sign in front:
  `100,000,000,000` DM in 14 cells → `100 MRD`, the 64-bit cap 9,999,999,999,999,990 DM → `9,999,999 MRD` (14 cells)
  or `9,999 BIO` (11 cells), −10,000,000,000 DM with a signed wrapper in 14 cells → `-10 MRD`. Values below
  1,000,000,000 DM, counts (mode 1), and a value no suffix makes fit keep the original's form. Classic keeps the
  original printer everywhere (`ui::set_compact_money`, set by the app outside Classic).
- Oracle results (Berlin snapshot, x = 300; empty cells as spaces, the field is right-aligned):

| Wrapper | Style | 0 | −7 | 1234 (w 10) | 1,234,567 (w 10) | 2,147,483,647 (w 10) |
|---|---|---|---|---|---|---|
| `28ad:00a0` | grey, sign | `0` | `-70` | `12,340` | `12,345,670` | `74,836,470` |
| `28ad:00c4` | grey, no sign | `0` | `70` | `12,340` | `12,345,670` | `74,836,470` |
| `28ad:00e6` | grey, no sign, no separator | `0` | `70` | `12340` | `12345670` | `1474836470` |
| `28ad:0108` | white box, sign | `0` | `-70` | `12,340` | `12,345,670` | `74,836,470` |
| `28ad:012e` | white box, no sign | `0` | `70` | `12,340` | `12,345,670` | `74,836,470` |

- Style *(code; colours verified: Bericht capture)*: the grey wrappers draw the cells in 0x0F, the white-box wrappers
  in 0xBF, in the inverse 16-pixel glyph mode (`2965:42cf`, as the clock in section 1), so the digits are **black
  (index 0)**; the style words 8 / 0x0A the wrappers pass do not change the text colour. Mode 0 uses the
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

### 8.4 Simulation effects of opening a window *(code; Bericht, Filialen, Wachstum verified: oracle)*

Some windows change game state just by being opened. The remake must issue these as commands (so journals and replays
stay identical) instead of treating the windows as pure views:

| Window | Effect when opened |
|---|---|
| Bericht | `balance_sheet_update` (`1177:2a52`, [`economy.md`](economy.md) 5) runs once more: AKTIVA, taxes, profit and the minimum-cash tracker `0x117C` of the current column are recomputed mid-day. So the bank's loan limit (AKTIVA × 0.7) follows the current cash after the report was looked at *(quirk)* |
| Filialen | the market list `5388:1002` is **rebuilt on every opening**: **18,545** `random_range` draws on the Berlin start snapshot ([`city-and-market.md`](city-and-market.md) 3.5), so opening Filialen shifts the RNG of everything that follows. The window also sets the map zoom word `DS:0x0ECA` = 1 while open |
| Wachstum | `city_blocks_rebuild` `1bba:0182` (city-and-market.md 1.9): block nibbles, city size and population index with sums starting at 0 (the hourly update starts at 1), city type, distribution percentages, station and vehicle counts. This answers the open point of city-and-market.md 1.9: the window does recompute them |
| Bank | the opening check fixes the visit's interest rate (command `bank_open` exists) |
| Börse | the same opening check as the bank. Every drawing of the company list (window 81's hook `518d:088c`) recomputes the shares held `DS:0x1ABE` (sum of the 36 holdings `DS:0x1A76`) and their market value `DS:0x1190` (the AKTIVA row AKTIEN). On closing, news 0x26 runs when the shares held are **more than 5,000 below** those at opening, i.e. after a net sale of over 5,000 (units of the holding array, shown × 10) in this visit (`518d:0784`; equal to 5,000 or less: no news) |

**Oracle check (2026-12-05, Berlin start snapshot, `local/tmp/g0a/sideeffects.py`):** the opening code of each window
was run in the Unicorn oracle from the window routine up to its first event poll (the screen output emulated):

- Bericht, with the cash lowered by 1,000,000 units since the last recompute: one `balance_sheet_update` call; AKTIVA
  column 11 (April) 23,331,548 → 22,332,098, the tracker `0x117C` 12,499,848 → 11,500,398, KAPITAL and GEWINN −999,649
  (the cash change plus the day's other bookings),
  taxes `0x13B8` 10 → 209, short-term profit `0x1380` −152 → 398, the column copies of expenses / revenue (`0x11C0`,
  `0x1428`) and liabilities (`0x13B0`) brought up to date; `0x1142` = 1. With the cash raised instead, the tracker
  stays (it keeps the minimum).
- Filialen: 18,545 `random_range` calls = 18,545 steps of the RNG state (`DS:0x60B8` 0x852B8230 → 0x0E371263),
  identical in a second run.
- Wachstum: one `city_blocks_rebuild` call; on this snapshot the population index `0x1678` changes 157,616,485 →
  157,616,484 (the sum starting at 0 instead of 1) and `0x1646` = 1.

Commands without fields (remake, `sim/commands/command.hpp`, package G0b): `report_open` (runs
`balance_sheet_update`), `subsidiary_market_open` (runs the list builder `subsidiary_market_list`), `growth_open` (runs
`city_blocks_rebuild`). The window registry issues them before the window opens, already while the windows are stubs.
A remake-against-original lock-step over the following days (packages G5, G6, G7) compares against the oracle state
right after opening.

### 8.5 Window language with menus in the other language (remake, issue #169)

The original draws its windows from `A4.FMT` and some of their content by code (category names of Filialen, size
and type of Wachstum, the ZÜGE / BUSSE grid titles of Fahrpläne, month and year letter of the Bank's dates, the clock's
day and month names). With the menus in another language than the imported data the remake keeps **every window in
one language** (`WindowContext::window_language(fmt_id)`, `src/app/include/oa4/app/original_texts.hpp`):

| Situation | `A4.FMT`, DIALH, PNAME, clock names | What the code draws |
|---|---|---|
| Classic, or menus in the data's language | the data's, unchanged | the data's language |
| an edition in the menu language is imported as well | that edition's window where its size and hit records (`A B C b c I M`, in order) equal the data's, else the data's; its DIALH / PNAME when the record counts match | the window's language |
| English menus, German data, no English edition | the German file with the remake's own short English labels for windows 5–9, 78–80, 83, 84 (a window whose label does not fit stays German as a whole); messages stay German; English clock names | the window's language |
| German menus, English data, no German edition | the data's | the data's language (English) |

A switch of SPRACHE to a language without its game data shows one note (`Text::texts_missing`). Text inside pictures
stays as drawn: JAHR in `MENUDAY.256` (date bar), the newspaper pages and the other `.256` pictures with lettering.
Remake windows and remake messages always follow the menu language.

## 9. Left panel and its sub-menus (events 0x80, 0x82, 0x83) **[new 2026-12-05]** *(code; tables: data, Berlin snapshot)*

`command_button_dispatch` `1177:0580` handles the events 0x80…0x8E of the main loop (jump table at `1177:0798`):

| Event | Button | Action |
|---|---|---|
| 0x80 | BUSSE & ZÜGE (2–15 × 16–230) | toggle the upper sub-menu `DS:0x0EF0` (and clear `0x0EF2`) |
| 0x82 | BAUEN (2–15 × 232–335) | lower panel = `MENUC3*` (`0x0EEE` = 0), clear `0x0EF6`, toggle `0x0EF4` |
| 0x83 | PROJEKT (2–15 × 337–447) | lower panel = `MENUC4*` (`0x0EEE` = 1), clear `0x0EF4`, toggle `0x0EF6` |
| 0x81, 0x84…0x88 | – | nothing here (0x88 = System, section 5) |

With the quick panel option (`DS:0x0EE4` ≠ 0, SYMBOLLEISTE EIN below) the events 0x80…0x83 are ignored. Opening or closing the lower menu also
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
| (remake) | Modern only, 16.7 | kind 37: the BAUEN sub-menu's eleventh row (21, 439) and the quick panel cell (16, 309) | 0x11B = tool 27 (ABREISSEN) |

Tool numbers and windows: section 16. The sub-menus stay open while a tool runs; the tool window lies over them.

**SYMBOLLEISTE (Optionen, `DS:0x0EE4`, DIP.DAT word 0x08) [new 2026-12-06]** *(code `270c:0000` cases 0x3F1 / 0x3F2,
`1177:1276`, `3df6:1ef0`; verified headless, PLAN BERLIN)*: the option chooses between the two looks of the left panel.

- **AUS** (default, shipped DIP.DAT 0): the text panels `MENUC1A` / `MENUC3A` / `MENUC4A` (each with a narrow icon
  column) and the sub-menus of this section.
- **EIN**: `MENUQK.256` (32 × 432) at (0, 16) instead of both halves, every tool as an icon in two columns (BUSSE & ZÜGE
  at the top, BAUEN / PROJEKT below; capture = picture in every pixel). The main loop polls `DS:0x3140` (the grids
  in the table above) instead of `DS:0x3102`: a cell starts its tool directly (event 0x100 + k, window k + 30 at (16, 16)
  over the strip; Esc / right click ends it and the strip stays), there are no sub-menus, and clicks on the labels do
  nothing (0x80…0x83 ignored, also from the keyboard). The map view keeps x 32…x_sat (the strip is as wide as the text
  panels); only a running tool adds the clip box 32…128 × 16…(window height) of its window (`5c31:DE68…DDB8`).
- **Switching** (the dialog's buttons, while the dialog stays open): every open sub-menu first gets its own toggle
  event (0x80…0x83 through `1177:0580`, so it closes as by its button, map redrawn), then `DS:0x0EE4` = button − 0x3F1
  (AUS 0, EIN 1), the left panels are redrawn at once (`ui_draw_left_panels(0)`: MENUQK, or both A pictures from the
  reset cache; the lower one `MENUC4A` when PROJEKT was the last lower button, `DS:0x0EEE`), the chosen button marked.
  The value is written to DIP.DAT when the dialog closes (verified: word 0x08 = 1 / 0 after EIN / AUS), so it holds
  for every game. A loaded game zeroes the sub-menu state while it is EIN (saves.md 4).
- **Right click / Esc** on the map screen does **not** close an open sub-menu in either look (verified: BAUEN stays
  open after a right click on the map, over the sub-menu, and after Esc); it ends a running tool only. **Remake
  comfort option** RECHTSKLICK MENÜ ZU / R-CLICK CLOSES MENU (Optionen, `Extras::right_click_closes_menu`, issue #34;
  on by default, off with the Classic canvas): a right click or Esc on the map screen (no tool running) closes the
  sub-menu opened last, as its own button would; a second one closes the other. Other non-modal windows (the Umsatz
  bar) stay *(decided by Claude for the owner's request 2026-12-06)*.

Remake (issue #29): `Settings::quick_menu` (openA4.json `quick_menu`, first start from the edition's DIP.DAT word
0x08); `ui::draw_left_panels` and `ui::left_panel_hits` (map_frame.hpp) give the picture and table of either look,
`GameApp::apply_quick_menu` does the switch (sub-menus closed with `WindowManager::close_one`, so Optionen above them
stays open). Widescreen: like the lower text panel, MENUQK is lengthened down to the bottom edge (map_layout.hpp,
its last row repeated), the cells keep their place; the map view and the right panels do not change.
**A tool cell acts on the release** *(verified in the original by the UI audit 2026-12-06: a normal click on BAHNHOF,
FAHRBAHN or VERGNÜGUNGEN opens the tool without choosing the picture under the cursor)*: the remake arms the cell on
the press and opens the tool when the button is released over the same cell (released elsewhere: nothing). Remake
rule for every window: a window that opens while the left button is down ignores that click (no events, no
`on_poll`) until the button is released or pressed again (`WindowManager`), so held-mode tools and held-report
entries never see the click that opened them.

**Remake, Modern only (#206)**: opening a sub-menu (BUSSE & ZÜGE, BAUEN, PROJEKT) closes the other open one first, so only
one is open (`GameApp::open_registered`); tools and windows opened from inside a menu follow their own close rules. Classic
keeps the original: the menus stay open side by side.

## 10. Right panel: vehicle number grid and vehicle info **[new 2026-12-05]** *(code)*

At satellite stage ≥ 2 the lower right panel (`MENUSATB` / `MENUSATC`) holds the TRAIN / BUS choice (0xDC / 0xDD,
4.4), the **vehicle number grid** and, at stage 3, the **info of the chosen vehicle** (a capture of Berlin shows
TYP: KI21000, KM/H: HOCH, ST: IN BEWG, PASSAGIERE 10, KOST 120, ERTRAG 1,280).

- Number grid `1822:1ada(x, y, columns, rows, kind, clip)`: for kinds < 2 a title box (0x0B outline, 0xBF fill, title
  from the far-pointer table `DS:0x0BB8`); then per cell (pitch 20 × 16) the number 1…30 (or 1…20 for buses) in the
  cell font `5c31:1B28`, colour **0xBB when the slot's record has bit 0 of byte +0x18 set, else 0x0F** (bit 0 is
  set by placing and cleared by removing, transport.md 6.2: the vehicle is on the map), cells right of the clip x are skipped. Event ids 0x164… follow vehicle n
  (`1177:2f66`, 4.4). **All columns × rows cells are drawn**: a bus grid (odd kind) has no slot for 21…30, those
  cells show a `-` (ASC08L, colour 0x0D, at x + 6) instead of the number *(code; capture panels/18, tools/07, 08)*. Remake: with the Modern rule `tweak.more_buses` (#377, transport.md 3.8.5j) cells 21…30 are buses 21…30 (slots
  52…61) with their numbers; the right panel gives them a hit grid of their own (kind 2800 + the panel's offset). A bus 21…30 picked in the Spielinfo
  timetable is saved in the sidecar (`extra_buses.diagram_vehicle`, saves.md 14d; #383), the AV word keeps the last original vehicle.
  The title is the padded 10-character string of `DS:0x0BB8` (`"   ZÜGE   "`, `"  BUSSE   "`) drawn from
  x + 10 · columns − 42 *(code; captures tools/02, 03, 05, 08)*.
- **Picking a vehicle moves the view** (`1177:2f66(w, slot)`, after the info is redrawn) *(code)*: only for a
  vehicle on the map (bit 0 of the record's byte 0); the head car's (x, y, level = byte 4 & 15) becomes view
  column x − (view columns · zoom) / 2 − 1 + ((32 − view x) / 32) · zoom (`DS:0x4B26 / 0x1B1C / 0x0ECA`) and row
  y − 2 · level − (view rows · zoom) / 2 (`DS:0x4B24 / 0x1B18`, window 0's even for window 1), i.e. one column left of
  the ZU STANDORT centring (13). The map is redrawn only when the view changed **(verified: DOSBox, #225)**. Remake:
  `WindowContext::follow_vehicle`, `app::follow_cell`.
  A train **waiting outside the map** (flag bit 3, transport.md 4.5) keeps bit 0, so the original jumps to its portal
  cell at the map edge *(verified: headless DOSBox 2026-12-07, COMO, train 1 behind the east portal: view (90, 56) →
  (111, 18), info ST: IN BEWG)*. **Modern (#192)** leaves the view where it is for such a vehicle (the number is
  chosen and its info shown); Classic follows like the original.
- Vehicle info `1822:2026(kind, x, y, slot, …)`: labels from `DS:0x0BD4` (TYP:, KM/H:, ST:, PASSAGIERE:, GÜTER:,
  KOST:, ERTRAG:) with row offsets `DS:0x3840`, x offsets `DS:0x3838`, widths `DS:0x3848`; values from the AT record
  (`5c31:0x8A00 + 0x40 · slot`, [`transport.md`](transport.md) 4.1): model name (table `DS:0x0A3C` by model), speed class
  (`DS:0x038C` by byte +0x35: 0 / 1 / 2), state (`DS:0x034E` by byte +0x34), passengers (+0x2F), freight (+0x30, × 10
  and × 2), cost (+0x39/+0x3A, big-endian) and income (+0x37/+0x38), cost and income × 10 when `DS:0x0EEA` = 3; numbers
  through `number_print` mode 1 (8.2), colours 0x0C (0x0F for kind 0x0D). At stage 3 (and in the tool windows,
  argument 3) labels and values go through the tool branch: an **empty slot** (model 0) prints `DS:0x384F`
  `"     -"` at x + 48 for KM/H, the load, KOST and ERTRAG (the names TYP / ST show `-------` from their tables);
  otherwise the load by `28ad:066e` with suffix `'0'` (= none: mode 1, 6 cells), KOST and ERTRAG with suffix −1
  (mode 0: the units cell, `,` separators and a sign, 6 cells, so 332 units show `3,320`) *(code; captures
  panels/18, 19)*. The other branch (stage < 3, x − 0x30, no labels) prints a zero as `-` and nothing for KM/H of an empty slot.
- **Refresh** *(code)*: the info is **not** redrawn by the clock or the simulation (the only other caller of
  `1822:2026` is the tool windows' info, `42b4:0a26`). It is redrawn by `3df6:1884` only when: a vehicle number is
  clicked (0x164…, also sets the followed vehicle), TRAIN / BUS is clicked, the info box is clicked (event 0xDF), the
  satellite stage changes or the right panel is redrawn as a whole (`3df6:0096` → `3df6:034e`, e.g. on closing the
  sales bar, on load), and by the routine `3df6:23b8` (grid + info, caller not found). So passengers, cost and income
  stay as they were until one of these happens.
- **Events 0xDC…0xE4** *(code)*: 0xDC…0xE0 belong to map window 0, 0xE1…0xE4 (minus 5) to window 1. At stage ≤ 2
  either TRAIN or BUS toggles the choice `DS:0x0EB8 + 2w` (**not when `DS:0x0FA4` = 1**, the scenario word = map number 1, e.g. Berlin; same code in all four builds; VERIFIED headless on the German CD: Berlin at stage 2 ignores the click, the same click after poking the word to 2 toggles, back to 1 blocks again, stage 3 sets 0xDC / 0xDD on Berlin; Classic only in the remake, #285); at stage 3 0xDC sets trains and
  0xDD buses. 0xDE…0xE0 change nothing; all of them mark the TRAIN / BUS button (`1822:1326`, only for 0xDC / 0xDD),
  redraw the grid (stage > 1) and the info. Only 0xDF has a box, the info area 58–106 × 289–306.
- Shown vehicle: `DS:0x0EC0 + 2w` (train) or `DS:0x0EC4 + 2w` (bus, stored + 30), the last number clicked; it is
  kept in the game state (Berlin snapshot: 0 and 30, i.e. train 1 and bus 1; `DS:0x0FA4` = 1 there (the scenario number), so at stage ≤ 2 the
  toggle is blocked).
- **Drawing details** *(code; verified: the remake's stage-3 frame equals the Como capture in every pixel except
  the palette and the changing values)*: `1822:1ada` fills each 19 × 15 cell (x = x_sat + 8 + 20 col, y = 188 + 16 row;
  numbering row·columns + col + 1, so stage 2 = two columns of numbers 1…12) with index 0x0B, draws the number in the
  ASC08L digits (n < 10 at x + 6; else tens at x + 1 and units at x + 9, or + 10 for 11 and n ≥ 20; y + 3) in 0xBB
  (on the map) or 0x0F, and for a bought vehicle three lines at y + 12…14 in the colour `DS:0x0042[model]`. The
  *mark* `1822:1362` only **recolours** inside a box: chosen = 0x0B → 0xCB (green) and 0xBB → 0xBF (white), unchosen
  the reverse; it is applied to the TRAIN / BUS buttons (488–536 and 538–586 × 167–184) and the chosen cell. The info
  (`1822:2026`, stage 3) prints black on index 12 in ASC16L (14 rows): labels at x_sat + 7, rows y = 288 / 307 / 326
  (TYP, KM/H, ST) with values at x_sat + 48 (model, state: 7 characters) and + 56 (speed: 6 characters); second block
  GÜTER or PASSAGIERE at y 348 (value at 367), KOST at 386 (value in the same row), ERTRAG at 405 (value at 424);
  values are right-aligned with the last cell at x_sat + 96 (formats above). The
  passengers value is load (+0x18 of the AT record) × 10, freight × 2; the AT offsets of this section are those of the
  far buffer (+0x18 = record byte 0), so `+0x2F` is the record's byte 0x17 (cars), `+0x30` the load, `+0x34` the
  state, `+0x35` the speed delay, `+0x37…0x3A` income and cost of the day.

## 11. Umsatz: the sales bar (event 0x89, windows 70–72) **[new 2026-12-05]** *(code)*

- **Not modal:** the bar stays on the map screen while the game runs. Each click on UMSATZ plays `TURNPAGE.VOC` (so do
  0x8A…0x8C) and steps `DS:0x10AC` 0 → 1 → 2 → 3 → 0. Stage s > 0 draws window 69 + s (70: 560 × 32, 71: 560 × 96,
  72: 560 × 144) at **x 32, y = map view bottom** (`6a1a:4B24`, recomputed first so the map view ends above the bar)
  with its hit boxes in `6a1a:9F88` (routed with the map screen tables, 4.3). Stage 0 closes it (`4e91:038a`: drop the
  saved backgrounds of 70–72, redraw the right panel and the map, clear the table). Remake on a widescreen canvas:
  x = centred bottom bar x + 32, so the bar keeps its place above UMSATZ (`MapScreenLayout::sales_bar_x`).
- **[new 2026-12-06] The bar shortens the map view** (`3df6:1ef0`) *(code; verified in DOSBox, COMO)*: the view bottom
  `6a1a:4B24` is 0x1A0 / 0x160 / 0x130 (448 − 32 / 96 / 144) at stages 1 / 2 / 3 unless a window of 12–14 sets its own
  (`DS:0x1142` 0x60, `0x15F2` 0x118, `0x1646` 0x110, `0x16B8` 0x100, `0x1B52` 0x110 win), shared by both map windows.
  So the camera limits grow (stage 3: y up to 78 instead of 60, maps.md *Camera limits*) and both satellite markers
  get shorter (`1177:07d0` moves them after the bottom-bar event: stage 1 54 → 50 rows, stage 3 → 36, the top edge
  stays). A stage change draws the next window over the last one (`1822:11f0` drops the saved background) without a
  map redraw. Closing recomputes the bounds, clamps the camera (78 → 60 in the test), redraws the map (only the strip
  that became free when the camera kept its place, `152e:0000`) and both markers at full height; in dual mode window
  1's panel first (4.4.2). Remake: `GameWindow::map_view_cut` → `GameApp::view_bounds_changed`; the map is then not
  drawn under the bar, so the bar is not drawn again after a map redraw. A widescreen view that runs under the bottom
  bar keeps its height (decided by Claude, pending owner review: cutting it would leave the strips beside the bar
  undrawn). **[new 2026-12-07, #188]** There the bar is drawn again after every map redraw that reaches it, also the
  partial one of a tool's build (`GameWindow::on_map_part_redrawn`; BAULAND clicks had painted the map over it). The
  original keeps the bar and the bottom bar through BAULAND clicks on free and owned lots *(verified headless, Berlin,
  stage 1)*.
- Numbers: the cash, category and total fields use the grey printer of 8.2, so the thin `ASC16L` cells (font
  pointer `5c31:1B20`) like the SOLL / STEU labels, not the bold `ASC16S` of the status clock *(capture
  bottombar/01_umsatz)*.
- Clip: windows 70–72 are clipped horizontally to the map view(s) (`DS:0x0E86…0x0E8C`, 2.1); with a lower left
  sub-menu open the left clip is 128, and the text clip starts at `5c31:DDBC` (128 or 0).
- Buttons (record order): 70: BAR (1000); 71: BAR, ZÜGE − =, BUSSE − =, ANDER − = (1000…1009); 72: the same plus
  GESAMT − = (1010…1012) and HEUTE, 1 MONAT, 1 JAHR (1013…1015). A click on 1000…1012 selects the chart series
  `DS:0x10AE` (stage 1 accepts only 1000, stage 2 only up to 1009) and marks the button (colour 0 / 9 / 0x0C for stage
  1 / 2 / 3); 1013…1015 select the period `DS:0x10B0` (today, one month, one year) and mark that button. Then the
  content is redrawn (window hooks, 2.8).
- Refresh: the main loop calls `4e91:03c8` instead of `sim_daily`; it runs `sim_daily` and then redraws the bar's content
  when the bar is open, so **once per game day**: cursor protection over the bar (`4e91:1126`, it only hides the mouse
  cursor if it is inside x 16…623 from bar y + 14 / 38 / 95 by stage; it draws nothing), totals (stage 3), category rows
  (stage ≥ 2), cash row, then the graph with the flicker-free variant (2.11).

**Fields** *(code; positions verified: oracle render of stages 1–3)*. X = 32, Y = bar top. Every number is
right-aligned with its last cell at the given x (number printer 8.2, money in units of 10 DM), width 14 cells (STEU 13):

| Row (y) | x + 240 | x + 392 (`−`) | x + 544 (`=`) |
|---|---|---|---|
| BAR / SOLL / STEU (Y + 14) | cash `0x1178` (signed) | loans `0x13B4` (signed) | tax due `6a1a:64CA`, negative shown as 0 (signed printer) |
| ZÜGE (Y + 38) | income trains `0x142C` | expenses trains `0x11C4` | income − expenses (signed) |
| BUSSE (Y + 57) | `0x14BC` | `0x1254` | difference |
| ANDER (Y + 76) | `0x154C` | `0x12E4` | difference |
| GESAMT (Y + 95, stage 3) | sum of the three incomes | sum of the three expenses | difference |

Each array value is the **running period of the chosen period** p = `DS:0x10B0` (0 day, 1 month, 2 fiscal year):
address = base + 0x30 · p (age 0, [`economy.md`](economy.md) 3.1). So the "−" column is the expenses and the "="
column the result of that category *(code; this settles the earlier hypothesis)*. Incomes and expenses use the
unsigned grey printer, the results the signed one. "ANDER" is category 2 (subsidiaries).

**Graph** `4e91:09ac(stage − 1)`, drawn only when the bar's left clip (`DS:0x0E88`, else `0x0E86`) is ≤ 32, i.e.
**not while a lower left sub-menu is open**: backdrop and grid at (X + 18, Y + 11), then `month_bar_chart` with series
s = stage − 1 (12 bars, 4 / 20 / 28 cells high, 2.11). The 12 values are the 12 ages of the chosen period (age 0 at
the right) of the array chosen by the series button `DS:0x10AE`: 0 BAR = cash at the start of each period (`0x10B2`),
1 / 2 / 3 = ZÜGE income / expenses / result, 4 / 5 / 6 = BUSSE, 7 / 8 / 9 = ANDER, 10 / 11 / 12 = GESAMT income /
expenses / result (results and sums computed per age into a local array). At stage 3 a 0xBF box (40…94, Y + 129…
Y + 134) and the period caption "12 TAGE" / "12 MONATE" / "12 JAHRE" (`DS:0x5824`, 0xBB on 0x0F) at X + 18 / X + 10 /
X + 14, Y + 129 follow. The period button gets the mark colour 0x0D (`1822:1340`).

**Remake extra: the wheel moves the selection at a list's end** *(owner request, issue #82; Modern only, off in the
Classic canvas, which keeps the arrow-only scrolling; no own switch, it belongs to the window wheel)*. In a list window
with a selection (Börse company list, Filialen list, the stop list of the schedule windows) the wheel scrolls as before
while the list can move. Once it is at its end in the wheel's direction, each further notch moves the selection by one
entry exactly like a click on that row (same update, same sounds and redraw), until the last visible entry with an
item (down) or the first (up); a list that fits without scrolling selects directly. Implemented once in
`GameWindow::on_wheel` with the two hooks `wheel_can_scroll` / `wheel_select`. The Neues-Spiel map list picks an entry
at once (no separate selection), so its wheel only scrolls; the Spielinfo timetable has no selection.

## 12. Bericht: the report (event 0x8A, windows 73–77) **[new 2026-12-05]** *(code)*

`report_window` `52c6:0006` sets `DS:0x1142` = 1 (the view bounds leave the map less room), runs
`balance_sheet_update` (8.4) and draws five windows (hit origin (32, 16)):

| Window | At | Rows (records) | Values (DGROUP, units of 10 DM) |
|---|---|---|---|
| 73 AKTIVA | (32, 16) | BAR, LIEGENSCH., BAUTEN, FAHRZEUGE, FILIALEN, AKTIEN | total `0x1148[col]`; rows `0x1178`, `0x1180`, `0x1184`, `0x1188`, `0x118C`, `0x1190` (signed printer) |
| 74 AUSLAGEN | (32, 216) | EISENBAHNEN, BUSSE, FILIALEN, INFRASTRUKTUR, PROVISIONEN, ZINSZAHLUNGEN, KURZFRISTIGE GEWINN | total `0x1194[col]`; rows `0x1224`, `0x12B4`, `0x1344`, `0x1374`, `0x1378`, `0x137C` (unsigned), `0x1380` (signed) |
| 75 VERBINDLICHKEITEN | (312, 16) | KREDITE, ERTRAGSTEUER, VERMÖGENSSTEUER | total `0x1384[col]`; rows `0x13B4`, `0x13B8`, `0x13BC` (unsigned) |
| 76 KAPITAL | (312, 156) | STAMMKAPITAL, GEWINN | total `0x13C4[col]`; rows from `0x13F4` |
| 77 ERTRÄGE GST | (312, 256) | ZÜGE, BUSSE, FILIALEN, LIQUIDATIONEN, ZINSEN U. DIVIDENDEN | total `0x13FC[col]`; rows `0x148C`, `0x151C`, `0x15AC` (year income per category, 3.1 of economy.md), `0x15DC`, `0x15E8` (unsigned), at y + 0x23, 0x36, 0x5C, 0x82, 0xA8 |

col = fiscal column of the month `DS:0x0FAE` (`1177:2a26`). Each window has a content hook in `52c6`, called by
`fmt_draw_window` after the records (2.8); the grid comes from the window's `P` 73…77 (2.9). The hook draws the
**12-month bar chart** of the column array (`month_bar_chart` at (x + 228, y + 20), series 3…7 for windows 73…77,
pixels and scale in 2.11; April at the left, March at the right), the current total in the title line at
(x + 200, y + 13) with a white-box printer and the rows right-aligned at x + 200 with a grey printer (8.2), width 14,
at y offsets 0x23, 0x3F, 0x52, 0x65, 0x94, 0xA7 (73; the other windows by their record lines). Then the routine waits
with `wait_any_event` (`2965:00cc`) until the event is **0x1B** (Esc or right click; other clicks do nothing), clears
`0x1142`, closes the five windows in reverse order and redraws the map. The annual report on 1 April (`sim_daily`)
draws the same five windows (`408a:0337…03af`). Remake: replace the own one-page window (`GameApp::open_report`) with
these five. The oracle render of the five windows on the Berlin snapshot matches the layout of the annual-report
capture (labels, values, chart frames) *(verified: oracle + capture)*.

Row positions *(data: the records of 73–77)*: a value sits at the label's y + 2, or at the lower rule + 4 for a row
whose rules step down at x 92 (two-line rows): 73: 0x23, 0x3F, 0x52, 0x65, 0x94, 0xA7; 74: 0x23, 0x36, 0x49, 0x6F,
0x82, 0xA8, 0xCE; 75: 0x23, 0x49, 0x6F; 76: 0x36, 0x49; 77 as above. All fields are 14 cells wide, so the blank cells
of the title total cover the end of a long caption ("VERBINDLICHKEITEN" shows as "VERBINDLICH" in the capture)
*(verified: capture)*. Remake: `src/app/src/windows/report.cpp` (G5), the chart in `windows/month_chart.cpp`.

**Signs** *(verified: oracle, #225: the five hooks run in Unicorn with −7, 2,147,483,647 and −2,000,000,000 in the
rows, the printer calls logged)*: the totals of 73 and 76 use the white-box printer with sign (`28ad:0108`), the
totals of 74, 75 and 77 the one without (`28ad:012e`); the rows of 73 and 76 and the last row of 74 (KURZFRISTIGE
GEWINN `0x1380`) are signed (`28ad:00a0`), every other row, **all three rows of 75 included**, unsigned (`28ad:00c4`):
a negative value there shows without its minus sign (−7 → `70`).

## 13. Filialen: subsidiaries (event 0x8B, windows 78, 79) **[new 2026-12-05]** *(code; look verified: capture and oracle renders)*

`subsidiary_window` `5388:0002` sets `DS:0x0ECA` = `DS:0x15F2` = 1 (map view shrinks), resets the site view `0x15FA`
2 → 0, **rebuilds the market list** (8.4), draws window 79 (list, 560 × 168) at (32, 280) and window 78 (detail,
560 × 200) at (32, 80), hit origin (32, 80). Window 78's boxes follow window 79's (the hit base `DS:0x0E92` is set to
79's box count 27, its four `M` records included, so 78's buttons are 1027…1033). The choices are DGROUP words that
**persist between openings and are saved** (AV 0x017C…0x0182): category `0x15F4`, chosen row `0x15F6`, list
`0x15F8` (0 VERK = owned, 1 KAUF = market), site view `0x15FA` (0 LAGE, 1 PUNKT, 2 ZU STANDORT); the first row shown
`DS:0xAE52` starts at 0. Remake: `src/app/src/windows/subsidiaries.cpp` (GameState `subsidiary_*`).

Event loop (press mode):

- 1000 VERK / 1001 KAUF: a new list sets the first row and the chosen row to 0, marks the button (`1822:1326`) and
  redraws title, OK label (`5388:04ec`), counts (`0d9c`) and rows.
- 1002…1022: the 21 category rows (`b` records) → `0x15F4`, first and chosen row 0; **in KAUF the rows 11
  (JACHTHAFEN) and 20 (WOLKENKRAT) are refused with message (0x23, 0xCF)** — the categories the market list never
  holds (city-and-market.md 3.2); their counts show "-".
- 1027 ▲ / 1029 ▼ (`337a:02b8` / `02d6`): first row ± 1 within 0…max(count, 7) − 7; 1028 (the `C` box under ▲)
  is shadowed; the track `P` 78 between them (`337a:000e(40, 166, max(count, 7), 7, 8, first)`, 13 × 86 at
  (40, 167)) is dragged through `337a:022a` (remake: a click sets the first row from the position).
- Grid kind 60 (`1822:19ec(60, 24, 69, 1, 7, 392, 17)`, ids 306…312): the seven list rows → `0x15F6`.
- 1030 LAGE / 1031 PUNKT / 1032 ZU STANDORT → `0x15FA`, button marked, site redrawn; ZU STANDORT on a filled row
  **closes the window and moves window 0 to the site**: top-left cell (x − (W/32)/2, y − (H/8)/2 − 2L) with the view
  size W × H in pixels and L = max(ground level, 3) (`5388:1b0a`, restored at the exit), then the map is redrawn.
- 1033 OK (`B` record, label "VERK<OK>" / "KAUF<OK>" at (486, 257)): `5388:18ce` (sell) / `5388:167a` (buy) of
  entry first row + chosen row (city-and-market.md 3.5, with their refusal messages); after a success the list,
  counts and rows are drawn again (the first row is pulled back when the list got shorter).
- Esc closes both windows.

**Content** (screen coordinates; number cells are opaque 8 × 14 cells of the number font, 0x0B behind 0x90 digits,
`28ad:0150` with the last cell at x; text by `2965:1c7d` in 0x90 with the glyph rows from y + 2):

- Window 79 (`5388:0b78`): BAR = cash, white box, 14 cells at (432, 293) (`28ad:0108`); category names at
  (48 + 136 col, 313 + 19 row) for c = 7 col + row, counts (owned `DS:0x15FE + 2c` or market count) in 3 count cells
  at (160 + 136 col, 315 + 19 row); LAND names at (456, 313 + 19k), the counts of `1177:3630` in grey count cells
  (0x0F, ink 0) of width 5 at (576, 315 + 19k): per cell STRAS/SCHI (a track piece at the ground level, or sprite
  1 / 5), FREILAND (sprite 0, 4, 0xB8, or 0xE0…0xF8 with sprite % 8 > 5), GEBIRGE (corners not equal; 0 in scenario
  5), AGRAR (0xB3); other buildings and missing sprites count in **the class of the cell before** (the class variable
  is not reset: quirk). Como: 2171 / 6086 / 7423 / 704 (capture = remake).
- Window 78 (`5388:04ec`, `06ca`): white boxes (48, 91)–(176, 106) "EIGENE       :" / "AUF DEM MARKT:" and
  (192, 91)–(289, 106) the category name; seven rows at y 151 + 18k, columns GESAMT (last cell 136, 11 cells),
  JAHRES GEWINN (216, 9, signed), WECHSEL (three digit cells ending at 243 and a per-cent cell at 251, or "---%"
  from 227; the figure is printed by `28ad:066e` with the suffix `'%'`, which that printer maps to cell code 0x45, the
  ASC16L glyph `e`: the **small** per-cent sign of the bank (15.2); the "---%" text keeps the full-height `%`;
  *verified: play-test capture, issue #161*),
  GESCHÄTZ. WERT (352, 12, signed), MAKLER (438, 10) — figures of `5388:13d2` (city-and-market.md 3.5); rows beyond
  the list and the turnover columns of categories 16 / 17 show "-" in the last cell and "---%". The chosen row
  (`09fe`) and category (`0aa2`) swap 0x0B ↔ 0xCB and 0x90 ↔ 0xBF in (56, 149 + 18 s)–(447, 165 + 18 s) and
  (41 + 136 col, 312 + 19 row)–(175 + 136 col, 329 + 19 row). Track: grid of 0x0B lines (x every 4 px, y ≡ 2 mod 4)
  on 0x0F, thumb 0xBF with a 0x90 outline, height 86 × 7 / total, top 167 + 86 × first / total, at the bottom
  (253 − height) when the last row is shown.
- Site (`5388:1b0a`, box (456, 129)–(583, 254)): an empty row fills it with 0x0F. Else the site (x, y) of the entry
  and L = max(ground level, 3) (**quirk**: for KAUF the level is read at owned-table entry 64 c + k, mostly beyond the
  table; the remake uses the offer's cell). LAGE: window 0's map view (origin (32, 16), full size) with top-left cell
  (x − 15 in −12…108, y − 24 − 2L in −7…97), clipped to the box (`152e:0330`). PUNKT (`3df6:0e56`): the satellite
  colours of map rows 6…126 and the 64 columns from e = ((x − 32)/4)·4 in 0…64, two pixels per column like the
  satellite panel (the odd-row carry pixel is not reset between rows), then white lines at x = 456 + 2(x − e)
  (y 129…248) and y = 123 + y (x 456…583); rows 250…254 0x0F.

Remaining open: the exact drag behaviour of the track (`337a:022a`) and the stack word the first market row divides
by.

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

**Content details (code `531f:0132`, positions window relative, capture-checked at Classic 640 × 480; remake: `src/app/src/windows/growth.cpp`)**

- Chart: the 18 words `DS:0x1678 + 2k` as signed values (index 0 = the running year, rightmost bar) through
  `month_bar_chart(158, 55, series 10)`; the grid is the `P` 80 widget at the same place (no +8 offset as in the Bericht).
- Diagram centre (434, 83), four axes of 40 px with tick marks every 4 px (3 px long, 5 px at 0 and 20), colour 0xCB;
  the four points are `DS:0x16B0 / B2 / B4 / B6` × 4 / 10 pixels on top (ROHSTOFFE), left (INDUSTRIE), bottom
  (DIENSTLEISTUNG) and right (WOHNBAU); a closed polygon top → right → bottom → left in 0xCC.
- Names: `28ad:0a08(x, y, n, text)` fills (x, y)…(x + 16n − 1, y + 15) with 0x0B and draws the text in 0xBB (glyph top y + 2);
  city (78, 11, n 9), company (246, 30, n 8).
- Size text `DS:0xD36 + 7 · size` (6 characters: LAND, STADT, KLEIN, MITTEL, GROSS) at (88, 33), type text `DS:0xD5A + 12 · type`
  (11 characters: WOHNSTADT, TOURISMUS, GESCHÄFTE, INDUSTRIE, LANDWIRTSCH) at (48, 52), 0xBB on the panel.
- Numbers (`28ad:0150`, count mode, last cell x, glyph-top y): BÜRGER = population × 100 (32-bit product) (128, 73), width 8;
  TUNNELS `0x169C` (128, 92), BRÜCKEN `0x169E` (128, 111), FLUGHAFEN `0x16A0` (128, 130), HÄFEN `0x16A2` (128, 149); BAHNHÖFE
  `0x16A4` (376, 54), ZÜGE `0x16A6` (376, 73), SCHIENEN `0x16A8` (376, 92), BUSSTATIONEN `0x16AA` (376, 111), BUSSE `0x16AC`
  (376, 130), ABSCHNITTE `0x16AE` (376, 149); width 5 each.
- Remake: the name edit is typed in place until the keyboard window 19 exists (`set_name` command, 16 characters); the
  statistics array `DS:0x1678…` lives in `GameState::population_history` (AV `0x0E52`; index 0 = the live population), shifted every 1 April
  ([`economy.md`](economy.md) 7).

## 15. Börse and Bank (events 0x8D, 0x8E) **[new 2026-12-05]** *(code)*

### 15.1 Börse `stock_window` `518d:0278`

1. Day type and office hours only (no bank rate, no event flag): day type ≠ 0 → message (0x20, day type); hour flag
   ≠ 0 → message (0x20, flag + 6), i.e. 7 from 17:00 and 8 before 9:00; nothing else happens *(code)*. The shares
   total `DS:0x1ABE` is read here, before the list recomputes it (the news rule of step 5 compares against it).
2. `STOCK.VOC`; the whole screen (640 × 480) is saved (`winbg_save`, id 0x1800), palette `PLTJ.COL` loaded, picture
   `STOCK.256` drawn opaque at (0, 0) over the whole screen, the palette faded in. *(Remake, wider canvases: the
   640 × 480 screen is drawn in the centred dialog area; `PLTJ.COL` applies only there and to the message box, the
   map screen around it keeps its palette at 50 % brightness, ADR 0007. Modern shows that area **alone**, scaled to
   the window height with black bars left and right (issue #131, `render/focus_view.hpp`): enlarged by the largest
   whole number that fits (nearest neighbour) and stretched the rest of the way with linear filtering (none at an
   exact fit, e.g. ×3 at 1440 lines); the mouse maps back into the area (the bars clamp to its edge) and the
   pointer, drawn in the canvas, scales with it. Message boxes open inside the area at the original's (224, 336)
   with the wait table over its top-left 640 × 400 (`ui::Desktop::screen_area`). Of the other bottom-bar screens
   none is full screen in the original — Umsatz is a bar, Bericht, Filialen, Wachstum and Bank are windows over the
   map screen (sections 11–15.2) — so they keep the map around them. Classic is unchanged.)*
3. Window 81 (company list, 272 × 192) at (32, 100) and window 82 (INFO / trade, 288 × 192) at (304, 100), hit origin
   (32, 176).
4. Event loop (press mode, tables: both windows, base of 82 = 9): each round the scroll bar (`337a:00b4`, `337a:022a`,
   the track is `P` 81) is polled first; a drag on it returns the new top row. Buttons *(code; ids verified: oracle
   hit-table dump)*:

   | Id | Box | Function |
   |---|---|---|
   | 1000 (0x3E8) | ▲ above the list (`A` record) | list up one row (`337a:02b8`) |
   | 1001 | the `C` ▲ at the same place | never reported (1000 is hit first, 4.2) |
   | 1002 | ▼ below the list | list down one row (`337a:02d6`) |
   | 1003…1008 | the six company rows | choose row r: `DS:0x16BA` = r, company `DS:0x16BE` = top + r, mark the row (`1822:1326`), quantity reset, INFO redrawn (`518d:0b5e`) |
   | 1009 KAUF / 1010 VERK | window 82 | mode `DS:0x16BC` = 0 buy / 1 sell (redraws the INFO part, `518d:0cd6` / `0dc0`), marks the button (`1822:1326`) |
   | 1011 ◄ / 1012 ► | next to ANZ. AKTIEN | digit cursor left / right (`1822:30d2` / `1822:3084`) |
   | 1013 ▲ / 1014 ▼ | | digit up / down (`1822:310e` / `1822:3202`), then the price fields are redrawn (`518d:0ec2`) |
   | 1015 `<OK>` | TRANSAKTION OK? | buy `stock_buy` `518d:0f24` or sell `stock_sell` `518d:11ee` by mode |
   | 0x40 | (no box) | `DS:0x16C2` = 8 (meaning open); does not close |
   | 0x1B | Esc / right click | close |

   In sell mode 1011…1014 are refused with message (0x1F, 0x0B) when the chosen company's holding is 0. The quantity
   and the chosen company are kept in `DS:0x16C0` / `0x16C6` / `0x16CA` between visits.
5. Close: `DS:0x16B8` = 0, view bounds, windows 82 and 81 closed, picture fade (`2767:045e(2)`), the saved screen
   restored, the map palette reloaded (`1177:259a`, `1177:1f9a`), then news 0x26 under the condition of 8.4.

The INFO part shows the 13-week chart of the chosen company with series 12 (2.11, 13 bars, labels mode 2) at the
place of `P` 82, BAR (cash), ANZ. AKTIEN (the quantity being edited), WERT, GEBÜHR.

**Content in detail** **[new 2026-12-05, package G8]** *(code; layout checked against the captures)*. Window X, Y =
(32, 100) / (304, 100); "cell" = one 8 × 14 cell of the number font (`28ad:000a` → `2965:42cf`: set glyph pixels are
written as **index 0** whatever foreground the wrapper passes, unset ones in the ground colour; cell code = character
− 0x20; only cell 0x4A is drawn upside down). Every number field is padded with blank cells to its width.

- **Before the windows** (`518d:01c0`): for every company 1…35 with volume ≠ 0, held < outstanding / 2 + 1 and
  outstanding / 2 < volume + held (16-bit sum), an own-text message of the broker (speaker 0x46B = portrait 0x1F,
  variant 1): "EINMALIGE GELEGENHEIT FÜR EIN ÖFFENTLICHES KAUFANGEBOT DER %s -AKTIEN !" (`DS:0x58BB`).
- **Company names**: far pointers `DS:0x762E` + 4 i to the 36 names of `BRAND.DAT` (8 characters each).
- **List** (`518d:088c(X, Y, top)`, rows r = 0…5, row y = Y + 35 + 19 r): name at (X + 32, y) (`2965:1c7d`, 0xBB,
  transparent); ZULET = price `+0` at last cell X + 144, count printer without separators, width 5; VAR. = price −
  last Saturday's price: a blank cell (code 0x45) at X + 200, then for a change ≠ 0 the triangle at (X + 168, y − 2)
  (cell 0x4B rising, 0x4A = the same drawn upside down, falling), then |change| at X + 200, width 4; AKTIEN = holding
  with the grey signed printer (× 10) at X + 256, width 6, or for more than 100 shares holding / 100 the same way, the
  units cell cleared to 0x0F (X + 256…263, y − 2…y + 13) and "K" (`DS:0x5920`) drawn there. Then the recompute of
  `DS:0x1ABE` (32-bit sum of the holdings) and `DS:0x1190` (Σ holding × price), printed grey signed at X + 256,
  Y + 152, width 12 (AKTIEN GESAMT) and at X + 256, Y + 171, width 14 (AKTUELLER WERT); finally the row mark.
  `518d:07b0` (scrolling) first fills the six name boxes (X + 24…X + 103, Y + 32 + 19 r…+ 17) with 0x0B.
- **Marks** `1822:1326(id, ox, oy, table, first, last)` → `1822:1362`: for the table entries first…last (rows 3…8,
  KAUF / VERK 9…10) the chosen box gets 0x0B → 0xCB and text 0xBB → 0xBF, the others 0xCB → 0x0B and 0xBF → 0xBB
  (colour replacement `2965:3918` in the box rectangle; text replacement skipped for flags 0x2001). The left edge is
  raised to the sales-bar clip `DS:0x0E88` / `0x0E86` when that lies inside the box (not reproduced; it never cuts
  these boxes in the captures).
- **Scroll bar** `337a:000e(40, 152, 36, 6, s 11, top)`, drawn by `337a:02fa`: x1 = 40, y1 = 153, x2 = 52, y2 = 223,
  thumb height (y2 − y1) × 6 / 36 = 11; box 0x0F (x1, y1 − 1)…(x2, y2), track grid of series 11 at (40, 152), 0x0B
  lines at y 152 and 224, thumb top t = (y2 − y1) × top / 36 + y1 (at the last page y2 − 11) as a 0xBF box with a 0x90
  outline (x1, t)…(x2, t + 11). The ▲ / ▼ buttons move by one row (`337a:02b8` / `02d6`, no change at the ends);
  holding the button on the track drags the thumb (`337a:00b4`, the top row follows the thumb).
- **INFO** (`518d:0b5e(X, Y)`): name box (X + 80, Y + 11)…(X + 160, Y + 26) filled 0xBF, the name at (X + 88, Y + 13);
  cash `DS:0x1178` white signed at (568, 138), width 14; the buy or sell part; the KAUF / VERK mark; backdrop, grid and
  chart (series 12) of the 13 weekly prices at (X + 12, Y + 34).
- **Buy part** (`518d:0cd6`): when coming from sell mode the sell quantity is stored and the buy one taken back; then
  the quantity **is always set to the company's volume on offer** (`DS:0x1B0A`). **Sell part** (`518d:0dc0(reset)`):
  when coming from buy mode the buy quantity is stored and the sell one taken back; when it is 0 or `reset` it becomes
  the whole holding. Both draw the digit field (`1822:300e`) at last cell (528, 166) with the white signed printer,
  width 7 (buy, maximum 9,999) or 8 (sell, maximum = holding), then WERT = price × quantity at (528, 185) and GEBÜHR =
  WERT / 100 at (528, 204), both width 12 (`518d:0ec2` redraws these two after a digit change). The quantity is a
  share count shown × 10 like money (35 shares = "350").
- **Digit field** (`1822:300e`…`336c`): the cursor index c (0 = units of the share count) may reach the number of
  digits of the maximum − 1 (at most 8); ◄ c + 1, ► c − 1; ▲ / ▼ turn digit c (9 → 0, 0 → 9, no carry, no limit
  check). The cursor is the cell at x = 528 + 8 × (−((c + 1) div 3) − c − 1) (separators skipped), its rectangle
  (x, 163)…(x + 6, 180) with 0xBF replaced by 0xB7 (erased the other way round). Choosing a row or scrolling resets
  all quantities to 0 and redraws INFO (`518d:0278` also erases a cursor at x 504, a harmless slip).
- **Buy** (`518d:0f24`): quantity 0 → message (0x1F + s, 0x59), s = 0 when the share value `DS:0x1190` < 10,000,
  else 1 (`518d:1372`); quantity > volume → "ACHTUNG : UNS WERDEN NUR %ld AKTIEN ANGEBOTEN" (`DS:0x5922`, the volume
  × 10; own text, speaker 0x407 = portrait 0x1F) or, when (volume × 10) mod 65,536 = 0, message (0x1F, 0x0D); cost >
  cash → (0x21, 0x0C); else the trade of [`city-and-market.md`](city-and-market.md) 4.6, the list and the cash
  redrawn (the quantity and WERT stay; **remake fix** `fix.ui.boerse_refresh` on the Patches page (issues #49,
  #100; until #100 the Optionen extra BÖRSE AKTUALISIEREN), `WindowContext::boerse_refresh()` from the game's rules: off
  unless chosen or *ALLES EIN*, never in Classic; with it the buy part is redrawn at once: the quantity is the volume still on offer, WERT / GEBÜHR of it). **Sell** (`518d:11ee`): quantity 0 → (0x1F + s, 0x59); quantity (low 16 bits)
  > holding → (0x1F, 0x5B); else the trade, the quantity set to the remaining holding, list, cash and sell part
  redrawn.
- The globals kept between visits: top row `0x16C0`, row `0x16BA`, mode `0x16BC`, company `0x16BE`, the sell and buy
  quantities `0x16CA` / `0x16C6` (written back on Esc) and the edited quantity `0xAE44`.

Remake (G8, `src/app/src/windows/stock_market.cpp`): commands `stock_open` (step 1 and the recompute) and
`stock_close` (fields `held_at_open`, the news rule, and `trend_key`, event 0x40 seen) keep replays identical; the
trades are `shares_buy` / `shares_sell`. Event 0x40 is reproduced (#225, city-and-market.md 4.4): only an unshifted
`@` key gives it, as on the original. Not reproduced: the palette fade, dragging the scroll thumb, the 16-bit compare of a sell quantity above 65,535; the broker's own texts use the
remake's own-text message box (advisor portrait). The oracle render of windows 81 and 82 (Berlin
snapshot) has the same layout as a capture of the original's Börse (list, scroll track, 13-week chart, INFO fields)
*(verified: oracle + capture)*.

### 15.2 Bank `bank_window` `58ff:0002`

Opening check and `ENTRBANK.VOC` (`58ff:0060`), then window 83 (FÄLLIGE KREDITE: the 5 loan slots with due date,
interest, total; SUMME) at (32, 272) and window 84 (DIESER KREDIT: 1 / 2 / 3 JAHRE, digit cursor arrows, + / −,
KREDIT, ZINSEN, FÄLLIG, MAX. = AKTIVA × 70 %, `<OK>`) at (320, 272), hit origin (32, 192). Button behaviour:
[`economy.md`](economy.md) 9.2–9.3 (ids 0x3E8…0x3EF are window 84's records). Remake: the logic exists
(`GameApp::open_bank`); only the look must change to these two windows.

The interest rate (title line of window 84 and the rate column of window 83) is the number in a grey box and, in the
next 8-pixel cell, the ASC16L glyph of code `e` – the font's small per-cent sign (glyph rows 6..12) – black on the
box *(verified: capture `bottombar/06`, pixel match of the glyph)*.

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
   **Verified in DOSBox (#246, Berlin, track and building tool, vanilla EXE)**: with a map tool open every right-panel
   control reacts and the tool stays open (Esc / a right click on the map still ends it afterwards), except two:
   the **hourglass** (SCHNELLGANG, 0x9C) lights up and nothing happens, and **BMP** lights up with no visible effect
   (no file appeared, also not without a tool). Verified per control: the scroll **pad** (map scrolls), the movement
   index **plus / minus** (x 2, x 3, back), the **satellite map** (the view jumps there) and **bar** (the rows scroll),
   the stage arrows and the **SATELLIT toggle** (the whole screen is drawn again, map and panel resize, the tool window
   is drawn again over it), a **ZÜGE number** (the vehicle's data shows, the view follows it) and the ZÜGE / BUSSE
   tabs, **ANZEIGE** (zoom: window 20; choosing BREIT zooms with the tool open), **180 degrees** (window 21), **EBENE**
   (window 22) and **CODES**: each opens its small window over the map, a right click / Esc closes only that window, the
   tool window is still there. The **dual view** (window 0's upper button starts it, its lower button ends it) and
   the **split** (window 1's upper / lower buttons move the split 352 <-> 320 by 32 pixels) work with the tool open too.
   While a tool is open game time stands still (the clock did not advance between clicks).
   **Remake (#245, #246, Classic and Modern alike)**: while a map tool (a `MapToolWindow`) is open, its poll adds the
   right panels' boxes (window 1's too in the dual view) and the vehicle-number grid, and every decoded panel event
   except the hourglass runs through the panel handler with the tool staying open (`GameApp::tool_panel_accepts`; BMP
   has no panel action and is refused). Pad, movement index, satellite map and bar and a vehicle number only repaint the
   map right of the tool window (`MapToolWindow::panel_event`). The satellite stage, the dual view and the split change the
   screen layout: the tool window and its hint strip are taken off, the event runs, the whole screen is drawn at once
   (`WindowContext::flush_screen_redraw`) and the tool window is drawn over it again. The zoom, 180-degree, level and
   codes windows open over the tool; when they have closed, the next poll repaints the map view and draws the tool
   window again (`dialog_pending_`). The dialog tools (2, 4, 7, 9, 25, 26) keep the right panel closed.
6. The tool's handler (table `2142:064a`, transport.md 3.8.1) gets the event: 0x3E8 / 0x3E9 set the mode byte
   `DS:0x1002 + k` (0 build / place, 1 remove), other ids are the tool's own buttons, 0xA0 is a map click.
**Remake, Modern only (issues #114, #115)**: *BETTER MENUS* (Optionen, `Extras::better_menus`, `WindowContext::better_menus()`):
a tool window that can move (the track, station / bus stop, building, land and demolish tools, windows of 112 x 62..412)
is drawn at x = right edge of the open left menu + 4 instead of 16 (`MapToolWindow::open`, `better_menus_x`): the
edge is the widest open sub-menu picture (MENUC1B / C3B / C4B), else the 32-px panel or SYMBOLLEISTE strip. Every
absolute coordinate of those windows follows the shift (`dx()`). It falls back to the original position (16, 16)
when the window would leave the screen or the map view would keep less than 160 px right of it; the vehicle
placement / purchase, schedule and super-project windows (#143) follow the same rule: they take their origin from
`window_origin(ctx, size)` (size = the A4.FMT window, plus the buy-out panel for the super project) and every
coordinate is relative to it; being wide they mostly fit only on 21:9 (the placement window and the bus purchase also
on 16:9), else they stay at (16, 16). A window beside the
menu polls the menu's cells with its own boxes (`GameWindow::passes_menu_clicks`, `WindowManager::update`): a click
on a menu entry closes the tool window and acts like a click on the map screen (`WindowContext::menu_click`), so a
sub-menu toggle or another tool opens at once. At the original position the menu is covered and not polled.
**Map pick area** *(issue #222)*: the original picks and draws the map only right of the tool window's right edge
(step 1 recomputes the view bounds with that edge as the left one), so the cells below the window cannot be built on;
Classic keeps this. Modern picks the whole map view right of the left menu except what the tool's own pictures cover
(the window and the Ctrl / Shift hint strip under it, 16.9): hit area = drawn area. The map's hit boxes are that area
cut into rectangles (`MapToolWindow::pick_rects`, `subtract_rect`), the cursor cell, the outline, the land rectangle
and the repaint after a build follow it, and the ghost leaves out the window and the strip. Drag lines keep their
rules (they follow the mouse over the whole view). *Variant key*: R /
Shift+R (code 'r' / 'R' of the poll; free in the original) step the selection of the open building, station and bus
stop tool through its icons (forward / backward, wrapping); the green mark moves and the ghost updates at once.
7. Esc (0x1B, also a right click) ends the session: cursor erased, tools 1 / 6 apply the reversal marks (`42b4:07e2`),
   window k + 30 closed (`1822:11fe`), the right panel redrawn (`3df6:04ee`), event cleared.

### 16.2 Tool windows (layout from `A4.FMT`) *(data; behaviour: code, transport.md)*

| k | Window | Title | Buttons / content | Commands (src/sim) |
|---|---|---|---|---|
| 0 | 30 | GLEIS | VERLEGEN / ENTFERNEN; 5 `I` icons = straight drag + 4 slope variants (`DS:0x107A`) | `track_drag` (tool 0), `track_slope` |
| 1 | 31 | INVENTAR | EINRICHTEN / ENTFERNEN; train number grid (`P` 0, 0x132…), `P` 6 / 7, fee box `E` | `vehicle_place`, `vehicle_remove`, `vehicle_reverse` |
| 2 | 32 | ZUGAUSWAHL | KAUF / VERK; slot grid `P` 0; model grid of **three passenger columns** (x 95 / 215 / 360 at 640x480; 42 entries, the third column = catalogue models 21-30 = entries 33-42, rows y 59 + 19 n; all available from the start, no year gating *(verified: capture, game years 1, 10, 40)*); model tabs `P` 10 / 11 / 12 (0x1C8…); WAGENANZAHL 2…5; TECHNISCHE ANGABEN (KAPAZITÄT, GRUNDTARIF); OK | `vehicle_buy`, `vehicle_sell` |
| 3 | 33 | BAHNHOF | EINRICHTEN / ENTFERNEN; 8 `I` icons = type T 0…7 (`DS:0x108A`) | `station_tool` |
| 4 | 34 | ZUG-FAHRPLAN | train grid `P` 2, stop list, hour grid, DURCH / NACH / UMKEHR / AB, SETZEN / ALLE SET, SPEZIAL (window 28), VERLÄNGERN, LÖSCHEN, BAHNHOF statistics | `schedule_stop`, `schedule_months`, `vehicle_rename`; `freight_stop` (remake, 16.4.2) |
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
| 27 | – | ABREISSEN / DEMOLISH (remake, Modern only, 16.7) | title and price box only (the remake's own window) | `building_demolish` |

`I` records draw the variant pictures (2.10) and register a hit box; the `P` widgets 0–13 are the number grids and
model lists of 2.9; the tool windows' dynamic parts come from their window hooks (2.8).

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
- the second pair is the **cursor snap** (below): a copy of (h, w), forced to (1, 1) for tool 0, 3, 5, 10, 18, 22,
  23, tool 11 variant 3, tool 14 variants 2…4 and tool 15 variants 0…3.

**Cursor snap** *(code; verified 2026-12-07, headless DOSBox, Berlin, VERGNÜGUNG 2 × 2: the XOR outline stays on one
cell for every mouse cell of a 2 × 2 block)* **[new 2026-12-07, #118 / #139]**: `tool_cursor_draw` (`1e54:0818`, args
w, h, su, sv, shape) turns the mouse screen cell (x, ys) (absolute, `1e19:0856` adds the camera) into diagonal
coordinates u = x + ys − ys/2, v = ys − u (`1e54:063a`, the coordinates of the map view's multi-cell pieces, maps.md),
rounds u down to a multiple of su and v to a multiple of sv (`idiv`, so negative v rounds toward zero), converts back
(`1e54:0660`: ys = u + v, x = u − (ys − ys/2)) and stores that cell in `6a1a:76D4` / `76CE`; the hover, the outline, the
building tool's validation and its click all use it. With the size table's pair (first, second) of the tool and variant,
su = second and sv = first; for the class-0 buildings (every cell the id, drawn piece by position) that is (rows, cells)
of their footprint (transport.md 3.8.5a), so a building always starts on its first piece and is drawn whole. The remake
snaps in the building tool window and in the map editor's building brush (`sim::city::cursor_snap` / `snap_cursor`);
without the snap the pieces came out cyclically shifted, the ghost changed from cell to cell and gaps showed the black
background (#118, #139). The snap moves the building, it never refuses a mouse cell (transport.md 3.8.5a, #195). With
the Modern switch `tweak.free_building_placement` (Spielregeln, BAU group: "GEBÄUDE FREI SETZEN" / "PLACE BUILDINGS
FREELY") the building tools keep the mouse cell for these buildings and the remove mode moves to the anchor of the
building under the cursor (`sim::city::tool_cursor`, transport.md 3.8.5a′); the editor's brush keeps the snap.

A drag tool keeps the start cell while the button is held and the handler extends the line (transport.md 3.8.2). The
tool window's `E` box shows the price; the station tool's status line shows its validation code (transport.md 3.8.4b).
**Remake extra station rails** (issue #116, Modern only; `extras.station_rails`, row BAHNHOF MIT GLEISEN / STATION WITH RAILS in
the SPIELREGELN construction group of #101, stored under `"rule_extras"`): the station tool's build command carries `rails = 1`, so over a site without its five straight rails the
price field shows rails plus station, the ghost both, and one click builds both as one change; a refused part
refuses the whole (transport.md 3.8.4d). Off and in a Classic run: the original's dash and silent click.
**Window hook of the track tools** `454e:21c2` *(code)*: `5c31:D77E` = mode byte, `5c31:DE6A` = the slope variant
(tools 0 / 5), then the button marks `1822:1362(id, 0, 0, table, first, last)` over the entries first…last of the
tool's hit table: the entry with that id gets 0x0B → 0xCB (grey → green) and 0xBB → 0xBF (text black → white), every
other one the reverse (2965:3918 replaces one colour inside the box). Marked: the mode buttons (entries 0–1, id 0x3E8 +
mode), the tunnel / bridge icons (entries 2–3, 0x3EA + `DS:0x107E` / `0x1080`), the rail / road icons (entries 2–6,
0x3EA + variant). So the selected `I` picture shows its grey ground green, as in the capture of the GLEIS window. Then
`454e:22f8(…, 1)`: for a straight variant this prints nothing (the price field stays empty until a preview). The price
is printed by `number_print` in the white-box form, y from the word table `DS:0x101E + 2k` (filled at run time), the
value 0 printed as a dash in the last cell *(code `454e:22f8`; verified in DOSBox, BERLIN, GLEIS and BRÜCKE, #194)*:

- **Straight drags** (rail and road straight, tunnel, bridge, S-Bahn): **11 cells, last cell x 0x6C (108)**, digits
  4 px below the box top (window at (16, 16): rows 362..374 for windows 30 / 35, 218..230 for the bridge window 51).
  The field stays **empty while hovering** (the move events print nothing) until the first click on the map; every
  click calls `22f8(0, 0, 0, 0, 0, 0)` before and after the drag handler `0006` (`454e:1262`), which prints the dash in
  that last cell (ink x 108..114, the row 10 px below the box top), and the preview `184a` prints the line's price
  (cost + land of all s + 1 cells, also for the start cell alone: "50" for one GLEIS cell on BERLIN). So after any line
  the field shows `-` until the next click, the old price fully covered.
- **Slopes**: **10 cells, last cell x 0x68 (104)**, for the price and for the dash (no valid slope, the pointer off the
  map; captures catalog/track 01..10). The field is not cleared right of the 10 cells: after a straight drag's dash at
  108 a slope variant shows `-` at 104 with the right part of the old dash still at 112..114 (DOSBox) - an original
  quirk the remake reproduces by drawing the same cells. A slope variant does **not** show the slope price of the
  ground level when the window opens (**[changed 2026-12-06]**): it shows the dash until a valid slope preview prints
  its price.

The remake drew the straight tools' dash in the slopes' cells (x 104, 10 cells) and while hovering; next to the units
cell of a previous price (108..115) that left "-)" (#194, fixed).

**Outline pixels** (`1e54:09c4` → `1e54:0c40`) *(code; verified: the hotel cursor of capture tools/19 pixel for
pixel)*: one diamond around the w × h footprint with the cell's screen position (x, y): A = (x + 16, y − 1),
B = (x + 15 − 16 w, y + 8 w − 1), C = (B.x + 16 h, B.y + 8 h), D = (x + 16 h + 15, y + 8 h − 1), i.e. one pixel above /
left of the cells' outer corners; the lines A–B, B–C, C–D, D–A by `2965:3c8f` in **colour 2, mode 8 = XOR**, each line
on its own (Bresenham), so a corner pixel that two lines share is XORed twice and keeps its colour. XOR 2 turns the map
pixels into their palette neighbours: a thin dark outline on the grey roads. Drawing it again erases it. The shape word
adds lines in colours 7 / 0x0C (slopes, station sides; not in the remake yet). At zoom 2 the corners are halved about
the view origin. Remake: `MapToolWindow::cell_pixels`. The slope footprint is shown, a straight variant shows no cursor
before the press (capture tools/01; *verified 2026-12-06, headless DOSBox, Berlin: rail, S-Bahn and tunnel tools show
only the mouse arrow while hovering*; the remake's BAUVORSCHAU shows the start piece there, see
[`../design/ghost-preview.md`](../design/ghost-preview.md)). Open: the y table `DS:0x101E` and the status texts per code.
**[new 2026-12-06] Drag previews are lines, not cell outlines** *(code; verified in DOSBox, COMO: a screen-horizontal
and a diagonal rail drag, a land rectangle, XOR value read back through the palette)*. Screen position of a cell
(`1e54:05d4`): x = (cx − vx)·32 + (cy & 1)·16 + 32 − 16, y = (cy − vy − 1)·8 + 16 (the diamond's top corner is
(x + 16, y)).

- Straight drags (`454e:184a`, called with the start and end map cells (x, ys + 2L) and L whenever the end changes;
  the old line is XORed away first): e = (16 / z)(L − 1) + 8 / z (so the line lies on the drag's cells); index i =
  s(sx − ex) + 3 s(sy − ey) with s(v) = (v ≥ 0) + (v > 0), word table `DS:0x4BD2` = 1, 0, 7, 2, −1, 6, 3, 4, 5 → entry
  of `DS:0x4BE4` (a, b, c, d) = (−2, 0, 2, 0), (−1, 1, 1, −1), (0, −2, 0, 2), (−1, −1, 1, 1), repeated (entry −1 for
  start = end reads 6, 3, 4, 5), each × f / z with f = 3 for the road tool 5, else 1. If a = c one line (sx + 16,
  sy − e) – (ex + 16, ey − e), else two: offset (a, b) and offset (c, d). Colour 0x0F, mode 8. At zoom 2 the points
  are (p − 32) / 2 + 32 − 8 and (p − 16) / 2 + 16 first. Capture: a horizontal drag is one line through the cells'
  centres, a diagonal one two parallel lines 6 pixels apart. **Tunnel tool** (tool 20) *(code; verified in DOSBox
  2026-12-06, SEATTLE, tunnel view level 2: three cursor ends on one axis, two on each side of the start, drew the
  same line and price, reaching far past both ends of the drag)*: before the line, `184a` walks from the start cell in
  d and in d + 4 like the tunnel extent (transport.md 3.8.2: the cell itself first, all four corners ≤ 4L ends a walk,
  at most 32 steps, a step leaving 8…120 gives up) and draws from the end in d to the end in d + 4 (the order decides
  the Bresenham pixels: the two directions of one axis differ in about half the pixels). A walk that gives up still
  draws to where it stopped and sets the refusal flag `DS:0xD77A` (the drag is refused when it ends); d = −1 draws
  nothing. Remake: `sim::transport::tunnel_preview` (`track_tools.cpp`), nothing when the start checks refuse or the
  view is above ground. With the Modern rule switch `tweak.flexible_tunnels` (#202, transport.md 3.8.2 "Flexible
  tunnels") the tool also works in the view above ground (the sim finds the level under the press), the walks start
  where the drag line enters the terrain, and a line that never enters is drawn along the drag itself (refused).
  **Hover axis (Modern, #360)**: before the press the start ghost of the tunnel tool (and the bridge tools) takes the
  axis whose line the build accepts from the cell under the pointer (same check as the drag; both senses; the last used
  axis first, so it only changes when that one is refused). R / Shift+R (`tool_variant`, rebindable) turns the preview
  axis by hand (axis tools: 1 <-> 3; rail bridge: through the four directions); the choice holds while the pointer stays
  on that cell and until the variant button or the tool changes. A press after R fixes the drag to the chosen axis (the sense
  follows the pointer); after the automatic pick the drag follows the pointer as before. Classic keeps the last drag's axis, R does nothing.
  **Tunnel picture (Modern, #360)**: in the TUNNEL window the selected variant's picture (the icon box of entries 2-3) is drawn
  horizontally mirrored while the preview axis is not the picture's own (axis 1), so it shows the direction the tunnel
  will be built; it follows R and the automatic pick at once and returns to normal on axis 1, on the variant button and
  in remove mode. Tunnel only (the bridge pictures stay); Classic never mirrors.
  **Clip and picking of the drag lines** *(verified in DOSBox 2026-12-06, BERLIN, track tool, headless; #61)*: the line is
clipped to the whole map view (Classic x 32...479, y 16...448: the first and last pixel rows were drawn), **not** to
the part right of the tool window: a cursor at x 100 over the window (edge x 128) drew the line to the end cell's
centre at x 112, 16 pixels inside the window; cursors at x 70 / 40 gave 80 / 48; over the left tab strip (x 8, 20) the line
stopped at x 32; a cursor over the right panel (x 560) drew to x 479, at y 8 / 462 the lines ran to y 16 / 448. So while a
drag is on, the end cell comes from the cursor wherever it is (under the window and the side panels too). A button
release over the window or a panel does not end the drag (the line and price stay; the next click ends it, as
after a click). Same for every tool of 454e:184a (track, road, tunnel, bridge); the **land rectangle** is different:
with the cursor under the window the price was shown but no line was drawn inside the window (clipped there as stated
below), and its picking under the window is not remade yet. Remake: `MapToolWindow::view_clip` (drag lines) vs
`map_clip` (the rest), `drag_follows_mouse()`.
- Land rectangle (`2282:2f5e` loop, `2282:2b6a`): the four corner cells (start, end and the two others of the diagonal
  rectangle, all within 0…127, else nothing) at (x + 16, y); the topmost becomes the top, the lowest of the rest + 16
  rows the bottom, of the remaining two the right one + (16, 8) and the left one + (−16, 8); lines top–right,
  top–left, bottom–right, bottom–left in colour 0x0F, mode 8, clipped to the active window (`3df6:1ef0` bounds); zoom
  2 halves the points about (32, 16). So one diamond around the rectangle, one pixel lower / right than the cursor
  outline. The 1 × 1 cursor outline (XOR 2) is gone while the rectangle follows the mouse.

**Building and land tools, hooks and hit ids** *(code: `1822:0d9a` -> `2282:1618`, `2282:166e`, `2282:1916`, `2282:361e`; hit ids by record order, 2.4)*:
window 48 has the hits C 1000 / 1001 (BAUEN / ENTFERNEN), M 1002...1006 (the five tower rows), b 1007...1011 (the figure
beside each row), C 1012...1014 (MITTEL / HOCH / GROSS = 0x3F4 + group). Hook of tools 10...19: the mode marks (entries
0-1), tools 10...17 the variant icon (entries 2...count + 1, id 0x3EA + `DS:0x103C + 2k`), tool 18 the group mark
(entries 12...14) and per row i the storeys word x 4 (`DS:0x0FE2 + 2 (5 G + i)`, y 0x77 + 0x2F i) over the
limit byte x 4 (`DS:0x01FE + 9 (2 + 5 G + i) + 0`, y 0x89 + 0x2F i), each by `28ad:066e(value, 0x70, y, 0xBB, 5, 0,
width 2, suffix 'E')`: the suffix maps to glyph 0x40 (an empty ASC16L cell) drawn opaque at x 0x70, then the number in
mode 1 (ASC16L, 14 rows, black 0xBB on 0x0B, blank cells up to 2) with its last cell at 0x68; the fraction rule between
the two numbers is part of the window and stays *(code; verified: all 15 office entries of the catalogue captures,
pixel for pixel)*. The variant words `DS:0x103C + 2k` (k = 10…19) and the group `DS:0x0FDC` are game state (AV.DAT
0x0106…0x0119 and 0x00C8): a fresh COMO game starts with HOTEL on MOTEL 1 (6) and BÜROHAUS on row 4 (3) *(verified
in the original, 2026-12-06; COMO's AV holds 0, 0, 6, 2, 0, 0, 0, 2, 3, 0 and group 0)*; **[changed 2026-12-06]** the
remake reads them when a game starts or loads and writes them into the save (`GameSession::tool_choices`; a value
beyond a tool's pictures reads as 0); `2282:361e` draws the row pictures when the group
changed (`DS:0x382E`). Window 49 prints the four counts of `1177:3630` at x 0x70, y 0x37 + 19 i
(EIGEN, OFFEN, HUEGEL, AGRAR; `sim::city::land_overview`, the category survives cells that fit no test, *quirk*;
HUEGEL is 0 in scenario 5 – the same routine as the Filialen LAND panel, `land_counts`).
The price box shows "-" for a refused cell (captures tools/12, 17, 21), and also while the cursor is off the map,
e.g. right after BAHNHOF / HALTESTELLE opened over the sub-menu (capture tools/04). **Land tool hover** *(verified in
the original, 2026-12-06, eight cells of a fresh COMO game)*: before a press the box shows the building tools' preview
(`2282:04d6` → `2282:17a6`): 4 × `land_price(x, y, 1, 1)` of the cursor cell (12,000 where the click books 7,500 =
2 × land_price × 5/4) at the ground pick l of `1f6e:07e8`, i.e. 4 × land_price(x, ys + 2 l, 1, 1), and `-` where
that pick fails (not `0`). **[changed 2026-12-06]** *(verified in the original: 35 cells of a COMO lake shore, 34 equal
to `land_buy`'s refusals; the one difference is land the player owns, which shows its price – 8,000 on a cell just
bought – while a click there buys nothing)*: water fails the pick and shows `-`; owned land shows a price.
**[changed 2026-12-07, #189]** *(verified in the original, Berlin: hover 12,000 on free soil, a field and owned land,
where two clicks book 7,500, 7,500 and nothing; `-` on a road the clicks buy for 1,250, on a town house and on water,
where they buy nothing; a dragged rectangle shows exactly its booking, 60,000 = 60,000)*: a road fails the hover
although the click buys it, so the hover also runs the building tools' single-cell test `cell_free(x, y, l, 1, 1,
0x101)` (flag 1 refuses a track piece; the click's walk uses flag 0) – *the exact routine is a hypothesis fitted to
these cases*. `sim::city::land_hover_price` (KAUF mode; VERK keeps the click's price). **Remake, Modern only:** the
hover shows what a click on that cell books (the 1 × 1 rectangle's check, `-` where it books nothing), so the box
never shows a price for owned land; Classic keeps the original's preview. **Price display** *(verified: captures)*: a
building tool's price box is filled only while the cursor is over a map tile where the item fits; "-" = refused there;
the hover price is the 3.8.5c price of every cell that passes the validation, also where the click itself would stop
at the cash, the catalogue or the materials (capture `tools/19`: 3,612,000 next to a cell whose click lacks
materials; issue #53). Cells: the last one at x 111 (digits end at x 115, the dash covers 111..117), the cells' top at
the price box's top + 3 in the building windows (captures `tools/17`, `19`, `25`) and + 2 in the land tool's window 49
(capture `tools/26`). **Catalogue hover (#88, checked 2026-12-06)** *(captures catalog/buildings, pointer at (200, 60))*: the
original prices 45 of 61 catalogue pictures there because the catalogue session's map was scrolled to open land,
different from the UI captures' view (catalog/buildings/01 differs from tools/17 on 65,000 of 70,000 pixels in the map
area); the remake's COMO test save has a built-up cell under that pointer, so `cell_free` correctly refuses (-4) and the
dash stays. Not a rule difference: the same buildings at a free cell match the captures (`tools/19`..`25`);
empty = no price before placing (track, road, tunnel, bridge, S-Bahn show it only while laying; the field is empty until the first click and shows the dash after a line, the slope variants the dash without a valid slope, see the track tools' hook above). The vehicle buy windows
(ZUGAUSWAHL, BUSAUSWAHL) show picture, name, class, KAPAZITÄT, GRUNDTARIF and the price for the chosen WAGENANZAHL, but
**no speed and no running cost** (those appear only in the vehicle panel after purchase: TYP, KM/H, KOST). Remake (G2c, `src/app/src/tools/building_tools.cpp`,
`land_tool.cpp`): footprint outline from the footprint byte (rows in direction 5, cells in direction 3; ski slope 3-5-7 /
5-3-1; water projects 2 x 2, 4 x 4, 3 x 3), price from the command check, placement on the press, the land rectangle like
the drags (press = start, release or next click = end). *Hypotheses:* a click on a row's figure selects the row and steps
its storeys word up to the limit then back to 1; the row pictures and the I icons are drawn (2.10); the price of a purchase the cash cannot pay shows "-" because the check carries no amount for it.
**Remake extras on the building tools (#78, off in the vanilla reference).** With BAUVORSCHAU the cursor shows the
building's own sprite at its real footprint (normal where it fits, red where refused; on an occupied site – a town
building, a landmark, a station – as if the site were clear, `sim::city::building_sketch`), see
[`../design/ghost-preview.md`](../design/ghost-preview.md). With *Überbauen (Shift)* on and Shift held the price box
shows the `building_replace` total (building + land + purchase + removal of the replaced buildings,
[`transport.md`](transport.md) 3.8.5g; a multi-cell town building touched by the new one is bought whole, P1b, and the
ghost shows all its cells cleared, also the red one of a cash refusal), also when the cash cannot pay it; Shift down / up re-checks the cursor cell
without a mouse move. Without the extras the hover is the original's: outline, the build price where the item fits,
"-" elsewhere.

### 16.4 Vehicle tools (1, 2, 6, 7) and schedules (4, 9) *(code; data: transport.md 6.1, 6.2, 4.6, 4.10)*

**Modern extras (#214):** the purchase window opens (in KAUF mode) with the first free slot of its kind preselected (trains 1-30 and buses 31-50 are counted separately; slots 1-3 used: 4, a gap at 2: 2; all used: the original's choice stays); the placement window (in EINRICHTEN mode) opens with the first vehicle that is bought but not yet on the map, none keeps the original's choice. Classic is unchanged.

**Modern extras (#215):** with the placement window open, Ctrl + left click on a vehicle on the map issues the remove mode's `vehicle_remove` (same rules, fee and refund, the fee being that of the selected slot, quirk 10); with Ctrl held the cars under the cursor get the green remove marker of #196. Without Ctrl a click works as before; Classic is unchanged.

Purchase (32 / 37): slot grid → slot, model grid / tabs → model, WAGENANZAHL 2…5, KAUF / VERK mode, OK → buy or sell
(prices and messages: transport.md 6.1). Placement (31 / 36): slot grid → selected vehicle, EINRICHTEN / ENTFERNEN
mode, the fee box shows `vehicle_place_fee` / 4; a map click places or removes (6.2). Schedules (34 / 39, `36bd:0178` /
`36bd:1afe`; the two windows have the same layout and ids):

**Button map** *(code; ids and boxes verified: oracle hit-table dump of windows 34 and 39)*. The first table entry is
the vehicle grid of `P` 2 / 3, so the boxes start at 1001 (2.4). "Selected stop" = scroll top `DS:0x109C` + selected
row `DS:0x10A2`; the stop list is the 6-byte table `5c31:DDBE` that the route trace builds from a dry run of the
vehicle ([`transport.md`](transport.md) 4.10), 0xFF marks an empty row.

| Id | Box (window-relative) | Function |
|---|---|---|
| 0x132… | grid 10 × 3 at (8, 54) | choose the vehicle (marked, window content redrawn) |
| 0x100…0x107 | stop list, 8 rows of 280 × 18 at (40, 205) (window hook, 2.8) | choose the row → `DS:0x10A2` |
| 0x3E9 (1001) | name field (106, 106) 198 × 20 | rename the vehicle: `text_input` at (120, 143), 17 characters into AT 0x2E (command `vehicle_rename`) |
| 0x3EA (1002) | SPEZIAL (217, 36) | window 28 (`36bd:36a2`): 12 month toggles FÄHRT / NICHT → `schedule_months` |
| 0x3EB (1003) | the labelled SPEZIAL box at the same place | never reported (1002 is hit first); its handler `36bd:0981` is dead code |
| 0x3EC (1004) | VERLÄNGERN (217, 78) | insert an empty row (byte 0 = 0xFF, bytes 1..5 kept) at the selected row; the rows from there move down one (only while the last index `DS:0x46F2` is below 27 and the selected row is not empty); no sim change until the next edit |
| 0x3ED (1005) | LÖSCHEN (217, 58) | delete the selected row (the following ones move up; `DS:0x46F2` − 1), then the router for the row (transport.md 4.10) |
| 0x3EE…0x3F1 (1006–1009) | DURCH, NACH (→), UMKEHR (↩), AB (★) at (164 / 187 / 206 / 231, 149) | set the selected row's action 0…3 (`36bd:301a`, then `36bd:318a` writes the station's bits) |
| 0x3FA (1018) | 1 STUNDE (259, 133) | action 4 for the selected row |
| 0x3F2 (1010) | SETZEN (259, 157) | departure time for the selected row: window 23 chooser (`36bd:0004`, returns 100 for cancel); writes record byte +3, sets flag bit 0 and clears bit 1 of byte +1 |
| 0x3F3 (1011) | ALLE SET (259, 169) | the same time for every row from the first visible row to the first empty row |
| 0x3F4 (1012) / 0x3F6 (1014) | ▲ (8, 188) / ▼ (8, 320) | scroll the stop list (`337a:02b8` / `02d6`); 0x3F5 is shadowed by 0x3F4; the track between them is `P` 79 and can be dragged |
| 0x3F7 (1015) | `M` box over the BAHNHOF name (391, 9) | no handler |
| 0x3F8 / 0x3F9 (1016 / 1017) | + / − next to BSTG (139, 138 / 159) | platform of the selected row up / down to the next platform with track (`34c3:1ab0`), then the router (in window 39 without hover; the remake ignores them for buses) |
| — | route map (0x148, 0xEB) 255 × 121 | a click picks the nearest station (`36bd:28de`) for the selected row, then the router (remake: hit id 0x7E00) |
| 0x1B | Esc / right click | close |

The statistics part (BAHNHOF name, PASSAGIERE / FRACHT PRO MONAT, UMSATZRANG, chart) shows the selected stop's
station. The rows, the edits and the router are in transport.md 4.10; every button is the command `schedule_stop`
(`schedule_months` for SPEZIAL), with the rows VERLÄNGERN inserted since the last rebuild in its `extend` field.

**Remake (G3, 2026-12-05; positions from the code 2026-12-06)** *(look: captures tools/02, 03, 05, 07, 08 and a
fresh-game ZUG-FAHRPLAN of the original, pixel for pixel but the cursor; behaviour: tests)*.
`src/app/src/tools/vehicle_tools.cpp`, `schedule_tools.cpp`, `vehicle_ui.*`.

- **Opening** (ui_get_event `2965:01e0`, events 0x104 / 0x109, while `DS:0x46FE` ≠ 0, i.e. outside windows 23 / 28):
  the slot `DS:0x109E` (trains) / `DS:0x10A6` (buses, + 30) is set to the **first** bought vehicle whose head car
  stands at x and y 1…124, every time; the right panel's choice plays no part. Without one the event is dropped
  and nothing opens. A grid click (`36bd:082a`) takes a slot only under the same test *(code; verified: the original
  opens on TRAIN 01 in a fresh COMO game and on TRAIN 02 when train 1 has left the map)*. A train **waiting outside
  the map** behind a portal (transport.md 4.5) has its cars on the portal cell in the edge band (x or y 0 / 126 /
  127), so it fails the test: the window skips it, a click on its number does nothing, **no message** *(verified:
  headless DOSBox 2026-12-07, COMO, train 1 held behind the east portal at (126, 54): the window opened on TRAIN 02,
  the click on 1 changed nothing, `DS:0x109E` stayed 1)*. A portal at x or y 1 passes the test (quirk, *code*;
  kept in Classic).
- **Modern (#192): trains outside the map.** The test becomes "bought and on the map" (record bit 0), so the window
  opens on such a train and its number can be chosen; every button works as usual (the stop list is the Modern route
  trace, which steps the train out of its wait from the portal, transport.md 4.10, and the edits are the station records' schedule bits, so they apply when the
  train comes back). While it waits outside (flag bit 3), a note bar sits at the top of the network map: white
  (0xBF) with a 0x0B outline, 20 high, 8 · letters + 8 wide, centred over the 255-pixel map, the text (remake texts
  `train_outside` / `bus_outside`: ZUG AUSSERHALB DER KARTE / TRAIN OUTSIDE THE MAP, BUS …) in ASC16L black from
  (+4, +3), cut to 30 letters. Nothing in the window uses the vehicle's position (the pictures show the stops'
  stations), so no button needs disabling; the right panel's follow skips such a vehicle (10). Classic: unchanged.
- Number grid `P` 0–3: title box columns × 20 − 1 by 20 (0x0B outline, 0xBF fill), title and dashes as in section 10.
- **Vehicle part** (`36bd:11c8`): load box `1822:1df0(model, 33, 122)` = box (x, y + 2)–(x + 80, y + 17) in 0xBF and
  the class title of `DS:0x0BB8` (PASSAGIERE 1…30, S-BAHN 31…32, GÜTER 33…42, BUS 43…52, `----------` for an empty
  slot) in 0x0B from x, glyph rows y + 4; the name `28ad:0a08` at (136, 126); `1822:2026(0, 24, 126, slot, 0x0D, 3)`:
  labels at x 23, rows from y 146, pitch 19, over the rules of `P` 6 (`1822:1e9c`: three lines x + 1…x + 0x61 at
  y + 19 / 38 / 57 in 0x0B). Window 31 / 36 (`42b4:0a26`): load box at (31, 173), info kinds 0 / 1 at (24, 177) and
  (24, 234), i.e. labels at x 23, rows from 197 and 254, over `P` 7 (`1822:1ee2`, the steps of the load / KOST /
  ERTRAG block); the fee by `number_print` with its last cell at x 104, y 402.
- **Rows** (`36bd:12ac`, row r at y = 205 + 19 r): the five cells in 0x0B, an **empty row in 0x0F with a 0x0B
  outline**; name (`28ad:0a08`, only its first **12** characters, verified in DOSBox, issue #165) at x 48, platform
  (mode 1, 1 cell) at x 160, the times and `1ST` from x 200 / 264, all glyph rows from y + 3; the action pictogram
  (two `2965:418f` glyphs `DS:0x4748`[flags] · 2 + 0x5E / 0x5F at x 174 /
  182), the small marks `r` = **AV** after the arrival (x 242) and `t` = **DP** after the departure (x 306), from y + 1.
  A DURCH row shows one pass mark `q` at x 179 instead of the pictogram and `qq qq` (`28ad:046c`, y + 1) in both time
  cells. Then `1822:1326` marks the selected row.
- **Scroll bar** (`337a:000e(24, 224, last index, 8, 9, top)` and `337a:02fa`): track x 24…36, y 225…335 in 0x0F with
  the `P` 79 dots (series 9), rules above and below in 0x0B; thumb (`DS:0xAD1E` = 110 · 8 / last index high) in 0xBF
  with a 0x90 outline at y = 335 − h when last − top = 8, else 225 + 110 · top / last.
- **Statistics** (`36bd:1748`): name box (415, 27)–(575, 42) in 0xBF, the name from (415, 29); passengers and freight
  by `28ad:00e6` (grey, units cell: **stat × 10** for both, 10 cells), the rank by `28ad:066e` (mode 1, 5 cells), last
  cells at x 568, rows y 53 / 72 / 91 (buses: passengers 53, rank 72). For an empty row only the pictures change; the
  name and the numbers stay.
- The stop list is the route trace (`transport::stop_list`); at the same game time the remake's list equals the
  original's (fresh COMO game, 00:20…02:40); the capture tools/05 differs only by the state of its pinned clock.
  A click on the route map picks a station (`36bd:28de`).
- **Window 23 FAHRPLAN** (`36bd:0004`, SETZEN / ALLE SET) *(code; verified: headless DOSBox capture 2026-12-06, COMO,
  TRAIN 02)*: `A4.FMT` window 23 (360 × 120: title bar `D` (8, 11) 346 × 13 with FAHRPLAN in font 1) at **(232, 74)**,
  then `36bd:00c2` prints the hours from the template `00:00` (`DS:0x4722`) as `HH:00`, hour h = 6 j + i, at
  (X + 16 + 58 i, Y + 31 + 20 j) by `2965:1c7d` (ASC16L, 0xBB, transparent; glyph rows from y + 2). No cell boxes. The
  hit table `DS:0x470C` is one grid: kind 10, 6 × 4 cells of 56 × 18, gaps 2 / 2, from (8, 30), flags 0x0B, so the
  hover inverts the cell (style 0, 2.6; capture: the 10:00 cell (472, 124)–(527, 141)). The event's low byte is the
  hour; Esc / right click (`DS:0x0DBE` = 2) returns 100 = no change.
- **Window 28 SPEZIAL** (`36bd:36a2`) *(code; verified: captures 2026-12-06)*: `A4.FMT` window 28 at **(232, 74)**
  (304 × 64; background saved and restored by `2965:2f3a` / `331c`): title `d` SPEZIAL, the legend boxes FÄHRT
  (green) / NICHT (grey), and twelve `C` boxes (8 + 24 m, 34) 25 × 19 labelled **1…12** in the small font (the file's
  `0` records: the month buttons carry numbers, not month names). The routine copies the mask (AT 0x23) into 12 bytes,
  then recolours (`1822:1326` with the range m…m) each running month (bit 0) as chosen: 0x0B → 0xCB, 0xBB → 0xBF. A
  click toggles the byte and recolours only that button: chosen when it runs again, else with id 999 (back to 0x0B /
  0xBB). Neighbouring boxes share a column, so after a click the shared column shows the clicked button's colour,
  while a fresh opening leaves it in the colour of the left neighbour's pass (capture: month 3 off, column x 288 grey
  after the click, green after reopening). Only Esc / right click closes; then the 12 bytes become the new mask (bits
  12–15 cleared) for `schedule_months`. The remake issues `schedule_months` on every click (same end state).
- BUSAUSWAHL `KAUF<OK>` / `VERK<OK>` starts at x 148 (captures tools/08, catalog/buses; box x 133..231): centred in
  a box 4 px narrower than the record (**[changed 2026-12-06]**, #90; ZUGAUSWAHL centres in the full width, ink from
  x 454). The model hover boxes are 135 / 135 / 134 wide in the three passenger columns and 123 / 122 in the freight
  rows (the `e` frame table of the remake draws the same rectangles as the capture).
- Purchase windows 32 / 37: price box last cell at box x + 83, glyph rows y + 3; TECHNISCHE ANGABEN name and type at
  y 302, KAPAZITÄT and GRUNDTARIF values at 321 / 340 (2 below the `e` records' text) *(captures tools/03, 08)*.

The pictures follow 16.4.1 (the station picture without the original's rest delay). The click level of the placement tool is the highest level with a track piece at (x, ys + 2L), else the
ground level.

#### 16.4.1 Pictures of the vehicle and schedule windows **[new 2026-12-05]** *(code; pixels verified against the captures tools/03, 05, 08)*

All positions on the screen, with the window at (16, 16).

**Model pictures (`P` 10–13, `33d2:05a0(k, x, y)`).** The widget puts the digit k + 1 into the name template
`SYARYO?` (DS:0x46E0; the loader adds the extension), loads that picture and draws it whole and opaque at
(X + x, Y + y), the `P` record's position. The four sheets are the model lists themselves, backgrounds included:

| `P` | Picture | Size | Record in 32 / 37 | Shows |
|---|---|---|---|---|
| 10 | `SYARYO1.256` | 408 × 96 | (8, 34) | passenger trains, three columns, rows 1–5 |
| 11 | `SYARYO2.256` | 408 × 95 | (8, 129) | the same columns, rows 6–10 |
| 12 | `SYARYO3.256` | 248 × 115 | (8, 226) | monorails 31, 32 and freight trains 33–42 |
| 13 | `SYARYO4.256` | 104 × 190 | 37: (8, 33) | buses 43–52 |

**Model frames** (window hooks: `33d2:0752` for 32, `3465:0538` for 37), drawn after the pictures on every window
draw: outlines (mode 1) in **0x0F** around every model cell, then the chosen model's outline in **0xCC**. The frames
are 20 pixels high, so neighbours share a line (the light grid of the captures). Window 32, model m (DS:0x1088,
raised to 1 when below):

- m 1–30, column c = (m − 1) / 10, row r = (m − 1) % 10: (24 + 136 c, 49 + 19 r) – (24 + 136 (c + 1) − c / 2,
  68 + 19 r);
- m 31, 32, column c = m − 31: (24 + 124 c, 241) – (148 + 123 c, 260);
- m 33–42, i = (m − 33) % 5, c = (m − 33) / 5: (24 + 124 c, 262 + 19 i) – (148 + 123 c, 281 + 19 i).

The 0x0F pass draws all 30 upper frames and 2 × 6 lower ones (row 0 at y 241, rows 1–5 at y 243 + 19 i). Window 37
(model DS:0x1090, raised to 43 when below): (24, 48 + 19 i) – (127, 67 + 19 i) with i = m − 43, ten frames.

**TECHNISCHE ANGABEN picture** (`33d2:05e0(m, x, y)`, called by the KAUF / VERK state routines `33d2:03f2` and
`3465:036a`): for 0 < m < 53 the template `TCARD??` (DS:0x46E8) gets the two digits of m − 1 and `TCARDnn.256`
(256 × 40 for trains, 208 × 40 for buses: front and side view) is drawn opaque at (280, 256) in window 32 and
(24, 256) in window 37. m is the chosen model in KAUF mode and the chosen slot's model in VERK mode; an empty slot
draws nothing (the last picture stays). The same routine then prints the model name at (x + 8, y + 46), the type
text (far string table DS:0x07C0 + 4 m, e.g. PERSONENZUG) at (x + 80, y + 46), and KAPAZITÄT (byte DS:0x01C6 + m)
and GRUNDTARIF (word DS:0x0158 + 2 m, divided by 4) as numbers whose first cell is at x + 144, y + 65 / y + 84.
Name, type and numbers therefore follow the same m as the picture: in VERK mode the chosen slot's model, and an empty
slot leaves the last texts too (the remake does the same since 2026-12-06).

**Station picture of the schedule windows** (`36bd:1748`, and the schedule loop at `36bd:0740…07fe`): window 0's map
view (`152e:0330`) at full size with the camera set for the call to the top-left cell (sx − 13, sy − L − 25), from the
station's anchor bytes +0, +1, +2 (AS record for 34, SB record for 39), redrawn into (328, 114)–(584, 227), so
clipped to x 328…583, y 114…226. The station is the selected stop's (or the one under the cursor on the network map,
`36bd:28de`); without one the box (328, 114)–(584, 227) is filled with 0x0B (mode 2). Timing quirk: the loop draws
the picture only after the mouse has rested for 500 polls (`DS:0x46F6`) and only when the station differs from the
one drawn last (`DS:0x46FC`); the window hook draws it at once for the stale index `DS:0x46FA`, which the loop then
corrects. The statistics (name, passengers, freight, rank) change at once.

**Network map** (`3df6:0b4c(328, 235, 0)`, drawn by the loop once after each window draw, `DS:0x46F0` = 1): map rows
6…126 at y = 235 + r − 6, all 128 columns two pixels wide from x 328, in groups of four like the satellite panel
(even row `c0 c0 c1 c1 c2 c2 c3 c3`, odd row `p c0 c0 c1 c1 c2 c2 c3`, p = the last colour of the previous odd row's
group; p starts at 0 for the whole map and is never reset). Cell colour (`3df6:0d06`): 0xB2 by default; for a
track/road cell the first level from 11 down to 0 whose `DR` sprite is not 0xFF and has a colour T ≠ 0 gives T (with
a third argument ≠ 0: T 0xFF → 0xE2, 0xD4 → 0xD5, 0xD5 → 0xEB); otherwise a cell of type ≠ 0 takes
T[`DB(type, max(3, lowest corner level))`] if that is ≠ 0 and then becomes **0 unless it is 0xD3** (water). So land
is black, water blue, the network in its satellite colours, and 0xB2 is left only for type-0 cells. With
`DS:0x1EB6` ≠ 0 the routine draws every cell 4 × 2 pixels (`3df6:0c74`); the Spielinfo line map (`4a2b:072e`) calls
it at (56, 144) with the third argument `DS:0x1EAC + 2 · DS:0x0FDA` (the large mode and the colours are in 17.2; the
page has no separate line overlay: it shows the track and road network).

**Cross** (`36bd:2e6a`, when the selected row's station changes, `DS:0x46F8`): the old cross is restored from a saved
copy (`36bd:3830` / `3908`), then two lines in 0xB7: horizontal at y = 235 + (sy − 6 if sy > 6, else sy) from x 328
to 582, vertical at x = 328 + 2 sx from y 235 to 355. An empty row only removes the old cross.

**Verification (2026-12-05).** Remake screenshots against the DOSBox captures (Como): window 32: the three `SYARYO`
pictures with all frames and the TCARD picture match 100 % (39,168 + 38,760 + 28,520 + 10,240 pixels); window 37:
`SYARYO4` with its frames and TCARD 100 %; window 34 with the station CHEMICAL: network map 99.97 % (8 pixels, track
cells that differ between the two game states), station picture 98.93 % (only a train standing elsewhere).

#### 16.4.2 Remake: freight toggles in ZUG-FAHRPLAN (issue #200, Modern) *(remake; owner decision 2026-12-07: mockup variant A)*

With the rule switch `tweak.freight_stop_control` ([`transport.md`](transport.md) 4.6a) and a **freight train**
selected, every stop row of window 34 gets two toggles; otherwise (switch off, passenger train, bus window 39) the rows
are the original's, pixel for pixel.

- **Layout** (screen coordinates at the window's home position; a moved window shifts them by its dx): the name cell
  shrinks to 40…129 (90 px) and shows the first **11** characters from x 42 (the original: 13 from x 48); x 130 and 141
  stay in the window colour 0x0F; toggle **L** (laden / load) at 131…140, toggle **A** (abladen; EN **U**, unload) at
  142…151, 18 px high like the row. The platform, action and time cells keep their places. Above the toggles the
  column letters `L` and `A` / `U` in ASC08S (black 0xBB) at (133, 196) and (144, 196); the rectangle (131, 195) 21 × 9
  is window colour in the original and is cleared again for a passenger train.
- **Look:** allowed = fill 0xCB (the green of a marked button) with the letter in 0xBF; not allowed = fill 0x0F with the
  letter in 0x0B. The toggles are drawn after the selected row's mark, so they keep their colours in the green row.
  A DURCH row (the train does not stop) shows plain cells without letters; empty rows show empty cells (0x0F, outline
  0x0B).
- **Input:** a hit grid (ids 0x7F00 + 2 × row + column, 2 × 8 cells of 10 × 18, pitch 11 × 19) before the row grid;
  a click flips that permission with the command `freight_stop` for the row's station and selects the row; a click on
  a row without toggles (empty, DURCH, passenger train) is a plain row click. The window has no keys for it (the
  original timetable has no keyboard control either).

### 16.5 Super Projects (25, 26)

Windows 55 / 56 at (16, 16) (HGV / SCHWEBEBAHN, opened by `5051:03c0` / `5051:0ba4`); the full dialog logic (direction
buttons 1000/1001, reduced map at (25, 70) with rows 6…126, hover and pick lines, state labels GEPLANTE / FERTIGE
STRECKE and DERZEIT IN BAU / PROJEKT FERTIG, ANNEHMEN 0x3EA, news of the HGV window, simulation halted while open) is in
[`super-projects.md`](super-projects.md) 4. Drawing *(code)*:

- **Cost lines** (`5051:03d8` HGV / `5051:0bbc` Schwebebahn): `28ad:00a0` (grey, signed, 13 cells) with the last cell
  at x 264, rows y = 219, 238, 257, 276, 295 (line × multiplier), the total at y 315 ((i16 sum) × multiplier).
- **State labels** (`5051:0580`, states 1 / 2): two boxes (24, 49)–(279, 68) and (24, 331)–(279, 350), filled 0xBF
  with a 0x0B frame, the text (`2965:1c7d`, font `5c31:1B20`, arguments 0xBB / 0x0F) centred at x = (32 − length) × 4 +
  24, y 51 / 333: GEPLANTE STRECKE + DERZEIT IN BAU (state 1), FERTIGE STRECKE + PROJEKT FERTIG (state 2).
- **State 0:** the direction button of the stored flag is marked (`1822:1326`, id 1000 + flag).
- **Reduced map** (`5051:06e8`): on a click the whole network map is redrawn (`3df6:0b4c(25, 70)`, the colours of
  16.4.1) and the pick line drawn in 0xB7 (`2965:3c49` mode 0); the hover line is drawn and erased in 0x90 with mode 8
  (*hypothesis: XOR*); the opening draws the map and the pick line through the stored P.

Remake: `app/src/tools/super_project.cpp` (commands `super_project_pick`, `super_project_start`, opening command
`super_project_open`; package SP.1). Remake extras (SP.4, off in the vanilla reference): with BAUVORSCHAU the stored valid pick keeps its
full ghost on the main map outside the window until ANNEHMEN or cancel (#80), the hovered line is drawn beside it at a
quarter strength, each as the finished line (#32: elevated
track, guideway, supports, both portals; built on past the cells where the build step would wait, which keep what stands
there; semi-transparent; refused: red with the message text, cells failing the level rule red, cells where the build
step would wait amber); with PROJEKT AUF KARTE / PROJECT ON MAP a main-map cell outside the window (plane of level 4)
picks the one line through it (hover line on the reduced map, a click = the same `super_project_pick`), and R turns
the direction. With the rule-changing PROJEKT ÜBERBAUEN / PROJECT BUILDS OVER (issue #33,
[`super-projects.md`](super-projects.md) 12) pick and ACCEPT carry `build_over`, the ghost shows the finished line as
after the buy-out (bought buildings gone, bought land as own land), and a **panel right below the window** (as wide as
it, 3 × 19 + 6 pixels high, background saved and restored on closing, fill 0xBF and frame 0x0B like the state labels)
shows in state 0 three rows (captions at x + 8, ASC16L black): ABLÖSE / BUY-OUT with the buildings of the stored valid
pick (0 without one), GRUNDSTÜCKE / LAND with its empty cells bought as own land (issue #42, the land tool's price) and
MIT ABLÖSE / WITH BUY-OUT with the window's total plus both, all in the cost lines' number field (last cell at x 264,
grey signed, 13 cells) at panel y + 4, + 23 and + 42; after ACCEPT it keeps the booked figures until the window
closes. All figures come from `city::project_line_buy_out` (the hover estimate uses the same helper). The window's own
lines and GESAMT stay the original's *(decided by Claude, pending owner review)*.
While the cursor hovers a pickable main-map cell, the window's own cost fields (KOSTENSCHÄTZUNG: the five lines and
GESAMT, `28ad:00a0` grey signed, the number fields of the dialog) show the estimate of that pick, the values and glyphs
the dialog prints after it (with `fix.construction.super_project_cost` the wide lines and sum; with PROJEKT
ÜBERBAUEN the level rule reads the line without the buildings it would buy, and the panel's ABLÖSE / GRUNDSTÜCKE /
MIT ABLÖSE show that pick's buildings, its land (#42) and the estimate's total with both, as the dialog does after the
pick); no box is drawn beside the cursor. When the pointer leaves the map, or the level rule refuses the pick (the ghost shows the reason), the fields
show the chosen pick's values again (the empty state of the original while none is chosen). A click and ANNEHMEN use the
record only. Remake only (needs PROJEKT AUF KARTE; off in Classic); needs no BAUVORSCHAU (owner decision 2026-12-06,
issue #18).

### 16.6 Station window (map click, windows 85 / 86 / 87) *(code)*

A left click on the map without a tool (`map_click` `1177:3902`) opens the station window when the cell holds a train
station (platform lookup `1f6e:1a4e`) or a bus stop: `station_window` `3c1f:0f8a`, at **(128, 198)** when the cursor
is above y 198, else at **(128, 16)**, so the window never covers the clicked cell. Window 85 (256 × 112, train station
whose type nibble, AS record byte
+3 >> 4, is below 4: no stage buttons), window 86 (train station of type nibble ≥ 4: name
button, PASSAGIERE / FRACHT / UMSATZRANG per month, KOST, VERKL 0x3E9, VERGR 0x3EA) or 87 (bus stop: name,
passengers, rank). Values: transport.md 3.8.4 (passengers = AS/SB `+6` × 10, freight `+0xA` × 2, rank). 0x3E8 = name
(`text_input` at (x + 16, y + 31), 17 characters, into the record's name field), 0x3E9 / 0x3EA = reduce / expand
(`station_stage`), Esc closes.

**Details** *(code: `1177:3902`, `1f6e:08a2` / `075a`, `3c1f:0f8a`, hooks `3c1f:0bf6` and `3c1f:0e26`, price `3c1f:0ab8`)*:

- **Pick:** the screen cell (x, ys) under the mouse; level L = the highest l ≤ min(view level, 11) at which map cell
  (x, ys + 2l) holds a track piece, a `DB` sprite or lies below its ground (`075a`); the click counts only when the
  occupancy class of (x, ys + 2L, L) is 0xF0 or 0xF1 (`08a2`). Then the platform lookup at (x, ys + 2L, L) → station
  window; else a shaft sprite 0x1E / 0x1F looks for a stair / stop sprite further down (same map row – quirk) and a
  stop sprite 0xD8…0xDF opens the bus-stop window of the first SB record with that x, y (no level compare). Quirk:
  without a matching SB record the original still opens it for record 40 when AS record 40 is in use (remake: nothing).
- **Loop:** VERKL / VERGR first test `cash_check_afford(price / 4)`, then the stage check `3c1f:1232(st, k, 0)`; when
  it passes, the loop ends, the window closes and only then the stage is applied and booked. A refused check keeps the
  window open. The original shows no message then; a Modern run shows (0x14, 0x39) for a stage whose rows are
  not free, which includes its own refusal of rows over water or off the map (transport.md 3.8.4a, #141).
- **Content** (relative to the window origin (X, Y)): name box (X + 0x5A, Y + 0x0C)…(X + 0xE5, Y + 0x1D) filled 0x0B,
  name in colour 0xBB with the number font at (X + 0x60, Y + 0x0D); passengers (+6 × 10) at (X + 0xE4, Y + 0x26),
  freight (+0xA × 2, stations) at Y + 0x39, rank at Y + 0x4C (bus stop: rank at Y + 0x39) – `number_print` mode 1
  (counts: no units cell, no separators), grey 0x0F / 8, 10 cells (rank: 5). Window 86 only: REDUCE price / 4 at
  (X + 0x95, Y + 0x84) and EXPAND price / 4 at (X + 0xEC, Y + 0x84), white box, signed, 10 cells (0 = button idle).
  The bus-stop rank compares the SB revenue words as signed 16-bit values (`2142:1136`).
- **Tool price** (tools 3 / 8, `3c1f:0ab8`): white box, signed, 10 cells, last cell at **(104, 274)** (not x 108 like
  the track tools). While the position is refused the field shows a dash in its last cell (capture tools/04; the code
  path that prints it is in the unread status hook `3c1f:095a`).

Remake (G2b, `src/app/src/windows/station_window.cpp`, `src/app/src/tools/station_tools.cpp`): as above; the name
button opens the text input and issues `station_rename` (17 bytes into record 0x10, and 0x21 = 0, transport.md
4.10), and the tool's type buttons do not write `5c31:DE6A` until a station is
built (the sim sets `tool_variant` only when `station_tool` runs), so EXPAND's land area can differ from the
original after picking a type without building. With the rule switch `tweak.larger_country_station` (#220,
transport.md 3.8.4e) a small station opens window 86 too: VERGR runs its one expansion (price 0 once it is expanded),
VERKL takes it back, and the name button renames it.

### 16.7 Remake tool 27: ABREISSEN / DEMOLISH (issue #81, Modern only) *(remake; decided by Claude for the owner's request 2026-12-06)*

One tool that removes any object (#119: also track, roads, stations, bus stops, tunnels, bridges and slopes), instead
of opening the object's own tool and switching to ENTFERNEN. Not in
the original: a Classic run (`--classic`, the title's KLASSISCH) shows neither
entry, so the vanilla screens stay pixel-identical.

- **Entries.** Quick panel (SYMBOLLEISTE EIN, #140): the right column's eighth cell, directly below the Schwebebahn
  cell, at (16, 309) = (16, 183 + 7 × 18), 14 × 17 with the column's frame (`0xF2`) and fill (`0xFC`), hit grid kind
  37 → event **0x11B** (the column's grid continued). The column's PROJEKT label began there: its area (MENUQK picture
  rows 293…389, x 16…30, canvas rows 309…405 with the picture at y 16) is moved down by one cell pitch (18 px,
  `ui::kQuickLabelShift`) into the empty rows under it, before the cell is drawn. The moved rows end at picture row
  407, above the picture's split row 430 where wider and taller canvases lengthen the panel, so the label stays whole
  and nothing else moves on every canvas (4:3 … 21:9; the left column with BAUEN is untouched). Text panels: an
  eleventh row **Abreißen / Demolish** in the lower BAUEN sub-menu (`MENUC3B`), one row pitch (19 px) under
  Grundstück: the picture's tenth row and the box edge under it are copied one row down, the copy's label is replaced
  by the text, its icon by the demolish icon; grid kind 37 at (21, 439), 101 × 18. The original's row labels are
  painted into the picture in a bold mixed-case lettering that no game font has (the fonts have no lower case), so the
  remake draws the label with its own letters in that style (`ui::draw_menu_label`: 7 rows, x height 5, 2-pixel stems,
  one pixel apart, ink `0x0A` on the button grey `0x0B`, centred, top 6 rows below the row's top like Grundstück),
  in the original rows' casing (`Text::demolish_row`). The row needs a lengthened panel (`ui::demolish_row_fits`: the
  canvas is taller than 480 or the centred bottom bar leaves the panel's corner free, i.e. at least 704 wide); on a
  640 × 480 Modern canvas only the quick panel cell offers the tool. The icon (12 × 12: a demolition excavator, bucket
  raised at the left, boom, cab with window, crawler track, in the 1-pixel line style of the column's icons) is the
  remake's own pixel art in the panels' ink `0x0A`, drawn in code (`ui::draw_demolish_icon`,
  `src/ui/src/map_frame.cpp`), no game picture.
- **Window** (no `A4.FMT` record; built in code like an `A4.FMT` window, id 157): 112 × 62 at (16, 16), the title bar
  `D` (6, 9, 99, 20) with ABREISSEN / DEMOLISH and the white price box `D` (6, 33, 99, 20). No mode buttons; Esc / a
  right click ends it like every tool.
- **Cursor.** What the click would take away is chosen by `sim::cmd::plan_demolish` (transport.md 3.8.5h): the
  topmost object at the cursor, a building, a station (all its cells), a bus stop, a slope or one connection of a
  track piece. Its outline (all cells of a building or station, also when the mouse is on any of its cells, also a
  multi-cell town building bought whole (P1b, #22); the cursor cell where there is nothing); the price box shows the
  price of the object's own remove click: the building's own ENTFERNEN price for the player's building, purchase +
  removal for a town building, the station / bus-stop tool's removal price, the slope's, the track drag's (one cell:
  its land part); also when the cash is short (as the build-over total, #78; the track drag reports no price on a cash
  refusal and shows `-`); `-` where the click would be refused. With BAUVORSCHAU the object is tinted **green**
  (`GhostStyle::remove_ok`: what goes) or **red** (refused: the free run's picture, or the footprint where even that
  has none). Refusals show the message of that object's own tool only on the click (no hover box, #77): a building
  the player does not own and the tool cannot buy (factories, the big towers, landmarks, a multi-cell building it
  cannot buy whole) the remove click's (0x14, 0x2E) *Dieses Gebäude gehört nicht der AIV-Gruppe*, ground and water
  (0x14, 0x28), as do the town's houses and fields. With the rule switch `tweak.demolish_town` (Spielregeln, Bau:
  **Stadt abreißen / Demolish the town**, Modern only, #191) the town's houses and fields and the buildings nobody owns
  go too, outlined whole, priced land + removal (transport.md 3.8.5h item 2a).
- **Click**: the plan's command, the object's own tool in remove mode with its rules, price, booking and messages:
  `building_demolish {x, ys, view_level}` for buildings, `station_tool` with `remove` 1 (bus 0 / 1) for a station or
  bus stop, `track_slope` remove for a slope, `track_drag` remove with `steps` 0 for a track, road, bridge or monorail
  piece (one connection: a straight goes whole without touching its neighbours, a switch loses one branch) and for a
  tunnel (the whole tunnel along its axis, from the underground view only). The Super Projects keep their own tools.
- **Goods (#365).** On a cell with material (a pile of 1 to 4 units) the click **moves** the pile to the nearest free
  cell of the same kind of ground within 6 rings (transport.md 3.8.5k; free of charge). The hover outlines the pile's
  cell and the target cell, shows the price 0 and, with BAUVORSCHAU, a translucent ghost of the pile on the target
  (the usual place ghost, 30 % blend like the build tools'). **Ctrl** (held: the mode switches without a mouse move;
  the tool has no mode button, the stored mode byte stays) turns the click into **delete**: only the pile's cell is
  outlined, no ghost. With no free cell the outline is red, the price `-`, and the click shows the hint *Kein freies
  Feld in der Nähe für die Ware. Strg + Klick löscht sie.* / *No free cell nearby. Ctrl + click deletes the goods.* Commands `demolish_goods {x, ys, view_level, remove}`; Classic has no demolish tool.

Code: `src/app/src/tools/demolish_tool.cpp` (window, cursor, price, ghost), `src/app/src/windows/left_panel.cpp`
(BAUEN row), `ui::left_panel_hits` / `ui::draw_left_panels` (quick cell), `WindowContext::demolish_tool()` and
`MapFrameState::demolish_tool` (Modern). Tests: `tests/app/tools/building_tools_test.cpp` `[demolish]`,
`tests/app/windows/left_panel_test.cpp` `[demolish]`.

### 16.8 Remake: hold Ctrl for the remove mode (issue #120, Modern only) *(remake; decided by Claude for the owner's request 2026-12-07)*

While a Ctrl key (left or right) is held, a build tool works in its remove mode; releasing it returns to the mode the
buttons were set to. Tools: rail, road, tunnel, bridge and monorail with their slope variants, station, bus stop and
the building tools 10…18, 22, 23 (`MapToolWindow::ctrl_removes`). Not the vehicle tools or the demolish tool; the land tool
switches to selling land (#324, below). The stored mode byte (`DS:0x1002 + k`, `tools::tool_mode`) is not changed:
`remove_mode()` is the byte or the held key.

- **At once.** Pressing or releasing Ctrl redraws the tool's state without a mouse move (`MapToolWindow::on_poll`):
  the green mode button moves (`mode_button()`, 0x3E8 / 0x3E9), then the tool's `on_mode` runs as for a click on the
  button (a drag line in progress is dropped) and draws the cursor cell again: outline, price and the BAUVORSCHAU ghost
  of the removal. A click while Ctrl is held issues the tool's remove command.
- **Keys** (`main.cpp`, scancodes 224 / 228, `GameApp::set_ctrl_held`): only the held state is new; the key still
  reaches the game as before, so Ctrl-S (satellite) works, and while it is held for it the tool shows its remove mode.
  The game has no other Ctrl shortcut and the wheel ignores Ctrl; Ctrl + wheel (working level) belongs to the map
  editor, which has its own input. A focus loss counts as released. `WindowContext::remove_key_held()` is false in a
  Classic run (`--classic`), so the vanilla tools are unchanged.

- **Any variant of the open menu** *(issue #323)*: in the remove mode (Ctrl or ENTFERNEN) the station, bus-stop and
  building tools take the player's own object of the tool's menu under the click whichever variant is selected (a small
  station selected still removes a large or country station; one park selected still removes another park). The click
  issues the removal plan's command (`MapToolWindow::category_removal`, the same as the right-click removal of 16.9, so
  the object's own tool rules, prices and refusals apply); other menus' objects, town buildings and empty ground keep
  the selected variant's command and its refusal. Classic is unchanged: the original's remove click only matches the
  selected variant's footprint and orientation.
- **Tunnel, bridge and ramp tools** *(issue #328)*: in the same remove mode the tunnel, bridge and slope (ramp) tools
  (rail and road variants alike) take the player's tunnel, bridge or ramp under a single click, whichever variant is
  selected: a tunnel piece goes with the tunnel tool of its family (rail 5 / road 7), a rail or road piece of an
  elevated line (level >= 4) with the bridge tool of its family, a slope with `track_slope`
  (`TrackToolWindow::object_removal`, `sim::cmd::plan_object_removal`). The price, bookings and refusals are the
  object's own tool's; there is no line to draw (a plain straight rail or road tool keeps its drag). Classic is
  unchanged. Test: `track_tools_test.cpp` `[i328]`.
- **Land tool** *(issue #324)*: a held Ctrl switches the land tool (window 49) from KAUF to VERK
  (`ctrl_switches_mode`): the green button moves to VERK, a drag or click then issues `land_sell` like the stored VERK
  mode, a rectangle in progress is dropped; releasing returns to KAUF. The stored mode byte stays; Classic ignores
  Ctrl. Test: `building_tools_test.cpp` `[ctrl]`.
**Vehicle windows (#317, #318).** The same Ctrl state switches the vehicle windows' own mode buttons while it is held: the train and bus placement windows (tools 1 / 6) to ENTFERNEN (`MapToolWindow::ctrl_switches_mode`, no hover removal and no hint strip; the stored mode byte stays), the train and bus purchase windows (32 / 37) from KAUF to VERK (the OK box then reads VERK and OK sells). Releasing Ctrl returns to the previous mode; Classic ignores Ctrl. Tests: `tests/app/tools/vehicle_tools_test.cpp` `[ctrl]`.

Code: `src/app/src/tools/tool_session.*`, the tools' `ctrl_removes`. Tests: `tests/app/tools/building_tools_test.cpp`
`[ctrl]`, `tests/app/tools/station_tools_test.cpp`.

### 16.9 Remake: an own building under the mouse, removed by a right click (issue #117, Modern only) *(remake; decided by Claude for the owner's request 2026-12-07)*

**Only while Ctrl is held (#196, #197).** Without a modifier a build tool never marks or changes existing objects: the
hover shows the tool's normal build cursor and ghost (with the original's refusal where it refuses) and a right click
ends the tool as in the original. Ctrl (16.8) shows the selector and enables the right-click removal, Shift builds over
(#22, #78); releasing Ctrl hides the selector at once. There is no hint strip under the tool window (removed, #316); the keys are documented in the controls and
building pages of the website.

**Design rule (#316): extra panels are real window parts.** Any panel attached to a window (hint strip, side panel) must reserve
its rect in the window manager for hit-testing and map clipping, the build ghost and map clicks must treat it like the
window itself, and it must follow split views. If it cannot do all of that, do not add it (the removed hint strip
failed this, like the tool window once did before #222).

With Ctrl held (the tool is then in its remove mode, 16.8) the build tools of 16.8 look at what lies under the mouse
with `sim::cmd::plan_demolish` in the scope `own_buildings` (transport.md 3.8.5h): the player's own buildings (a
subsidiary at its anchor, a tool-15 object, the airport, a port; from any of its cells), stations (all their cells) and
bus stops. Town buildings, landmarks of the map and track are never offered (ABREISSEN or ÜBERBAUEN are for those).
**Only objects of the tool's own kind** *(issue #226)*: an object is removed only with ABREISSEN or with the build tool
that builds it (`DemolishPlan::tool` = the own building's tool, 3 for a station, 8 for a bus stop; `MapToolWindow::
update_cursor` compares it with the open tool). Any other tool shows its normal remove cursor there (with its own
refusal, e.g. the dash of the hotel tool's ENTFERNEN on an office) and a right click ends the tool: no station from the
hotel tool, no hotel from the airport or a track tool.

- **Hover.** Over such a building the tool draws, instead of its own build cursor, the building's outline, the price of
  its removal in the tool's own price field (`show_removal_price`: the building tools' box, the station tools' field,
  the track tools' field; the price also when the cash is short, `-` when refused) and with BAUVORSCHAU the building
  tinted green like the demolish tool. Leaving it draws the tool's cursor again. Not while a drag line is under way
  (track tools) or a button is held.
- **Right click** (Ctrl held) over the highlighted building: the plan's command, i.e. the building's own remove click
  (`building_demolish` on the own path = its tool's ENTFERNEN rules, price and booking; `station_tool` remove for a
  station or bus stop); the tool stays open and the cell is drawn again. The press is consumed
  (`ui::InputRouter::consume_right_click`), so it is not the Esc that ends the tool. **Anywhere else** a right click
  ends the tool as before, and with RECHTSKLICK MENÜ ZU (#34) closes the sub-menu as before.
- `WindowContext::hover_removal()` is false in a Classic run (`--classic`): the vanilla tools are unchanged.

Code: `MapToolWindow::update_cursor` / `right_click_removal` (`src/app/src/tools/tool_session.cpp`). Tests:
`tests/app/tools/building_tools_test.cpp` `[hover]`.

### 16.10 Remake: own map-edge portals and the tunnel-mouth picture (issue #133, Modern only) *(remake; owner request and decision 2026-12-07)*

Rules, fee and removal: transport.md 4.5a. With the rule switch `tweak.player_portals` (SPIELREGELN / Gameplay tweaks,
label EIGENE KARTENPORTALE / OWN MAP-EDGE PORTALS, off by default) in a Modern run:

- **Question.** A rail drag (tool 0, straight variant, build mode; a straight line or a diagonal one, #218) that was
  built and whose end (else start) cell qualifies (transport.md 4.5a: on every side the last cells of the line the
  view can show, e.g. map rows 6, 7 and 119, 120 at level 3 with the camera at y 0 or at its limit, x 1 on the left,
  x 125 or 124 on the right) opens the registered window `question` (the remake's own, `src/app/src/windows/question.cpp`, background id
  2133): a grey window of 304 pixels, centred in the dialog area (`WindowContext::dialog_origin` + the middle of
  640 × 480), the lines VERBINDUNG NACH AUSSEN BAUEN? and KOSTEN: <fee in DM> (BUILD A CONNECTION TO THE OUTSIDE? /
  COST: …) centred in the large font, and two C buttons JA / NEIN (YES / NO, 112 × 18, hit ids 1000 / 1001). Keys J or
  Y answer yes, N no; Esc or a right click closes it as no. When it closes, the rail tool (`on_resume`) issues
  `portal_build` for a yes through its build path (the original's message for a refusal, the map repainted). The fee
  shown is the one the command books; the price box of the tool keeps the drag's price.
- **Removal.** In remove mode (ENTFERNEN or Ctrl) the rail tool's hover ghost and click use `portal_build` remove when
  the topmost track piece of the cell at or below the view level is a portal; any other track above it leaves the
  ordinary drag in charge.
- **Picture.** `render::MapViewport::portal_tunnels` (set for every map viewport of a Modern run: map windows, the
  magnified view, the Filialen site preview, the Spielinfo maps; off in Classic, the editor and the CLI) draws every
  piece 0x08 as the tunnel mouth of its line (`render::portal_tunnel`: 0x44 + 0x45 for the axis 1 / 5, 0x46 + 0x47
  for 3 / 7, the line's own diagonal straight under 0x45 or 0x47 for a diagonal line, in the order back half,
  vehicles, mouth), the shipped maps' portals included (variant A of the owner's mockups: the track visibly runs into
  a tunnel at the edge). Since #218 the cells from a portal near the edge to the map edge are drawn as the same
  tunnel (`render::portal_tunnel_cells`, picture only), so the tunnel leaves the map instead of standing one cell
  before it. A portal without a line neighbour keeps the original piece.

Code: `src/app/src/tools/track_tools.cpp` (`offer_portal`, `portal_removal`, `on_resume`), `src/render/src/map_view.cpp`.
Tests: `tests/sim/player_portal_test.cpp` `[portal]`, `tests/render/map_view_test.cpp` `[portal]`,
`tests/app/tools/track_tools_test.cpp` `[portal]`.

### 16.11 Remake: level keys Q / E in the map tools (issue #198, Modern only) *(remake; decided by Claude for the owner's request 2026-12-07)*

**The original** *(code; verified headless 2026-12-07, Berlin, vanilla)*: no tool window has a level selector. Every
map tool works on the view level D of the map window (`DS:0x0ED4 + 2w`, 0…15 = L−3…L12), which only the EBENE window
22 sets (4.4.1, right panel button 0x98; it can be opened while a tool runs). The tools search downwards from
min(D, 11): the track tools start on the highest track, terrain or `DB` sprite of the cell (the tunnel tool on the
tunnel view's level, so D ≤ 2), the station tool on the highest track piece at the cell anchor + c (transport.md
3.8.2, 3.8.4b). A station therefore always needs track: on open land the status code is −1 and the click does
nothing for every type (also the elevated / underground types 4…7) and every D.

**Keys.** With a map tool open (track, road, tunnel, bridge, monorail, station, bus stop, buildings, land, demolish,
vehicle placement; `MapToolWindow`), **E** moves D of the map window the tools pick in (`WindowContext::pick_window`:
window 1 in the dual view) one level **up**, **Q** one level **down**, clamped to 0…15 like the window's rows (no
wrap; at a limit nothing happens). The value is the one the EBENE window sets, so the window shows it, city growth
sees it (`SetViewLevel`) and saves keep it. At once: the map window is drawn again at the new level (the tool window
keeps its pixels instead of being drawn over its saved background), a drag line or land rectangle in progress is
dropped (its start level is fixed, like a mode change), then the cursor cell is drawn again: outline, price, ghost.
While a mouse button is down the keys do nothing. Why Q / E: they are plain letters that the original returns as
poll codes 0x71 / 0x65 and nothing uses (no hit id, no dispatch entry, verified above); **PgUp / PgDn are taken**
by the original's diagonal cursor steps (4.2 item 4) and Right Shift scrolling (4.2 item 5), so they stay as they
are. Classic (`modern_ui()` false) ignores both keys.

**Alt + wheel** (issue #210, Modern only). While an Alt key is held, the wheel over the map view steps the same view
level D: wheel up = one level up, wheel down = one down, clamped to 0 to 15, with or without a map tool open, ahead of
zoom and scrolling (`GameApp::wheel_level`; a tool steps through `MapToolWindow::on_level_wheel`, which is the Q / E
step, and does nothing while a button is down). Without a tool the map window is set like the EBENE window's close does
(`set_view_settings`). While it steps, the EBENE window is shown passively (`LevelPeek`: the window 22 picture, column
and level in the title bar, no hit boxes) at its normal place; it stays while Alt is held and closes when Alt is released (#326; it replaces the separate level number of #210). The
map repaint a level step causes draws the window again over the new map with a fresh saved background
(`LevelPeek::refresh`), and opening any registered window first closes it, so no stale patch or number stays (#325). With a
tool open the window still appears at its normal place on the right. If the EBENE window was open already (modal), it stays open and its column follows the
wheel (`LevelWindow::on_level_wheel`, applied to the map when it is closed). Classic ignores Alt + wheel.

**Stations without track** are not added in Modern either. The keys make choosing among stacked tracks fast (lower D
under an elevated line to put the station on the track below it), and the extra station rails (transport.md 3.8.4d)
still lays the rails where the rail drag would start, i.e. on the ground of open land. A station at a chosen level in
free air or inside the terrain would need rails the original cannot lay there: its rail drag starts only on existing
track, terrain or a `DB` sprite (3.8.2), elevated track comes only from slopes and underground track only from the
tunnel tool. That needs a new construction rule (start level, supports, the elevated price factor, the shaft) that
cannot be checked against the original, and it breaks 3.8.4d's promise that the result is what the original builds
from the same start. Underground stations stay possible as in the original: Q down to the tunnel level, tunnel tool,
then the station tool (type 4…7) on that track.

Code: `src/app/src/tools/tool_session.cpp` (`step_level`, `on_level`), `track_tools.cpp` / `land_tool.cpp`
(`on_level`). Tests: `tests/app/tools/station_tools_test.cpp`, `track_tools_test.cpp`, `building_tools_test.cpp`
`[level]`.

### 16.12 Remake: build level of the rail, road and bridge tools (issue #400, Modern only) *(remake; owner request and decisions 2026-12-09)*

**Control.** With the rail (GLEIS) or road (FAHRBAHN) tool open, **Shift + mouse wheel** steps the **build level**
one level per notch, anywhere on the screen: L−3 … L00 … L08 in the EBENE window's naming (track levels 0 … 11, the
ground L00 = level 3). Below the A4.FMT window the remake draws a strip of its own (window 900, 2 pixels under the tool
window, as wide as it, 52 rows): the title BAUEBENE / BUILD LEVEL, a **−** and a **+** button and the value box between
them (white at L00, green otherwise); a click on the value box returns to L00. The strip belongs to the tool window
(`draw_window` returns both as one rectangle), so the map is neither picked nor drawn under it. While a mouse button
is down the level does not change (a drag keeps its level); a change drops a line started by a click, like the level
keys. Shift + wheel normally scrolls the map sideways (`wheel_sideways`, map screen without a tool); in the rail and
road tools it is the build level instead (`GameApp::wheel_build_height`, before the modal window's own wheel). In the
tunnel tool, whose level is the view's own, Shift + wheel steps the view level like Q / E. The bridge tool (BRÜCKE)
has the same strip with L00 … L08 (a bridge is never underground): a bridge can then start on the shore without an
elevated line (transport.md 3.8.2). Other tools keep the wheel as before (the monorail keeps its station rule). Page Up / Page Down were proposed first and are not used: they are the original's diagonal pointer steps
(4.2 item 4).

**Meaning.** L00 is the original's behaviour (the drag starts where the press finds track, else on the ground). Above
ground (L01 … L08) the drag command carries `height` = level (transport.md 3.8.2 "Build at a chosen height"): a press
on free land or over a road builds there, with pillars, at the original's elevated price; a press on track, a ramp top
or a station track still continues that track at its level. The hover ghost and the drag preview run the same
command, so they show the pieces at that level with their pillars, and the price field the price. If the view is cut
below the chosen level it is raised to that level so the new track can be seen. **Below ground** (L−1 … L−3) the
view of the map window the tool picks in is cut at that level (`MapToolWindow::set_view_level`, the Q / E mechanism:
map redrawn, the tool window kept), and the drag is the original's own underground drag on the cut view (no `height`
in the command). Going back to L00 (or above) restores the view level from before; closing the tool resets the
build level to L00 and restores that view level too (owner decision: the level lasts while the menu is open). A view
level the player sets himself (Q / E, Alt + wheel, EBENE window) while the build level is below ground makes the
build level follow the view (L00 when the view is above ground). Alt + wheel's LevelPeek is not shown for Shift +
wheel: the strip shows the level.

**Classic** has no strip, ignores Shift + wheel in the tools and never sends a height; the sim ignores a height
outside a Modern run. The key help (F1) lists the binding `build_level_wheel` (group tools).

## 17. System-menu windows in `A4.FMT` look **[new 2026-12-05]**

Package G10 (2026-12-05): Optionen, Spieltakt, Pause Prog., Beenden, the text input and the BMP export window run on
the window framework (`src/app/src/windows/{options,speed,pause_program,quit,text_input,bmp_export}.cpp`); Spielinfo
(5-9) and the bank (83 / 84) are G11 / G9. The windows use the `SystemServices` of the app
(`windows/system_services.hpp`: settings, the System menu, quit, the programmed pause).
**Classic (#87):** the sub-windows are placed from the System menu's height, so a Classic run (menu with the original's
rows only, section 5) puts them exactly where the original does; outside Classic the three remake rows push them down
by 48..80 px.

**Positions** *(verified: captures `system/05`, `07`, `08`, `09`)*: Spieltakt (240 x 64), Pause Prog. (200 x 120) and
Beenden (192 x 64) at x 240, y by item (section 5 step 3: 144, 160, 176; with the remake's rows by the item's own
row); the System menu stays drawn under them and takes the input again when they close (section 5 step 3). **Optionen (408 x 200) is at x 136, y 96** in Classic (Modern: centred, below), not at x 240 (the capture shows
136 / 96 at Classic; the y is the item's rule). Chosen buttons are filled **0xCB** (green) with white text 0xBF
(PLT1 bank 3: 65, 130, 81), the others are the grey `B` buttons.

**Optionen (93)**: the ids of the records are the original's (economy.md 13.1): 1000 `12 ST.`, 1001 `24 ST.`, 1002 OHNE,
1003 FRUEHLING, 1004 SOMMER, 1005 HERBST, 1006 WINTER (music 0..4), 1007 / 1008 RASTER AUS / EIN, 1009 / 1010
SYMBOLLEISTE AUS / EIN, 1011 / 1012 NACHRICHT AUS / EIN, 1013 / 1014 TAG/NACHT AUS / EIN. SYMBOLLEISTE is a setting
(section 9, saved with the others). The remake has no grid or music buttons yet: RASTER and MUSIK are kept for the
session (`SystemUiState`); music will call `WindowContext::audio()->play_music(n)` when G12 is merged. **In the
Classic canvas the window is the original's alone** (408 x 200 at x 136, y 96, records and ids above, no remake rows,
no scroll column) *(verified 2026-12-07, issue #96: a headless `--classic` shot of the remake equals capture
`system/05` in every pixel of the window except 6 that the capture's mouse pointer covers at x 325..328, y 96..97)*.
It has no key or option back to the remake's window *(owner decision, issue #36)*: only a restart of the program leaves
the Classic canvas. **Modern layout** *(issue #147, owner review 2026-12-07; code `windows/options.cpp`, the records
from `options_modern_records()` in `app/windows/options_layout.hpp`)*: the window is **centred on the screen** (the
dialog area's centre = the canvas's centre, every resolution and aspect ratio) and ordered by use, most used on top.
The original's records keep their hit ids and move as blocks: **left column** (x 8, 256 wide) MUSIK (bar y 9, the five
buttons 18 rows below it as in the original), then **the volumes** *(issue #97)*: two sections 48 apart from y 153, each a
heading bar `D` with the centred caption MUSIK-LAUTSTÄRKE / EFFEKTE (MUSIC VOLUME / EFFECTS) and a slider like
Spieltakt's: a `-` arrow `B` (x 8, 24 x 17), 51 cells of 3 x 17 at x 35 + 4 c (y 168 / 216; grey 0x0B, the chosen one
black 0xBB, **0xCC at volume 0** = off, like Spieltakt's stopped cell), ticks below at rows + 19 .. + 20 (+ 21 for every
fifth cell) and a `+` arrow (x 240). Cell c sets volume 2 c (`Settings::music_volume` / `effects_volume` 0..100; 18.3);
the cells are grids (kinds 10 and 61, ids 0x100 + c and 0x133 + c) whose gaps belong to the nearer cell, and a press
starts a drag that follows the mouse's column until the release (like Spieltakt in Modern, #216); the arrows (ids 1015 / 1016 music - / +, 1017 / 1018 effects) step one cell; the **mouse wheel** over a slider does not change the volume but scrolls the page like anywhere
else (issue #182); the keys `-` / `+` (music) and `,` / `.` (effects) 10. The **right column** (x 272, 128 wide, the
original's sections 48 apart, buttons 63 + 64 wide 18 rows below the bar) next to them: ZEITANZEIGE (y 9; its two
buttons narrowed from 127 / 128 to 63 / 64, 24 ST. left), RASTER (57), SYMBOLLEISTE (105), TAG/NACHT (153) and
SPRACHE / LANGUAGE (201, DEUTSCH / ENGLISH), so the room right of the volume sliders holds TAG/NACHT and SPRACHE. **No
divider** follows: from y 249 the remaining options in **rows of two columns of 194** (x 8 and 206, both ending at the
original block's right edge x 399; buttons 96 and 97 wide, 15 rows below the bar), 37 apart, in this order: NACHRICHT
(the original's, ids 1011 / 1012), BAUVORSCHAU / BUILD PREVIEW (P2), MAUSRAD (ZOOM / SCROLLEN), NACHRICHT 1 KLICK / ONE
CLICK MESSAGES (section 3 step 8), RECHTSKLICK MENÜ ZU / R-CLICK CLOSES MENU (section 9), BESSERE MENÜS / BETTER
MENUS (16.1, issue #114; on by default, off with the Classic canvas), the row BILDER / PICTURES (4.4.3, issues #125 and #181: **one full-width row of four buttons**, BMP (CLASSIC) 158
wide, then BMP, PNG, JPG 78 wide each, 1 row apart; BMP (CLASSIC) is chosen by default; off with the Classic canvas)
after the first three rows of two, then WEICHES SCROLLEN, RANDSCROLLEN,
ZIEHEN (MITTL. TASTE), VIDEOS / VIDEOS (the CD's MUX videos: intro, win / lose video, every other NETMUX clip;
`Settings::mux_videos`, `"mux_videos"` in `openA4.json`, on by default; off = the title screen stays as if the player
had skipped the video; Classic plays them whatever is stored; the city-entry clip ENTERING.MUX is the last video of the
start list, so the switch covers it), NEWS-CLIPS / NEWS ANIMATIONS (until #98 NACHRICHTENFILME; the original's `/NV` as
a setting, 3.2: on by default, not touched by the Classic canvas because the vanilla original plays them), then
MAUS IM FENSTER / MOUSE IN WINDOW (issue #178, a host setting: `Settings::mouse_confine`, `"mouse_confine"` in
`openA4.json`, off by default, honoured in Classic too; keeps the pointer inside the window with SDL's mouse grab,
released on focus loss, while a native dialog is open and while Ctrl+Alt is held, grabbed again afterwards; exclusive
fullscreen needs none; logic in `app/mouse_confine.hpp`, logged at DEBUG), then the **graphics rows** *(issue #180; decided by Claude: in Optionen rather than a sub-window, because they are two drop-downs
and one pair that fit the rows of two, all settings stay on one page and the scroll rule already covers the height;
last, because they are set once and not used during play)*: GRAFIK / GRAPHICS (VOLLBILD | FENSTER, FULLSCREEN |
WINDOW; the stored `fullscreen`, ids 1047 / 1048) with TASTEN / TASTENBELEGUNG (17.7, id 1051) right of it, and below them FORMAT / ASPECT RATIO (id 1049)
and AUFLÖSUNG / RESOLUTION (id 1050), each one grey button as wide as its column showing the value (AUTO, 4:3, ...;
AUTO or `1920 X 1080`) and a small down arrow (7, 5, 3, 1 black pixels in rows 7..10, 8 columns from its right edge).
A click opens the **drop-down list**, a window in the look of the list windows (5.4): 194 wide over the button's
column, a heading bar with the caption, the entries as grey 18-row buttons 19 apart (from y 27), the marked entry
green like a chosen button (at first the current value), at most 12 rows and no more than Optionen's visible height
holds, the list windows' scroll column (13 wide, 8 from the right edge, ids 1300 / 1301) when the entries do not
fit; below the button when there is room, else above it. A click on a row (ids 1200 + row) picks it; the arrows,
Home / End and Page Up / Down move the mark (the rows follow), Enter picks it; the wheel scrolls a long list one entry
per notch and moves the mark in a short one; Esc or a right click closes the list only. Picking applies at once and
opens **BEHALTEN? (n) / KEEP? (n)** (208 x 64, centred over Optionen, the question in ASC16L, JA / NEIN buttons ids
1400 / 1401): while it is up it alone takes clicks; JA, J / Y and Enter keep, NEIN, N, Esc and a right click undo, ten
seconds without an answer undo (ADR 0007 amendment #180). A change that lays the map screen out anew opens Optionen
again scrolled to the end with BEHALTEN? up. Every
section caption is centred in its bar (#96). The four rule-changing extras (RAMPEN ANSCHLIESSEN, PROJEKT AUF KARTE,
ÜBERBAUEN (SHIFT), PROJEKT ÜBERBAUEN) are on the SPIELREGELN page since issue #101 (section 17.5), the Börse refresh is
a fix on the Patches page since #100; the full edge areas (section 1, #99) and the title edge fill (section 5, #102)
are always on in Modern. The content is 408 x 737 rows (700 before #288 / #289, 626 before #267 / #269 / #286, 589 before #260 / #262, 515 before #180; the last row's buttons end 11 rows above the bottom). Ids:
remake section k at 1019 + 2 k (left) and + 1 (right) in the order language, smooth / edge scrolling, wheel, drag
scrolling, build preview, one-click messages, right click, videos, news animations, better menus, mouse in window, pictures (the ids do not follow the place; the
pictures row has four buttons, ids + 2 k + mode, so it must stay the last section), then the graphics rows 1047..1050
(`kOptionsFullscreen` .. `kOptionsResolution`), TASTENBELEGUNG 1051 (`kOptionsKeys`, #212) and AUTOSAVE 1052
(`kOptionsAutosave`, #260): the row below FORMAT / AUFLÖSUNG, left column, bar AUTOSAVE and one button that shows the
mode (AUS / OFF, MONATLICH / MONTHLY, QUARTAL / QUARTERLY) and steps to the next one per click; stored as
`"autosave": "off" | "monthly" | "quarterly"` in openA4.json (Modern only, saves.md 16). AUTO-PAUSE shares its row (right
cell, below AUFLÖSUNG; the message log button #262 moved to Spielinfo, 17.10). Below them, **accessibility and translation rows** *(issues #267, #269; Modern only, off
in a Classic run, which only has the original's window)*: AUTO-PAUSE / PAUSE AFTER MESSAGE (`kOptionsAutoPause` 1053,
right of AUTOSAVE) and FARBENBLIND-MODUS / COLOUR-BLIND MODE (`kOptionsColourBlind` 1054, left of the next row) with GRÖSSERER TEXT / LARGER TEXT (`kOptionsLargerText` 1055, right, EIN / AUS), each a single
button that shows EIN / AUS and flips per click, then SPRACHPAKET / LANGUAGE PACK
(`kOptionsLanguagePack` 1056, left) in the row below, with AUFZEICHNEN (1057) right of it and MUSIKQUELLE (1058) alone in the last row: the pack's button shows the pack's name (AUS without one) and steps none ->
first pack -> ... -> last -> none through the files of `languages/*.txt` (`SystemServices::language_packs`). Stored as
`extras.auto_pause_messages`, `extras.colour_blind` and `"language_pack": "<code>"` in openA4.json. **AUTO-PAUSE**: when a
message or news item has been shown (the entries of the message log, so only Modern with messages on) and closed, the
next tick opens the pause banner of the programmed pause (window 15, "press a key or click") once; the game stands
still until the click. The original's boxes already stop the game while they are open; the option adds the pause
*after* them, so the player can look at the map before the clock runs on. **COLOUR-BLIND MODE** switches the colour
ramps of the land value and demand overlays (`render::set_overlay_colour_blind`; light-to-dark ramps without a red /
green pair; the other overlays keep apart already); the original's pictures are never recoloured. **LANGUAGE PACK**: a
text file of the remake's own texts (`app/language_pack.hpp`, docs/modding/translations.md), consulted by `text()` after
a mod's replacement and before the built-in text, so a missing key stays German or English; the original game's texts
are not part of it. **LARGER TEXT** *(issue #286)*: GRÖSSERER TEXT / LARGER TEXT (`kOptionsLargerText` 1056, EIN / AUS, the left cell of the
row below AUTO-PAUSE, LANGUAGE PACK 1057 to its right), `extras.larger_text`, off by default,
off in a Classic run. The remake's windows draw with the fixed bitmap fonts (ASC08L, ASC16L) at pixel positions and hit
tables in their own pixels, so no window is laid out again. Instead the **presentation** enlarges the open modal dialog as a
whole (`render/dialog_zoom.hpp`, `GameApp::dialog_zoom()`): the dialog's footprint is the union of the background-stack
slots saved since the last frame without a modal window (`BackgroundStack::footprint_since`, so the System menu, Optionen
and a BEHALTEN? box on top count together), it is enlarged by the whole number 2 (nearest neighbour) in the converted
frame, centred on the dialog and moved inside the canvas where it would stick out. A dialog (or chain) that is
larger than half the canvas in width or height (e.g. Optionen on a 1080-pixel canvas, pictures, the Börse) is not enlarged,
nothing is cut or scrolled half way; the map screen, the title canvas (640 x 480) and videos are never enlarged. The mouse position
inside the enlarged picture maps back to the window's own pixels (`PointerMapping::dialog_zoom`, applied after the canvas
mapping for motion, clicks and the wheel), so hit boxes, drags and the software pointer (drawn at the mapped place, so
it appears twice as big) work unchanged; HD art falls back to the plain canvas picture while a dialog is enlarged. The
canvas, its size and all logic stay as they are, so Classic is pixel-identical (test "larger text (#286)") and language packs
need no extra room (the window is the same, only shown bigger). The enlarged picture is exactly `dest`, which always lies
inside the canvas (test "dialog zoom").

The **last row** (#288, #289), below LARGER TEXT / LANGUAGE PACK, holds AUFZEICHNEN / RECORD REPLAYS 1058
(`kOptionsReplays`, left: one button EIN / AUS,
a click toggles; `"record_replays"`, on by default) and MUSIKQUELLE / MUSIC SOURCE 1059 (`kOptionsMusicSource`, right: one
button showing AUTOMATISCH / CD / ADLIB / MOD; a click steps through AUTOMATISCH and the sources that have music, the
button asks the sound board `source_available`; `"music_source": "auto" | "cd" | "adlib" | "mod"`).

**Replay recording switch (#288):** off = `record_replay()` writes nothing (no `replays/` folder is created); the title
menu's REPLAY row keeps its rule (only while a replay exists), so older replays stay watchable; a game's replay written
before the switch stays as last written. Classic never records.

**Music source (#289, #379):** AUTOMATISCH = a mod's track for a number the mod provides, else ONE source for the whole
session, the imported edition's own music (CD audio when CD tracks are imported, else the floppy's AdLib songs); sources are
never mixed per number, a number the source lacks stays silent (INFO log line). CD / ADLIB / MOD force one source; a number
it lacks falls back to AUTOMATISCH. A source with nothing at all is not in the button's ring (a stored choice of it plays as
AUTOMATISCH). A Classic run never plays a mod's music; MOD is not offered there. A change restarts the playing music;
decodes of the old source are dropped.
**Size** *(decided by Claude; owner decision 2026-12-07, issue #158: all three settings pages use the available height,
Modern only; play-test D: the original's windows never cover the bottom bar)*: the **room** is the canvas less the top
menu bar (16 rows) and the **bottom bar (32 rows)** (`settings_page_room()`, `kSettingsPageMargin` in
`windows/options_layout.hpp`; 480 rows: 432, 540: 492, 1080: 1032). The window is centred and moved up where it would
reach the bottom bar (`settings_page_y()`), so a page that fills the room sits right under the top bar and ends at
the bottom bar's top row; no settings page covers either bar (test "settings pages at 960x540 leave the bottom bar
free"). Optionen shows its whole content when the room holds it (every canvas of 785 rows or more, e.g. 1080; 480 rows
scroll, 540 rows scroll by 245);
else it is as tall as the room and **428 wide** with the scroll column
(the look of the list windows' column, 5.4: `C` arrow boxes 13 x 21 with the glyphs `vw` / `xy`, the dotted track with
the white thumb of size window / content) at x 407 from y 9 to height - 9; ids 1100 up / 1101 down; the **mouse wheel
anywhere else over the window** does the same (one stop per notch: every section bar row lands at y 9, then the end; a
stop within 12 rows of the end is dropped). The content is drawn off screen and the visible rows are copied inside the
window's frame; hit boxes move with it and are cut to the visible rows (a slider takes clicks only when it is wholly in
view). The layout tests (`tests/app/app_test.cpp`, "Optionen layout") check that no boxes overlap, every box is inside
x 8..399, every caption fits its bar with the composed umlaut dots (2 rows above the 8-pixel text, #146) inside it,
every button label fits its button, and that the window is centred on 4:3, 16:9 and 21:9 screens. **A canvas change**
(window resize, zoom) while Optionen, Patches or Spielregeln is open rebuilds the screen and opens the page again,
laid out for the new canvas (Optionen over the System menu when that was under it; a rule page keeps its pinned rule
and its scroll offset, kept inside the new range) *(#158; tests "settings pages use the canvas height ..." and "a
canvas change lays an open settings page out again")*.
**There is no Classic row** *(#92, owner rule "Classic
is chosen per launch and always identical to the original")*: Classic is KLASSISCH on the title (restarts with
vanilla rules, no mods) or `--classic`; a running Modern session cannot switch to it mid-game (that would keep its rules
and mods), it ends through Beenden > HAUPTMENÜ first. A Classic run turns the build preview, the title edge fill (always on in Modern) and the
comfort options (one-click messages, right click closes the sub-menu) and the full edge areas off and shows
the original's 408 x 200 window alone; a stored setting without their keys reads them as not Classic.
Spielinfo (section 8.1) in a Classic run also shows window 5 alone: the "modified rules" strip with PATCHES /
SPIELREGELN is remake-only and hidden (`GameInfoWindow::classic`, from `Settings::extras.classic_canvas`).

**Spieltakt (10)** *(verified for the pixels: captures `system/07`, `title/08`, `title/09`)*: the records draw title,
the two arrow buttons (ids 1000 left / 1001 right) and the labels; the slider is code: **41 cells of 3 x 17 at
x 38 + 4 c, y 28** (grey 0x0B on the light interior), grid ids 0x100 + c (kind 10, 41 x 1 of 3 x 17 with 1-pixel
gaps), speed = 2 c; the chosen cell is black (0xBB; **0xCC at speed 0** in the capture: hypothesis for the rule);
below each cell a tick at x 39 + 4 c, rows 47-48, row 49 as well for every fifth cell; the chosen cell's tick is drawn
in the knob colour. The arrows step by one cell (hypothesis: the spec only has the slider event).
**Remake, Modern only** *(issue #216)*: a click in a gap between two cells (or just left of the first) selects the
nearer cell (the 1-px gap is a tie and goes to the right one), and while the left button stays down after a press on
the slider the speed follows the mouse's column, also above, below or beside the slider, until the release. The same
helper (`sysui::DotSlider` for the nearest-cell grid and column, `sysui::SliderDrag` for the drag; `windows/
system_widgets.hpp`) runs the Optionen volume sliders. Classic keeps the original's grid (a gap misses, no drag). The
remake's own windows with a knob slider (`WindowSlider`, `app_window.cpp`) already jump to the nearest value and drag.
**Remake, Modern only** *(issue #319)*: while the pointer is over a dotted slider (Spieltakt, Optionen volumes) or its drag runs, the marker cell is drawn in the hover yellow 0xB7 (`sysui::kSliderHot`); the original has no hover on these sliders (grid flags 0), Classic is unchanged.

**Pause Prog. (11)** *(verified for the pixels: capture `system/08`)*: records 1000 AUS, 1001 EIN, 1002 left, 1003
right, 1004 up, 1005 down (the cross of four `C` buttons), `T/M/J` label. Code draws the date field at (24, 92)
96 x 14 in 0x0C with the text `TT MMM J JJJ` (ASC16L, 0x90, glyph top y 90); the start value is the game date
("01 APR J 001"); a yellow (0xB7) cursor mark 7 wide sits at the last glyph of the chosen part (x 112..118, rows 90-91
above and row 106 below the field, for the year). The field is grey 0x0C also in the original *(verified: capture
`system/08` and two headless captures 3 s apart, 2026-12-06; the UI audit's "white field" was not reproducible)*.
In the English builds the field reads `Y 001 APR 01` and the cursor starts on the
day (the original's cursor `DS:0x0FD0` counts digit cells from the right: German 0..2 year, 7 month, 10..11 day;
English 0..1 day, 5 month, 7..9 year; *code*, #280). **Hypothesis (not in the spec):** left / right choose day, month
or year, up / down change it by one with wrap; EIN turns the programmed pause on. When the game date reaches it
(`PauseProgram::due`) the game stops and banner 15 (448 x 40, centred; the original's position is unknown) waits for a
key or click, then the program is off. The original keeps the date in `DS:0x0FD2..0x0FD8` and in the saves
([`formats/saves.md`](formats/saves.md)); the remake keeps it for the session only.

**Beenden (13)**: `<OK>` quits; Esc or a right click cancels. Remake extra (running game only, Classic has none): the window is 9 px taller (192 x 73) and a second row `<HAUPTMENÜ>` sits directly under `<OK>` after a 2 px gap (x 8, y 46, 175 x 18, same grey fill, 16-px font and black ink, centred, in the same frame; hover like `<OK>`); it ends the game and shows the title screen, an unsaved game first shows `UNGESPEICHERT! KLICK` in the row (yellow) and needs a second click. **Text input (19)**: see 8.3; the grid of 65 cells is
13 x 5 of 13 x 18 at (10, 40) *(hypothesis, no capture)*, cells in the order A-Z, space, 0-9, the punctuation of
0x21..0x40, the umlaut letters f g h (the last three cells are empty), field at (62, 10) 168 x 20, buttons 1000 OK,
1001 BS, 1002 DEL; callers use `request_text_input()` + `open_window("text_input")`. **BMP export (29)**: 1000 name
field (opens the text input), 1001 BESTAET writes through the caller's callback, 1002 ABBRECH; a failed write shows
banner 92 (`request_bmp_export()` + `open_window("bmp_export")`; the file writer and the trigger are G11's).

Spielinfo (window 5) plays **music track 7** while open (`4a2b:002d`) and opens 6-9 from its buttons.

Ramps (#401): the rail and road tools' ramp variants (1..4) use the same build level (Shift + wheel, BAUEBENE box).
The ramp click carries it (`track_slope.height`, above L00 only, never in remove mode); the hover footprint and the
ghost use it too, so the preview shows the free-standing ramp with its pillars. Where an end already finds track the
level has no effect (the original's search decides). Underground levels still cut the view as for rail.
The box tops out at L07 for the ramp variants (the ramp always refuses L08; its top end would pass the limit); rail,
road and bridges keep their ranges, and switching to a ramp variant at L08 drops the box to L07.

### 17.1 Spielinfo pages (windows 6–9) **[new 2026-12-05]** *(code; pixels verified: oracle)*

Window 5's buttons store the page in `DS:0x0FDA` (0 Gesamtplan, 1 Linien, 2 Fahrpläne) and open it with
`4a2b:0c56`: page window 6 + page at (32, 96), the name bar 9 under pages 0 and 1 at (32, 412). Esc returns to window
5. The per-page choice (MASSSTAB / ANZEIGE) is `DS:0x1EAC + 2 page`, the page is drawn again when it differs from
`DS:0x1EB2` (`4a2b:03d2`, `072e`, `0780`). Screen coordinates below are Classic (page at (32, 96)).

- **Frame** (`4b7c:067e`, pages 0 and 1): hatch 544 × 256 at (40, 136) – a 0x0F box with 0x0B lines every 4 pixels
  from its corner (`4b7c:0774`) – then 0x0B outlines (40, 136)–(583, 392) and (40, 392)–(583, 403).
- **Name bar** (`4a2b:0c56`): the city name (`DS:0x1648`, 18 characters) at (150, 424) and the company name
  (`DS:0x165E`, 16) at (441, 424), `2965:1c7d` in 0xBB (glyph rows from y + 2).
- **Chosen buttons** (`1822:1326`): 0xCB box, the label in 0xBF 4 rows down in these 20-row boxes. **Gesamtplan
  quirk** *(verified headless 2026-12-06)*: the mark is drawn when the page opens; a click on 1/8 or 1/4 redraws the
  map at the new scale but leaves the green mark on the scale the page opened with (reopened, the page marks the new
  scale). The remake copies this.
- **Bar** at (41, 393) 542 × 10: on Linien and at 1/8 a 0xBF box with a 0x90 frame; at 1/4 a 0x0F box with the thumb
  (284 × 10, 0xBF framed 0x90) centred at x = `DS:0x1EA6`, kept inside the bar. The thumb follows the mouse while the
  button is held (`4a2b:063c`, `2844:0102`); its first column = (centre − 183) × 100 / 431 (`4a2b:05d6`), 0…59.

### 17.2 Gesamtplan and Linien

**Gesamtplan** (`4a2b:03d2` → `4b7c:015e`) is the map view itself, drawn band by band below the visible screen
(video memory from row 480) with window 0 (origin (32, 16), deepest level 15, the mesh option forced to 0 and the
pixel scroll cleared by `4b7c:0400` / restored by `056c`), then shrunk by keeping every fourth pixel of every fourth
row (`4b7c:092a` in chunks of 32 rows, `0a5c` → two passes of `0b30`, each taking the even pixel of every even row;
the `HENKOU.DAT` table pointer is passed but not used):

| | zoom | bands × strips | band | source rectangle | destination | clip |
|---|---|---|---|---|---|---|
| 1/8 | 2 (half size) | 8 × 6, 126 columns | 16 columns × 22 rows | (32, 480) 256 × 88 | (64 + 64 k, 204 + 22 j) | (64, 204) 496 × 116 |
| 1/4 | 1 | 4 × 6, 66 columns | 20 columns × 22 rows | (0, 480) 640 × 176 | (48 + 160 k, 144 + 44 j) | (48, 146) 528 × 236 |

Band k, strip j draws with camera vx = first + 1 + k · columns per band (first = 0 at 1/8, the thumb's column at
1/4), vy = −480 / (8 / zoom) + 1 + 22 j, redrawing only the band's columns (the last band is narrower; its stale
right part falls outside the clip). Each strip polls the keyboard: Esc stops the picture. The 180° flag `DS:0x0ED2` is
not touched, so with the turned view the overview would be drawn turned *(code; the remake always draws it unturned)*. At 1/4 a later redraw moves
the old picture (`2965:1a1b`) and draws only the new columns; the result is the same as a full redraw.

**Linien** (`4a2b:072e` → `3df6:0b4c(56, 144, ZÜGE 0 / BUSSE 1)` with `DS:0x1EB6` = 1): the satellite drawer with
large cells: map rows 6…126, columns in groups of four, every cell 4 × 2 pixels at (56 + 4 x, 144 + 2 (y − 6)); odd
rows start 2 pixels to the right and show in their first 2 pixels the last colour of the previous odd row's last group
(0 at the start, `3df6:0c74`). Cell colour (`3df6:0d06`, the route colour of 16.4): the first track level from 11 down whose DR sprite has a
colour in `DS:0x499E` – with BUSSE 0xFF → 0xE2, 0xD4 → 0xD5, 0xD5 → 0xEB –, else for a cell type ≠ 0 the colour of the
DB sprite at max(3, lowest corner level) if it is 0xD3 (water), otherwise 0 (black); else 0xB2. So the page shows the
track and road network on black land, not the vehicles' routes.

### 17.3 Fahrpläne (window 8)

**Rows** come from the schedule diagram of the chosen vehicle (`DS:0xA28E`, transport.md 4.11), computed when the
page opens and when another vehicle is chosen (`4a2b:0b04`: grid ids 0x132 + train, 0x164 + bus, `DS:0x0E8E` = 4 for
trains). 14 rows from `DS:0x0320` (`4a2b:0f94`), row r at y = 165 + 19 r:

- Grid (`4a2b:0780`, records `DS:0x533E`, 16 bytes each, through `4b7c:0774`): x 64 w 161 (lines every 160), 226 w 55,
  280 w 19 in 0xB7, 298 w 81, 378 w 89 (every 88), all from y 165, 267 high, 0x0B lines every 19 rows on 0x0F.
- A row with a stop: the name (AS / SB `+0x10`, 16 characters) at (84, y + 3) by `2965:1c7d` in 0xBB. Then by flags:
  - 0 (passes): glyph 0x51 at (286, y + 2) in 0xBB, `qq qq` in 0xC1 at (308, y + 2) and (388, y + 2).
  - else: platform + 1 as an inverse number cell (black on 0x0F, 14 rows) at (236, y + 3) and `RANG.` (ASC08S, 0xBB)
    at (248, y + 11) – for slots below 29 only, else `-` in 0x0B at (236, y + 3); the arrow glyph pair 2c + 94 /
    2c + 95 at (281 / 289, y + 2) with c = 1 for flags 1, 2 for 2–3, 3 for 4–7, 4 for 8 and more; the arrival
    `HH:00` (`28ad:08a2`: inverse cells, the last at 340) or `--:--` in 0x0B for flags ≥ 8; `AN` at (352, y + 11);
    with flag 2 the cells `1ST` (`28ad:000a`) at (388, y + 5) and `ABFH.` at (432, y + 11), else the departure `HH:00`
    with its last cell at 420.
- The first row after the list (`DS:0xA282`): 0x0F turned into 0x90 in (64…224), (226…280), (298…466) × (y…y + 19)
  (`2965:3918`), texts in 0xBF; later rows in 0x0B: `----------------` at 84, `-` at 236, `--:--` at 308 and 384
  (y + 3, ASC16L, transparent). A vehicle without a model shows only such grey rows.
- Header (`4a2b:0860`): 0xBF box (72, 146)–(192, 160) with the column title (`DS:0x0DB2`: the EXE's BAHNOF /
  HALTESTALLE) at (72, 146); ZUGTYP = the model name (`DS:0x0A3C`, spaces dropped, at most 8 characters read, ended by
  NUL or `p`, padded to 7) as inverse cells at (358, 112) and the speed class (`DS:0x038C`: speed delay 0, 1, more) at
  (424, 112); 0xBF box (227, 145)–(465, 162) with the vehicle's name centred: x = 226 + 4 (30 − length).
- Scroll bar (`337a:000e(44, 164, max(rows, 14), 14, series 13, first)`): track 44…56 × 165…411 with the grid of
  series 13, 0x0B lines above and below, a 0xBF thumb framed 0x90, (411 − 165) × 14 / rows high.
- Number grids (drawn like the right panel's, `1822:1ada`): titles in 0xBF boxes 99 × 20 at (480, 144) and (480, 268),
  the text ending at x 543, glyphs from y + 4; cells 19 × 15 on a 20 × 16 pitch from (480, 166) and (480, 290): 0x0B,
  the number in ASC08L (0xBB on the map, 0x0F off it), the model colour (`DS:0x0042`) in rows 12–14 of a bought
  vehicle, the chosen cell 0xCB with white text; bus cells 21–30 hold a bar (x + 6…x + 13, y + 6) in 0x0D.

**Facts from the captures and a code re-check** *(code; verified: capture where noted)*:

- The caption is "DIAGRAMM", but the window is the **timetable of one vehicle**, not a time/space graph: the rows are
  the stop list of the dry run `3a59:02ea` (transport.md 4.10 / 4.11), so the first row is the vehicle's **next** stop and
  the start station can reappear as the last row.
- **Chosen vehicle** = `6a1a:A28E` (`DS:0xA28E`) = AV.DAT word `0x131E` (formats/saves.md), written only by this
  window's grid click (`4a2b:0bc5`, `0bf9`): the last chosen vehicle is remembered and saved, and the page opens at it.
  PLAN COMO holds 15 = TRAIN 16 *(verified: file + capture)*.
- An empty slot (model 0, trace error 6) keeps the previous rows (`5c31:DDBE` is not cleared) but draws them only as
  empty grey rows, which still size the scroll bar; a vehicle not on the map (error 7) clears the rows first. No message
  box (unlike windows 34 / 39). ZUGTYP shows `-------` and the speed class `     -` as cells on box colour 8. The 0x90
  end-of-list bar exists only for a non-empty slot and marks the first *visible* empty row; with model 0 there is none.
- Quirks: slot 30 (the 30th train) is treated like a bus (`A28E < 29` test, platform `-`); a pass row that carries the AB
  mark has flags 8 and shows "15:00"; `4a2b:0b04` prints the event code with `number_print` at (5, 5) after an event (a
  debug number; visible effect *hypothesis*, not in a capture). Esc / right click returns to window 5.
- **Remake** (`game_info.cpp`, `GameSession::diagram_vehicle`; page Fahrpläne, no sim change): of the 10 gaps of the
  first review, 1–9 are done: 1 rows from the stop list in travel order; 2 platform + 1 and `RANG.` (`-` for buses);
  3 arrival `HH:00 AN`, AB row `--:--`, departure `1ST ABFH.` / `HH:00` / pass fillers; 4 stop glyphs by flags (0x51,
  0x62/63, 0x64/65, 0x66/67); 5 ZUGTYP model name + HOCH / MITTEL / NIEDER, empty slot `-------` / `     -` on colour 8;
  6 the original captions BAHNOF / HALTESTALLE (typos kept); 7 initial vehicle and write-back through `0x131E`; 8 digit
  ink by "on the map", bus cells 21-30 as red `--`; 9 the end-bar rule above. Left out: 10 the debug number
  (*hypothesis*).
- **Station click on the map:** the popup "BAHNHOF MINITALK" of the captures is the station window 85 (16.6) for the
  station named MINITALK (record 2 of PLAN COMO); BAHNHOF is the fixed caption. Not a separate feature *(verified:
  capture + map file)*.

### 17.4 BMP-ABZUG (`4ccc:0324`, `4ccc:0040`)

Button 1002 of pages 0 and 1, 1000 of page 2 open window 29 at (440, 16) (text input at (352, 96)) with the name `A4`.
BESTÄTIGEN writes `<name>.BMP` (space, `.` and `/` become `@`, at most 9 characters, `4ccc:05fc`) in the game folder
and draws window 29 again (only ABBRECHEN / Esc close it, 4.4.3):
the rectangle (32, 96) 560 × 352 – the whole page with the name bar – as an 8-bit BMP: file header `BM`, size
w·h + 0x436, reserved 0, data offset 0x436; info header 40, w, h, 1 plane, 8 bits, no compression, image size w·h,
resolution and colour counts 0; 256 entries B, G, R, 0 with every 6-bit DAC value v of the current palette
(`DS:0x1F2A`) written as 4 v + 2; then the rows from the bottom up, w bytes each, no padding. A failed write shows
window 92 at (32, 360) *(code; verified: headless DOSBox 2026-12-06, LINIEN of a fresh COMO game: `A4.BMP` of
198,198 bytes with exactly this header, all 256 entries 4 v + 2 with a 0 byte, and the 560 × 352 rows from the bottom
up equal to the screen capture taken just before BESTÄTIGEN; the remake's `encode_bmp()` writes the same layout)*.

Remake (`windows/game_info.cpp`, `bmp_export.cpp`): pages 6–9 as above at the page's place in the dialog area;
`encode_bmp()` writes the original's file from the screen palette; the 1/4 thumb also steps one column per scroll key
and jumps to a click on the bar (the original drags it). Pixel checks: Gesamtplan 1/8 and 1/4, Linien (ZÜGE) and
Fahrpläne (train 1) are identical to the oracle's pictures of the Berlin snapshot at 10:00 *(verified: oracle)*.

### 17.5 Patches and Spielregeln pages (remake only)

The two rule pages of the System menu (and of Spielinfo's PATCHES / SPIELREGELN) list the rule options of
[`../modding/rules.md`](../modding/rules.md): *Patches* every `fix.*` option under a heading per area, *Spielregeln*
the `tweak.*` options under the headings WIRTSCHAFT, STRECKEN, GEBÄUDE, SPIELENDE, SPIELABLAUF and last MOGELN
(ECONOMY, ROUTES, BUILDINGS, GAME END, GAME, CHEATS; at most seven entries per group, so BAU / CONSTRUCTION was
split into lines and buildings, owner decision 2026-12-07; #179: MOGELN holds monthly payment, start money, higher loan limit, no tax, no
bankruptcy and no takeover, VOLLE AKTIENMENGEN moved to WIRTSCHAFT; only the page order, the keys stay), a number field
below its switch while that is on. WIRTSCHAFT: bank always open, 64-bit cash, full share volume, land content
surcharge, green without material (#224); STRECKEN: ramps, station with rails, larger country station (#220), own
portals, easier tunnels, S-Bahn on any platform; GEBÄUDE: demolish the town, build over, project builds over, project
on map, unlimited catalogue, free building placement (#195), reserve buildings (#230); SPIELABLAUF: freight per stop
(#200), real-time random numbers, more than five ports and several airports (#363, transport.md 3.8.5j). STRECKEN and GEBÄUDE also hold the six
**rule-changing remake extras** (issue #101, before in Optionen): RAMPEN ANSCHLIESSEN, BAHNHOF MIT GLEISEN (#116),
ÜBERBAUEN (SHIFT), PROJEKT ÜBERBAUEN, PROJEKT AUF KARTE and GEBÄUDE RESERVIEREN (#230, transport.md 3.8.5i). They are program settings (`"rule_extras"` in `openA4.json`), act at once and stay switchable in a running game
(never greyed there, #148); a Classic run lists none.

**Look** *(issue #103, owner decisions 2026-12-07: variant B, badge in the heading bar; code
`app/rule_window.hpp`)*: the window has the look of Optionen (section 17): the frame of an `A4.FMT` window, centred,
as tall as the content needs within Optionen's room (the canvas less the 16-row top bar and the 32-row bottom bar,
#158; at least 340), **408 wide** like Optionen when everything fits (1440 rows: Spielregeln, since #363) and **428 wide** with the
scroll column when it does not, then as tall as the room (480 rows: 432; 1080 rows: Patches, the longer page, 1032
rows and scrolls the rest): the page title
(PATCHES / SPIELREGELN, ASC16L, centred) over a rule, then the scroll area, then, outside it, the legend and the
buttons. In the scroll area each group's name stands centred between two rules (ASC16L); each rule is one Optionen
section, **in two columns** *(issue #147)* of 194 (x 8 and 206, like Optionen's rows of two): a white heading bar `D`
with its name centred in ASC08L (`rule_heading()`; every name is worded to fit the bar next to the badge, no
small-font fallback, a test checks both languages; names and texts in player words without internal ids, #176), below it EIN / AUS (`B`, 96 + 97 wide, 1 row apart) with the chosen one green (0xCB)
and white text; the rules fill the cells left to right, 37 rows apart, a group heading starts a new row. A number
shows its value centred in a white field `E` of the cell's width instead (typed digits with `_`); a switch with a
number starts a row and its number takes the cell right of it, which stays free while the switch is off, so a click
never moves the rules below. A rule that **acts only while a new game is set
up** carries a badge inside the right end of its heading bar: a black box with a white circular arrow (7 x 7, drawn,
the fonts have no ⟳) and NEUES SPIEL / NEW GAME (ASC08S). Per the code only `tweak.start_capital` qualifies (read by
`economy::start_new_game` alone); every other option acts whenever a game runs with it, the remake extras at once.
The scroll column is Optionen's (x 407, ids 1100 / 1101), shown only when the rows do not fit, one stop per item; the wheel scrolls one stop per notch,
`+` / `-` three. **Legend** (ASC08S under a rule, 10 rows per line so the composed umlaut dots (#146) never touch the
line above; as many lines as the longest description of a rule **of that page** in German or English needs, plus the
clamp note of a value field, and the lock reasons only on a running game's page (#373):
`RuleWindow::legend_capacity(mode, read_only)`; the legend is fixed 64 columns wide whatever the canvas, so the height
does not depend on its size and the rule list gets everything else: window height minus 68 rows of chrome minus the
legend; at 640x480 that still leaves the list at least four rows of rules, a taller canvas only grows the list; a test
hovers every rule of both pages in both languages and requires no cut line): the description of the rule under the mouse (its name,
then the ORIGINAL / FIX or TWEAK paragraphs of `rule_page.cpp`); a click on a rule's heading **pins** it (the legend
keeps it when the mouse leaves; a second click releases it), as does `I` for the rule chosen with `N` / `B`; the
pinned rule's heading bar is filled light blue 0x9B (unlike the yellow hover) while it stays pinned *(#177)*. With
nothing under the mouse or pinned it shows the page hint (GILT FÜR DAS NÄCHSTE NEUE SPIEL / LAUFENDES SPIEL:
GRAUE REGELN SIND GESPERRT), the fixes profile (Patches), how the legend works, what the badge means and the keys. The heading
bars and buttons light up yellow under the mouse like `B` boxes (hover style 2). **Buttons**: ALLES AUS, ALLES EIN
(Patches: every fix, the profile `all`; Spielregeln: every tweak switch and the remake extras), OK; a running game's
page has OK only and **changes the running game's options at once** *(issue #148)*: each option whose value changed
becomes one player command `set_rule` (executed now, written to the replay journal; nothing is sent when the value
stays). Locked are every rule of a **Classic** game (as in the original) and, in Modern, the rules a running game never
changes and those the game's state forbids now (`cmd::rule_lock`: 64-bit cash off while the money needs it, the
unlimited catalogue off with more than 511 stacks, the Super Project cost fix while a project is picked, free building placement off while a freely placed building stands (reason ES STEHEN FREI PLATZIERTE GEBÄUDE. / FREELY PLACED BUILDINGS STAND ON THE MAP., #195); list in
[`../modding/rules.md`](../modding/rules.md)). Locked rules are **greyed** without touching the glyphs' shapes (#168; a
checkerboard over the 8-pixel font made titles and the NEUES SPIEL badge unreadable): the heading bar stays white, its
ink (title, badge box) and the button labels turn dark grey 0xC7 (97, 97, 97: 6:1 on the white bar, 4:1 on the interior),
the buttons are flat in the interior colour 0x0F with a grey 0x0B outline, the chosen one pale green 0xB0 with a green
0xCB outline (all indices the same in every palette bank); in Modern the locked row is then drawn at 30 % opacity over
the interior (#209: `ui::kDisabledOpacity`, `ui::dim_disabled`, a per-pixel RGB blend mapped to the nearest palette
entry; Classic and runs without a palette keep the dark grey look); their buttons have no hit boxes, and
the legend says why right below the rule's name (IM LAUFENDEN SPIEL GESPERRT: and the reason); a state lock is drawn
from the state at the page's last redraw (the next hover), the command checks it again. The remake extras always
switch (never in Classic, where the page does not list them). Ids: rule row
r 2000 + 3 r (heading), + 1 (EIN or the value field), + 2 (AUS); 1032 ALLES AUS, 1034 ALLES EIN, 1033 OK. The old
info box per row is gone (its texts are the legend's). **Value fields** (issue #104): a click starts typing digits
(Backspace deletes); **Enter** or a click elsewhere keeps the value, clamped to the option's range with a note at the
top of the legend when it was outside; **Esc** leaves the field with the old value (a second Esc closes the page).
### 17.6 Remake: the key help (issue #211, Modern only) *(remake; owner request 2026-12-07)*

**F1**, or **H** when no name is being typed (the text input window, ui.md 8.3), opens a help window over whatever is
on the screen: the title menu, the map screen, an open window or tool. It is the remake's window look (section 17,
`app_window.hpp`): frame, white title bar TASTEN / KEYS, 616 pixels wide, centred, as tall as its lines need and at
most the canvas less 32 rows. Under it, per topic (KARTE UND ANSICHT, WERKZEUGE UND BAUEN, MENÜS UND FENSTER,
SPIELTEMPO, MODERN-EXTRAS) a heading centred between two grey rules like the rule pages' groups, then one row per
binding: its keys (ASC16L, 20 columns) and what they do (49 columns, at most two lines). Below a rule: two hint lines
(ASC08S) and OK. A list taller than the window scrolls by line like the other list windows: the wheel, the arrow
keys, Page Up / Page Down (a page), Home / End and the scroll column (`ui::draw_scroll_column`). **Esc**, **Delete**, a
right click, **F1**, **H** or OK close it and restore the pixels under it (background id 2211). While it is open the
game stands still and nothing else gets input. Classic passes F1 and H on unchanged (neither does anything there); a
video, the identification form and the news picture show keep the help shut. `--press help` opens it for screenshots.

**One table** (`app/keymap.hpp`): every binding of the game, original and remake, with its keys and description in
German and English, its topic, the context it acts in and whether it is Modern only, plus machine-readable chords.
The help lists it; the executable's F11 and Ctrl+F1 (the diagnostics overlay, which F1 opened before #211), the help
keys, the tools' R keys, E / Q and the rule pages' keys are matched through it (`key_matches`, `key_char`,
`key_code_matches`); `tests/app/keymap_test.cpp` checks that
the input router's Alt / Ctrl / Shift keys, the cursor keys and the rule pages' keys are exactly the table's, that no
two bindings share a key where both act (H was free: no key of the original or the remake used it), and that every
text fits the help's columns in both languages. The table also lists the input of other issues
(#178 Ctrl + Alt, #196 Ctrl / Shift in the tools, #198 E / Q, #204 turbo, #210 Alt + wheel, #230 Alt + click reserves a
building).

### 17.7 Remake: the keybindings window and `--reset-settings` (issue #212, Modern only) *(remake; owner request 2026-12-07)*

Optionen gets a cell right of GRAFIK in the graphics rows (#180; bar TASTEN / KEYS, one button TASTENBELEGUNG /
KEYBINDINGS a column wide, hit id the last of the page: `kOptionsKeys` = 1051) that opens the keybindings window over
everything, like the help (background id 2212, game stands still, `app/keybind_window.hpp`). The cell was free, so the
row count did not change then (#260 and #262 later added a row below FORMAT / AUFLÖSUNG for AUTOSAVE and NACHRICHTEN-LOG, 17.8); the page scrolls as before when the canvas has less room (#158). The window is 624 wide (it must fit the 640-pixel title screen), frame and
title bar TASTENBELEGUNG / KEYBINDINGS, one section per **context** of the key table (ÜBERALL, KARTENBILD, WERKZEUGE,
GROSSPROJEKT, MENÜS UND FENSTER, LISTEN, REGELSEITEN, MODS, OPTIONEN, FRAGEN, NAMENSEINGABE, SCHNELLGANG, SPIELTAKT-ZEILE,
SPIELTAKT-FENSTER, VIDEOS, ANMELDEFORMULAR, HILFE; only those with a row), each binding as keys (20 columns) and what it
does (40 columns, up to three lines). It scrolls like the help (wheel, arrows, Page Up / Down, Home / End, scroll
column). Under the list: two hint lines (ASC08S; the first shows the message of the last action), ALLE ZURÜCK / RESET ALL
and OK.

- **Rebind:** a click on a row of a rebindable action turns it yellow, its keys read TASTE DRÜCKEN / PRESS A KEY, and the
  next key press is the new key (a key with Ctrl / Alt / Shift counts with them). **Esc** or a right click cancels the
  waiting. A key that another action has **in the same context** (the context ÜBERALL, valid everywhere, shares every
  context; a binding's other chords count, "any key" and the mouse do not) is **refused**: the hint reads BELEGT /
  TAKEN with the other action's description, the row keeps waiting. Not accepted either: Esc, a key without a chord,
  and for the character actions (tool variant, super-project turn, E / Q, N / B / I, + / -) anything but one plain
  unshifted key (no Ctrl / Alt / Shift, no space, no function key). The check is per context: E may be N's key because
  E acts in the tools and N in the rule pages, but not another rule page key.
  Choosing the table's own key again drops the override.
- **Reset:** a changed row shows a ZURÜCK / RESET button at its right edge (one action back to the table's keys);
  ALLE ZURÜCK / RESET ALL clears every override.
- **Which rows can be rebound (#244):** those whose handler asks the table (`key_rebindable`): the help (F1 / H becomes
  the one chosen key), full screen (F11), the diagnostics overlay (Ctrl+F1), the tools' variant key, the super project's
  turn key, **E / Q** (one row each: level up, level down), and the rule pages' (Patches, Spielregeln) **N / B** (next /
  previous rule), **I** (pin) and **+ / -** (scroll the description; one row each, `=` is the default's second key for
  +). Every other row is listed for information and says FEST / FIXED on a click, and each has a reason: the
  original's keys (Alt menus, Ctrl+S, Right Shift + cursor keys, digits, Esc, Enter ...) are polled by the input router
  with the original's codes and Classic must keep them; **Ctrl** (remove), **Shift** (build over), **Alt** (reserve) and
  **Alt + wheel** are modifiers whose held state the executable tracks by scancode and that are combined with a mouse
  button or the wheel, so a free choice of key would need a second input layer for no gain; the turbo's stop key is the
  original's Esc and its speed-up is a click; the Mods window's own keys (N / B, + / -, Space, U / D, S, O, X, P, Q) and
  Optionen's volume keys are listed as one fixed row each. The tools have no timetable keys (the timetable windows are
  mouse only). Mouse actions are fixed. F2..F10 and F12 reach the table as `ui::Key::function` (number in `ch`).
- **Arrow keys scroll the map (#256, Modern):** the original's plain cursor keys move the mouse pointer by 8 pixels
  (ui.md 4.2) and only Right Shift + cursor keys scroll; Classic keeps exactly that. In Modern, on the map screen with
  nothing modal open (`GameApp::map_arrows_ready`), the four arrow keys scroll the map like Right Shift + cursor keys
  (`GameApp::arrow_scroll`): one step of the current movement index per press and auto-repeat, or held smooth scrolling
  (`MapScroller::set_key_held`, two held keys scroll diagonally) when smooth scrolling is on; they no longer move the pointer; with a window, menu or the help in front they keep the pointer job. Four rebindable rows
  (`map_arrow_up/down/left/right`), a key with modifiers is allowed there.
- **Old keys are free:** a rebound action no longer reacts to its old key; the handlers read the effective chords
  (`key_code_matches` for the poll's character codes, Shift counts the same). The help (F1) shows the effective keys.
- **Stored** in `openA4.json` as `"keys": {"<action id>": "<chord>"}` (e.g. `"help": "f2"`, `"fullscreen": "ctrl+f11"`),
  only what differs from the table. Unknown ids, non-rebindable actions and malformed chords are ignored with a warning.
  `key_matches`, `key_char` and the help (keys column and the hint's closing keys) read the effective bindings. While the
  window waits for a key the executable's own F11 / Ctrl+F1 are not acted on (`GameApp::key_capture_active`).
- **Classic** keeps the original's keys: the app never activates the overrides in a Classic run (they stay in the file),
  and the window is not offered (`open_keybindings` is false). `--press keys` opens it for screenshots.

**`--reset-settings`** (command line, every start mode): before anything reads the file, `openA4.json` is copied to
`openA4.json.bak-<yyyymmdd-hhmmss>` next to it (local time; `-2`, `-3` ... when that name exists), then removed, so the run
and the next ones start with the default options and key bindings (the first save writes a new file). The backup's path
is logged at INFO and printed on stderr; without a settings file nothing is copied. A restart into Classic (KLASSISCH)
does not repeat it.

### 17.8 Remake: the message log (issue #262, Modern only) *(remake; owner request 2026-12-08)*

A window **NACHRICHTEN-LOG / MESSAGE LOG** (`app/log_window.hpp`) lists the messages and news items of the running game,
newest first, so a message that was clicked away can be read again. It opens with **L** (key table row `message_log`,
rebindable like the help; not while a name is being typed), from the INFORMATION menu (button NACHRICHTEN-LOG / MESSAGE LOG, 17.10; it was an Optionen button before #314) and with `--press log` (`code::message_log` 0x1F5). It is
the look and the rules of the help (616 wide, frame, background id 2262, the game stands still, one line per row,
wheel, arrows, Page Up / Down, Home / End and the scroll column; Esc, Delete, a right click, L or OK close it).

- **Rows:** per entry the date `YYY-MM-DD` (the game's year, month, day), the speaker (the box's title without its
  colon as a short label of at most 12 characters in the UI language, e.g. SEKRETÄR / SECRETARY for the private secretary, from a table of the PNAME titles in German and English (`log_speaker_label`); an unknown title is cut with a dot; for an entry without a speaker its kind; #344) and the text of the box, its lines joined and wrapped
  to 46 columns, at most three lines. A thin grey rule separates the entries. A picture-only news event (no message of
  its own in `kDialog`) is listed with a short own name from `news_title(n, german)` (`app/news_notices.hpp`: by known effect, e.g. BANK GESCHLOSSEN / BANK CLOSED, BRANCHENBOOM / SECTOR BOOM, takeover, Christmas / New Year, else ZEITUNGSMELDUNG / NEWS REPORT; own words, no game text, #313); the event id is kept as the entry's detail (`LogEntry::news`, sidecar key `"news"`). Entries of older saves with the text "ZEITUNGSBILD n" / "NEWSPAPER PICTURE n" are renamed on load.
- **Filters:** five toggle buttons across the top, green = listed: NEWS, BERATER / ADVISORS, BANK, BÖRSE / STOCKS, BAU /
  BUILD. The kind of an entry is fixed when it is recorded: news events and the holiday greetings are NEWS, loan
  reminders and the banker's refusals BANK, the broker's messages and the takeover warning BÖRSE, refusals of the
  construction tools BAU, everything else (annual report, milestones, game end, mod notices) BERATER; a message that
  nobody named takes the kind of the window it came from (Bank, Börse, a tool).
- **Jump:** a click on an entry that has a place closes the log and centres map window 0 there (`centre_map`, the
  same move as the vehicle panel's number click). Only the construction refusals have a place: the map cell and level
  of the command (`command_site`: `x, y, level`, or the screen cell `x, ys` at `view_level` = map cell `y = ys + 2 L`),
  noted by `MapToolWindow::build` (`WindowContext::note_site`) right before the message. A click on an entry without a
  place does nothing.
- **Source of the text:** the box itself. `GameApp::queue_message` resolves the message once (`resolve`, the same
  DIAL / PNAME tables, own texts and language the message window uses at that moment) and gives the result to both the
  box and the log, so the log shows what the box showed (or would have shown: the log also records a message that
  Optionen NACHRICHT = AUS suppresses, and the shown box is unchanged). The text is stored as it was resolved, so a
  later change of the menu language does not rewrite old entries.
- **Not part of the simulation:** the log lives in `GameSession` next to the sim, never inside `GameState`; recording
  writes nothing to the state, the random generator or the message buffer `6a1a:5D5A` (section 3: the buffer copy
  stays where the original does it), so the state hash and every replay are unchanged. Classic has no log (no entries,
  no window, no sidecar key); `tests/app/app_test.cpp` ("message log (#262)") checks the entries, filters, scrolling, the jump, the
  save round trip, Classic and that two games with and without the log write the same AV.DAT and map files.
- **Saved** in the sidecar key `"message_log"`, the last 500 entries ([`formats/saves.md`](formats/saves.md) 14b).

### 17.9 Remake: vehicle list, station list and history graphs (issue #264, Modern only) *(remake; owner request 2026-12-08)*

One window class (`app/insight_window.hpp`, background id 2264), the remake's window look like the help (17.6): 616 pixels
wide, centred, frame and white title bar FAHRZEUGE / VEHICLES, STATIONEN / STATIONS or VERLAUF / HISTORY, scroll column
and the footer of the help (rule, two small-font hint lines, OK). It shows a **snapshot** taken when it opens; the game
stands still while it is open (like the help). Esc, Delete, a right click, OK or the opening key close it and restore the
pixels. Data and sorting are `app/insights.hpp` (no UI), tested in `tests/app/insights_test.cpp`.

- **Opening:** the buttons FAHRZEUGLISTE / STATIONSLISTE / VERLAUF of the INFORMATION menu (17.10; they were System menu rows
  0xAD..0xAF before #314, the ids stay for `--press`) or the keys **V**, **T**, **G** (key table rows
  `vehicle_list`, `station_list`, `history_graph`, context map screen, rebindable under Optionen > Tastenbelegung; they
  do not act while a name is typed or anything modal is open). `--press vehicles | stations | history`. Classic has
  neither the rows nor the keys (`open_insight` is false).
- **Vehicle list:** columns NR (the record's name), TYP, ALTER (`nJ mM`), GEWINN (fiscal year so far, income minus running
  cost, DM = units x 10), VORJAHR, AUSL. (average load factor, `-` for freight / unknown), STATUS. Rows: every slot in use
  (trains 0..29, buses 30..49, Super Project trains 50, 51 shown as trains). Source: the ledgers (saves.md 14c) and the
  vehicle records.
- **Station list:** NAME, ART, PASSAG. (stat 6 x 10, as the station window), FRACHT (stat 0xA x 2, `-` for bus stops),
  ERTRAG (stat 8, signed 16 bit, x 10 DM), EINZUG (`demand()` of the block under the station now, transport.md 5.1 - a
  *hypothesis* for "catchment population": the original has no population per station).
- **Sorting:** a click on a heading (hit ids 3000 + column) or the digit key of the column (1..7 / 1..6) sorts by it; the
  same column again reverses. The sorted heading is a white box with a small triangle (up = ascending). Ties always
  keep slot / record order (stable). **Clicking a row** (ids 3100 + row) closes the window and the app centres the map on
  the vehicle's head cell or the station (`centre_map`).
- **History:** buttons KASSE / CASH, GEWINN / PROFIT (retained profit), EINWOHNER / POPULATION, KURS / SHARE PRICE (keys
  1..4) and 1 JAHR / 5 JAHRE / ALLES (keys 5..7; the last 12 / 60 / all monthly samples). A white plot with three quarter
  lines, a zero line when the values cross it, the curve two pixels thick, the top / middle / bottom value left (small
  font, money in DM with K / M / MRD style short numbers) and the first and last sample's date (J1/04 = game year 1,
  month 4) below. The hint lines under the windows
  name the edition's money word (DM, DOLLARS, POUNDS; #385).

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

`DS:0x0E08` holds the current number (0 = off; it is also the MUSIK option, `DIP.DAT` word 0). **While it is 0,
`music_play(n)` does nothing for every n ≠ 0** (`4820:019e`), so no trigger below switches the music on again; only a
MUSIK button does, because it writes the number before the call (`270c:0159`). Otherwise `music_play` stops the CD
(`4864:0582`); n = 0 leaves it off; at speed `DS:0x0FAA` > 61 the numbers 6, 8, 9 and 11 are **dropped after the
stop**, so `0x0E08` keeps the old number and the loop check below starts the old track again when its end time has
passed; else `0x0E08` = n and track n + 1 starts at once from its beginning, even when n is already playing (on failure
`0x0E08` = 0). `music_loop_check` `4820:0214`, called from every event poll, replays `0x0E08` when the DOS clock passes
the track's end time (endless loop). *(code; the "off" rule verified in DOSBox, issue #201)*

All 21 call sites of `music_play` *(code, byte search)*:

| n | When |
|---|---|
| 1…4 | season + 1 (`DS:0x0FC2`): **season change** at 0:00 of 1 March / 1 July / 1 October / 1 December (`1177:1723` in `sim_clock_advance`, after the month's news, the season's `1177:259a` and the palette reload `1177:1f9a`; **at every speed**), the day after a holiday at 0:00 (`1177:15d7`, when `DS:0x2A86` ≠ 0, which it clears; only at speed ≤ 61), Monday (weekday 0) 0:00 after the weekend music (`1177:19a3`, flag `DS:0x2A88`), 26 December 0:00 (`1177:1a1d`), loading a game (`55c5:17cb`, only when music is on: `0x0E08` = season + 1 first) |
| 6 | **25 December 8:00**: news 0x37 and the Christmas greeting message (3.3), then track 6 (`1177:19f3`) |
| 7 | Spielinfo window (`4a2b:002d`) |
| 8 | holiday: `calendar_day_type` returns 2 at 0:00 (`1177:2590`, also sets `DS:0x2A86` = 8 at every speed and with the music off) |
| 10 | game end (`1177:1bcd`) |
| 11 | **weekend music: Friday (weekday 4) 19:00**, only at speed ≤ 61 (`1177:196c`, sets `DS:0x2A88` = 1) |
| 9 | **never requested**: no call site passes 9; the restoring calls below only pass numbers that were current before |
| 0 | stop: `1000:06f8` and the list windows (`4917:0050`) (both set `0x0E08` = 1 first, so the stop always happens), MUSIK OHNE (`270c:0138`), the news picture show (`2767:0919`), `speak_number` |
| 1…4 (button) | MUSIK FRÜHLING / SOMMER / HERBST / WINTER (`270c:014e`): `0x0E08` = n, then `music_play(n)`: starts even when the music was off |
| restore | the previous number again after the picture show (`2767:0bb9`), after Spielinfo (`4a2b:0312`), after `speak_number` (`4c42:0516`): only when it was ≠ 0, with `0x0E08` = 1 written first (so at speed > 61 a dropped 6/8/9/11 leaves `0x0E08` = 1); `2ef4:01e1` replays `0x0E08` (CD resume) |

**Order at 0:00** (one tick): `sim_clock_advance` first runs the new day (end of the holiday music) and the new
month (season change), then `sim_hourly` runs the hour-0 job (`calendar_day_type`, holiday music) and after it the
weekday / date checks (Friday 19:00, Monday 0:00, 25 December 8:00, 26 December 0:00). So a holiday Monday after the
weekend music ends with the season music, and the holiday music ends at 0:00 of the next day. *(code)*

**Season change, player's view** *(verified in DOSBox, vanilla EXE, issue #201)*: the seasons are Mar–Jun (music 1,
CD track 2), Jul–Sep (2, track 3), Oct–Nov (3, track 4) and Dec–Feb (4, track 5); 1 June and 1 September change
nothing. At 0:00 of 1 March / July / October / December the running track is cut off and the new season's track
starts at once (not at the end of the current track), independent of the time of day, the day/night option and the
game speed (seen at speed 0 and 80, i.e. also in SCHNELLGANG). The month's news (October 0x58, December 6 "Der
Winter ist da!") comes first: the picture show stops the music, its close restores the old number and the season
call follows in the same tick. With MUSIK OHNE nothing starts (`0x0E08` stayed 0 over 1 December). While the game is
paused the clock stands still, so the change waits for the next 1st of the month.

So track 9 of the CD (music number 9 = CD track 10) is never played by the German CD build *(code)*; the earlier note
"6 on Friday 19:00" was wrong (that is 11).

The options window's MUSIK buttons set the `DIP.DAT` music value 0…4 ([`economy.md`](economy.md) 13.1). The remake
plays the imported FLAC tracks (`audio/trackNN.flac`, [`../installer.md`](../installer.md)); floppy editions would map
the same numbers to their synthesizer songs.

### 18.3 The remake's sound board (package G12)

`src/app/include/oa4/app/audio/sound_board.hpp`: `MusicDirector` is the table above as a state machine (unit-tested
with dates), `SoundBoard` plays clips and music through an `AudioSink` (the executable: two streams on the platform
audio output; headless runs get SDL's dummy driver). Clips are looked up by name in the data folder (`.VOC`, `1nnd.CD`);
music number n plays `trackNN.flac` with NN = n + 1 of the first edition that has tracks, decoded in the background and
looped. Missing tracks, clips or audio device are logged once and stay silent (a failed start sets the number to 0, as
in the original).

- Hooks in place: `TURNPAGE.VOC` from the bottom-bar dispatch (0x89…0x8C), `ENTRBANK.VOC` when the remake's bank
  opens (G9 moves it into `windows/bank.cpp`), the message-box voice (`TitleFlow::voice`), the clock triggers per
  tick, season music when a game is started or loaded, track 10 at the game end, music off on the title screen
  (except after the game end).
- For later packages (`WindowContext::audio()` → `AudioService`): `play_clip(clip::stock)` when the Börse opens (G8),
  `NEWS.VOC` (through the voice hooks, so its end and an Esc are seen) + `interrupt_music(0)` / `restore_music()`
  around the news picture show and its animated variant (done 2026-12-05 / 2026-12-06, sections 3.1 and 3.2), `interrupt_music(music::spielinfo)` / `restore_music()` for Spielinfo (G11), `speak_number(n)` for the game-end
  number, `play_music(n)` for the MUSIK buttons (G10). A clip asked for twice in one frame plays once, so a window
  and the game flow may both call it.
- Not copied: the stop (0) under the list windows and the options window; the remake keeps the music there.
- `MusicDirector` follows 18.2 including the "off" rule (#201): `play()` ignores n ≠ 0 while `current()` is 0;
  `choose(n)` is the MUSIK button (`SoundBoard::play_music`); `game_started(state, speed, music_on)` gets
  `SystemUiState::music_mode != 0` (MUSIK OHNE keeps a new or loaded game silent); `restore()` sets 1 before replaying
  a saved number ≠ 0. The clock triggers run at the hour change in the original's 0:00 order (holiday end, season,
  holiday, Friday, Monday, 25 / 26 December); the season change has no speed rule. A new or changed track starts at
  once on the music channel (the old one is stopped in the same tick), for the imported CD tracks and a mod's
  `music/TRACKnn` alike, in Classic and Modern. The remake's music volume 0 keeps the channel silent while the
  number still follows the rules, so turning the volume up plays the right season.
- *Hypotheses (not checked in DOSBox):* a new game starts the season music like a loaded one; the hold of the speed >
  61 rule lasts the rest of the old track.
- **English floppy edition (#279):** there is no CD audio; music number n plays `NW<n>.ADD` through the AdLib driver
  (format and driver: [`formats/adlib-music.md`](formats/adlib-music.md)). The sound board uses it when no CD tracks are
  imported and no mod provides number n (#379: with CD tracks present it never plays AdLib in automatic): the song is synthesised live (own OPL2 emulation `formats::Opl2`, sequencer
  `formats::AdlibSequencer` = a port of the driver, register-exact against the original driver) and queued on the
  music channel at 49,716 Hz. Differences from the CD build, read from the floppy's `music_play` (`_.EXE` 24b5c):
  numbers 5, 6, 7 and 10 play once, then the season track resumes (#379, as the CD build's loop does; not after 10, the game end, and only after the interruption's restore for 7), all others loop in the driver; at game speed > 61 a dropped
  request (6, 8, 9, 11) is ignored **before** the old music is stopped, so the old song simply plays on (no silent
  hold).
- Settings (`openA4.json`, `Settings` in `user_data.hpp`): `music_volume` and `effects_volume`, 0…100, default 100;
  0 = off (effects 0 = the original's digital sound off, which also silences the voices). They belong to the remake
  section of the Optionen window (its last content row; not in Classic), which calls `settings_changed()`: it passes
  them to the sound board and saves them.

## 19. Code addresses of sections 2.8–2.11 and 8–18 (proposed names)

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
| `1822:0d80…1088` | (part of `fmt_draw_window`) | window content hooks, 2.8 |
| `1822:16e8` / `19ec` | `fmt_widget_draw` / `fmt_grid_entry_add` | `P` widgets, 2.9 |
| `1822:1e9c` / `1ee2` / `2dca` | `widget_name_field` / `widget_info_frame` / `widget_level_column` | `P` 6, 7, 9 / 20 |
| `33d2:05a0` | `model_list_draw` | `P` 10–13: `SYARYO<k + 1>.256` |
| `33d2:03ac` / `0752` / `03f2` / `05e0` | `train_buy_hook` / `train_model_frames` / `train_buy_state` / `model_card_draw` | 16.4.1 |
| `3465:033e` / `0538` / `036a` | `bus_buy_hook` / `bus_model_frames` / `bus_buy_state` | 16.4.1 |
| `36bd:10d2` / `27ee` / `1748` / `2e6a` | `schedule_hook` / `bus_schedule_hook` / `schedule_station_draw` / `schedule_cross_draw` | 16.4.1 |
| `36bd:3830` / `3908` | `cross_save` / `cross_restore` | 16.4.1 |
| `3df6:0b4c` / `0c74` / `0d06` | `network_map_draw` / `network_group_large` / `network_cell_colour` | 16.4.1 |
| `2282:3422` / `3826` / `36e2` | `fmt_picture_draw` / `tile_picture_compose` / `picture_builtin_cells` | `I` / `J`, 2.10 |
| `2282:4072` / `361e` | `picture_sprite_list` / `office_row_pictures` | 2.10 |
| `1822:2568` / `2b74` / `2c1e` | `chart_grid_draw` / `chart_backdrop` / `chart_redraw_offscreen` | 2.11 |
| `2965:3c49` | `draw_rect` | rectangle primitive (mode 0 line, 1 outline, 2 filled; colour, 0x0F) |
| `2965:1386` | `cursor_hide_in_rect` | hides the mouse cursor when it is inside a rectangle |
| `4e91:09ac` / `04b2` / `05d2` / `07fa` / `08ac` / `066a` / `0542` / `1126` | `sales_graph_draw` / `sales_cash_hook` / `sales_rows_hook` / `sales_totals_hook` / `sales_totals_draw` / `sales_rows_draw` / `sales_cash_draw` / `sales_cursor_protect` | 11 |
| `518d:088c` / `0b5e` | `stock_list_draw` / `stock_info_draw` | 15.1 |
| `58e8:0008` / `0054` | `milestone_message` / `milestone_window_stub` | 8.1 |
| `3df6:1884` / `23b8` | `vehicle_panel_info_redraw` / `vehicle_panel_redraw` | 10 |
| `4c42:043a` | `speak_number` | 18.1 |

## 20. Remake: map overlays (issue #261, Modern only) *(remake; decided by Claude for the owner's request 2026-12-08)*

Five switchable info layers over the map view. **Classic never shows or reads them** (no key, no button, no hit box,
the map picture is the original's pixel for pixel).

- **Open (#320, replaces the first button of #261):** the key **O** (`KeyAction::map_overlay`, rebindable under
  Optionen > TASTENBELEGUNG, context `map_screen`, help group *Map and view*) steps directly none -> land value ->
  population density -> passenger demand -> station catchment -> material -> none, without the menu (`--press
  overlay`, `overlay2` .. `overlay5` do the same). The mouse uses the **square button** of window 0's panel, the
  single-view picture of event 0x9B (column + 26..40 x 385..401; the extra button above the movement index is gone).
  The original runs 0x9B only to end the dual view (4.4.2): with one view it does nothing, so the remake can use it.
  **Decision (with #321):** in Modern the square button is the overlay button *in every state* (one view, two, three);
  splitting works only through the TEILEN button (4.4.2). The square buttons of windows 1 and 2 (0xD0, 0x7 9B + 0x700)
  open the menu of their own view and show their own icon (#327, #354). Classic: the button is the original's (ends the dual view), nothing changes.
  *Icon:* with the overlay off the button is the original's picture pixel for pixel (the pixels are saved when the
  panel is drawn and put back). With an overlay on, the button shows the original's square frame (10 x 9, black, at button column 2, row 4) with an own pixel icon in its inside (8 x 7; `overlay_icon`, `app/map_overlay.cpp`, drawn on every shown panel, #327): six glyph rows in black plus a colour bar as the last row, 8 pixels wide in the overlay's five legend band colours (`a`..`e`); some marks use yellow / orange (population windows, material) or the catchment's dark and mid blue (centre dot, radius line):
  land value the edition's currency sign (DM for the CD and the German floppy, `$` US, the pound UK, from
  `economy.currency`), population density small houses, demand a person with an arrow, catchment a circle with a
  radius line, material a crate. *Menu:* a click on the button opens the window `overlay_menu` (registry entry, built
  in memory, background id 2135) left of the panel column and ending at the button (like the level menu): six rows
  of 18 pixels, OFF first, then the five overlays by their DE / EN names; each overlay row has its five legend
  colours as swatches left of the name; the current overlay's row is green (the chosen look of the options windows).
  A row click closes the menu and switches (`GameApp::set_overlay_kind`, the icon follows), Esc or a right click closes
  it unchanged, the key O is ignored while it is open. It works while a map tool is open.
- **Picture:** after the map is drawn (every view: window 0, the dual and the third view, magnified or not, HD art on)
  each map cell with a level 1..6 gets a tinted diamond: the cell's surface diamond (`render::cell_diamond`, so slopes
  and the 180 degree view are right), every pixel blended 45 % with the overlay colour in RGB with the screen palette and
  stored as the nearest palette entry (like the ghost preview and the 30 % disabled look, #209). Cells are visited
  front to back and every pixel is tinted once (a cell with level 0 still hides the cells behind it). Buildings
  that rise above their diamond keep their upper part. HD art: the tint is drawn into the 8-bit map picture *after* the
  HD snapshot is taken, so the tinted canvas pixels differ from it and stay in front of the HD layer.
- **One overlay per view (#354):** every map view (window 0..2) has its own overlay (`GameApp::overlays_`, session
  only: the overlay is not in AV.DAT, so it is not saved). The square button and the overlay menu of a view change only
  that view; **O** changes the view under the pointer (`view_at`), view 1 (window 0) when the pointer is over no view; each
  button shows its own icon; each view tints with its own levels. A new split view starts with the overlay of the view it
  splits off; closing the split (TEILEN rules, #321) leaves the remaining main view with its own overlay, and when
  window 2 moves up (`close_view`, `fit_third_view`) its overlay moves with it. The hourly levels are cached per view; a
  view with the same kind, hour and station copies the levels of an earlier view instead of computing them again.
- **Legend (#355):** shown **only while the pointer is on the square button of a view whose overlay is not off** (per
  view; hidden at once when the pointer leaves, the map picture is redrawn so no remnant stays, like the quick note
  #331); also hidden (and the map redrawn) when the overlay menu opens from the button, so the menu's saved background
  holds no legend (#384). A grey box with black frame, placed clear of every open window (UMSATZ bar, tool windows), the panels, the
  button and the bottom bar: first left of the panel at the button's height, then above that, then the first free spot
  in the view (bottom left first); with nothing free it is drawn on top but inside the view. Content: title, note, a five-swatch colour bar with low / high
  labels and single swatches for the markers. Texts in DE and EN (`overlay_legend`), upper case in the 8-pixel small
  font.
- **Levels** (all read from the running game; nothing new is stored, nothing is saved). Each cell gets level 0 (not
  tinted) .. 5 (a band) or 6 (a marker). `band(v, max) = 0` for v = 0, else `1 + (min(v, max) - 1) * 5 / max`.

  | Overlay | Per | Value v and max | Spec |
  |---|---|---|---|
  | Land value | cell | price class `min(15, (9 landclass + 2 c0 + c1 + 3 c2 + c3) / 16 + 1)`, max = the highest class on the map | [`city-and-market.md`](city-and-market.md) 2 |
  | Population density | 8 x 8 block | `((c1 + c2 + c3) / 2 + c0) / 2` of the block nibbles (the hourly population index, 1.9, for one block), max = the densest block | 1.9 |
  | Passenger demand | 8 x 8 block | `demand(x, y)` at the current hour and day type, negative = 0, max = the block with the most demand now. Computed before demand()'s integer divisions (`demand_fine`, factor x s): by night demand() truncates to 0 for nearly every block (peak 2 at 03:00 in Göteborg), which blanked the overlay from 0:00 to about 6:00 (#335) | [`transport.md`](transport.md) 5.1 |
  | Catchment | station | the block(s) of the HEAD car at its stopping positions: 5 (demand reads the head car's cell, transport.md 5.1, while the stop test uses the middle car, 4.6: a train's head is up to (n - 1) / 2 cells before or behind a platform cell along the axis, n of the longest train on the map; a bus stops with its head on the stop cell; so the area follows the fixed 8 x 8 grid and may lie left or right of the anchor, or span two blocks; #332); a *chosen* railway station also the cells within Chebyshev distance 18 of its FIRST TRACK CELL (anchor + 1 step, the start of the freight search, 5.3): 3; the anchor cell: 6. A bus stop has no freight reach. No chosen station: every station's block and anchor | 5.1, 5.3 |
  | Material | cell | units of the stock pieces `0xFB..0xFE` (1..4 each) summed over the cell's 12 track levels, max 8; the factories (subsidiary category 0, the producers) are marker 6 | city-and-market.md 1.8, transport.md 5.3 |

  The station of the catchment overlay is the one under the mouse: the pick cell (`render::pick_cell` on the real
  heights, the view under the mouse) and the nearest station anchor within 4 cells or bus stop within 1 cell
  (`station_near`); leaving a station keeps it chosen, a new overlay starts again from "none chosen". The movement of
  material by trains is not in the state, so "flow" is shown as the sources (factories) and the stock they leave.
- **Speed:** the levels are recomputed only when something they read changed: the overlay or the chosen station, a
  new game hour (the stamp is session, year, month, day, hour), or another game; never per frame. A paint costs one pass
  over the cells in view with a per-palette lookup table; the map is redrawn only as often as without an overlay (the
  levels changing sets the map dirty once).
- **Code:** `render/overlay.hpp` (colours, bands, `OverlayTinter`), `app/map_overlay.hpp` (levels, legend, cycle,
  `MapOverlay`), `app/game_app_overlay.cpp` (key, button, legend, refresh); tests `tests/app/map_overlay_test.cpp` and
  the last cases of `tests/app/app_test.cpp`.

## 21. Remake: the replay viewer (issue #266, Modern only) *(remake; decided by Claude for the owner's request 2026-12-08)*

A recorded game is played back deterministically with the player's input locked. **Classic neither records nor shows
it** (no menu row, no `--replay`, no keys; `GameApp::open_replay` and `record_replay` return false).

- **Recording:** every Modern game keeps how it started (`ReplayOrigin`: the map or save files exactly as read, the
  arguments of `new_game()` / `load()`, the "loaded before the first new game" flag) and the simulation's command journal
  (`Simulation::journal()`: every player command with its tick, `set_rule` included; docs/building.md). The
  replay folder `<user dir>/replays/<MAP>-<yyyymmddhhmmss>/` (`REPLAY.JSON` + `START/`, `app/replay.hpp`) is rewritten
  after every save, autosave and quick save, at the game end, when leaving for the main menu and on Beenden. Not
  written while a replay is shown.
- **State hash:** `GameSession::state_hash()` = SHA-256 of the save set after `sync_set()` (AV.DAT without the words the
  UI keeps there: cameras / zoom / levels / satellite 0x3E..0x83, tower group 0xC8, tool variants 0x106..0x119,
  diagram vehicle 0x131E), the map and vehicle files, the random generator (state, action counter, ticks) and the tick
  count. Every 52,416 ticks (one game week; 312 ticks an hour) the first 16 digits are stored as a checkpoint; the full hash
  of the final state (after the commands due at the end tick, `Simulation::run_due_commands()`) is stored too.
- **Playing:** `ReplayPlayer` starts the game from `START/` (`start_replay_session`), schedules the journal
  (`Simulation::schedule`) and locks the input (`Simulation::set_input_locked`: `submit()` is ignored, `execute_now()`
  answers `Reason::replay_locked` and journals nothing; the ghost preview `check()` still works). The app's tick loop is
  replaced by the replay's pace: eight steps, the game speeds 20 / 40 / 60 / 70 / 80 and the turbo x2 / x3 / x5 at 80 (default
  step 2 = speed 40); the work per frame is capped like the turbo's. Events of the replayed game run through
  `handle_events` (so the message-buffer quirk of the original behaves as recorded) and the boxes are dropped; no picture
  show, message box or programmed pause appears. The map screen, camera, windows for looking and the lists work as always;
  Spiel sichern is allowed.
- **Keys** (`GameApp::replay_key`, only while nothing modal is open): Space pause, `+` / `-` speed step, `.` one day (pauses),
  `[` / `]` previous / next month start, Page up / down one year, Home start, End end, Esc back to the title. A jump
  forward plays on; a jump back **re-simulates from the start** (a save cannot stand in for a checkpoint: loading moves the
  clock to the next full hour). Jumps run over several frames (40 ms of work each); the overlay shows "...".
- **Overlay** (`draw_replay_hud`, top left of the map view, ASC08S on a black box, redrawn with every map repaint): date and
  hour, speed step / 8, percent played, "PAUSE"; the last executed command as `n/total T <tick>: <command text>`; on a
  hash mismatch two yellow lines (the tick and both hashes); at the end "END OF THE RECORDING"; the key hint.
- **Desync:** a checkpoint or final hash that differs stops the playback (`ReplayPlayer::desync()`), logs an ERROR with the
  tick, date and both hashes and shows the yellow overlay lines; so does a game that ends before the recording does. Home
  starts again.
- **Entry:** the title System menu has the row **WIEDERGABE / REPLAY** (`ui::system_menu::replay_view`, 0xB0, above Beenden)
  only while a replay folder exists; it opens a window with the newest eight replays (`Text::replay_view`, map name and end
  date), a click opens one at the start of the next frame. `--replay <folder>`, `--replay-at YYYY-MM-DD`, `--press replays`.
- **Limits:** the replay holds what the commands carry. Things the UI does to the game outside a command (the day/night
  option's base prices, text a window writes into the message buffer, mods whose scripts differ) are not recorded: the
  hash then reports the difference. `tweak.real_time_rng` games are not reproducible. The mods of the recording are not
  stored: watch with the same mods.
- **Code:** `app/replay.hpp` / `replay.cpp` (file, player), `app/game_app_replay.cpp` (viewer, overlay, list),
  `Simulation::set_input_locked`, `GameSession::state_hash`; tests `tests/app/replay_test.cpp` (record = replay, jump =
  straight, lock, desync, damaged folders) and the last cases of `tests/app/app_test.cpp`.

### 17.10 Remake: the INFORMATION menu in Modern (issues #314, #315) *(remake; owner request 2026-12-08)*

Window 5 (INFORMATION) keeps its three original buttons GESAMTPLAN, LINIEN and FAHRPLÄNE (hit ids 1000..1002) and gets four
more below them in exactly the same style, height (18) and pitch (19): **NACHRICHTEN-LOG / MESSAGE LOG** (1003),
**FAHRZEUGLISTE / VEHICLE LIST** (1004), **STATIONSLISTE / STATION LIST** (1005) and **VERLAUF / HISTORY** (1006). The window
is 144 x 172 (96 + 4 x 19). If a label is longer than the buttons allow (8 pixels a letter plus 8 slack), the window grows by
the difference and **all** buttons and the heading bar get the same new width (`app/src/windows/info_menu.hpp`,
`info_menu::build`); it stays centred on the original's place and is moved to lie on the canvas. A click on one of the new
buttons closes the menu (and, when it was opened from the System menu, the System menu) and opens the window
(`SystemServices::open_info_tool`, executed by the app after the menu has closed, so the redraw does not paint over it).
The keys L, V, T and G stay. Classic and an A4.FMT whose window 5 has another shape keep the original three-button window.
The System menu lost the rows FAHRZEUGLISTE / STATIONSLISTE / VERLAUF and Optionen the NACHRICHTEN-LOG button (the last Optionen row,
MUSIKQUELLE, is now alone in its row at the full page width; the content height 737 is unchanged).

**Key I (#315, Modern only)** (key table row `info_menu`, group windows, context map screen, rebindable under Optionen >
Tastenbelegung, setting id `info_menu`): opens the INFORMATION menu on the map screen of a running game; while the menu (or one of
its pages) is open, I closes it. Not while a name is typed, a video plays or anything else modal (help, log, lists, a
window) is open. The original has no key for it, so Classic has none. `I` was free on the map screen and in the editor; the
rule pages use it for pinning an info box (their own context). Tests: `tests/app/windows/game_info_test.cpp`,
`tests/app/app_test.cpp` ("INFORMATION menu (#314, #315)").
