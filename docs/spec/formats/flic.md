# FLIC animations (`RE_<nnn>.FLC`)

The CD holds 36 news animations `RE_<nnn>.FLC`, each next to a picture `RE_<nnn>.256` (nnn = news id in decimal,
three digits). The game plays them inside that picture when a news event fires (picture show, [`../ui.md`](../ui.md)
3.2). The files are Autodesk FLIC animations, 8 bits per pixel. Reader: `src/formats/include/oa4/formats/flic.hpp`.

## Files on the German CD *(verified: every file parsed, 2026-12-06)*

| | |
|---|---|
| ids | 1, 2, 3, 5, 6, 7, 11, 13, 14, 16, 17, 21, 39, 41, 42, 43, 44, 57, 61, 68, 69, 76, 77, 82, 85, 90, 94, 95, 96, 99, 100, 103, 122, 125, 131, 132 |
| FLC (magic `0xAF12`) | 33 files, 266 × 196, `speed` 0 |
| FLI (magic `0xAF11`) | `RE_013`, `RE_039` (266 × 196) and `RE_132` (**270 × 200**), depth field 0, `speed` 0 |
| frames | 38…61 per file (header count; one more record, the ring frame, follows) |
| sizes | 1.36…3.2 MB; the played frame records average 46 KB (26…53 KB per file) |

`RE_003` is never played (news 3 always shows its newspaper, ui.md 3.2). The US CD has the same `.FLC` files (hashes
in `data/editions/`); its `RE_*.256` pictures differ (English texts).

## Layout (standard FLIC)

All numbers little endian.

| Offset | Type | Field |
|---|---|---|
| 0x00 | u32 | file size |
| 0x04 | u16 | magic: `0xAF11` FLI, `0xAF12` FLC |
| 0x06 | u16 | frames of one pass (the ring frame after them is not counted) |
| 0x08 / 0x0A | u16 | width / height |
| 0x0C | u16 | bits per pixel (8; the FLI files store 0) |
| 0x10 | u32 | speed (FLC ms per frame, FLI 1/70 s); **0 in every game file** |
| 0x50 | u32 | FLC only: file offset of the first frame (`oframe1`) |

An FLI's frames start at offset 128; an FLC's at `oframe1` (the game files: 2906, after a prefix record `0xF100`).
Each frame record: u32 size (including its 16-byte header), u16 magic `0xF1FA`, u16 chunk count, 8 reserved bytes,
then the chunks. Each chunk: u32 size (including its 6-byte header), u16 type, data.

| Type | Name | Data |
|---|---|---|
| 4 | COLOR_256 | u16 packet count; per packet: u8 entries to skip, u8 count (0 = 256), count × RGB with 8-bit values |
| 11 | COLOR_64 | the same with 6-bit values |
| 15 | BYTE_RUN | per line: u8 packet count; per packet: s8 n, n ≥ 0: one byte repeated n times, n < 0: −n literal bytes |
| 16 | COPY | width × height raw pixels |
| 7 | DELTA_FLC | u16 line count; per line: words with bits 15…14 = 11: skip −w lines, 10: low byte is the line's last pixel, 00: packet count; per packet: u8 skip, s8 n, n ≥ 0: n words, n < 0: one word −n times |
| 12 | DELTA_FLI | u16 first line, u16 line count; per line: u8 packets; per packet: u8 skip, s8 n, n ≥ 0: n bytes, n < 0: one byte −n times |
| 13 | BLACK | none: every pixel 0 |
| 18 | PSTAMP | postage-stamp preview (not drawn) |

**What the game files use** *(verified, all 36)*: frame 0 = COLOR_256 with all 256 entries + BYTE_RUN (FLC files also a
PSTAMP first); frame 1 of the FLC files = a one-entry COLOR_256 (entry 0) plus COPY (19 files), DELTA_FLC (7) or
nothing more (7); every later frame = BYTE_RUN only; the FLC ring frame = one-entry COLOR_256 + COPY (25) or DELTA_FLC
(8). The FLI files use BYTE_RUN in every frame and COLOR_256 in frame 0 only. Every BYTE_RUN line fills exactly the
frame width. The US CD's files are identical.

## The original's player (`2767:024e`, `2767:001e`) *(code; results verified, see ui.md 3.2)*

The game has its own small player, not Autodesk's:

- It reads the 128-byte header, accepts `0xAF11` (frames from offset 128) and `0xAF12` (seek to `oframe1`), and plays
  exactly the header's frame count (the ring frame is never played). Other magics or a short read end the show's
  animation (codes 3 / 4); a missing file code 6.
- Each frame record is read whole (size − 16 bytes) into a 64 KB EMS buffer (4 pages; too little EMS stops the game
  with `MEMORY-01: Zuwenig EMS-Speicherplatz.`). The frame magic must be `0xF1FA`.
- **Only three chunk types do anything:** COLOR_256 (4) and COLOR_64 (11) write their packets into a 768-byte palette
  buffer (both as 8-bit values, so a COLOR_64 chunk would come out four times too dark; no game file has one), and
  BYTE_RUN (15) draws the frame. **COPY, DELTA_FLC, DELTA_FLI and BLACK are ignored**: in the FLC files frame 1
  therefore shows frame 0 again, and the original's animation differs there from a standard player (*quirk*).
- BYTE_RUN (`2823:000a`) decodes **196 lines of 266 pixels**, whatever the header says, into a one-line buffer (each
  line exactly its packet count byte's packets; the buffer keeps what earlier lines left past the line's end) and
  copies each line to the screen at (270, 90 + line) (`2767:0002`). `RE_132` (270 × 200) is therefore cut to its top
  left 266 × 196 pixels *(verified: pixel-exact capture)*.
- Esc (key read) or the right mouse button held (INT 33h function 5) during a frame stop the animation.
- **No frame clock** (no timer, vsync or sound wait): each frame is read from the CD and drawn as fast as the PC
  allows, so the header `speed` is never read. Measured rates and the remake's choice: ui.md 3.2 (*Timing*).

The remake's decoder (`FlicDecoder`) supports every chunk above; `FlicChunkSet::artdink` restricts it to the original's
rules (palette chunks as 8-bit values, BYTE_RUN by packet count with a kept line buffer, the rest ignored). Errors
name the file, frame and chunk offset; pixels outside the frame are dropped. The news show plays a file at its
header `speed` when set (FLC ms, FLI 1/70 s), else at 125 ms per frame (`PictureShow::frame_us`, ui.md 3.2).
Tests: synthetic files only (`tests/formats/flic_test.cpp`, fuzz target `fuzz_flic`).
