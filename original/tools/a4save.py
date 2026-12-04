"""Save game / map editor for A IV Network$ (German CD version).

A save slot (SAV01..SAV10) and a map (MAP01..MAP10 on the CD or on C:) have the same format: a folder with
AV.DAT (game variables), the map layers M?.DAT and more (..\\README.md). This tool edits AV.DAT.
Only edit saves while the game is not loading/saving them; load the slot in the game afterwards.

usage:
  python a4save.py list [DIR]                       all SAVxx/MAPxx below DIR (default: the installed game)
  python a4save.py show SLOTDIR                     details of one save/map
  python a4save.py cash SLOTDIR --set 5000000000    set cash (DM as shown in the game; max 20 billion)
  python a4save.py cash SLOTDIR --add 1000000000
  python a4save.py rename SLOTDIR "COMO"            map name shown in "Neues Spiel" (max 16 chars, A-Z 0-9 . space)

SLOTDIR is a folder such as drive_c\\INFOGRAM\\A4\\SAV01 or a slot name (SAV01, MAP01) inside the installed game.
"""
import argparse
import os
import shutil
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
GAME = os.path.normpath(os.path.join(HERE, '..', 'drive_c', 'INFOGRAM', 'A4'))
CASH_MAX = 2_000_000_000   # stored units (x10 DM)

# AV.DAT offsets (u16 for the date, i32 money in units of 10 DM)
NAME = 0x20
DATE = {'year': 0x06, 'month': 0x08, 'day': 0x0a, 'hour': 0x0c}
MONEY = [  # (offset, label) ; 0x13b4.. is the full balance sheet, 0x14ac.. are the totals used by the slot list
    (0x13b4, 'BAR (cash)'), (0x13b8, 'cash at start of period'), (0x13bc, 'Liegenschaften (land)'),
    (0x13c0, 'Bauten (buildings)'), (0x13c4, 'Fahrzeuge (vehicles)'), (0x13c8, 'Filialen (branches)'),
    (0x13cc, 'Aktien (shares)'), (0x14ac, 'AKTIVA (assets)'), (0x14b0, 'AUSLAGEN (expenses)'),
    (0x14b4, 'VERBINDLICH (liabilities)'), (0x14b8, 'KAPITAL (equity)'), (0x14bc, 'ERTRAEGE (revenue)'),
    (0x1830, 'Ertragsteuer (income tax)'), (0x1834, 'Vermoegenssteuer (wealth tax)'),
    (0x183c, 'Stammkapital'), (0x1840, 'Gewinn (profit)'),
]
CASH, AKTIVA, KAPITAL = 0x13b4, 0x14ac, 0x14b8
FONT = {'Ö': 'g', 'ö': 'g'}   # the game font draws 'g' as Ö (CD map "GgTEBORG" = GÖTEBORG)


def slot_path(s):
    if os.path.isdir(s):
        return s
    p = os.path.join(GAME, s.upper())
    if os.path.isdir(p):
        return p
    sys.exit(f'no such save/map folder: {s}')


def load(slot):
    p = os.path.join(slot, 'AV.DAT')
    if not os.path.isfile(p):
        sys.exit(f'{slot}: no AV.DAT (empty slot?)')
    return p, bytearray(open(p, 'rb').read())


def name(d):
    return bytes(d[NAME:NAME + 16]).split(b'\0')[0].decode('latin-1').rstrip().replace('g', 'Ö')


def i32(d, o):
    return struct.unpack_from('<i', d, o)[0]


def summary(slot):
    p = os.path.join(slot, 'AV.DAT')
    if not os.path.isfile(p):
        return f'{os.path.basename(slot):6} (empty)'
    d = open(p, 'rb').read()
    y, m, day, h = (struct.unpack_from('<H', d, o)[0] for o in DATE.values())
    return (f'{os.path.basename(slot):6} {name(d):16} year {y:3} {day:2}.{m:2}. {h:2}h   '
            f'cash {i32(d, CASH) * 10:>16,} DM')


def write(p, d):
    bak = p + '.bak'
    if not os.path.exists(bak):
        shutil.copy2(p, bak)
    open(p, 'wb').write(d)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    l = sub.add_parser('list'); l.add_argument('dir', nargs='?', default=GAME)
    s = sub.add_parser('show'); s.add_argument('slot')
    c = sub.add_parser('cash'); c.add_argument('slot')
    g = c.add_mutually_exclusive_group(required=True)
    g.add_argument('--set', type=int, metavar='DM'); g.add_argument('--add', type=int, metavar='DM')
    r = sub.add_parser('rename'); r.add_argument('slot'); r.add_argument('name')
    a = ap.parse_args()

    if a.cmd == 'list':
        for e in sorted(os.listdir(a.dir)):
            if e.upper().startswith(('SAV', 'MAP')) and os.path.isdir(os.path.join(a.dir, e)):
                print(summary(os.path.join(a.dir, e)))
        return

    slot = slot_path(a.slot)
    p, d = load(slot)
    if a.cmd == 'show':
        print(summary(slot))
        for o, label in MONEY:
            print(f'  AV+{o:#06x} {label:32} {i32(d, o) * 10:>16,} DM')
    elif a.cmd == 'cash':
        old = i32(d, CASH)
        new = a.set // 10 if a.set is not None else old + a.add // 10
        new = max(0, min(CASH_MAX, new))
        delta = new - old
        struct.pack_into('<i', d, CASH, new)
        # keep the totals consistent (the game recomputes them anyway)
        struct.pack_into('<i', d, AKTIVA, i32(d, AKTIVA) + delta)
        struct.pack_into('<i', d, KAPITAL, i32(d, KAPITAL) + delta)
        write(p, d)
        print(f'cash {old * 10:,} -> {new * 10:,} DM ({p}; backup .bak)')
    elif a.cmd == 'rename':
        n = ''.join(FONT.get(ch, ch) for ch in a.name.upper())
        if len(n) > 16 or not all(ch.isalnum() or ch in ' .-' for ch in n):
            sys.exit('name: max 16 characters, letters/digits/space/.-')
        d[NAME:NAME + 16] = n.encode('latin-1').ljust(16, b' ')
        write(p, d)
        print(f'renamed: {summary(slot)}')


if __name__ == '__main__':
    main()
