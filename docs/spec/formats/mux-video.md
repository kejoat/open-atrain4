# MUX videos (CD)

The CD editions carry their full-motion videos (James Coburn as Dwight Owen Barnes, the host and log-in sequences,
credits, logo, win and lose endings, on the US CD also CNN news clips) as `*.MUX` files in the CD root. Own
description from reverse engineering (ADR 0009) of the files and of the player `NETMUX.EXE`; reader:
`src/formats` (`mux.hpp`), playback: `src/app` (`video_player.hpp`).

Marks: *(verified)* = checked against the files and against the original player running in DOSBox (raw captures
match the decoded frames pixel for pixel); *(code)* = read from the player's code, not seen in any file;
*(hypothesis)* = inferred, not checked.

Player: `NETMUX.EXE` is a Watcom C/C++ 32-bit program bound to DOS/4GW (linear-executable inside, two objects at
0x10000 and 0x20000). It still carries Watcom debug information with the original function names, so this text uses
them: `PlayMux`, `GetNewVec` (chunk dispatcher), `Event` (video/palette callback), `_Display_Frame` (the codec,
hand-written assembler, image 0x12E85..0x131FC), `Game` (keys). Addresses are linear addresses of that load.
The game itself (`_.EXE`) never plays a video; the Borland launcher `__.EXE` starts `NETMUX.EXE` (see *Where the
original plays them*).

All numbers are little endian. Every file on the German and the US CD (77 files, 24,318 frames) parses and decodes
without a single error or leftover byte with the rules below *(verified)*.

## File layout

```
0x0000  header (32 bytes)
0x0020  block table: u32 per block, up to the header size
0x1800  blocks (header size = 0x1800 in every file), back to back up to the end of the file
```

### Header *(verified)*

| Offset | Type | Name (debug info) | Value in the CD files | Meaning |
|---|---|---|---|---|
| 0x00 | u32 | signature | 0x0000AA07 | file signature |
| 0x04 | u16 | sizeheader | 0x1800 | size of header + block table = offset of the first block |
| 0x06 | u16 | nbbloc | 67..604 | number of block table entries, including the final 0xFFFFFFFF entry |
| 0x08 | u32 | userid | 1 or 0 | 1 = the 640×480 "Video On Line" desktop videos (`SB*`, `CREDI_*`, `SCNN*` …): after the first four frames the player only copies the video window (269, 89, 320×240) to the screen *(code)*; 0 = full-screen |
| 0x0C | u16 | timer | 8285 | PIT divisor of the player's timer; frame rate = 1,193,180 / (12 × timer) = **12 frames/s** |
| 0x0E | u16 | frequency | 22050 | audio sample rate in Hz; 0 = no audio *(code)* |
| 0x10 | u16 | audiobuffersize | 1000 | audio buffer parameter (not needed for playback) |
| 0x12 | u16 | audionbbuffer | 6 | audio buffer parameter (not needed for playback) |
| 0x14 | u16 | audiomaxbloc | 7350 | largest audio chunk in bytes (the player allocates its audio buffers with it) |
| 0x16 | u32 | sizebuffervideo | 120,000 / 500,000 / 1,000,000 | size of the player's streaming buffer |
| 0x1A | u16 | nbbufferaudio | 8 | number of audio buffers |
| 0x1C | u16 | width | 320 or 640 | frame width in pixels |
| 0x1E | u16 | height | 200 or 480 | frame height in pixels |

The field names are the members of the player's `T_MUXINFO` structure in their declared order; the values match one
to one. Timing check: one audio chunk of 7350 samples at 22050 Hz lasts 1/3 s and comes every four frames, i.e.
12 frames/s, the same rate the PIT formula gives *(verified)*.

### Block table *(verified)*

Entry *i* (at 0x20 + 4*i*): bits 0..29 = file offset of block *i*, bits 30..31 = flags. Block *i* ends where block
*i*+1 starts; the last real block ends at the end of the file. The last entry is 0xFFFFFFFF. The player masks the
flags away (`and 0x3FFFFFFF`) when it seeks. Flags seen: 0xC0 (every block with a video frame), 0x40 (the block with
only an audio chunk and the end block), 0x00 (a block with only a frame-number chunk). *(hypothesis: bit 31 = block
holds a video frame.)* A reader can ignore them.

### Chunks *(verified)*

A block is a sequence of chunks:

| Offset | Type | Meaning |
|---|---|---|
| 0 | u8 | chunk type |
| 1 | u8 | parameter (0 in all files; for audio chunks the player passes it as the audio buffer number) |
| 2 | u32 | payload size in bytes |
| 6 | … | payload |

| Type | Payload | Meaning |
|---|---|---|
| 0x07 | 8-bit unsigned PCM | first audio chunk (block 0) |
| 0x06 | 8-bit unsigned PCM | further audio chunks |
| 0x70 (also 0x65 *(code)*) | 768 bytes | palette: 256 × R, G, B, **8 bits** per value |
| 0x6F (also 0x64 *(code)*) | frame record | one video frame (below) |
| 0x05 | u16 | number of the frame just stored (0, 1, 2, …): ends a frame, the player paces on it |
| 0x04 | none | end of the video (the player loops when started with `loop`, else stops) |
| 0x01 | – | stop *(code)* |
| 0x03 | – | wrap of the player's ring buffer back to its start *(code)* |

Order in the files: block 0 = audio (0x07), palette, frame 0, frame number 0; then one block per frame (frame,
frame number), every fourth also starting with an audio chunk (0x06). The audio chunk at frame 4*k* covers frames
4*k* … 4*k*+3. At the end come one block with a last audio chunk (some files) or a frame-number-only block, then the
end block (chunk 0x04). `CREDI_AL.MUX` changes the palette ten times during the video.

## Pacing *(code; measured 2026-12-06, issue #30)*

`NETMUX` plays in real time, not as fast as it can decode: a frame counter (`GetRealTimeFrame_`, word at 0x20439)
is advanced once per frame time by the sound mixer's callback (`MajTimeRate_`; `_InitSampleMix` gets frequency /
`_NbPicBySec` samples per buffer) or, without sound, from the player's timer interrupt (`SetFlag_`, PIT divisor
`timer`).
`MakeEvenMuxFrame_` reads and decodes chunks until the decoded frame number reaches that counter + 1, so a slow PC
drops behind and catches up by decoding several frames in a row, a fast one waits. Measured: `NETMUX ENTERING.MUX`
(147 frames = 12.25 s at 12 per second) ran 13.7 s in DOSBox at 60,000 protected-mode cycles, DOS/4GW start-up
included. The BIOS tick count stands still meanwhile (the player takes over INT 8).

## Audio *(verified)*

Mono, 8-bit unsigned PCM (0x80 = silence) at the header's frequency (22050 Hz in all files), the payloads of all
audio chunks in file order. Converted to 16 bit as `(v − 128) × 256`. The sound runs from the first frame; the video
lasts frames / 12 s, the sound about the same (up to 1/3 s longer).

## Palette *(verified)*

The player writes each palette byte shifted right by 2 to the VGA DAC (8-bit file values, 6-bit DAC). Shown colour
= the 6-bit value widened like the game's own palettes (`palettes.md`): `round((v >> 2) × 255 / 63)`. The palette is
set when its chunk is read, i.e. before the frame that follows it.

## Video frames

A frame changes the picture of the previous frame (the frame buffer is `width × height` bytes, one palette index per
pixel, rows top to bottom, no padding). The codec writes **linearly**: it has no notion of rows.

### Frame record

| Offset | Type | Meaning |
|---|---|---|
| 0 | u8 | flags (below) |
| 1 | u32 | start offset in the frame buffer (0 in all files) |
| 5 | u32 | size of the control stream in bytes (C) |
| 9 | u32 | size of the pixel stream in bytes (P) |
| 13 | … | data |

| Flag | Meaning | Seen |
|---|---|---|
| 0x01 | pixel stream packed with the 7-bit scheme (below) *(code)* | never |
| 0x02 | delta mode: the codes can skip pixels (the rest is kept from the previous frame) | 6,917 × `0x02`, 17,306 × `0x06` |
| 0x04 | control and pixel stream packed together with the LZ scheme (below) | 17,306 × `0x06`, 45 × `0x04` |
| 0x08 | do not decode this frame *(code)* | never |

Without packing, the control stream (C bytes) follows the record directly and the pixel stream (P bytes) follows it.
With flag 0x04 the data is one LZ stream that unpacks to C + P bytes: first the control stream, then the pixel
stream. Key frames of the files use flags 0 or 0x04, all others 0x02 or 0x06.

### Control stream

The control stream holds a bit reader and plain bytes, mixed: the bits come from 32-bit words (little endian) read
from the stream when the current word is used up, most significant bit first, all 32 bits used; a "count byte" is the
next byte of the stream after the current word. A pixel is the next byte of the pixel stream. A **run length** comes
in nibbles: on every first run a new byte is read from the control stream and its high nibble is used, on every second
run the low nibble of that byte; nibble *n* ≠ 0 gives *n* + 4 pixels (5..19), nibble 0 gives the next count byte +
20 (20..275). The nibble state lives for the whole frame.

Decoding runs as long as the pixel stream has bytes left; each step reads one code:

| Code (bits) | Normal mode (flag 0x02 clear) | Delta mode (flag 0x02 set) |
|---|---|---|
| `0` | copy one pixel | copy one pixel |
| `10` | read a pixel, write it *run length* times | the same |
| `110` | read a pixel, write it 2 times | the same |
| `1110` | read a pixel, write it 3 times | the same |
| `1111` | read a pixel, write it 4 times | – |
| `11110` | – | read a pixel, write it 4 times |
| `11111` | – | skip the next count byte (0..255) pixels |

In normal mode the pixel is read right after the first `1` bit; in delta mode after the second bit. The order of
reads from the pixel stream is the same either way. A frame ends when the pixel stream is used up (a frame that only
skips has P = 0 and changes nothing). The 320×200 key frames fill 63,680 pixels (199 rows); the last row keeps its
earlier contents (black).

### LZ scheme (flag 0x04)

The packed stream again mixes 32-bit flag words with bytes, but its words carry an **end marker**: bits are taken most
significant first; the lowest set bit of a word is not a flag but marks the word's end (when shifting the word leaves
zero, the next word is read and the shifted-out bit is dropped). Flags:

- `1`: literal run: the next nibble (same nibble scheme as above, but with its own state) + 1 bytes are copied from
  the stream (1..16).
- `0`: back reference: a distance byte *d*, then the next nibble + 2 bytes (2..17) are copied one by one from *d*
  bytes back in the output (overlapping copies repeat the pattern). *d* = 0 never occurs in the files.

Here the nibble state is shared by both kinds: the first nibble of a pair reads a new byte (high nibble), the second
uses its low nibble. Unpacking stops when C + P bytes are out *(verified: every packed frame ends exactly at the end of
its chunk)*.

### 7-bit scheme (flag 0x01) *(code)*

Unpacks only the pixel stream (to P bytes) into a work buffer; the control stream follows the packed bytes in the
record. A byte 0..127 is a literal; a byte 128..255 is a back reference to (byte − 256) bytes back (−128..−1) with
length nibble + 2 (shared nibble pairs as in the LZ scheme). Literals cannot exceed 127, so it only suits pictures
with 128 colours. Not used by any CD file.

## Where the original plays them *(verified for the file lists, code for the launcher)*

`A4.BAT` runs the launcher `__.EXE` before and after the game. It finds the CD drive (MSCDEX), changes to its root and
runs `NETMUX @<list>` (`NETMUX -noaudio @<list>` with `/C`, the game's no-digital-sound switch). A list (`MUXS*.CFG`
in the CD root) names one `.mux` file per line; NETMUX plays them in order.

| When | Launcher call | List (`/VO` = English original) | List (German dub) |
|---|---|---|---|
| start, before the game | `__ /VO|/VF` | `MUXS1.CFG`, then `ACCRED.EXE` runs (the identification form, [`accred.md`](accred.md)), then `MUXS2H.CFG` (`MUXS2L.CFG` with `/LOW`) | `MUXS1.CFG`, `ACCRED`, `MUXS2HP.CFG` (`MUXS2LP.CFG`) |
| game lost (`_.EXE` exit code 2) | `__ /PLOS` | `MUXSLOSH.CFG` (`MUXSLOSL.CFG`) | `MUXSLHP.CFG` (`MUXSLLP.CFG`) |
| game won (exit code 3) | `__ /PWIN` | `MUXSWINH.CFG` (`MUXSWINL.CFG`) | `MUXSWHP.CFG` (`MUXSWLP.CFG`) |

`/VO` comes from the flag screen of `___.EXE` (errorlevel 3 = English original voices, else `/VF` = German dub);
`/LOW` (never given by `A4.BAT`) selects the 320×200 lists, so the normal game plays the 640×480 `SB*` videos and the
full-screen 320×200 ones that the lists contain (`HOST2`, `ENTERING`, `LOGO_EU`). The US CD (*C.E.O.*) has only the
English lists, with other files (`HOST1`, `SGENE`, CNN news `SCNN*`, `SSTEVEE`, `CREDI_US`, `LOGO_US`).

German CD lists: `MUXS1` = `credi_al`, `logo_EU`; `MUXS2H` = `host2`, `sbae` … `sbge` (seven videos), `entering`;
lose = `sble`, win = `sbwe` (`…g` for the German dub, `vb…` instead of `sb…` in the `L` lists). The `…E`/`…G` pairs
have the same pictures and differ only in the sound.

`ENTERING.MUX` (320×200, 147 frames, the "city entry" clip) is **only** the last entry of the `MUXS2*.CFG` start lists, i.e.
the last video before the title screen, after the seven `SB*`/`VB*` videos; neither `_.EXE` nor `__.EXE` names it
(*verified*: no `ENTERING` string in the game or launcher, the lists are the only reference), so the game never plays it on
loading a map or save. Esc in the second list skips it with the rest. The remake plays it as part of that list (test
`start list ends with the full-screen ENTERING clip`); Optionen VIDEOS off skips the whole start sequence.

Video mode: per file, from its size: 320×200 = VGA mode 13h (full screen), 640×480 = VESA; a video smaller than the
mode is centred vertically *(code)*.

Keys while a video plays (scan codes in `Game`): **Esc** stops the video and the rest of the list *(verified)* (the
launcher still runs the next list, so the start sequence needs Esc twice); **S** stops only the current video (the
next one in the list starts); **P** pauses until the next key; F10 is a debug message. *(code)*

## Remake

`formats::read_mux` checks the header, the block table and every chunk boundary; `MuxDecoder` decodes the frames with
bounds checks (a code that would write past the frame buffer, read past a stream or reference data before the start
of the output throws `FormatError` with file, frame and offset). Playback (`app::VideoPlayer`): the lists above by the
menu language (German dub when German and the `P` list exists) in the 640×480 variant; 640×480 videos 1:1 on the
Classic canvas, 320×200 ones stretched to 640×480 (the 4:3 picture of mode 13h; Classic: rows repeated 2 or 3 times on
the canvas). **Modern** (issue #95) doubles every row and column of a 320×200 video exactly (640×400) and shows the
video alone at the full window height in 4:3 (the focus view of `ui.md` 15.1: whole-number enlargement with nearest
neighbour, the rest — the rows' 1.2 — with linear filtering), so the lettering stays even; 640×480 videos likewise at
the window height. Checked against the original (headless capture 2026-12-07, German CD): NETMUX shows the decoded
320×200 frames unchanged in mode 13h (`LOGO_EU` frame for frame equal to the remake's decoder), so the softness of the
logo and business-card lettering is in the video itself; the grey bars of the closing *IDENTIFICATION* card are empty
in the video — text appears there only in `ACCRED.EXE`, the separate 640×480 input form the launcher runs after
`MUXS1` (not reproduced). Sound on the effects channel at the
effects volume (0 = silent, like the original's `/C`); the music pauses meanwhile. Frame *k* is shown when the real-time
clock passes *k* frame times (12 per second from the header's `timer`), whatever the render frame rate (monitor refresh
or an unlocked loop); after a stall the due frames are decoded in a row, as `NETMUX` does. Esc or a right click skips
the rest of the list, Space, Enter, S or a left click the current video. The intro plays when the game starts without
`--new-game`/`--load` (not in `--headless` runs, `--no-videos` turns all videos off); the win/lose video after the
game-end message, before the title screen. Editions without MUX files (floppy) skip all of this silently.

Choices without an original equivalent (decided by Claude, pending owner review, 2026-12-05): the 640x480 lists only
(the original's `/LOW` lists are not offered); German dub or English voices follow the menu language instead of the
flag screen; the video sound uses the effects volume; 320x200 videos are stretched to the 4:3 640x480 picture; Space,
Enter and the mouse buttons skip as well; no intro after returning from the map editor.
