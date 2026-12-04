"""Convert A IV Network$ .256 images to PNG (stdlib only).

usage:
  python a4gfx.py IMAGE.256 [OUT.png] [--pal FILE.COL|FILE.PAL] [--bank N] [--wh]

.256 = 32-byte header + raw 8-bit pixels (see README.md, "Graphics"):
  0x00 8+4 bytes   file name and extension (space padded, e.g. 'stock   .256')
  0x18 u16         flags/frames (1 for most, 0x10 for the TCARD*.256 tiles)
  0x1a u16         height    0x1c u16   width            (pixels = height * width bytes)
Palettes: NEWS*.PAL = 768 bytes (256 x RGB, 8-bit), PLT*.COL = 6144 bytes = 8 banks of 768 (6-bit VGA 0..63).
Without --pal the converter uses PLTI.COL bank 0 from the game folder (or grey).
--wh swaps the two dimension fields if an image looks sheared.
"""
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
GAME = os.path.join(HERE, '..', 'drive_c', 'INFOGRAM', 'A4')


def read_256(path, swap=False):
    d = open(path, 'rb').read()
    flags, h, w = struct.unpack_from('<HHH', d, 0x18)
    if swap:
        w, h = h, w
    px = d[32:32 + w * h]
    if len(px) < w * h:
        raise SystemExit(f'{path}: {len(d)} bytes, header says {w}x{h}')
    return w, h, px, flags


def palette(path=None, bank=0):
    if path is None:
        path = os.path.join(GAME, 'PLTI.COL')
        if not os.path.exists(path):
            return bytes(i for i in range(256) for _ in range(3))
    d = open(path, 'rb').read()
    p = d[bank * 768:(bank + 1) * 768]
    if max(p) <= 63:                                     # .COL: 6-bit VGA values -> 8-bit
        p = bytes(v * 255 // 63 for v in p)
    return p                                             # .PAL (NEWS*.PAL): already 8-bit


def write_png(out, w, h, px, pal):
    def chunk(t, data):
        c = struct.pack('>I', len(data)) + t + data
        return c + struct.pack('>I', zlib.crc32(t + data) & 0xffffffff)
    raw = b''.join(b'\0' + px[y * w:(y + 1) * w] for y in range(h))
    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 3, 0, 0, 0))
    png += chunk(b'PLTE', pal) + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')
    open(out, 'wb').write(png)


def main(a):
    if not a or a[0] in ('-h', '--help'):
        print(__doc__)
        return
    src = a[0]
    out = a[1] if len(a) > 1 and not a[1].startswith('--') else os.path.splitext(os.path.basename(src))[0] + '.png'
    pal = a[a.index('--pal') + 1] if '--pal' in a else None
    bank = int(a[a.index('--bank') + 1]) if '--bank' in a else 0
    if pal is None:
        guess = os.path.splitext(src)[0] + '.PAL'
        pal = guess if os.path.exists(guess) else None
    w, h, px, flags = read_256(src, '--wh' in a)
    write_png(out, w, h, px, palette(pal, bank))
    print(f'{src}: {w}x{h} flags={flags:#x} -> {out}')


if __name__ == '__main__':
    main(sys.argv[1:])
