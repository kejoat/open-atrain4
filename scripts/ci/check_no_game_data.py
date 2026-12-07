#!/usr/bin/env python3
"""CI guard: reject game data and sources of game copies (project rule, ADR 0009).

Checks the files changed between two git revisions (or every tracked file with --all) for
  - size above 1 MB,
  - game/disc-image file extensions (case-insensitive),
  - sha256 listed in known_game_file_hashes.txt,
  - mentions of where game copies come from (deny-list below, stored base64 so this file stays clean).

Usage: check_no_game_data.py --all | --base <rev> [--head <rev>]
Exit code: 0 ok, 1 violations found, 2 usage/environment error.
"""
from __future__ import annotations

import argparse
import base64
import hashlib
import logging
import subprocess
import sys
from pathlib import Path

log = logging.getLogger("guard")

MAX_BYTES = 1024 * 1024
# Keep in sync with the safety net in .gitignore, plus further game/disc formats.
BANNED_EXTENSIONS = frozenset(
    ".exe .dat .256 .mux .voc .mid .xmi .pcx .lbm .sav .mdf .mds .iso .cue .bin .img .ima .ccd .sub "
    ".rar .zip .7z .cd .x32 .x16 .m08 .m16 .col .pal .fmt .orig".split()
)
# Repo-relative paths that may break the rules (none needed so far).
ALLOWED_PATHS: frozenset[str] = frozenset()
# Own files that may be larger than MAX_BYTES; every other check still applies to them. The app icon's master and the
# owner's source pictures (#153) are own artwork, not game data.
SIZE_EXEMPT: frozenset[str] = frozenset({
    "assets/icon/openA4-1024.png",
    "assets/icon/source/openA4-source.jpg",
    "assets/icon/source/openA4-pixel-source.jpg",
})
# Own files that legitimately contain test data or the word list; their content is not scanned for words.
WORD_SCAN_SKIP = frozenset({"scripts/ci/check_no_game_data.py", "scripts/ci/test_check_no_game_data.py"})

# Words naming sources of game copies. base64 so that neither this script nor the tests contain them in clear text.
_DENY_B64 = ("dW5kZXJkb2c=", "ZXhvZG9z", "dG9ycmVudA==", "YWJhbmRvbndhcmU=", "dG90YWwgZG9zIGNvbGxlY3Rpb24=")
DENY_WORDS = tuple(base64.b64decode(w).decode() for w in _DENY_B64)

HASH_FILE = Path(__file__).with_name("known_game_file_hashes.txt")
ZERO_SHA = "0" * 40


def load_known_hashes(path: Path = HASH_FILE) -> frozenset[str]:
    if not path.is_file():
        raise FileNotFoundError(f"hash list missing: {path} (generate with make_known_hashes.py)")
    out = set()
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            out.add(line.split()[0].lower())
    return frozenset(out)


def is_text(data: bytes) -> bool:
    return b"\0" not in data[:8192]


def check_file(rel: str, root: Path, known: frozenset[str]) -> list[str]:
    """Return the violations of one repo-relative path (empty list = fine)."""
    if rel in ALLOWED_PATHS:
        return []
    path = root / rel
    if not path.is_file():  # deleted or submodule
        return []
    problems = []
    ext = path.suffix.lower()
    if ext in BANNED_EXTENSIONS:
        problems.append(f"game file extension '{ext}'")
    size = path.stat().st_size
    if size > MAX_BYTES and rel not in SIZE_EXEMPT:
        problems.append(f"larger than 1 MB ({size} bytes)")
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() in known:
        problems.append("sha256 matches a known game file")
    if rel not in WORD_SCAN_SKIP and is_text(data):
        low = data.decode("utf-8", "ignore").lower()
        hits = [w for w in DENY_WORDS if w in low]
        if hits:
            problems.append(f"mentions a forbidden source word ({', '.join(hits)})")
    return problems


def git(root: Path, *args: str) -> str:
    res = subprocess.run(["git", "-C", str(root), *args], capture_output=True, text=True, check=False)
    if res.returncode != 0:
        raise RuntimeError(f"git {' '.join(args)} failed: {res.stderr.strip()}")
    return res.stdout


def list_files(root: Path, all_files: bool, base: str | None, head: str) -> list[str]:
    if all_files or not base or base == ZERO_SHA:
        log.info("checking all tracked files")
        out = git(root, "ls-files", "-z")
    else:
        log.info("checking files changed %s..%s", base, head)
        out = git(root, "diff", "--name-only", "-z", "--diff-filter=ACMR", f"{base}...{head}")
    return [f for f in out.split("\0") if f]


def run(root: Path, files: list[str], known: frozenset[str]) -> int:
    failed = 0
    for rel in files:
        for p in check_file(rel, root, known):
            print(f"GUARD FAIL: {rel}: {p}", file=sys.stderr)
            failed += 1
    if failed:
        print(f"{failed} violation(s): game data and sources of game copies must never be committed (ADR 0009).",
              file=sys.stderr)
        return 1
    print(f"guard ok ({len(files)} file(s) checked)")
    return 0


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--all", action="store_true", help="check every tracked file")
    ap.add_argument("--base", help="base revision (PR base or push 'before' sha)")
    ap.add_argument("--head", default="HEAD")
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args(argv)
    logging.basicConfig(level=logging.INFO if args.verbose else logging.WARNING, format="%(message)s")
    root = Path(__file__).resolve().parents[2]
    try:
        known = load_known_hashes()
        files = list_files(root, args.all, args.base, args.head)
    except (OSError, RuntimeError) as e:
        print(f"guard error: {e}", file=sys.stderr)
        return 2
    return run(root, files, known)


if __name__ == "__main__":
    sys.exit(main())
