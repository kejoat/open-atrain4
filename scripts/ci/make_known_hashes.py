#!/usr/bin/env python3
"""Generate known_game_file_hashes.txt from the owner's local game copies (hashes only, no content; ADR 0009).

Usage: py -3 -I scripts/ci/make_known_hashes.py [dir ...]
Default dirs: original/drive_c/INFOGRAM/A4 and original/floppy/Disk (recursive). Files below 256 bytes are skipped
(generic batch files etc. would cause false positives).
"""
from __future__ import annotations

import argparse
import hashlib
import logging
import sys
from pathlib import Path

log = logging.getLogger("hashes")
MIN_BYTES = 256
ROOT = Path(__file__).resolve().parents[2]
DEFAULT_DIRS = ("original/drive_c/INFOGRAM/A4", "original/floppy/Disk")
OUT = Path(__file__).with_name("known_game_file_hashes.txt")
HEADER = """\
# sha256 of known game files (German CD install, English floppy release, ...); one per line, sorted.
# Used by check_no_game_data.py to reject these files wherever they are committed or renamed.
# Hashes are facts about the files, not their content (ADR 0009). Regenerate with make_known_hashes.py
# and extend it whenever another edition is added; never remove entries.
"""


def hash_dirs(dirs: list[Path]) -> set[str]:
    out = set()
    for d in dirs:
        if not d.is_dir():
            raise FileNotFoundError(f"folder not found: {d}")
        n = 0
        for f in d.rglob("*"):
            if f.is_file() and f.stat().st_size >= MIN_BYTES:
                out.add(hashlib.sha256(f.read_bytes()).hexdigest())
                n += 1
        log.info("%s: %d files", d, n)
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("dirs", nargs="*", type=Path)
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args()
    logging.basicConfig(level=logging.INFO if args.verbose else logging.WARNING, format="%(message)s")
    dirs = args.dirs or [ROOT / d for d in DEFAULT_DIRS]
    try:
        new = hash_dirs(dirs)
    except OSError as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    old = set()
    if OUT.is_file():  # merge, so hashes of other editions stay
        old = {l.strip() for l in OUT.read_text(encoding="utf-8").splitlines() if l.strip() and not l.startswith("#")}
    allh = sorted(old | new)
    OUT.write_text(HEADER + "\n".join(allh) + "\n", encoding="utf-8", newline="\n")
    print(f"{len(allh)} hashes written to {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
