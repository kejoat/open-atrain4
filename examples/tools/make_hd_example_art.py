#!/usr/bin/env python3
"""Draws the synthetic true-colour sprite of examples/mods/hd_colours (own art, CC0). Standard library only.

  make_hd_example_art.py examples/mods/hd_colours/hd/2x/sprites/T01.X32/0.png
"""
import struct
import sys
import zlib
from pathlib import Path

W, H = 64, 32  # 2x of a 32 x 16 sprite


def pixel(x: int, y: int) -> tuple[int, int, int, int]:
    """A brick-red box with a yellow window row and a smooth blue roof gradient; the corners are transparent."""
    if (x - 31.5) ** 2 / 31.5**2 + (y - 15.5) ** 2 / 15.5**2 > 1.0:
        return 0, 0, 0, 0
    if y < 10:
        return 40 + x, 70 + y * 6, 150 + y * 5, 255  # a gradient: colours between palette entries
    if 16 <= y < 20 and x % 12 in range(4, 9):
        return 250, 214, 80, 255
    return 178 + (x * 7) % 9, 72 + (y * 5) % 7, 52, 255


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    rows = b"".join(b"\0" + b"".join(bytes(pixel(x, y)) for x in range(W)) for y in range(H))

    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 6, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))
    out = Path(sys.argv[1])
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(png)
    print(f"wrote {out} ({W}x{H})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
