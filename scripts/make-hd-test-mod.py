#!/usr/bin/env python3
"""Makes a synthetic HD test mod for the player's own game data (#454): true-colour gradients (no real art) at k times
the size of every map sprite and of a few pictures, with the sprites' silhouettes so the drawing work is realistic.
The result is derived from your game files' sizes: keep it in local/tmp, never commit it.

    py -3 -I scripts/make-hd-test-mod.py <game data folder> <output folder> [scale 2..4]

Used by scripts/check-gpu-palette.py --hd-mod.
"""
import json
import logging
import os
import pathlib
import struct
import sys
import zlib

log = logging.getLogger("make-hd-test-mod")


def png(path: pathlib.Path, w: int, h: int, alpha_fn) -> None:
    rows = bytearray()
    for y in range(h):
        rows.append(0)
        for x in range(w):
            rows += bytes(((x * 255) // max(w, 1), (y * 255) // max(h, 1), 140 + (x + y) % 50, alpha_fn(x, y)))

    def chunk(t: bytes, d: bytes) -> bytes:
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    data = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(bytes(rows), 6)) + chunk(b"IEND", b""))
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def main() -> int:
    if len(sys.argv) not in (3, 4):
        print(__doc__)
        return 2
    logging.basicConfig(level=logging.INFO, format="%(message)s")
    game, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    k = int(sys.argv[3]) if len(sys.argv) == 4 else 2
    if not 2 <= k <= 4:
        log.error("scale must be 2..4")
        return 2
    out.mkdir(parents=True, exist_ok=True)
    (out / "mod.json").write_text(json.dumps({"manifest": 1, "id": "hd_test", "name": "HD test", "version": "1.0.0",
                                              "authors": ["test"], "license": "CC0-1.0", "game": "*"}),
                                  encoding="utf-8")
    try:
        tile = (game / "TILE.DAT").read_bytes()
    except OSError as e:
        log.error("cannot read TILE.DAT in %s: %s", game, e)
        return 1
    offsets = struct.unpack("<512I", tile[0:2048])
    heights = struct.unpack("<512H", tile[3072:4096])
    sheets: dict[int, bytes] = {}
    sprites = 0
    for sid, hgt in enumerate(heights):
        if hgt == 0:
            continue
        sheet, idx = sid // 64 + 1, sid % 64
        if sheet not in sheets:
            sheets[sheet] = (game / f"T0{sheet}.X32").read_bytes()
        px = sheets[sheet][offsets[sid]:offsets[sid] + 32 * hgt]  # index 0 = transparent
        png(out / f"hd/{k}x/sprites/T0{sheet}.X32/{idx}.png", 32 * k, hgt * k,
            lambda x, y, px=px: 0 if px[(y // k) * 32 + x // k] == 0 else 255)
        sprites += 1
    pictures = 0
    for f in sorted(os.listdir(game)):
        up = f.upper()
        if up.endswith(".256") and (up.startswith("MENU") or up in ("OVER05.256", "STOCK.256")):
            hdr = (game / f).read_bytes()[:0x20]
            h, w = struct.unpack("<HH", hdr[0x1A:0x1E])
            png(out / f"hd/{k}x/pictures/{up}.png", w * k, h * k, lambda x, y: 255)
            pictures += 1
    log.info("%d sprites, %d pictures at %dx in %s", sprites, pictures, k, out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
