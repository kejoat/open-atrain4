"""Live trainer for A IV Network$ (German CD version) running in DOSBox Staging.

Talks to the DOSBox Staging REST API (webserver_enabled = on in dosbox-a4.conf, http://127.0.0.1:8086, local only)
and reads/writes the game's variables in emulated memory. Works while the game runs; no Cheat Engine needed.

usage:
  python a4trainer.py status                      date, cash, balance sheet
  python a4trainer.py cash --set 5000000000       set cash (DM, shown value; stored /10, capped at 20 billion)
  python a4trainer.py cash --add 100000000        add to cash
  python a4trainer.py clock --hour 22             set the in-game clock (also --day/--month/--year)
  python a4trainer.py stipend 50000000            every new in-game month: +50 million DM (runs until Ctrl+C)
  python a4trainer.py stipend 0 --floor 100000000 keep cash at least at 100 million (checked every second)

All money values are in DM as the game shows them. Background and memory map: ..\\README.md.
"""
import argparse
import os
import struct
import sys
import time
import urllib.error
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))   # python -I drops the script dir
import a4lib  # noqa: E402
from a4lib import get, locate, put  # noqa: E402

CASH_MAX = 2_000_000_000          # stored units (x10 DM); the game clamps cash to this (20 billion DM)

# offsets inside the game's data segment (DGROUP, DS = SS while _.EXE runs)
OFF = {
    'year': 0xfac, 'month': 0xfae, 'day': 0xfb0, 'hour': 0xfb2,          # u16 each
    'aktiva': 0x1174, 'bar': 0x1178, 'bar_prev': 0x117c, 'liegensch': 0x1180, 'bauten': 0x1184,
    'fahrzeuge': 0x1188, 'filialen': 0x118c, 'aktien': 0x1190,
    'kurzfr_gewinn': 0x1380, 'verbindlich': 0x13b0, 'kredite': 0x13b4, 'ertragsteuer': 0x13b8,
    'vermsteuer': 0x13bc, 'kapital': 0x13f0, 'stammkapital': 0x13f4, 'gewinn': 0x13f8,
}
LABELS = [('aktiva', 'AKTIVA (assets)'), ('bar', 'BAR (cash)'), ('liegensch', 'Liegenschaften (land)'),
          ('bauten', 'Bauten (buildings)'), ('fahrzeuge', 'Fahrzeuge (vehicles)'), ('filialen', 'Filialen (branches)'),
          ('aktien', 'Aktien (shares)'), ('verbindlich', 'VERBINDLICH (liabilities)'), ('kredite', 'Kredite (loans)'),
          ('ertragsteuer', 'Ertragsteuer (income tax)'), ('vermsteuer', 'Vermoegenssteuer (wealth tax)'),
          ('kapital', 'KAPITAL (equity)'), ('stammkapital', 'Stammkapital'), ('gewinn', 'Gewinn (profit)')]


def read_all(base):
    d = get(base + 0xfac, 0x1400 - 0xfac)
    out = {}
    for k, o in OFF.items():
        fmt = '<H' if o < 0x1000 else '<i'
        out[k] = struct.unpack_from(fmt, d, o - 0xfac)[0]
    return out


def dm(units):
    return f'{units * 10:>16,}'


def cmd_status(base, _):
    v = read_all(base)
    print(f'data segment at {base:#x} (DS={base // 16:#06x})')
    print(f'date: year {v["year"]}, {v["day"]}.{v["month"]}., {v["hour"]}:00')
    for k, label in LABELS:
        print(f'  {label:30} {dm(v[k])} DM')


def set_cash(base, units):
    units = max(0, min(CASH_MAX, units))
    put(base + OFF['bar'], struct.pack('<i', units))
    return units


def cmd_cash(base, a):
    cur = read_all(base)['bar']
    if a.set is not None:
        new = set_cash(base, a.set // 10)
    elif a.add is not None:
        new = set_cash(base, cur + a.add // 10)
    else:
        new = cur
    print(f'cash: {dm(cur).strip()} -> {dm(new).strip()} DM')


def cmd_clock(base, a):
    for k in ('year', 'month', 'day', 'hour'):
        val = getattr(a, k)
        if val is not None:
            put(base + OFF[k], struct.pack('<H', val))
    v = read_all(base)
    print(f'date: year {v["year"]}, {v["day"]}.{v["month"]}., {v["hour"]}:00')


def cmd_stipend(base, a):
    per_month, floor = a.amount // 10, (a.floor or 0) // 10
    last = None
    print(f'stipend: +{a.amount:,} DM per in-game month' + (f', cash floor {a.floor:,} DM' if floor else '') +
          ' (Ctrl+C to stop)')
    while True:
        try:
            v = read_all(base)
            if not (1 <= v['month'] <= 12):
                raise ValueError
        except Exception:
            time.sleep(2)
            base = locate()          # game restarted / save loaded into another layout
            continue
        key = (v['year'], v['month'])
        if last is not None and key != last and per_month:
            new = set_cash(base, v['bar'] + per_month)
            print(f'{v["day"]}.{v["month"]}. year {v["year"]}: +{a.amount:,} DM -> cash {dm(new).strip()} DM', flush=True)
        if floor and v['bar'] < floor:
            set_cash(base, floor)
            print(f'cash below floor, set to {a.floor:,} DM', flush=True)
        last = key
        time.sleep(1)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--port', type=int, default=a4lib.DEFAULT_PORT, help='REST API port (8086; headless N: 8086+N)')
    sub = p.add_subparsers(dest='cmd', required=True)
    sub.add_parser('status')
    c = sub.add_parser('cash')
    g = c.add_mutually_exclusive_group()
    g.add_argument('--set', type=int, metavar='DM')
    g.add_argument('--add', type=int, metavar='DM')
    k = sub.add_parser('clock')
    for f in ('year', 'month', 'day', 'hour'):
        k.add_argument('--' + f, type=int)
    s = sub.add_parser('stipend')
    s.add_argument('amount', type=int, help='DM added at every change of the in-game month (0 = none)')
    s.add_argument('--floor', type=int, metavar='DM', help='keep cash at least at this amount')
    a = p.parse_args()
    a4lib.set_port(a.port)
    try:
        base = locate()
    except urllib.error.URLError:
        sys.exit(f'DOSBox API not reachable ({a4lib.API}) - start the game with A4.cmd')
    try:
        {'status': cmd_status, 'cash': cmd_cash, 'clock': cmd_clock, 'stipend': cmd_stipend}[a.cmd](base, a)
    except KeyboardInterrupt:
        pass


if __name__ == '__main__':
    main()
