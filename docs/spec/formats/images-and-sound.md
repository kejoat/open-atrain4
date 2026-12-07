# Images, palettes and sound files

Description of the picture, palette and sound containers of the original in our own words. Readers:
`src/formats` (`indexed_image`, `palette`, `lbm`, `voc`, `png`, `wav`), command `openA4-cli asset info|export`.
Status: **verified** = the reader decodes every such file of the German CD game folder (156 `.256`, 2 `.LBM`,
5 `.COL`, 207 speech/sound files) and a few exports were inspected visually; **hypothesis** = not checked.

All multi-byte values in the original's own formats (`.256`, `.COL`, `.PAL`, VOC) are little endian; IFF is big endian.

## `.256` indexed picture (verified)

| Offset | Size | Meaning |
|---|---|---|
| 0x00 | 12 | file name in 8.3 form, space padded (`NAME    .256`); no terminator |
| 0x0C | 12 | not interpreted (kept as `raw_header`; mostly zero) |
| 0x18 | u16 | flags. Seen: `0x0001` (102 files), `0x0010` (51), `0x001A` (2), `0x0000` (1). Meaning unknown |
| 0x1A | u16 | height in pixels |
| 0x1C | u16 | width in pixels |
| 0x1E | 2 | not interpreted |
| 0x20 | w * h | pixels, one byte (palette index) each, row by row, top to bottom, no padding |

Total size is exactly `32 + width * height` in all 156 files (no trailing bytes). The picture does not say which
palette it needs; see `palettes.md` (M2.1) for that. A reader without a palette uses a greyscale ramp.

## `.PAL` palette (verified)

768 bytes: 256 entries of R, G, B, 8 bits each (0..255). Used by the `NEWS*` pictures.

## `.COL` palette banks (verified)

N x 768 bytes (the game's five files hold 8 banks each). Each entry is R, G, B as 6-bit VGA DAC values 0..63 (a value
above 63 is an error). For 8-bit output we widen with `round(v × 255 / 63)` = `(v × 255 + 31) / 63`, the
conversion DOSBox Staging uses: every pixel of a raw capture of the title screen matches `PLTI.COL` bank 3 with it *(verified)*, while the bit
trick `(v << 2) | (v >> 4)` differs by 1 for v = 11–15 and 48–52. The original itself writes the 6-bit values straight
to the DAC.

## IFF `.LBM` (verified for ILBM with ByteRun1; PBM untested on real data)

Standard EA IFF: `FORM` + big-endian length + type `ILBM` (planar) or `PBM ` (chunky), then chunks (4-byte id, u32
big-endian length, data, one pad byte if the length is odd). Used chunks:

| Chunk | Content |
|---|---|
| `BMHD` | u16 width, u16 height, i16 x, i16 y, u8 planes, u8 masking, u8 compression, u8 pad, u16 transparent colour, u8 x/y aspect, u16 page width/height |
| `CMAP` | 3 bytes (R, G, B, 8 bit) per colour |
| `BODY` | pixel data |

Compression 0 = none, 1 = ByteRun1 (control byte n: 0..127 copy n+1 bytes; 129..255 repeat the next byte 257-n times;
128 does nothing). ILBM rows are stored plane by plane, each plane row `((width + 15) / 16) * 2` bytes, bit 7 =
leftmost pixel, plane 0 = bit 0 of the index; masking 1 adds one more plane row per row, which we skip. PBM rows are
`width` bytes padded to an even count. Both game files (`PRE_INTR`, `ACCRED`) are 640 x 480, 8 planes, ByteRun1, 256 CMAP entries, no mask; `PRE_INTR`
is ILBM (the flag screen of `___.EXE`), `ACCRED` is PBM (the identification form of `ACCRED.EXE`, `accred.md`). Not supported: more than 8 planes (HAM, 24 bit), other compression types.

## Creative Voice `.VOC` and the `.CD` speech files (verified)

Header: ASCII `Creative Voice File` + 0x1A (20 bytes), u16 header size (0x001A), u16 version (0x010A), u16 check
value; blocks start at the header size. A block is a type byte, a 24-bit payload length and the payload; type 0 (end)
has neither length nor payload.

| Type | Meaning | Handled |
|---|---|---|
| 0 | end | yes |
| 1 | sound: rate byte `r` (rate = 1,000,000 / (256 - r) Hz), codec byte (0 = 8-bit unsigned PCM), samples | yes, codec 0 only |
| 2 | continuation of the last sound block | yes |
| 3 | silence: u16 length - 1, rate byte | yes (scaled to the current rate) |
| 4 | marker (u16) | skipped |
| 5 | text | collected |
| 6 / 7 | repeat start (u16 count = extra repeats, 0xFFFF = forever) / end | unrolled; infinite plays once |
| 8 | extended: u16 divisor, u8 codec, u8 mode (0 mono, 1 stereo), applies to the next type 1; rate = 256,000,000 / (channels * (65536 - divisor)) | yes |
| 9 | new format: u32 rate, u8 bits, u8 channels, u16 codec, 4 reserved bytes, samples | codec 0 (8 bit) and 4 (16 bit signed) |

Other codecs (ADPCM 1..3, A-law, mu-law) make the reader throw an error naming the block offset and codec. All sound
blocks of a file must use one rate and channel count. 8-bit samples are widened to 16 bit as `(v - 128) * 256`.

Real files: every one of the 14 `.VOC` and 207 of the 208 `.CD` files consists of exactly one type 1 block (codec 0)
followed by the end block; rates seen: 22727 Hz (70 files), 11363 Hz (128), 11111 Hz (23); all mono.
**`TIME.CD` is not a Voice file**: 288 bytes of u16 values (a table, purpose unknown); `asset info` reports it as an
unrecognised type.

## Output formats (our own tools)

PNG: 8-bit palette (colour type 3, `PLTE`) or RGBA, filter 0, zlib stream of stored blocks (no compression, byte-exact
and dependency free). WAV: RIFF PCM, 16-bit signed.
