#!/usr/bin/env python3
"""Makes the font, sound and music of examples/mods/sound_and_type (own work, CC0). Standard library, plus ffmpeg with
libvorbis for the Ogg file.

  make_sound_and_type_example.py examples/mods/sound_and_type [--ffmpeg PATH]

- fonts/ASC16L.M16.png: ten seven-segment digits (1-bit, 128 x 16, one row of 8 x 16 cells); fonts/ASC16L.M16.json
  lists them, so every other character keeps the game font's glyph.
- sounds/TURNPAGE.VOC.wav: a short swoosh (filtered noise with a falling pitch), 22050 Hz mono.
- music/TRACK02.ogg: an 8-second loop (four sine-tone arpeggios), 22050 Hz mono, Ogg Vorbis.
"""
import argparse
import math
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import wave
import zlib
from pathlib import Path

#   aaaa
#  f    b
#  f    b
#   gggg
#  e    c
#  e    c
#   dddd
SEGMENTS = {
    "0": "abcdef", "1": "bc", "2": "abged", "3": "abgcd", "4": "fgbc",
    "5": "afgcd", "6": "afgedc", "7": "abc", "8": "abcdefg", "9": "abcdfg",
}
DIGITS = "0123456789"
CELL_W, CELL_H = 8, 16


def glyph_pixels(digit: str) -> set[tuple[int, int]]:
    """Set pixels of a digit in its 8 x 16 cell: two-pixel strokes, rows 1..12 (the game shows the top 13 rows)."""
    boxes = {  # segment: x range, y range
        "a": (range(1, 7), range(1, 3)), "g": (range(1, 7), range(6, 8)), "d": (range(1, 7), range(11, 13)),
        "f": (range(1, 3), range(1, 8)), "b": (range(5, 7), range(1, 8)),
        "e": (range(1, 3), range(6, 13)), "c": (range(5, 7), range(6, 13)),
    }
    return {(x, y) for s in SEGMENTS[digit] for x in boxes[s][0] for y in boxes[s][1]}


def png_1bit(width: int, height: int, on: set[tuple[int, int]]) -> bytes:
    rows = b""
    for y in range(height):
        bits = bytearray((width + 7) // 8)
        for x in range(width):
            if (x, y) in on:
                bits[x // 8] |= 0x80 >> (x % 8)
        rows += b"\0" + bytes(bits)

    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 1, 0, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def write_wav(path: Path, rate: int, samples: list[float]) -> None:
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(b"".join(struct.pack("<h", max(-32767, min(32767, round(s * 32767)))) for s in samples))


def swoosh(rate: int) -> list[float]:
    rng = random.Random(26)
    n = rate // 4
    out, low = [], 0.0
    for i in range(n):
        t = i / n
        cutoff = 0.5 - 0.45 * t  # the noise gets darker: a falling swoosh
        low += cutoff * (rng.uniform(-1.0, 1.0) - low)
        out.append(0.6 * low * math.sin(math.pi * t) ** 0.7)
    return out


def loop(rate: int) -> list[float]:
    chords = [(261.63, 329.63, 392.00), (220.00, 261.63, 329.63), (174.61, 220.00, 261.63), (196.00, 246.94, 293.66)]
    note = rate // 4  # eight notes per 2-second chord
    out: list[float] = []
    for chord in chords:
        for k in range(8):
            f = chord[k % 3] * (2 if k >= 4 else 1)
            for i in range(note):
                env = math.exp(-4.0 * i / note)
                out.append(0.3 * env * math.sin(2 * math.pi * f * i / rate)
                           + 0.08 * math.sin(2 * math.pi * chord[0] / 2 * (len(out) / rate)))
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("mod", type=Path)
    ap.add_argument("--ffmpeg", default=shutil.which("ffmpeg"), help="ffmpeg with libvorbis (default: from PATH)")
    a = ap.parse_args()
    if not a.ffmpeg:
        print("ffmpeg with libvorbis is needed for music/TRACK02.ogg (--ffmpeg PATH)", file=sys.stderr)
        return 2
    (a.mod / "fonts").mkdir(parents=True, exist_ok=True)
    (a.mod / "sounds").mkdir(parents=True, exist_ok=True)
    (a.mod / "music").mkdir(parents=True, exist_ok=True)

    on: set[tuple[int, int]] = set()
    for i, d in enumerate(DIGITS):
        on.update((i * CELL_W + x, y) for x, y in glyph_pixels(d))
    (a.mod / "fonts" / "ASC16L.M16.png").write_bytes(png_1bit(16 * CELL_W, CELL_H, on))
    (a.mod / "fonts" / "ASC16L.M16.json").write_text(
        '{\n  "cell_height": 16,\n  "glyphs": "' + DIGITS + '"\n}\n', encoding="utf-8")

    write_wav(a.mod / "sounds" / "TURNPAGE.VOC.wav", 22050, swoosh(22050))

    with tempfile.TemporaryDirectory() as tmp:
        src = Path(tmp) / "loop.wav"
        write_wav(src, 22050, loop(22050))
        out = a.mod / "music" / "TRACK02.ogg"
        subprocess.run([a.ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-i", str(src), "-c:a", "libvorbis",
                        "-q:a", "2", "-map_metadata", "-1", "-fflags", "+bitexact", str(out)], check=True)
    print(f"wrote the font, sound and music of {a.mod}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
