#!/usr/bin/env python3
"""Compare a raw DOSBox capture with an original .256 picture (milestone M2.9).

The capture is the 640x480 24-bit PNG that DOSBox Staging writes for "raw" screenshots. The picture is drawn through
a palette (a .COL bank or a .PAL file) with the same 6-to-8-bit widening DOSBox uses, round(v * 255 / 63), then
compared pixel by pixel. Without --at the tool searches the position where the picture matches best (sampled first,
then counted exactly), so pictures that are only part of the screen (menus, portraits) can be checked too.

usage:
  py -3 -I capcompare.py CAPTURE.png PICTURE.256 --pal PLTI.COL --bank 3 [--at X,Y] [--diff OUT.png] [--verbose]

Exit code: 0 = all compared pixels identical, 1 = differences, 2 = usage/file error.
Stdlib only. Game files and captures are game data: keep outputs in local/ (never commit them).
"""
from __future__ import annotations

import argparse
import logging
import pathlib
import random
import struct
import sys
import zlib

log = logging.getLogger("capcompare")
Rgb = tuple[int, int, int]


def read_png_rgb(path: pathlib.Path) -> tuple[int, int, list[Rgb]]:
    """Decodes an 8-bit RGB/RGBA PNG (all filter types) into a list of RGB tuples."""
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a PNG file")
    pos, idat, width, height, colour_type = 8, bytearray(), 0, 0, -1
    while pos < len(data):
        (length,) = struct.unpack_from(">I", data, pos)
        kind, chunk = data[pos + 4:pos + 8], data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if kind == b"IHDR":
            width, height, depth, colour_type = struct.unpack_from(">IIBB", chunk)
            if depth != 8 or colour_type not in (2, 6):
                raise ValueError(f"{path}: need 8-bit RGB/RGBA PNG, got depth {depth} colour type {colour_type}")
        elif kind == b"IDAT":
            idat += chunk
    bpp = 3 if colour_type == 2 else 4
    raw, stride = zlib.decompress(bytes(idat)), width * bpp
    rows, prev, i = [], bytearray(stride), 0
    for _ in range(height):
        kind, line = raw[i], bytearray(raw[i + 1:i + 1 + stride])
        i += 1 + stride
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0
            b = prev[x]
            c = prev[x - bpp] if x >= bpp else 0
            if kind == 1:
                line[x] = (line[x] + a) & 255
            elif kind == 2:
                line[x] = (line[x] + b) & 255
            elif kind == 3:
                line[x] = (line[x] + (a + b) // 2) & 255
            elif kind == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(line)
        prev = line
    px = [(r[x * bpp], r[x * bpp + 1], r[x * bpp + 2]) for r in rows for x in range(width)]
    return width, height, px


def read_256(path: pathlib.Path) -> tuple[int, int, bytes]:
    data = path.read_bytes()
    height, width = struct.unpack_from("<HH", data, 0x1A)
    if len(data) < 32 + width * height:
        raise ValueError(f"{path}: {width}x{height} needs {32 + width * height} bytes, file has {len(data)}")
    return width, height, data[32:32 + width * height]


def read_palette(path: pathlib.Path, bank: int) -> list[Rgb]:
    data = path.read_bytes()
    widen = [(v * 255 + 31) // 63 for v in range(64)]  # DOSBox Staging's 6-to-8-bit conversion
    if path.suffix.upper() == ".PAL":  # 768 bytes, 8-bit values; the game writes them to the DAC as v >> 2
        if len(data) < 768:
            raise ValueError(f"{path}: {len(data)} bytes, a .PAL needs 768")
        return [(widen[data[i * 3] >> 2], widen[data[i * 3 + 1] >> 2], widen[data[i * 3 + 2] >> 2])
                for i in range(256)]
    if len(data) % 768 or not 0 <= bank < len(data) // 768:
        raise ValueError(f"{path}: {len(data)} bytes, bank {bank} not available")
    raw = data[bank * 768:(bank + 1) * 768]
    return [(widen[raw[i * 3]], widen[raw[i * 3 + 1]], widen[raw[i * 3 + 2]]) for i in range(256)]


def count_diff(cap, cw, pic, pw, ph, pal, x0, y0, limit=None):
    bad = 0
    for y in range(ph):
        row = (y0 + y) * cw + x0
        for x in range(pw):
            if cap[row + x] != pal[pic[y * pw + x]]:
                bad += 1
                if limit is not None and bad > limit:
                    return bad
    return bad


def find_position(cap, cw, ch, pic, pw, ph, pal):
    """Best position by a 64-pixel sample, then exact count for the best few candidates."""
    rnd = random.Random(1)
    sample = [(rnd.randrange(pw), rnd.randrange(ph)) for _ in range(64)]
    scored = []
    for y0 in range(ch - ph + 1):
        for x0 in range(cw - pw + 1):
            hits = sum(cap[(y0 + y) * cw + x0 + x] == pal[pic[y * pw + x]] for x, y in sample)
            if hits >= 48:
                scored.append((hits, x0, y0))
    scored.sort(reverse=True)
    best = None
    for _, x0, y0 in scored[:8]:
        bad = count_diff(cap, cw, pic, pw, ph, pal, x0, y0)
        if best is None or bad < best[0]:
            best = (bad, x0, y0)
    return best


def write_diff(path, cap, cw, ch, pic, pw, ph, pal, x0, y0):
    """Greyscale capture with differing pixels in red."""
    out = bytearray()
    for y in range(ch):
        out.append(0)
        for x in range(cw):
            r, g, b = cap[y * cw + x]
            inside = x0 <= x < x0 + pw and y0 <= y < y0 + ph
            if inside and cap[y * cw + x] != pal[pic[(y - y0) * pw + x - x0]]:
                out += b"\xff\x00\x00"
            else:
                grey = (r + g + b) // 6
                out += bytes((grey, grey, grey))

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", cw, ch, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(out))) + chunk(b"IEND", b"")
    pathlib.Path(path).write_bytes(png)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("capture", type=pathlib.Path)
    ap.add_argument("picture", type=pathlib.Path)
    ap.add_argument("--pal", type=pathlib.Path, required=True, help=".COL file (with --bank) or .PAL file")
    ap.add_argument("--bank", type=int, default=0)
    ap.add_argument("--at", help="X,Y of the picture's top-left corner on the screen (default: search)")
    ap.add_argument("--diff", type=pathlib.Path, help="write a PNG marking differing pixels in red")
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="%(levelname)s %(message)s")
    try:
        cw, ch, cap = read_png_rgb(args.capture)
        pw, ph, pic = read_256(args.picture)
        pal = read_palette(args.pal, args.bank)
    except (OSError, ValueError, struct.error, zlib.error) as e:
        log.error("%s", e)
        return 2
    if pw > cw or ph > ch:
        log.error("picture %dx%d is larger than the capture %dx%d", pw, ph, cw, ch)
        return 2
    if args.at:
        x0, y0 = (int(v) for v in args.at.split(","))
        bad = count_diff(cap, cw, pic, pw, ph, pal, x0, y0)
    else:
        found = find_position(cap, cw, ch, pic, pw, ph, pal)
        if found is None:
            print(f"{args.picture.name}: not found in {args.capture.name} (no position with 75 % sample hits)")
            return 1
        bad, x0, y0 = found
    total = pw * ph
    print(f"{args.picture.name} at {x0},{y0} ({pw}x{ph}) with {args.pal.name}[{args.bank}]: "
          f"{total - bad}/{total} identical, {bad} differ")
    if args.diff:
        write_diff(args.diff, cap, cw, ch, pic, pw, ph, pal, x0, y0)
        log.debug("diff written to %s", args.diff)
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
