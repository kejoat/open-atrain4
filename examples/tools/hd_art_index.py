#!/usr/bin/env python3
"""Index a PNG to a game palette (palette-indexed art for OpenA4 mods), using only the standard library.

Reads a PNG you drew (8 bit grey, RGB, RGBA, grey+alpha or palette; not interlaced), replaces every pixel by the
nearest colour of one bank of a game palette file (PLT1.COL ... from YOUR OWN installed game) and writes an indexed
PNG with all 256 palette entries. Docs: docs/modding/hd-colours.md.

  hd_art_index.py art.png out.png --col <game folder>/PLT1.COL --bank 3 --kind sprite
  hd_art_index.py --col <game folder>/PLT1.COL --bank 3 --export-palette palette.png   # for GIMP / ImageMagick

--kind sprite: pixels with alpha < 128 become index 0 (transparent), opaque pixels never use index 0.
--kind picture (default): alpha is ignored, every index may be used.
--col also takes a NEWS*.PAL file (768 bytes, 8-bit values; --bank is then ignored).
"""
import argparse
import logging
import struct
import sys
import zlib
from pathlib import Path

log = logging.getLogger("hd_art_index")
PNG_SIG = b"\x89PNG\r\n\x1a\n"


def read_bank(col_path: Path, bank: int) -> list[tuple[int, int, int]]:
    """One bank of a .COL file (8 banks x 256 x RGB, 6-bit VGA values) or a .PAL file (768 bytes, 8-bit) as 6-bit."""
    data = col_path.read_bytes()
    if len(data) == 768:  # NEWS*.PAL: one palette, 8-bit values; the game shows them as value >> 2
        return [tuple(v >> 2 for v in data[3 * i:3 * i + 3]) for i in range(256)]
    if len(data) != 6144:
        raise SystemExit(f"{col_path}: expected a 6144-byte .COL or a 768-byte .PAL file, got {len(data)} bytes")
    if not 0 <= bank <= 7:
        raise SystemExit("--bank must be 0..7")
    base = bank * 768
    return [tuple(min(63, v) for v in data[base + 3 * i:base + 3 * i + 3]) for i in range(256)]


def widen(v6: int) -> int:
    """6 -> 8 bit like the VGA DAC would show it; the game compares at 6 bits, so either widening is accepted."""
    return (v6 << 2) | (v6 >> 4)


def chunks(data: bytes):
    pos = 8
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        yield kind, data[pos + 8:pos + 8 + length]
        pos += 12 + length


def write_png(path: Path, width: int, height: int, color_type: int, raw_rows: bytes, extra: list) -> None:
    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    out = PNG_SIG + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, color_type, 0, 0, 0))
    for kind, body in extra:
        out += chunk(kind, body)
    out += chunk(b"IDAT", zlib.compress(raw_rows, 9)) + chunk(b"IEND", b"")
    path.write_bytes(out)


def read_png(path: Path):
    """Returns (width, height, [(r, g, b, a)] row-major). 8-bit, non-interlaced PNGs only."""
    data = path.read_bytes()
    if not data.startswith(PNG_SIG):
        raise SystemExit(f"{path}: not a PNG file")
    width = height = depth = ctype = interlace = 0
    palette: list[tuple[int, int, int]] = []
    trns = b""
    idat = b""
    for kind, body in chunks(data):
        if kind == b"IHDR":
            width, height, depth, ctype, _, _, interlace = struct.unpack(">IIBBBBB", body)
        elif kind == b"PLTE":
            palette = [tuple(body[i:i + 3]) for i in range(0, len(body), 3)]
        elif kind == b"tRNS":
            trns = body
        elif kind == b"IDAT":
            idat += body
    if depth != 8 or interlace:
        raise SystemExit(f"{path}: only 8-bit, non-interlaced PNGs are supported (export again as 8-bit)")
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}.get(ctype)
    if channels is None:
        raise SystemExit(f"{path}: unsupported PNG colour type {ctype}")
    stride = width * channels
    raw = zlib.decompress(idat)
    rows, prev = [], bytearray(stride)
    pos = 0
    for _ in range(height):
        ftype, line = raw[pos], bytearray(raw[pos + 1:pos + 1 + stride])
        pos += 1 + stride
        for i in range(stride):
            a = line[i - channels] if i >= channels else 0
            b = prev[i]
            c = prev[i - channels] if i >= channels else 0
            if ftype == 1:
                line[i] = (line[i] + a) & 255
            elif ftype == 2:
                line[i] = (line[i] + b) & 255
            elif ftype == 3:
                line[i] = (line[i] + ((a + b) >> 1)) & 255
            elif ftype == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(line)
        prev = line
    pixels = []
    for line in rows:
        for x in range(width):
            p = line[x * channels:(x + 1) * channels]
            if ctype == 0:
                pixels.append((p[0], p[0], p[0], 255))
            elif ctype == 2:
                pixels.append((p[0], p[1], p[2], 255))
            elif ctype == 3:
                r, g, b = palette[p[0]]
                pixels.append((r, g, b, trns[p[0]] if p[0] < len(trns) else 255))
            elif ctype == 4:
                pixels.append((p[0], p[0], p[0], p[1]))
            else:
                pixels.append(tuple(p))
    return width, height, pixels


def index_image(pixels, palette6, sprite: bool) -> bytes:
    """Nearest palette entry per distinct colour (squared distance in 6-bit RGB; first entry wins on a tie)."""
    first = 1 if sprite else 0
    cache: dict[tuple[int, int, int], int] = {}
    out = bytearray()
    for r, g, b, a in pixels:
        if sprite and a < 128:
            out.append(0)
            continue
        key = (r >> 2, g >> 2, b >> 2)
        idx = cache.get(key)
        if idx is None:
            idx = min(range(first, 256), key=lambda i: sum((palette6[i][k] - key[k]) ** 2 for k in range(3)))
            cache[key] = idx
        out.append(idx)
    return bytes(out)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("input", nargs="?", type=Path)
    ap.add_argument("output", nargs="?", type=Path)
    ap.add_argument("--col", type=Path, required=True, help="a .COL (or NEWS*.PAL) palette file of your own game")
    ap.add_argument("--bank", type=int, default=3, help="bank 0..7 (3 = daylight; default 3)")
    ap.add_argument("--kind", choices=("picture", "sprite"), default="picture")
    ap.add_argument("--export-palette", type=Path, help="write the bank as a 16x16 PNG (for GIMP / ImageMagick -remap)")
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="%(levelname)s %(message)s")

    palette6 = read_bank(args.col, args.bank)
    if args.export_palette:
        rows = b"".join(b"\0" + b"".join(bytes(widen(v) for v in palette6[y * 16 + x]) for x in range(16))
                        for y in range(16))
        write_png(args.export_palette, 16, 16, 2, rows, [])
        log.info("wrote %s", args.export_palette)
        if not args.input:
            return 0
    if not args.input or not args.output:
        ap.error("input and output are required (or only --export-palette)")

    width, height, pixels = read_png(args.input)
    indices = index_image(pixels, palette6, args.kind == "sprite")
    plte = b"".join(bytes(widen(v) for v in c) for c in palette6)
    rows = b"".join(b"\0" + indices[y * width:(y + 1) * width] for y in range(height))
    write_png(args.output, width, height, 3, rows, [(b"PLTE", plte)])
    log.info("%s: %dx%d, %d distinct indices", args.output, width, height, len(set(indices)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
