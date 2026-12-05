r"""Step the original tick by tick through the tick-gate patch (a4patch.py apply tick-gate) and the DOSBox
Staging REST API (127.0.0.1:8086).

  py -3 -I tickgate.py [-v] status              gate, stopped flag, tick counter, game clock
  py -3 -I tickgate.py stop [--no-wait]         stop before the next tick's simulation part
  py -3 -I tickgate.py run N                    run exactly N ticks (stops first if running free), wait until stopped
  py -3 -I tickgate.py run --to T               continue until the tick counter is T (after a stalled run)
  py -3 -I tickgate.py free                     run free again (normal play)
  py -3 -I tickgate.py step-dump N --out DIR    run N ticks, then save a full snapshot (snapshot.py) into DIR

312 ticks = 1 game hour, 7,488 = 1 day. The gate sits in main_loop after the input poll and before the event
dispatch and the simulation, so a stopped game has finished all work of the previous tick. A modal window
(message, Focus cover, menu) runs inside a tick: the counter stalls until it is dismissed. `run` then exits with
code 2 and prints the target; dismiss the window and continue with `run --to <target>`.
Layout of the gate (signature "A4TG", GATE u8, STOPPED u8, TICKS u32): ..\a4patch.py.
"""
import argparse
import json
import logging
import os
import struct
import sys
import time
import urllib.error

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.dirname(HERE), HERE]   # python -I drops the script dir
import a4lib  # noqa: E402
import a4patch  # noqa: E402

log = logging.getLogger('tickgate')
LAYOUT = a4patch.tick_gate_layout()
BLOB = a4patch.PATCHES['tick-gate'][1][0][2]
MATCH = BLOB[:LAYOUT['sig'] + 4 - LAYOUT['start']]     # code + signature (the variables after it change)
DGROUP_PARA = 0x6444    # image paragraph of DGROUP: load segment = DGROUP - 0x6444
FREE, MAX_CHUNK = 0xFF, 0xFE
POLL = 0.005


class Gate:
    def __init__(self):
        try:
            mem = a4lib.get(0, 0xA0000)
        except urllib.error.URLError as e:
            sys.exit(f'DOSBox REST API not reachable ({getattr(e, "reason", e)}); start DOSBox with the webserver on')
        hits = []
        i = mem.find(MATCH)
        while i >= 0:
            if (i - LAYOUT['start']) % 16 == 0:
                hits.append(i)
            i = mem.find(MATCH, i + 1)
        if not hits:
            sys.exit('tick gate not found in memory: is _.EXE running, and is the patch applied '
                     '(a4patch.py status / apply tick-gate)?')
        if len(hits) > 1:
            log.warning('signature found %d times (%s); using the first', len(hits), [hex(h) for h in hits])
        self.base = hits[0] - LAYOUT['start']          # physical address of image offset 0
        self.sig = self.base + LAYOUT['sig']
        self.dgroup = self.base + DGROUP_PARA * 16
        log.info('gate at %#x (load segment %#06x, DGROUP %#06x)', self.sig, self.base // 16, self.dgroup // 16)

    def state(self):
        """(gate, stopped, ticks)"""
        raw = a4lib.get(self.sig + 4, 6)
        return raw[0], raw[1], struct.unpack_from('<I', raw, 2)[0]

    def set_gate(self, v):
        a4lib.put(self.sig + 4, bytes([v]))

    def clock(self):
        speed, y, m, d, h, sub = struct.unpack('<6H', a4lib.get(self.dgroup + 0xFAA, 12))
        return {'year': y, 'month': m, 'day': d, 'hour': h, 'sub_tick': sub, 'speed': speed}


def fmt_clock(c):
    return f'year {c["year"]} {c["day"]:2}.{c["month"]:2}. {c["hour"]:2}:xx sub-tick {c["sub_tick"]:3}'


def fmt_gate(g, stopped):
    if g == FREE:
        return 'free'
    return f'{g} tick(s) left' if g else ('stopped' if stopped else 'stopping (current tick still running)')


def wait_stopped(gt, timeout, until=None, resume=None):
    """Wait until the gate is closed and the loop waits at it (and, with `until`, the counter equals it).
    Returns the tick counter; exits with code 2 if the counter stalls for `timeout` seconds (`resume` = target
    for the hint)."""
    last, since = None, time.monotonic()
    while True:
        g, stopped, ticks = gt.state()
        if g == 0 and stopped and (until is None or ticks == until):
            return ticks
        if ticks != last:
            last, since = ticks, time.monotonic()
        elif time.monotonic() - since > timeout:
            msg = f'no progress for {timeout:g} s at tick {ticks} (gate: {fmt_gate(g, stopped)})'
            if resume is not None:
                msg += f'; dismiss the open window, then "run --to {resume}"'
            else:
                msg += ': a modal window (message, Focus cover, menu) is probably open'
            print(msg)
            sys.exit(2)
        time.sleep(POLL)


def cmd_status(gt, a):
    g, stopped, ticks = gt.state()
    c = gt.clock()
    print(f'gate:    {g:#04x} ({fmt_gate(g, stopped)}), stopped flag {stopped}')
    print(f'ticks:   {ticks}')
    print(f'clock:   {fmt_clock(c)}, speed {c["speed"]}')
    print(f'address: gate block {gt.sig:#x}, DGROUP {gt.dgroup:#x}')


def stop(gt, a):
    g, stopped, ticks = gt.state()
    if g == 0 and stopped:
        return ticks
    while True:
        gt.set_gate(0)
        if a.no_wait:
            print('gate closed; the game stops at the start of the next tick')
            return None
        ticks = wait_stopped(gt, a.timeout)
        # a stop written while a gated run decremented the gate could leave it at 0xFF: close it again
        if gt.state()[0] == 0:
            return ticks


def cmd_stop(gt, a):
    ticks = stop(gt, a)
    if ticks is not None:
        print(f'stopped at tick {ticks}, {fmt_clock(gt.clock())}')


def run(gt, a):
    g, stopped, ticks = gt.state()
    if a.to is None:
        if a.n is None or a.n < 0:
            sys.exit('run: give N >= 0 or --to T')
        if g == FREE or not (g == 0 and stopped):
            a.no_wait = False
            ticks = stop(gt, a)
            log.info('stopped first at tick %d', ticks)
        target = (ticks + a.n) & 0xFFFFFFFF
    else:
        target = a.to
    c0, t0, start = gt.clock(), time.monotonic(), ticks
    log.info('target tick %d', target)
    while True:
        g, stopped, ticks = gt.state()
        if g == FREE:
            sys.exit('gate was opened (free run) by someone else; stop and start again')
        if not (g == 0 and stopped):            # a chunk is still running (resumed with --to)
            wait_stopped(gt, a.timeout, resume=target)
            continue
        left = (target - ticks) & 0xFFFFFFFF
        if left == 0:
            break
        if left > 0x7FFFFFFF:
            sys.exit(f'counter {ticks} is already past the target {target}')
        chunk = min(left, MAX_CHUNK)
        log.debug('tick %d: gate %d', ticks, chunk)
        gt.set_gate(chunk)
        wait_stopped(gt, a.timeout, (ticks + chunk) & 0xFFFFFFFF, resume=target)
    c1 = gt.clock()
    print(f'ran {(ticks - start) & 0xFFFFFFFF} ticks in {time.monotonic() - t0:.1f} s; counter {ticks}')
    print(f'before: {fmt_clock(c0)}')
    print(f'after:  {fmt_clock(c1)}')
    return ticks, c0, c1


def cmd_run(gt, a):
    run(gt, a)


def cmd_free(gt, a):
    gt.set_gate(FREE)
    print('gate open: the game runs free')


def cmd_step_dump(gt, a):
    import snapshot   # here: needs only the stdlib, but keeps status/run independent of it
    a.to = None
    ticks, c0, c1 = run(gt, a)
    out = os.path.abspath(a.out)
    snapshot.cmd_save(argparse.Namespace(outdir=out, name=None, extended=a.extended))
    with open(os.path.join(out, 'tickgate.json'), 'w') as f:
        json.dump({'ticks': ticks, 'ran': a.n, 'clock_before': c0, 'clock_after': c1, 'gate_block': gt.sig,
                   'dgroup_base': gt.dgroup}, f, indent=1)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('-v', '--verbose', action='count', default=0, help='-v info, -vv debug')
    ap.add_argument('--port', type=int, default=a4lib.DEFAULT_PORT, help='REST API port (8086; headless N: 8086+N)')
    ap.add_argument('--timeout', type=float, default=15, help='seconds without progress before giving up (15)')
    sub = ap.add_subparsers(dest='cmd', required=True)
    sub.add_parser('status')
    s = sub.add_parser('stop')
    s.add_argument('--no-wait', action='store_true', help='only close the gate (e.g. while a menu is open)')
    r = sub.add_parser('run')
    r.add_argument('n', nargs='?', type=int, help='number of ticks')
    r.add_argument('--to', type=int, help='continue until the tick counter equals this value')
    sub.add_parser('free')
    d = sub.add_parser('step-dump')
    d.add_argument('n', type=int)
    d.add_argument('--out', required=True, help='snapshot folder (must not hold a snapshot yet)')
    d.add_argument('--extended', action='store_true', help='also dump extended memory (snapshot.py --extended)')
    a = ap.parse_args()
    logging.basicConfig(level=[logging.WARNING, logging.INFO, logging.DEBUG][min(a.verbose, 2)],
                        format='%(name)s: %(message)s')
    a.no_wait = getattr(a, 'no_wait', False)
    a4lib.set_port(a.port)
    gt = Gate()
    {'status': cmd_status, 'stop': cmd_stop, 'run': cmd_run, 'free': cmd_free, 'step-dump': cmd_step_dump}[a.cmd](gt, a)


if __name__ == '__main__':
    main()
