"""Shared helpers for the tools that talk to the DOSBox Staging REST API (127.0.0.1:8086) and need the game's
data segment (DGROUP). Used by a4trainer.py and dosbox/snapshot.py. Python 3 stdlib only."""
import json
import struct
import time
import urllib.error
import urllib.request

DEFAULT_PORT = 8086
API = f'http://127.0.0.1:{DEFAULT_PORT}/api/v1'


def set_port(port):
    """Talk to another DOSBox instance (headless instance N listens on 8086+N, tools/headless)."""
    global API
    API = f'http://127.0.0.1:{port}/api/v1'


def get(addr, n):
    return urllib.request.urlopen(f'{API}/memory/{addr:#x}/{n:#x}', timeout=10).read()


def put(addr, data):
    req = urllib.request.Request(f'{API}/memory/{addr:#x}', data=data, method='PUT',
                                 headers={'Content-Type': 'application/octet-stream'})
    urllib.request.urlopen(req, timeout=10).read()


def plausible(seg_base):
    """Check that seg_base (physical address of DS:0) is the game's data segment (DGROUP)."""
    try:
        y, m, dd, h = struct.unpack('<4H', get(seg_base + 0xfac, 8))
        # the game's table of segment pointers (in DGROUP) points back to DGROUP itself
        refs = struct.unpack('<H', get(seg_base + 0x61a2, 2))[0], struct.unpack('<H', get(seg_base + 0x67b6, 2))[0]
    except urllib.error.HTTPError:
        return False
    return refs == (seg_base // 16,) * 2 and 1 <= y <= 999 and 1 <= m <= 12 and 1 <= dd <= 31 and 0 <= h <= 23


def locate():
    """Physical address of the game's DS:0. Uses the CPU's DS first, then scans conventional memory."""
    for _ in range(20):
        r = json.load(urllib.request.urlopen(f'{API}/cpu/state', timeout=10))['registers']
        if r['ds'] == r['ss'] and plausible(r['ds'] * 16):
            return r['ds'] * 16
        time.sleep(0.02)
    mem = get(0, 0xa0000)
    for seg in range(0x100, 0xa000 - 0x700):
        b = seg * 16
        if struct.unpack_from('<H', mem, b + 0x61a2)[0] == seg and struct.unpack_from('<H', mem, b + 0x67b6)[0] == seg \
                and plausible(b):
            return b
    raise SystemExit('game data not found - is _.EXE running in DOSBox (with a game loaded)?')
