# Texts and text layout files (German CD build)

Work package M2 (own words, clean-room rule, ADR 0009). Sources: the German CD files, `_.EXE.orig` (Ghidra 12.1.4 +
capstone) and, for comparison only, the files of the own US *C.E.O.* copy. Tags: *(code)* read from the code,
*(data)* seen in the files, *(hypothesis)* interpretation. Address conventions as in [`../main-loop.md`](../main-loop.md)
(image offset = file offset - 0x5E00; DS offset = image offset - 0x64440). No game text is reproduced beyond short
example lines.

## Overview

| File | Size (DE) | What | Used by |
|---|---|---|---|
| `A4.FMT` | 34,418 | **window layout script**: 96 windows (0..95), each a list of drawing/button records in plain ASCII | loader `1822:02a4`, renderer `1822:0376` *(code)* |
| `DIALH.TXT`, `DIALF.TXT` | 17,221 each | **message texts** (210 fixed-size records of 82 bytes); H = *homme*, F = *femme* (hypothesis, see below) | message box `403b:00e6` *(code)* |
| `PNAME.TXT` | 1,333 | **speaker titles** (37 fixed-size records of 36 bytes) with portrait number | message box *(code)* |
| `BRAND.DAT` | 324 | 36 company brand names, 8 characters + NUL each (parodies of real brands) | loaded once in `main` into `DS:0x27A0` *(code)*; consumer not traced |
| `NAME.DAT` | 10 | `masculin ` or `feminin ` + the player's "personal save file" code + NUL, written by `ACCRED.EXE` (the launcher's identification form, `accred.md`) at every start | loaded in `113c:00ae`, then `DS:0x2985` set to 1 *(code)* |
| `HENKOU.DAT` | 1,536 | byte table, values 0..15, looks like a 2x2 tile expansion map; not text | `1177:25e6` together with `TILE.DAT`, `TV.DAT`, `WIDE.DAT` (graphics set, only when its argument is > 7) *(code)* |
| `ENDING.DAT` | 2,742 | binary table with 0xFFFF terminators; not text (ending sequence, *hypothesis*) | `main_loop` setup `1177:0108` *(code)* |
| `LIESMICH.TXT` | 127,909 | German readme/help text, CP437, CRLF; **not referenced by the EXE** (0 hits) | nobody *(code)* |

Edition comparison *(data)*: `ENDING.DAT` and `HENKOU.DAT` are byte-identical in the US build, `BRAND.DAT` differs in
one name, `DIALF`, `DIALH` and `PNAME` have the same sizes (17,221 / 17,221 / 1,333) with English text, `A4.FMT` is larger
(35,125 bytes, 1,219 lines vs 1,102) but has the same 96 windows and the same grammar. The format is therefore
language-independent; only content differs.
Window by window *(data, German CD vs. English floppy build A and US CD)*: windows 2, 49 and 52–54 differ in height,
3 and 4 are empty in the German file and filled in the English ones, 57–60 are filled only in the German file, 14
differs in the US file; every other window has the same size and the same button / hit records (`A B C b c I M`) in
the same order, some with moved buttons or extra text lines (e.g. 79). This is what the remake checks before it shows
an English edition's window over German data (#169, ui.md 8.5).

## Character set *(data, code)*

- The game font is an **8x8 upper-case font**: all texts are upper case, one character is 8 pixels wide (the layout
  code computes text width as `length * 8`) *(code)*.
- **Umlauts are stored as three lower-case letters** that the font draws as glyphs: `f` = Ae (A umlaut), `g` = Oe
  (O umlaut), `h` = Ue (U umlaut). There is no sharp s (`SS` is used) *(data)*. The same mapping holds in the strings
  inside the EXE and in `PNAME`/`DIAL` *(data)*.
- **8-pixel fonts (`ASC08L/S`, record types 5/6/7) end at code 0x63** and so have no `f`/`g`/`h` glyphs: those codes
  are drawn blank. The remake draws A/O/U there with two dots above the cell (`draw_text8`, issue #146; the sharp s
  is spelled "SS" by `to_small_text`, issue #28) and tests every remake text for dropped characters.
- Other lower-case letters and the high ASCII range are **pictogram glyphs**, used in `A4.FMT` records of type `3`/`4`
  (and a few text records): `v w x y z { | } ~ DEL`, `0x80..0x87`, `0x8C..0x8E`, `0x9C 0x9D`; two consecutive codes form
  a 2-glyph-wide icon (e.g. `vw`, `xy`, `z{`) *(data)*.
- The loader that scans for `@` treats every byte `>= 0x80` as the lead byte of a 2-byte character and skips the next
  byte; a leftover from the Japanese original (Shift-JIS), harmless here because the glyph codes are followed by a
  comma *(code)*.
- Line ends are CR LF; `PNAME.TXT` and `DIAL*.TXT` end with a Ctrl-Z byte (0x1A) *(data)*. `LIESMICH.TXT` is plain
  CP437 (ue = 0x81, ae = 0x84, oe = 0x94, sz = 0xE1) *(data)*.
- Some DIAL records (roughly 165 to 207 in the German build) are French, not translated *(data)*.

## `A4.FMT` window layout script

### Loading and lookup *(code)*

1. `1822:02a4` loads the whole file into a far buffer (limit 0x9000 bytes) and scans it once. Every `@` starts a record;
   the **offset of that `@` from the buffer start** is stored in a table of 96 words (`DS:0x6454`, far pointer).
2. For each window it also reads the id (ignored), then the window **width** and **height**, and stores `width/4` and
   `height/4` as bytes in two tables (`DS:0x6462` width, `DS:0x645C` height).
3. The loop stops after 95 or 96 records (counter limit 0x5F) or at end of data.
4. A window is therefore found **by its position index** (the n-th `@`), not by comparing ids; the id numbers in the
   file are simply 000..095 in order. The length of a record is `offset[n+1] - offset[n]`.

The renderer `1822:0376(window_id, x, y, ...)` makes the record the current read source, reads id, width, height, draws
the window frame (rectangles and a bevel from a 10-entry table at `DS:0x375C`, 12 bytes per entry), then runs the record
interpreter below. Windows 70..72 (full-width bars) are the **clipped** ones: they are clipped by their own header, all other windows use the full screen rectangle 0,0..639,479 *(corrected, see ui.md 2.7)*. Further parameters carry a scroll/origin offset and a far pointer to the **hit-box registry** (below)
*(code, details partly guessed)*.

### Grammar *(code, data)*

```
file      := record*
record    := '@' NNN ',' WWW ',' HHH ',' CRLF  line*  CRLF
line      := TYPE ',' field (',' field)* ',' CRLF
NNN, WWW, HHH, all numeric fields := exactly 3 ASCII digits (value = d1*100 + d2*10 + d3)
text field := any bytes except ',' up to the next comma (may start with a space)
```

- Numbers are **always three digits**, read by position (`1822:1104`), so `008`, not `8`. A comma in front of a field
  is skipped by the reader (`1822:11CA`); text ends at the first comma (`1822:117A`), hence **texts cannot contain
  commas**. CR is skipped; an unknown type letter is ignored and parsing resumes with the next byte *(code)*.
- A record ends at the next `@` (or end of file, 0xFFFF). Empty windows (`@003,000,000,`) exist: 16 in the German file
  (ids 3, 4, 12, 25, 26, 61..69, 94, 95) *(data)*.
- Two deviations in the German file, found by the C++ reader (`read_a4fmt`) *(data)*: the last number of the `I` line
  in window 47 has no trailing comma (`...,148,000,102`), and one `0` line in window 83 has a 2-digit first number
  (`0,80,011,,`; the original's positional reader takes garbage from it). The reader accepts the first and keeps the
  second as an unknown record with the reason; everything else in all 96 windows (80 non-empty) parses as described.
- `WWW,HHH` are the window size in pixels on the 640x480 screen (typical 272x230 = file dialogs; 560x316 and 560x352 =
  big windows; 144x96 = small info menu). All other coordinates are pixels **relative to the window's top-left corner**
  *(code)*.
- The US edition uses the same grammar, only texts differ (e.g. `NEW GAME`, `MAP` instead of the German captions) *(data)*.

### Record types (first character of a line)

Handler groups come from the jump table at `1822:0C50` (types `'0'..'l'`).

| Type | Fields after the type | Meaning |
|---|---|---|
| `A` `B` `C` | x, y, w, h, text | **push button / label box** with centred text (upper case = centred); registers a hit box *(code)* |
| `b` `c` | same | same as `B`/`C` but text **left-aligned** (lower case = left) *(code)* |
| `D` | x, y, w, h, text | **title bar** (colour 0xBF); text centred; no hit box *(code)* |
| `d` `e` | x, y, w, h, text | like `D`/`E` with left-aligned text *(code)* |
| `E` | x, y, w, h, text | input/value box (colour 0xBF); no hit box *(code)* |
| `I` `J` | x, y, w, h, then 3 numbers, then about 40 more 3-digit numbers (0..255, 255 frequent) | small graphic strip drawn by `1282:3422` (pattern/colour list, *hypothesis*); `I` registers a hit box, `J` does not *(code for the field layout)* |
| `L` `l` | x1, y1, x2, y2, colour, extra | **rectangle/line given by corners** (not by size); colour mapped through a 16-entry table (0 -> 0x0B, 1 -> 0xC1, 4 and 7 -> 0x90, 5 -> 0xBB, 8 and 13 -> 0x0F, 10 -> 0x0B, 11 -> 0xCB, 12 -> 0xCC, 14 -> 0xB7, 15 -> 0xBF, others and values > 15 used as palette index); the last field `extra` is the **draw mode** (0 line; 1 outline; 2 box, see ui.md `rect_draw`) *(code)* |
| `M` | x, y, w, h | **invisible hit box** (click area, nothing drawn) *(code)* |
| `P` | x, y, n | **picture/sprite number n** drawn at x, y (`1822:16E8`) *(code)* |
| `0` `1` | x, y, text | **small-font text**; `0` and `1` draw the same *(code, corrected)* |
| `3` `4` | x, y, text | text in the **16-pixel fonts** S (`3`) and L (`4`) *(code, corrected; not pictograms)* |
| `5` `6` `7` | x, y, text | **text in font 0 / 1 / 6** (parameter = type - 0x35, type `7` maps to 6) *(code)* |
| any other | - | ignored (`0x68C` handler just resumes parsing) |

Line counts of the German file by first character *(data)*: `C` 71, `D` 50, `b` 30, `4` 28, `L` 24, `5` 24, `I` 19,
`P` 17, `0` 17, `B` 13, `6` 9, `e` 6, `3` 5, `l` 3, `d` 3, `E` 2, `M` 1, `A` 1, plus 96 `@` lines.

**Hit-box registry** *(code)*: every button/hit-box record appends a 20-byte entry to a table pointed to by `DS:0xA5BC`
(count at `DS:0xE90`): kind (2), id = `1000 + index`, x1, y1, x2, y2 (window-relative coordinates plus the call's origin),
and a flag word at +0x12 (0x2000 for ordinary buttons, 0 for `I`/`M`). Click handlers therefore see button numbers from
1000 upwards.

Example (first window, German, shortened) *(data)*: `@000,272,230,` header; `D,008,009,256,013,,` title bar;
`6,024,012, NEUES SPIEL,` title text; `B,008,026,048,041,,` preview box; `b,064,026,199,018, PLAN,` list button.

## `DIALH.TXT` / `DIALF.TXT` message texts

- **Fixed-size records of 82 bytes**: 2 prefix digits, text, NUL, the rest padded with spaces, CR LF (80 bytes of
  content incl. prefix). 210 records (0..209); the file ends with 0x1A *(data)*.
- A record is read by **index x 82** with the generic random-access reader `2e4e:0606(name, buffer, index, size)`;
  the file is never parsed as text *(code)*.
- Prefix digits: `00` or `11` in all records. The **second digit** is read by the code and passed on as a one-digit
  variant (0/1) when the portrait/voice name is built; `11` marks the "good news" messages (market up, profit, new
  options), `00` refusals and warnings *(code for use, data for meaning)*. The first digit is skipped *(code)*.
- Display: the text is word-wrapped by `403b:0004` to lines of at most 32 characters (at most 4 lines, 19 pixels
  apart), cutting at a space and treating `, . ; : ! ? )` as soft end marks; runs of two spaces inside the text are
  collapsed first *(code)*. Many records contain space runs after a comma, probably to force a line break *(hypothesis)*.
- **Two files**: `DIALH` is used when the byte `DS:0x2985` is non-zero, otherwise `DIALF`. `113c:00ae` sets that byte to
  1 right after loading `NAME.DAT` (content `masculin`), so the German build always reads `DIALH`. The two files are
  **byte-identical** in the German and the US build; H/F = *homme/femme* (male/female player) is the likely
  meaning, but it is unused in the shipped data *(code for selection, hypothesis for meaning)*.
- No placeholders: no `%`, no colour or newline codes in the records *(data)*.

## `PNAME.TXT` speaker titles

- **Fixed-size records of 36 bytes** (2 digits, text, NUL, space padding, CR LF), 37 records (0..36), then 0x1A *(data)*.
- The first two digits are a **portrait number** (00 construction manager, 01 amusement park manager, ... 22 station
  manager, 24 bank clerk, ... 31 highest); several roles share one number *(data)*. The text is the title shown
  above the message, ending in a colon *(data)*.
- `403b:00e6(speaker, dialog_index)`: the portrait number is `digit1*10 + digit2` (done in character codes with an
  offset of 0x210); four numbers are remapped when game-state flags `DS:0x2556..0x2559` are set: 0x11 -> 0x1F, 0x13 ->
  0x14, 0x1C -> 0x12, 0x1E -> 0x0C *(code)*.
- **Voice clip name** `1%02i%i.CD` (format string at DS 0x4AD8 and 0x4AE3): "1" + two-digit number + dialogue index. The
  208 `*.CD` files in the game folder are the German speech (Creative Voice data), e.g. `10034.CD` = number 00,
  text 34 *(code for the format, hypothesis for the pairing)*.
- Message codes >= 1000 use no DIAL record: the caller prepares the text in a buffer (see placeholders below) and
  `code - 1000 >= 100` selects variant digit 1 *(code)*. The box is window 0x18 of `A4.FMT` (368x112) *(code)*.

## Strings inside `_.EXE` *(code, data)*

Texts are **split between files and EXE**: refusal/news messages and window captions come from the files above;
everything with numbers and many labels live in the EXE.

- DGROUP contains about **380 NUL-terminated printable strings** in DS 0x0000..0x6EAA, about 140 of them upper-case
  German text. The US EXE has about the same count (385) in the same region with English text *(data)*.
- Clusters (DS offsets): 0x02D6..0x0A00 station labels and **vehicle class names** (20 characters, space padded),
  0x1C00 weekday and month abbreviations, 0x24xx..0x28xx file names (`base.dat`, `brand.dat`, `NAME.DAT`, `END.DAT`,
  `*.X32`, `PLT*.COL`), 0x3222 / 0x3259 the secretary's Christmas and New Year greetings
  ([`ui.md`](../ui.md) 3.3), 0x3000..0x4000 image/sound names (`*.256`, `*.VOC`, `A4.FMT`, `DIP.DAT`), 0x4ABA `PNAME.TXT`,
  0x4AC4 `DIALH.TXT`, 0x4ACE `DIALF.TXT`, 0x4C00.. C-runtime messages, 0x52D3 the greeting after the first new game, 0x5000 save paths (`!:SAV00\MB.DAT` ...),
  0x5808..0x5C98 stock-market, loan and bank messages *(data)*.
- Strings are referenced as plain 16-bit DS offsets (`PUSH 0x....`); there is no string table or text-ID system *(code)*.

## Placeholders and format codes *(data)*

- `A4.FMT`, `DIAL*`, `PNAME` contain **none**: no `%`, no escape or colour codes; line layout comes from the 32-column
  wrap and from position fields.
- Only a few EXE strings are C `printf` templates, filled by the calling code: `%s`, `%ld`, `%02i`/`%i` (e.g. take-over
  offer with company name `%s`, offered share count `%ld`, capital in billions `%ld`, railway length `%ld`), plus
  `%02X`, `%08ld`, `%s%s` (file names) and `---%` (blank percent field).

## Code addresses

| Address (Ghidra) | Image offset | Proposed name | What it does |
|---|---|---|---|
| `1822:02a4` | 0x084C4 | `fmt_load_index` | loads `A4.FMT`, builds the 96-entry record offset table and width/4, height/4 tables |
| `1822:0376` | 0x08596 | `fmt_draw_window` | draws a window from its `A4.FMT` record: frame, then the type interpreter; fills the hit-box registry |
| `1822:10e8` | 0x09308 | `fmt_getc` | reads one byte of the current record, advances the read pointer (`DS:0xDE76`) |
| `1822:1104` | 0x09324 | `fmt_read_num3` | reads a 3-digit number (skipping one leading comma) |
| `1822:117a` | 0x0939A | `fmt_read_text` | reads text up to the next comma into scratch buffer `6a1a:74DC` |
| `1822:11ca` | 0x093EA | `fmt_skip_comma` | skips one comma at the read pointer |
| `403b:00e6` | 0x30496 | `show_message` | message box: window 0x18, portrait, title from `PNAME`, text from `DIAL*`, voice clip, wrap, wait |
| `403b:0004` | 0x303B4 | `wrap_text_line` | cuts the next line (max 32 chars) at a space or punctuation |
| `2e4e:0606` | 0x1EAE6 | `read_record` | random-access read of record `index` of `size` bytes from a named file |
| `2e4e:0080` | 0x1E560 | `file_read_to` | reads a whole file into a given far buffer |
| `2e4e:000a` | 0x1E4EA | `file_load_alloc` | allocates memory and loads a whole named file, returns the far pointer |
| `2e4e:0128` | 0x1E608 | `file_read_raw` | lower-level read used by the two above and by `ENDING.DAT` loading |
| `1177:25e6` | 0x03D56 | `load_tile_tables` | loads `TILE.DAT`, `TV.DAT`, `WIDE.DAT`, `HENKOU.DAT` when the argument is > 7 |

Related, in earlier specs: `113c:00ae` (`game_init_and_run`, loads `NAME.DAT`, sets `DS:0x2985` = 1), `1000:04b8` (`main`,
loads `BASE.DAT` to `DS:0x1F26` and `BRAND.DAT` to `DS:0x27A0`).

Data *(code)*: `DS:0x6454` record offset table (96 words, far pointer), `DS:0x6462` / `DS:0x645C` window width/4 and
height/4 bytes, `DS:0xDE76` record read pointer, `DS:0xA5BC` hit-box registry pointer, `DS:0xE90` hit-box count,
`DS:0x2985` DIALH/DIALF selector, `6a1a:74DC` text scratch buffer (far segment, not DGROUP). Records are re-read from the file on every draw (no cache).

## Open points

- Meaning of the numbers in `I`/`J` records; purpose of the first digit of DIAL records;
  consumer of `BRAND.DAT` and `ENDING.DAT`; the flags `DS:0x2556..0x2559`.
- The US EXE was compared only by string layout, not for the `DS:0x2985` initialisation.
- Frame bevel table `DS:0x375C` and exact colour/pixel rules of `fmt_draw_window` are only partly decoded: enough to
  re-implement layout, text placement and hit testing, not yet pixel-exact frames.
