#!/usr/bin/env python3
"""Compares two PNGs written by openA4 (--shot, --window-shot, --gpu-shot): same size, pixel by pixel. Used for the
byte-exact check of the GPU path with no effect (#406): openA4 --renderer gpu --gpu-shot a.png --window-shot b.png ...

    py -3 -I scripts/compare-shots.py a.png b.png [--ignore x,y,w,h]...

--ignore skips a rectangle (the ImGui version text of the title screen is only in the GPU picture). Reads only the
unfiltered 8-bit RGB/RGBA PNGs openA4 writes. Exit 0 = identical, 1 = differs, 2 = cannot compare.
"""
import argparse
import logging
import struct
import sys
import zlib

log = logging.getLogger("compare-shots")


def load(path):
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a PNG")
    pos, idat, w, h, ctype = 8, b"", 0, 0, 0
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        chunk = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", chunk[:10])
            if depth != 8 or ctype not in (2, 6):
                raise ValueError(f"{path}: only 8-bit RGB/RGBA is supported")
        elif kind == b"IDAT":
            idat += chunk
        pos += 12 + n
    bpp = 4 if ctype == 6 else 3
    raw = zlib.decompress(idat)
    stride = w * bpp
    rows = []
    for y in range(h):
        if raw[y * (stride + 1)] != 0:
            raise ValueError(f"{path}: filtered rows are not supported")
        rows.append(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
    return w, h, bpp, rows


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("a")
    ap.add_argument("b")
    ap.add_argument("--ignore", action="append", default=[], metavar="x,y,w,h")
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="%(message)s")
    try:
        wa, ha, ba, ra = load(args.a)
        wb, hb, bb, rb = load(args.b)
        ignore = [tuple(int(v) for v in s.split(",")) for s in args.ignore]
    except (OSError, ValueError, zlib.error) as e:
        log.error("cannot compare: %s", e)
        return 2
    if (wa, ha) != (wb, hb):
        log.error("sizes differ: %dx%d vs %dx%d", wa, ha, wb, hb)
        return 1
    bad = 0
    for y in range(ha):
        for x in range(wa):
            if any(ix <= x < ix + iw and iy <= y < iy + ih for ix, iy, iw, ih in ignore):
                continue
            if ra[y][x * ba:x * ba + 3] != rb[y][x * bb:x * bb + 3]:
                bad += 1
                if bad <= 3:
                    log.info("first differences: pixel %d,%d", x, y)
    log.info("%d of %d pixels differ", bad, wa * ha)
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
