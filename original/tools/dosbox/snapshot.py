"""Full machine snapshot of a running DOSBox Staging session through the REST API (127.0.0.1:8086).

  py -3 -I snapshot.py [-v] save [outdir] [--name NAME] [--extended]
  py -3 -I snapshot.py info <dir>

`save` writes into <outdir> (default: local\\snapshots\\<timestamp>):
  mem_00000.bin   conventional memory 0x00000-0x9FFFF
  mem_A0000.bin   video + upper memory 0xA0000-0x10FFEF (EMS page frame E0000-EFFFF, ROM area, HMA), as far as
                  the API serves it (readable ranges are listed in the manifest)
  mem_ext.bin     only with --extended: 0x110000-0xFFFFFF (XMS, EMS logical pages live here in DOSBox)
  cpu.json        GET /api/v1/cpu/state
  manifest.json   time, API info, DGROUP base, game date and cash, EXE hash/edition, EMM driver address

Snapshots contain game memory: they stay in local\\snapshots\\ (git-ignored), never commit them.
"""
import argparse
import datetime
import hashlib
import json
import logging
import os
import struct
import sys
import urllib.error
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))   # python -I drops the script dir
import a4lib  # noqa: E402

log = logging.getLogger('snapshot')
REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
DEFAULT_DIR = os.path.join(REPO, 'local', 'snapshots')
EXE = os.path.join(REPO, 'original', 'drive_c', 'INFOGRAM', 'A4', '_.EXE')
STEP = 0x10000          # request size: small enough to stay well below the API timeout
UPPER_END = 0x10FFF0    # 1 MB + HMA (FFFF:0010-FFFF:FFFF), the 8086-visible part is 0x100000
EXT_END = 0x1000000     # memsize = 16 MB in the configs
# _.EXE sha256 -> edition (README table "Edition comparison"); the installed file is patched by a4patch.py
EDITIONS = {
    '1348329386524602ac2cec1674147d779dcaccf302ac3d82326a8b3b3f8f1ccd': 'German CD',
    '3e4e4940a8de484980ac1d9563ebf0eef4d5e1752065ae32735a4f6d896aacdb': 'US CD (C.E.O.)',
    'b23029eafa9af1f88a773871a10ddf67b59d4f09c5a80d23f420f796a70b3a62': 'US CD standalone',
    'a90877239e821864256cd589e2f6e99130ee4d47ef705c870753e23296fbca25': 'French CD',
    '2847dbfca9167ff27339bf242008693651e92b28ee30d578a18c47caff314ea4': 'English floppy (build A)',
    'ea9e941b34c337b1090dfc01a46c5a60370501ca2a36b99940ca1b5caceb7e14': 'English floppy v1.122',
}


def api_json(path):
    return json.load(urllib.request.urlopen(f'{a4lib.API}/{path}', timeout=10))


def read_range(start, end, out):
    """Append [start, end) to the open file; returns the readable (start, end) ranges. Unreadable chunks are
    written as zeros so the file offsets stay address-true."""
    ranges = []
    for a in range(start, end, STEP):
        n = min(STEP, end - a)
        try:
            data = a4lib.get(a, n)
            if len(data) != n:
                raise ValueError(f'short read ({len(data)} of {n} bytes)')
            ok = True
        except (urllib.error.HTTPError, ValueError) as e:
            log.warning('%#x+%#x not readable: %s', a, n, e)
            data, ok = bytes(n), False
        out.write(data)
        if ok:
            if ranges and ranges[-1][1] == a:
                ranges[-1][1] = a + n
            else:
                ranges.append([a, a + n])
    return ranges


def exe_info():
    if not os.path.isfile(EXE):
        return {'note': 'EXE not found (snapshot taken outside the repo layout?)'}
    def sha(p):
        return hashlib.sha256(open(p, 'rb').read()).hexdigest()
    h = sha(EXE)
    info = {'path': os.path.relpath(EXE, REPO), 'sha256': h, 'edition': EDITIONS.get(h)}
    if info['edition'] is None and os.path.isfile(EXE + '.orig'):
        ho = sha(EXE + '.orig')       # patched by a4patch.py: classify by the backup
        info.update(patched=True, orig_sha256=ho, edition=EDITIONS.get(ho, 'unknown'))
    elif info['edition'] is None:
        info['edition'] = 'unknown'
    return info


def cmd_save(a):
    try:
        cpu = api_json('cpu/state')
    except urllib.error.URLError as e:
        sys.exit(f'DOSBox REST API not reachable ({e.reason}); start DOSBox via A4.cmd (webserver is on in the confs)')
    base = a4lib.locate()
    y, m, d, h = struct.unpack('<4H', a4lib.get(base + 0xfac, 8))
    cash = struct.unpack('<i', a4lib.get(base + 0x1178, 4))[0]   # stored units of 10 DM

    stamp = datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
    out = os.path.abspath(a.outdir or os.path.join(DEFAULT_DIR, a.name or stamp))
    if os.path.exists(os.path.join(out, 'manifest.json')):
        sys.exit(f'{out} already holds a snapshot; choose another directory')
    os.makedirs(out, exist_ok=True)
    log.info('writing to %s', out)

    ranges = {}
    for fname, start, end in [('mem_00000.bin', 0, 0xA0000), ('mem_A0000.bin', 0xA0000, UPPER_END)] + \
            ([('mem_ext.bin', 0x110000, EXT_END)] if a.extended else []):
        with open(os.path.join(out, fname), 'wb') as f:
            ranges[fname] = read_range(start, end, f)
        log.info('%s: %s', fname, [f'{s:#x}-{e:#x}' for s, e in ranges[fname]])

    # EMM driver ("EMMXXXX0" device name) shows that EMS is active; DOSBox maps its page frame at E000
    emm = -1
    for fname, off in (('mem_00000.bin', 0), ('mem_A0000.bin', 0xA0000)):   # DOSBox puts it in the upper area
        i = open(os.path.join(out, fname), 'rb').read().find(b'EMMXXXX0')
        if i >= 0:
            emm = off + i
            break
    with open(os.path.join(out, 'cpu.json'), 'w') as f:
        json.dump(cpu, f, indent=1)
    try:
        info = {'version': api_json('version')}
    except (urllib.error.URLError, ValueError):
        info = {}
    manifest = {
        'time': datetime.datetime.now().isoformat(timespec='seconds'),
        'api': a4lib.API, 'api_info': info,
        'dgroup_base': base, 'dgroup_seg': base // 16,
        'game': {'year': y, 'month': m, 'day': d, 'hour': h, 'cash_units10dm': cash, 'cash_dm': cash * 10},
        'exe': exe_info(),
        'files': {k: {'bytes': os.path.getsize(os.path.join(out, k)), 'readable': v} for k, v in ranges.items()},
        'ems': {'emm_device_name_at': None if emm < 0 else emm, 'page_frame_assumed': 0xE0000,
                'note': 'page frame bytes = mem_A0000.bin offset 0x40000-0x4FFFF; unmapped logical pages need --extended'},
        'cpu_regs': cpu.get('registers'),
    }
    with open(os.path.join(out, 'manifest.json'), 'w') as f:
        json.dump(manifest, f, indent=1)
    print(f'snapshot saved: {out}')
    cmd_info(argparse.Namespace(dir=out))


def cmd_info(a):
    mf = os.path.join(a.dir, 'manifest.json')
    try:
        m = json.load(open(mf))
    except (OSError, ValueError) as e:
        sys.exit(f'cannot read {mf}: {e}')
    g = m['game']
    print(f'time:   {m["time"]}')
    print(f'game:   year {g["year"]}, {g["day"]}.{g["month"]}., {g["hour"]}:00, cash {g["cash_dm"]:,} DM')
    print(f'DGROUP: base {m["dgroup_base"]:#x} (DS={m["dgroup_seg"]:#06x})')
    e = m['exe']
    print(f'EXE:    {e.get("edition")}{" (patched)" if e.get("patched") else ""} sha256 {e.get("sha256", "?")[:16]}...')
    for k, v in m['files'].items():
        r = ', '.join(f'{s:#x}-{t - 1:#x}' for s, t in v['readable']) or 'none'
        print(f'{k}: {v["bytes"]:#x} bytes, readable {r}')
    print(f'EMS:    EMM device at {m["ems"]["emm_device_name_at"]}, page frame {m["ems"]["page_frame_assumed"]:#x}')
    print(f'API:    {m["api"]} {m.get("api_info") or ""}')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('-v', '--verbose', action='store_true')
    ap.add_argument('--port', type=int, default=a4lib.DEFAULT_PORT, help='REST API port (8086; headless N: 8086+N)')
    sub = ap.add_subparsers(dest='cmd', required=True)
    s = sub.add_parser('save')
    s.add_argument('outdir', nargs='?', help=f'target folder (default {DEFAULT_DIR}\\<name>)')
    s.add_argument('--name', help='subfolder name under local\\snapshots (default: timestamp)')
    s.add_argument('--extended', action='store_true', help='also dump 0x110000-0xFFFFFF (up to 15 MB)')
    i = sub.add_parser('info')
    i.add_argument('dir')
    a = ap.parse_args()
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.WARNING, format='%(name)s: %(message)s')
    a4lib.set_port(a.port)
    {'save': cmd_save, 'info': cmd_info}[a.cmd](a)


if __name__ == '__main__':
    main()
