"""Prints the demolish tool icon as the C++ character grid used in src/ui/src/map_frame.cpp (issue #205).

    py -3 -I assets/ui/demolish/make_demolish_icon.py [--sampled] [--verbose]    (needs Pillow)

The owner's template is drawn on a 48x48 logical pixel grid (about 21.33 px per pixel) with a black frame. This script
finds that grid and samples the template to logical pixels (--sampled prints them). A 12x12 button icon cannot be
a resize of that, so HAND_TUNED is the owner-template excavator redrawn by hand at 12x12; the C++ array is generated
from it. One ink colour only: the button supplies the grey, the game ink (palette 0x0A) draws the '#' pixels.
"""

from __future__ import annotations

import argparse
import logging
import sys
from pathlib import Path

try:
    from PIL import Image
except ImportError:  # pragma: no cover
    sys.exit("make_demolish_icon: Pillow is missing (pip install pillow, preferably in a venv)")

LOG = logging.getLogger("make_demolish_icon")
TEMPLATE = Path(__file__).resolve().parent / "owner-demolish-template.png"
GRID = 48  # logical pixels per side, frame included

HAND_TUNED = (
    "..##........",  # boom apex and the cable
    ".#.#.#......",
    ".#.#..##....",
    ".#.#....##..",
    ".#.#......#.",
    "...#...#####",  # cab
    ".##....#.#.#",  # wrecking ball (rows 6..9) and the cab window
    "####...#####",
    "####...#####",
    ".##..#######",  # crawler track
    ".....#.....#",
    ".....#######",
)


def sample_template(path: Path = TEMPLATE) -> list[str]:
    """Samples the template at the centre of each of the 48x48 cells and drops the one-cell frame."""
    img = Image.open(path).convert("L")
    if img.size[0] != img.size[1]:
        raise ValueError(f"{path}: expected a square picture, got {img.size}")
    step = img.size[0] / GRID
    rows = []
    for j in range(1, GRID - 1):
        rows.append("".join("#" if img.getpixel((int((i + 0.5) * step), int((j + 0.5) * step))) < 100 else "." for i in range(1, GRID - 1)))
    return rows


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--sampled", action="store_true", help="print the 46x46 sampled template instead")
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.WARNING, format="%(message)s")
    if args.sampled:
        print("\n".join(sample_template()))
        return 0
    if len(HAND_TUNED) != 12 or any(len(r) != 12 for r in HAND_TUNED):
        LOG.error("HAND_TUNED must be 12x12")
        return 1
    print("constexpr std::array<std::string_view, 12> kDemolishIcon{")
    for r in HAND_TUNED:
        print(f'    "{r}",')
    print("};")
    return 0


if __name__ == "__main__":
    sys.exit(main())
