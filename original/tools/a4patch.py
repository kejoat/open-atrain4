"""Optional gameplay patches for _.EXE of A IV Network$ (German CD version, 463185 bytes).

usage:
  python a4patch.py [EXE] status            show which patches are applied
  python a4patch.py [EXE] apply  NAME...    apply patches (NAME or 'all'); keeps _.EXE.orig as backup
  python a4patch.py [EXE] revert NAME...    restore the original bytes of these patches

EXE defaults to ..\\drive_c\\INFOGRAM\\A4\\_.EXE (next to this script's folder).
Offsets are image offsets (file offset minus the MZ header size). Every patch checks the original bytes first
and refuses to touch bytes that the DOS loader relocates. Background: ..\\README.md.
"""
import os
import shutil
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_EXE = os.path.join(HERE, '..', 'drive_c', 'INFOGRAM', 'A4', '_.EXE')
EXE_SIZE = 463185

# name: (description, [(image offset, original bytes, patched bytes), ...])
PATCHES = {
    'bank-open': (
        'Bank and stock exchange open around the clock (the hourly clock tick always sets "office hours")',
        [
            # mov word es:[0x619c], 1   (after 17:00) -> 0
            (0x2cc2, bytes.fromhex('26c7069c610100'), bytes.fromhex('26c7069c610000')),
            # mov word es:[0x619c], 2   (before 9:00) -> 0
            (0x2cd8, bytes.fromhex('26c7069c610200'), bytes.fromhex('26c7069c610000')),
        ]),
    'no-tax': (
        'Taxes due on June 1st are never deducted from cash, and owing more tax than cash no longer ends the game',
        [
            # cmp [tax], cash ; jle ok  -> jmp ok  (skip "tax > cash" game-over flag)
            (0x30990, bytes.fromhex('7e0b'), bytes.fromhex('eb0b')),
            # sub dword es:[0x1178], eax  (cash -= tax) -> 6x nop
            (0x309aa, bytes.fromhex('662629067811'), bytes.fromhex('909090909090')),
        ]),
}


def header(d):
    if d[:2] != b'MZ':
        raise SystemExit('not an MZ executable')
    nrel, hdr_paras = struct.unpack_from('<HH', d, 6)
    relo = struct.unpack_from('<H', d, 0x18)[0]
    relocs = set()
    for i in range(nrel):
        off, seg = struct.unpack_from('<HH', d, relo + 4 * i)
        a = seg * 16 + off
        relocs.update((a, a + 1))
    return hdr_paras * 16, relocs


def state(d, hdr, patch):
    s = set()
    for off, orig, new in patch[1]:
        cur = d[hdr + off:hdr + off + len(orig)]
        s.add('applied' if cur == new else 'original' if cur == orig else 'unknown')
    return s.pop() if len(s) == 1 else 'mixed'


def main(argv):
    exe = DEFAULT_EXE
    if argv and argv[0] not in ('status', 'apply', 'revert'):
        exe, argv = argv[0], argv[1:]
    cmd = argv[0] if argv else 'status'
    names = argv[1:]
    if names == ['all']:
        names = list(PATCHES)
    for n in names:
        if n not in PATCHES:
            raise SystemExit(f'unknown patch {n!r}; known: {", ".join(PATCHES)}')
    d = bytearray(open(exe, 'rb').read())
    if len(d) != EXE_SIZE:
        raise SystemExit(f'{exe}: {len(d)} bytes, expected {EXE_SIZE} (German CD version of _.EXE)')
    hdr, relocs = header(d)

    if cmd == 'status' or not names:
        for n, p in PATCHES.items():
            print(f'{n:10} {state(d, hdr, p):8}  {p[0]}')
        return

    for n in names:
        for off, orig, new in PATCHES[n][1]:
            if any(a in relocs for a in range(off, off + len(orig))):
                raise SystemExit(f'{n}: offset {off:#x} overlaps a relocation entry, refusing')
            want_from, want_to = (orig, new) if cmd == 'apply' else (new, orig)
            cur = bytes(d[hdr + off:hdr + off + len(orig)])
            if cur == want_to:
                continue
            if cur != want_from:
                raise SystemExit(f'{n}: unexpected bytes at {off:#x}: {cur.hex()} (wrong EXE version?)')
            d[hdr + off:hdr + off + len(orig)] = want_to
    backup = exe + '.orig'
    if not os.path.exists(backup):
        shutil.copy2(exe, backup)
        print(f'backup: {backup}')
    open(exe, 'wb').write(d)
    for n in names:
        print(f'{n}: {state(d, hdr, PATCHES[n])}')


if __name__ == '__main__':
    main(sys.argv[1:])
