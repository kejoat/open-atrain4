"""Builds the OpenA4 app icon files from the owner's picture (source/openA4-source.jpg, issue #153).

    py -3 -I assets/icon/make_icons.py [--out assets/icon] [--verbose]      (needs Pillow, e.g. in a venv)

Writes openA4-1024.png (master), openA4-<512|256|128|64|48|32|16>.png and openA4.ico (256 as PNG, 128..16 as 32-bit
BMP). The picture's light background outside the rounded frame becomes transparent through a mask fitted to the
frame's outer edge. 512..48 are Lanczos downscales (64 and 48 lightly sharpened); 32 and 16 are hand-placed pixel art
in the picture's colours, because a downscale of the picture is mush at those sizes. The outputs are committed, so
building and packaging need neither Python nor Pillow; run this only after changing the source or this script.
"""

from __future__ import annotations

import argparse
import io
import logging
import math
import struct
import sys
from pathlib import Path

try:
    from PIL import Image, ImageFilter
except ImportError:  # pragma: no cover - a clear message instead of a traceback
    sys.exit("make_icons: Pillow is missing (pip install pillow, preferably in a venv)")

LOG = logging.getLogger("make_icons")
HERE = Path(__file__).resolve().parent
SOURCE = HERE / "source" / "openA4-source.jpg"
SOURCE_SIZE = 2048

# The frame's outer edge per corner, fitted to the source (max. error 1 px at 2048): a superellipse
# |1 - u'/R|^n + |1 - v'/R|^n = 1 with u' = u - ex, v' = v - ey, where u and v run inward from the picture's sides.
# The straight parts of the frame touch the picture's border, so only the corners are cut.
CORNERS = {  # name: (R, n, ex, ey)
    "tl": (427.0, 2.00, 1.0, -1.0),
    "tr": (427.0, 2.00, 1.0, -1.0),
    "bl": (463.0, 2.20, 0.0, 0.5),
    "br": (467.0, 2.22, -0.5, 0.25),
}
DECONTAMINATE_PX = 3.0  # edge pixels take the colour this far inside the frame (no white JPEG bleed)

DOWNSCALED = (512, 256, 128, 64, 48)
SHARPENED = (64, 48)
ICO_SIZES = (256, 128, 64, 48, 32, 16)

# 32 and 16: the red "4" dominates (owner: it must read at 16 px), a small locomotive on a track below it, on a
# plain light ground with a dark rounded frame, so the icon reads on light and dark taskbars alike.
PALETTE = {
    ".": None,
    "K": "#1a1f2a",  # outline, frame
    "l": "#e4edf0",  # ground (the picture's pale sky)
    "R": "#dc3329", "D": "#8c1c1a", "h": "#f07a62",  # red 4, shade, highlight
    "B": "#203260", "b": "#34508c", "L": "#5a6d86",  # loco underframe, body, roof
    "y": "#f2c230", "w": "#a8d8f0",  # stripe, cab window
    "r": "#7c8290", "n": "#a89c84", "t": "#5a3e2c",  # rail, ballast, tie
}
PIXEL_ART = {
    32: [
        "...KKKKKKKKKKKKKKKKKKKKKKKKKK...",
        ".KKlllllllllllllKKKKKKKKKKKKlKK.",
        ".KlllllllllllllKKhRRRRRRRRDKllK.",
        "KlllllllllllllKKhRRRDKRRRRDKlllK",
        "KllllllllllllKKhRRRDKKRRRRDKlllK",
        "KlllllllllllKKhRRRDKKKRRRRDKlllK",
        "KllllllllllKKhRRRDKKlKRRRRDKlllK",
        "KlllllllllKKhRRRDKKllKRRRRDKlllK",
        "KllllllllKKhRRRDKKlllKRRRRDKlllK",
        "KlllllllKKhRRRDKKllllKRRRRDKlllK",
        "KllllllKKhRRRDKKKKKKKKRRRRDKlllK",
        "KllllllKhRRRRRRRRRRRRRRRRRDKlllK",
        "KllllllKhRRRRRRRRRRRRRRRRRDKlllK",
        "KllllllKhRRRRRRRRRRRRRRRRRDKlllK",
        "KllllllKDDDDDDDDDDDDDDRRRRDKlllK",
        "KllllllKKKKKKKKKKKKKKKRRRRDKlllK",
        "KllllllllllllllllllllKRRRRDKlllK",
        "KllllllllllllllllllllKRRRRDKlllK",
        "KllllllllllllllllllllKRRRRDKlllK",
        "KllllllllllllllllllllKKKKKKKlllK",
        "KllllllllllllllllllllllllllllllK",
        "KllllllllllllllllllllllllllllllK",
        "KllllllllllLLLLllllllllllllllllK",
        "KllLLLLLLLLbwwbblllllllllllllllK",
        "KllbbbbbbbbbwwbbbllllllllllllllK",
        "KllyyyyyyyyyyyyyyllllllllllllllK",
        "KllbbbbbbbbbbbbbbllllllllllllllK",
        "KllBBBBBBBBBBBBBBllllllllllllllK",
        "KlllKKlKKllKKlKKlllllllllllllllK",
        ".KrrrrrrrrrrrrrrrrrrrrrrrrrrrrK.",
        ".KKtnntnntnntnntnntnntnntnntnKK.",
        "...KKKKKKKKKKKKKKKKKKKKKKKKKK...",
    ],
    16: [
        "..KKKKKKKKKKKK..",
        ".KllllKhRRRDKlK.",
        "KllllKhRRRRDKllK",
        "KlllKhRDKRRDKllK",
        "KllKhRDKlKRRDKlK",
        "KlKhRDKllKRRDKlK",
        "KlKRRRRRRRRRRKlK",
        "KlKDDDDDDDRRDKlK",
        "KllKKKKKKKRRDKlK",
        "KllllllllKRRDKlK",
        "KlllllbbllKKKllK",
        "KlbbbbbwBllllllK",
        "KlyyyyyyyllllllK",
        "KlBKBBBKBllllllK",
        "KrrrrrrrrrrrrrrK",
        ".KKKKKKKKKKKKKK.",
    ],
}


def corner_point(u: float, v: float, corner: tuple[float, float, float, float]) -> tuple[float, float, float] | None:
    """Signed distance in pixels (> 0 outside) of (u, v) to the corner curve and the outward normal (a, b);
    None where the point is not inside the corner's square."""
    radius, n, ex, ey = corner
    a = (radius - (u - ex)) / radius
    b = (radius - (v - ey)) / radius
    if a <= 0 or b <= 0:
        return None
    s = (a**n + b**n) ** (1.0 / n)
    return radius * (s - 1.0) * math.hypot(a, b) / s, a, b


def cut_corners(src: Image.Image) -> Image.Image:
    """RGBA copy of the source with the area outside the frame transparent and an anti-aliased edge."""
    rgb = src.convert("RGB")
    out = rgb.convert("RGBA")
    w, h = out.size
    px, colours = out.load(), rgb.load()
    for name, corner in CORNERS.items():
        flip_x, flip_y = name[1] == "r", name[0] == "b"
        span = int(corner[0]) + 4
        for j in range(span):
            for i in range(span):
                hit = corner_point(i + 0.5, j + 0.5, corner)
                if hit is None:
                    continue
                dist, a, b = hit
                alpha = min(1.0, max(0.0, 0.5 - dist))
                if alpha >= 1.0:
                    continue
                x, y = (w - 1 - i if flip_x else i), (h - 1 - j if flip_y else j)
                if alpha <= 0.0:
                    px[x, y] = (0, 0, 0, 0)
                    continue
                norm = math.hypot(a, b)
                si, sj = i + DECONTAMINATE_PX * a / norm, j + DECONTAMINATE_PX * b / norm
                sx = round(w - 1 - si if flip_x else si)
                sy = round(h - 1 - sj if flip_y else sj)
                r, g, bl = colours[sx, sy]
                px[x, y] = (r, g, bl, round(alpha * 255))
    return out


def downscale(image: Image.Image, size: int, sharpen: bool) -> Image.Image:
    out = image.resize((size, size), Image.Resampling.LANCZOS)  # Pillow resamples RGBA premultiplied
    if sharpen:
        r, g, b, a = out.split()
        rgb = Image.merge("RGB", (r, g, b)).filter(ImageFilter.UnsharpMask(radius=0.8, percent=70, threshold=1))
        out = Image.merge("RGBA", (*rgb.split(), a))
    return out


def pixel_art(rows: list[str]) -> Image.Image:
    n = len(rows)
    if any(len(r) != n for r in rows):
        raise ValueError(f"pixel art {n}x{n}: every row needs {n} characters")
    im = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    for y, row in enumerate(rows):
        for x, key in enumerate(row):
            colour = PALETTE[key]
            if colour:
                im.putpixel((x, y), (*(int(colour[k : k + 2], 16) for k in (1, 3, 5)), 255))
    return im


def ico_bytes(images: list[Image.Image]) -> bytes:
    """Windows ICO: 256 as PNG (Vista and later), smaller sizes as 32-bit BMP with an AND mask (classic shell)."""
    blobs = []
    for im in images:
        w, h = im.size
        if w >= 256:
            buf = io.BytesIO()
            im.save(buf, "PNG", optimize=True)
            blobs.append(buf.getvalue())
            continue
        px = im.load()
        xor, mask = bytearray(), bytearray()
        stride = ((w + 31) // 32) * 4
        for y in range(h - 1, -1, -1):  # bottom-up rows
            row = bytearray(stride)
            for x in range(w):
                r, g, b, a = px[x, y]
                xor += bytes((b, g, r, a))
                if a == 0:
                    row[x // 8] |= 0x80 >> (x % 8)
            mask += row
        header = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, len(xor) + len(mask), 0, 0, 0, 0)
        blobs.append(header + bytes(xor) + bytes(mask))
    out = bytearray(struct.pack("<HHH", 0, 1, len(images)))
    offset = 6 + 16 * len(images)
    for im, blob in zip(images, blobs):
        w, h = im.size
        out += struct.pack("<BBBBHHII", w % 256, h % 256, 0, 0, 1, 32, len(blob), offset)
        offset += len(blob)
    return bytes(out) + b"".join(blobs)


def build(out_dir: Path) -> dict[int, Image.Image]:
    src = Image.open(SOURCE)
    if src.size != (SOURCE_SIZE, SOURCE_SIZE):
        raise ValueError(f"{SOURCE}: expected {SOURCE_SIZE}x{SOURCE_SIZE}, got {src.size[0]}x{src.size[1]}")
    full = cut_corners(src)
    images = {1024: full.resize((1024, 1024), Image.Resampling.LANCZOS)}
    images.update({s: downscale(full, s, s in SHARPENED) for s in DOWNSCALED})
    images.update({s: pixel_art(rows) for s, rows in PIXEL_ART.items()})
    out_dir.mkdir(parents=True, exist_ok=True)
    for size, im in sorted(images.items(), reverse=True):
        path = out_dir / f"openA4-{size}.png"
        im.save(path, optimize=True)
        LOG.debug("wrote %s", path)
    ico = out_dir / "openA4.ico"
    ico.write_bytes(ico_bytes([images[s] for s in ICO_SIZES]))
    LOG.debug("wrote %s (%d bytes)", ico, ico.stat().st_size)
    return images


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--out", type=Path, default=HERE, help="output folder (default: next to this script)")
    parser.add_argument("-v", "--verbose", action="store_true", help="log every file written")
    args = parser.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="%(name)s: %(message)s")
    try:
        build(args.out)
    except (OSError, ValueError) as e:
        LOG.error("cannot build the icons: %s", e)
        return 1
    LOG.info("icons written to %s", args.out)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
