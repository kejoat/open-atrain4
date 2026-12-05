"""Draws the OpenA4 program icon (own design, the website's favicon.svg: a bevelled grey tile in a red frame with a
stretch of track) as PNG and Windows ICO files for the release packages (ADR 0018). Standard library only, so the
packaging scripts need no image tools and the repository keeps no binary icon files.

    py -3 -I packaging/icon/make_icons.py --png out/openA4.png [--size 256] --ico out/openA4.ico
"""

from __future__ import annotations

import argparse
import logging
import struct
import sys
import zlib
from pathlib import Path

LOG = logging.getLogger("make_icons")

# The 32x32 design of website/public/favicon.svg: (x, y, w, h, colour), painted in order.
GRID = 32
RECTS = [
    (0, 0, 32, 32, "b3221a"),
    (2, 2, 28, 28, "c8c5bd"),
    (2, 2, 28, 2, "f4f2ec"),
    (2, 2, 2, 28, "f4f2ec"),
    (2, 28, 28, 2, "807c73"),
    (28, 2, 2, 28, "807c73"),
    (7, 8, 18, 2, "6b4a2a"),
    (7, 13, 18, 2, "6b4a2a"),
    (7, 18, 18, 2, "6b4a2a"),
    (7, 23, 18, 2, "6b4a2a"),
    (10, 6, 2, 21, "2a2a2a"),
    (20, 6, 2, 21, "2a2a2a"),
]
ICO_SIZES = (16, 24, 32, 48, 64, 128, 256)


def render(size: int) -> list[bytes]:
    """RGBA rows of the icon at `size` pixels (nearest neighbour from the 32-unit grid, crisp edges)."""
    grid = [[(0, 0, 0)] * GRID for _ in range(GRID)]
    for x, y, w, h, colour in RECTS:
        rgb = tuple(int(colour[i : i + 2], 16) for i in (0, 2, 4))
        for yy in range(y, y + h):
            for xx in range(x, x + w):
                grid[yy][xx] = rgb
    rows = []
    for py in range(size):
        gy = py * GRID // size
        row = bytearray()
        for px in range(size):
            row += bytes(grid[gy][px * GRID // size]) + b"\xff"
        rows.append(bytes(row))
    return rows


def png_bytes(size: int) -> bytes:
    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    raw = b"".join(b"\x00" + row for row in render(size))  # filter type 0 per row
    header = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)  # 8-bit RGBA
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")


def ico_bytes(sizes: tuple[int, ...]) -> bytes:
    """ICO with PNG-compressed images (Windows Vista and later)."""
    images = [png_bytes(s) for s in sizes]
    out = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    for size, data in zip(sizes, images):
        dim = 0 if size >= 256 else size  # 0 means 256 in the directory entry
        out += struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    return out + b"".join(images)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--png", type=Path, help="write a PNG here")
    parser.add_argument("--size", type=int, default=256, help="PNG size in pixels (default 256)")
    parser.add_argument("--ico", type=Path, help="write a Windows ICO here")
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.WARNING, format="%(name)s: %(message)s")
    if not args.png and not args.ico:
        parser.error("give --png and/or --ico")
    if args.size < 16 or args.size > 1024:
        parser.error("--size must be 16..1024")
    try:
        if args.png:
            args.png.parent.mkdir(parents=True, exist_ok=True)
            args.png.write_bytes(png_bytes(args.size))
            LOG.info("wrote %s (%d px)", args.png, args.size)
        if args.ico:
            args.ico.parent.mkdir(parents=True, exist_ok=True)
            args.ico.write_bytes(ico_bytes(ICO_SIZES))
            LOG.info("wrote %s (%s px)", args.ico, ", ".join(map(str, ICO_SIZES)))
    except OSError as e:
        print(f"make_icons: cannot write the icon: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
