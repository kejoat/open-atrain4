"""Builds the OpenA4 app icon files from the owner's artwork (issue #153).

    py -3 -I assets/icon/make_icons.py [--out assets/icon] [--verbose]      (needs Pillow, e.g. in a venv)

Writes openA4-<1024|512|256|128|64|48|32|24|16>.png and openA4.ico (256 as PNG, 128..16 as 32-bit BMP). Each size
comes from the source that reads best there (owner's picks, 2026-12-07):

- 1024..128: the base artwork (source/openA4-source.jpg), Lanczos downscales;
- 64, 48: the pixel-look artwork (source/openA4-pixel-source.jpg), whose chunky pixels survive the downscale better;
- 32, 16: hand-placed pixel art (pixel_grids.py), because a downscale is mush there;
- 24: the 32 px grid scaled down smoothly (crisper than a downscale of the artwork).

Both pictures get a transparent outside through a mask fitted to their rounded frame. The outputs are committed, so
building and packaging need neither Python nor Pillow; run this only after changing a source or this script.
"""

from __future__ import annotations

import argparse
import io
import logging
import math
import struct
import sys
from dataclasses import dataclass
from pathlib import Path

try:
    from PIL import Image, ImageFilter
except ImportError:  # pragma: no cover - a clear message instead of a traceback
    sys.exit("make_icons: Pillow is missing (pip install pillow, preferably in a venv)")

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))  # pixel_grids.py next to this script (python -I leaves the script folder out)
from pixel_grids import ICON16, ICON32, PALETTE  # noqa: E402

LOG = logging.getLogger("make_icons")
WORK_SIZE = 2048  # both pictures are masked at this size


@dataclass(frozen=True)
class Artwork:
    """A source picture: the crop that holds its rounded frame and the frame's outer edge per corner, fitted at
    WORK_SIZE as a superellipse |1 - u'/R|^n + |1 - v'/R|^n = 1 with u' = u - ex, v' = v - ey, where u and v run
    inward from the picture's sides. The straight parts of the frame touch the crop's border, so only the corners
    are cut."""

    path: Path
    crop: tuple[int, int, int, int] | None  # (left, top, right, bottom) or None for the whole picture
    corners: dict[str, tuple[float, float, float, float]]  # name: (R, n, ex, ey)


BASE = Artwork(  # the owner's picture, 2048 x 2048, frame edge fitted to max. 1 px
    HERE / "source" / "openA4-source.jpg",
    None,
    {"tl": (427.0, 2.00, 1.0, -1.0), "tr": (427.0, 2.00, 1.0, -1.0),
     "bl": (463.0, 2.20, 0.0, 0.5), "br": (467.0, 2.22, -0.5, 0.25)},
)
PIXEL = Artwork(  # the owner's pixel-look version: its light ground and painted checkerboard outside the frame go
    HERE / "source" / "openA4-pixel-source.jpg",  # radii inscribed in the stair-stepped frame edge (no grey left)
    (84, 91, 1964, 1961),
    {"tl": (464.0, 2.0, 0.0, 0.0), "tr": (464.0, 2.0, 0.0, 0.0),
     "bl": (484.0, 2.0, 0.0, 0.0), "br": (484.0, 2.0, 0.0, 0.0)},
)
DECONTAMINATE_PX = 3.0  # edge pixels take the colour this far inside the frame (no light JPEG bleed)

FROM_BASE = (512, 256, 128)
FROM_PIXEL = (64, 48)
SHARPENED = (64, 48)
ICO_SIZES = (256, 128, 64, 48, 32, 24, 16)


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


def cut_corners(rgb: Image.Image, corners: dict[str, tuple[float, float, float, float]]) -> Image.Image:
    """RGBA copy of the picture with the area outside the frame transparent and an anti-aliased edge."""
    out = rgb.convert("RGBA")
    w, h = out.size
    px, colours = out.load(), rgb.load()
    for name, corner in corners.items():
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


def load_masked(art: Artwork) -> Image.Image:
    src = Image.open(art.path).convert("RGB")
    if art.crop:
        left, top, right, bottom = art.crop
        if right > src.width or bottom > src.height:
            raise ValueError(f"{art.path}: crop {art.crop} does not fit a {src.width}x{src.height} picture")
        src = src.crop(art.crop)
    if src.size != (WORK_SIZE, WORK_SIZE):
        if abs(src.width - src.height) > src.width // 100:
            raise ValueError(f"{art.path}: expected a square frame, got {src.width}x{src.height}")
        src = src.resize((WORK_SIZE, WORK_SIZE), Image.Resampling.LANCZOS)
    return cut_corners(src, art.corners)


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
            if key not in PALETTE:
                raise ValueError(f"pixel art {n}x{n}: unknown colour key {key!r} at ({x}, {y})")
            colour = PALETTE[key]
            if colour:
                im.putpixel((x, y), (*colour, 255))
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
    base, pixel = load_masked(BASE), load_masked(PIXEL)
    images = {1024: base.resize((1024, 1024), Image.Resampling.LANCZOS)}
    images.update({s: downscale(base, s, s in SHARPENED) for s in FROM_BASE})
    images.update({s: downscale(pixel, s, s in SHARPENED) for s in FROM_PIXEL})
    images[32] = pixel_art(ICON32)
    images[24] = images[32].resize((24, 24), Image.Resampling.LANCZOS)
    images[16] = pixel_art(ICON16)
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
