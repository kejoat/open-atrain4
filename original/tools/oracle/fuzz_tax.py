r"""Differential test: tax block of the original (in Unicorn) vs. ref_tax.py on random input vectors.

  local\tools\oracle-venv\Scripts\python.exe original\tools\oracle\fuzz_tax.py [-v] [--snapshot DIR] [-n 10000] [--seed 1]

The balance-sheet routine 1177:2a52 (image 0x41C2, far, cdecl) first sums the balance sheet from many variables, then
computes the taxes. We enter at 1177:2bc5 (image 0x4335, loads short-term profit DS:0x1380) inside a hand-built frame
([BP-6] = month index 11, the "current" column; DS:0x1148 + 4*idx = AKTIVA) and run to the RETF. Results are written
to local\tmp\m1-4\fuzz_tax.jsonl (never committed).
"""
import argparse
import json
import logging
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))     # python -I drops the script dir
import ref_tax as R                                                # noqa: E402
from unicorn_runner import Oracle, OracleError, SENTINEL           # noqa: E402

log = logging.getLogger('fuzz_tax')
REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
OUT = os.path.join(REPO, 'local', 'tmp', 'm1-4')
ENTRY = (0x1177, 0x2BC5)            # image 0x4335: MOV EAX, [0x1380]
IDX = 11                            # column index: AKTIVA = DS:0x1174
V_PROFIT, V_AKT, V_CASH, V_VEH, V_SHARES, V_LOANS = 0x1380, 0x1174, 0x1178, 0x1188, 0x1190, 0x13B4
O_INC, O_WEALTH = 0x13B8, 0x13BC
O_VERB, O_EQ = 0x1384 + 4 * IDX, 0x13C4 + 4 * IDX
V_PREV_VERB = 0x13F4                # subtracted/added again for the equity column (cancels out)
EDGES = [0, 1, -1, 2, 3, 19, 20, 21, -19, -20, -21, 39, 40, 41, 0x7FFFFFFF, -0x80000000, 0x7FFFFFFE, -0x7FFFFFFF,
         0x7FFFFFF0, 0x40000000, -0x40000000, 0xFFFF, 0x10000, -0x10000]


def rnd_val(rng):
    k = rng.random()
    if k < 0.25:
        return rng.choice(EDGES)
    if k < 0.45:
        return rng.randint(-0x80000000, 0x7FFFFFFF)                 # full range
    if k < 0.75:
        return rng.randint(0, 2_000_000_000 // 10)                   # realistic (up to 20 billion DM = 2e9 units)
    return rng.randint(-100000, 100000)


def run_vector(o, v):
    o.reset_cpu()
    o.set_seg(ds=o.dgroup, es=o.dgroup, ss=o.dgroup)
    for off, val in ((V_PROFIT, v['profit']), (V_AKT, v['aktiva']), (V_CASH, v['cash']), (V_VEH, v['vehicles']),
                     (V_SHARES, v['shares']), (V_LOANS, v['loans']), (V_PREV_VERB, 0), (O_INC, 0x5A5A5A5A),
                     (O_WEALTH, 0x5A5A5A5A)):
        o.w32(off, val)
    o.w32(0x117C, 0)                                  # keep the unrelated "cash maximum" update inert
    # frame as left by ENTER 6,0 : [sentinel far ret][old BP][6 locals]
    o.push16(SENTINEL[0]); o.push16(SENTINEL[1]); o.push16(0)
    o.set_reg(ebp=o.reg('esp'), esp=(o.reg('esp') - 6) & 0xFFFF)
    o.w16((o.reg('ebp') - 6) & 0xFFFF, IDX, o.reg('ss'))
    o.run(o.ghidra_cs(ENTRY[0]), ENTRY[1], SENTINEL)
    return {'income': o.r32(O_INC), 'wealth': o.r32(O_WEALTH), 'verb': o.r32(O_VERB), 'equity': o.r32(O_EQ)}


def expected(v):
    inc = R.income_tax(v['profit'])
    wt = R.wealth_tax(v['aktiva'], v['shares'], v['vehicles'], v['cash'])
    verb = R.verbindlich(inc, wt, v['loans'])
    return {'income': inc, 'wealth': R.i32(wt), 'verb': verb, 'equity': R.equity(v['aktiva'], verb)}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('-v', '--verbose', action='store_true')
    ap.add_argument('--snapshot', default=os.path.join(REPO, 'local', 'snapshots', 'snaptest'))
    ap.add_argument('-n', type=int, default=10000)
    ap.add_argument('--seed', type=int, default=1)
    a = ap.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.INFO, format='%(levelname)s %(message)s')
    try:
        o = Oracle.load(a.snapshot)
    except OracleError as e:
        log.error('%s', e)
        return 2
    rng = random.Random(a.seed)
    os.makedirs(OUT, exist_ok=True)
    bad = 0
    with open(os.path.join(OUT, 'fuzz_tax.jsonl'), 'w') as f:
        for i in range(a.n):
            v = {k: rnd_val(rng) for k in ('profit', 'aktiva', 'cash', 'vehicles', 'shares', 'loans')}
            exp = expected(v)
            try:
                got = run_vector(o, v)
            except OracleError as e:
                log.error('vector %d %s: %s', i, v, e)
                return 2
            ok = got == exp
            f.write(json.dumps({'i': i, 'in': v, 'got': got, 'exp': exp, 'ok': ok}) + '\n')
            if not ok:
                bad += 1
                if bad <= 10:
                    log.warning('MISMATCH %d in=%s\n   got=%s\n   exp=%s', i, v, got, exp)
    print(f'{a.n - bad} / {a.n} vectors match, {bad} mismatches (details: {os.path.join(OUT, "fuzz_tax.jsonl")})')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
