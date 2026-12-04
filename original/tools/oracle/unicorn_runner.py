r"""Run routines of the original game (16-bit real mode) in the Unicorn CPU emulator on a DOSBox memory snapshot.

Library:
    o = Oracle.load(r'local\\snapshots\\snaptest')
    o.w32(0x1380, -5)                       # DS-relative poke
    o.call_far(seg=0x177, off=0x2a52)       # CS = Ghidra seg - 0x1000 + load_segment (see docs/spec/main-loop.md)
    o.r32(0x13B8)                           # DS-relative peek

CLI (python -I unicorn_runner.py -v info|call ...), run with the oracle venv:
    local\\tools\\oracle-venv\\Scripts\\python.exe original\\tools\\oracle\\unicorn_runner.py -v info SNAPDIR
    ... call SNAPDIR --ghidra 1177:2bc5 --stop 1177:2d11 --poke 0x1380=100 --peek 0x13B8:4

Any INT/SYSCALL/HLT/invalid instruction raises OracleError (the routines under test must be pure computation).
The snapshot is copied into emulator memory; the snapshot files are never modified.
"""
import argparse
import json
import logging
import os
import struct
import sys

try:
    from unicorn import (Uc, UcError, UC_ARCH_X86, UC_MODE_16, UC_HOOK_INTR, UC_HOOK_CODE, UC_HOOK_MEM_UNMAPPED)
    from unicorn import x86_const as X
except ImportError:                                              # pragma: no cover
    sys.exit('unicorn missing: use the oracle venv (local\\tools\\oracle-venv, see original\\tools\\oracle\\README.md)')

log = logging.getLogger('oracle')

DGROUP_IMAGE_PARA = 0x6444          # DGROUP paragraph inside the image (load_segment = DGROUP - this)
GHIDRA_BASE_SEG = 0x1000            # Ghidra loads the image at segment 0x1000
MEM_SIZE = 0x110000                 # 1 MB + HMA, matches snapshot.py (0x10FFF0 readable)
LOW_END = 0xA0000
SENTINEL = (0x9000, 0x0000)         # fake return address; free conventional memory in the snapshots
SEGS = {'cs': X.UC_X86_REG_CS, 'ds': X.UC_X86_REG_DS, 'es': X.UC_X86_REG_ES, 'ss': X.UC_X86_REG_SS,
        'fs': X.UC_X86_REG_FS, 'gs': X.UC_X86_REG_GS}
REGS32 = {n: getattr(X, f'UC_X86_REG_{n.upper()}') for n in
          ('eax', 'ebx', 'ecx', 'edx', 'esi', 'edi', 'ebp', 'esp', 'eip')}


class OracleError(RuntimeError):
    pass


class Oracle:
    def __init__(self, low, high, cpu, dgroup_seg):
        self.dgroup = dgroup_seg
        self.load_segment = dgroup_seg - DGROUP_IMAGE_PARA
        self.cpu = cpu
        self.uc = Uc(UC_ARCH_X86, UC_MODE_16)
        self.uc.mem_map(0, MEM_SIZE)
        self.uc.mem_write(0, low)
        self.uc.mem_write(LOW_END, high)
        self.uc.mem_write(self.phys(*SENTINEL), b'\xF4')         # HLT, never executed (hook stops first)
        self._error = None
        self.steps = 0
        self.uc.hook_add(UC_HOOK_INTR, self._on_intr)
        self.uc.hook_add(UC_HOOK_MEM_UNMAPPED, self._on_unmapped)
        self.reset_cpu()

    @classmethod
    def load(cls, snapdir):
        def rd(name):
            p = os.path.join(snapdir, name)
            if not os.path.isfile(p):
                raise OracleError(f'snapshot file missing: {p}')
            return open(p, 'rb').read()
        manifest = json.loads(rd('manifest.json'))
        cpu = json.loads(rd('cpu.json'))['registers']
        low, high = rd('mem_00000.bin'), rd('mem_A0000.bin')
        if len(low) != LOW_END or LOW_END + len(high) > MEM_SIZE:
            raise OracleError(f'unexpected snapshot sizes: {len(low):#x} / {len(high):#x}')
        log.info('snapshot %s: DGROUP %#06x, game %s', snapdir, manifest['dgroup_seg'], manifest.get('game'))
        return cls(low, high, cpu, manifest['dgroup_seg'])

    # --- addresses ---------------------------------------------------------------------------------------
    @staticmethod
    def phys(seg, off):
        return (seg << 4) + off

    def ghidra_cs(self, gseg):
        """Ghidra segment of a code address -> real-mode segment of the loaded program."""
        return gseg - GHIDRA_BASE_SEG + self.load_segment

    # --- CPU state ---------------------------------------------------------------------------------------
    def reset_cpu(self):
        """Registers as in the snapshot; DS/ES/SS = DGROUP."""
        r = self.cpu
        for n, v in r.items():
            if n in REGS32:
                self.uc.reg_write(REGS32[n], v)
        for n in SEGS:
            self.uc.reg_write(SEGS[n], r.get(n, 0))
        self.uc.reg_write(X.UC_X86_REG_EFLAGS, r['flags'] & ~0x100 & ~0x200 | 0x2)   # no TF, IF off
        self.set_seg(ds=self.dgroup, es=self.dgroup, ss=self.dgroup)

    def set_seg(self, **kw):
        for n, v in kw.items():
            self.uc.reg_write(SEGS[n], v)

    def set_reg(self, **kw):
        for n, v in kw.items():
            self.uc.reg_write(REGS32[n], v & 0xFFFFFFFF)

    def reg(self, name):
        return self.uc.reg_read(REGS32.get(name) or SEGS[name])

    # --- memory ------------------------------------------------------------------------------------------
    def read(self, seg, off, n):
        return bytes(self.uc.mem_read(self.phys(seg, off), n))

    def write(self, seg, off, data):
        self.uc.mem_write(self.phys(seg, off), bytes(data))

    def r16(self, off, seg=None):
        return struct.unpack('<H', self.read(self.dgroup if seg is None else seg, off, 2))[0]

    def r32(self, off, seg=None):
        """Signed 32-bit value at DS:off."""
        return struct.unpack('<i', self.read(self.dgroup if seg is None else seg, off, 4))[0]

    def w16(self, off, v, seg=None):
        self.write(self.dgroup if seg is None else seg, off, struct.pack('<H', v & 0xFFFF))

    def w32(self, off, v, seg=None):
        self.write(self.dgroup if seg is None else seg, off, struct.pack('<I', v & 0xFFFFFFFF))

    def push16(self, v):
        sp = (self.reg('esp') - 2) & 0xFFFF
        self.set_reg(esp=sp)
        self.write(self.reg('ss'), sp, struct.pack('<H', v & 0xFFFF))

    # --- running -----------------------------------------------------------------------------------------
    def _on_intr(self, uc, intno, _):
        cs, ip = self.reg('cs'), self.reg('eip')
        self._error = f'unexpected INT {intno:#04x} at {cs:04x}:{ip:04x} (AX={self.reg("eax") & 0xFFFF:04x})'
        uc.emu_stop()

    def _on_unmapped(self, uc, access, addr, size, value, _):
        self._error = f'unmapped memory access {addr:#x} (+{size}) at {self.reg("cs"):04x}:{self.reg("eip"):04x}'
        return False

    def run(self, cs, ip, stop, max_insn=2_000_000):
        """Execute from cs:ip until CS:IP == stop (a (seg, off) tuple, checked before the instruction runs)."""
        stop_lin = self.phys(*stop)
        self.set_seg(cs=cs)
        self.set_reg(eip=ip)
        self._error = None
        hit = []

        def on_code(uc, addr, size, _):
            if addr == stop_lin:
                hit.append(True)
                uc.emu_stop()
        h = self.uc.hook_add(UC_HOOK_CODE, on_code, begin=stop_lin, end=stop_lin)
        try:
            self.uc.emu_start(self.phys(cs, ip), 0xFFFFFFFFF, count=max_insn)
        except UcError as e:
            raise OracleError(self._error or f'emulation error at {self.reg("cs"):04x}:{self.reg("eip"):04x}: {e}')
        finally:
            self.uc.hook_del(h)
        if self._error:
            raise OracleError(self._error)
        if not hit:
            raise OracleError(f'stopped at {self.reg("cs"):04x}:{self.reg("eip"):04x} without reaching {stop[0]:04x}:{stop[1]:04x} '
                              f'(instruction limit {max_insn}?)')

    def call_far(self, seg, off, args=(), max_insn=2_000_000, ghidra=True):
        """Call a far cdecl routine; `args` are 16-bit words pushed right to left (caller cleans up).
        seg is a Ghidra segment unless ghidra=False. Returns (DX:AX) as unsigned 32-bit."""
        cs = self.ghidra_cs(seg) if ghidra else seg
        for a in reversed(args):
            self.push16(a)
        self.push16(SENTINEL[0])
        self.push16(SENTINEL[1])
        self.run(cs, off, SENTINEL, max_insn)
        return ((self.reg('edx') & 0xFFFF) << 16) | (self.reg('eax') & 0xFFFF)


def _parse_addr(s):
    seg, off = s.split(':')
    return int(seg, 16), int(off, 16)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('-v', '--verbose', action='store_true')
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('info', help='show snapshot geometry')
    p.add_argument('snapdir')
    p = sub.add_parser('call', help='call a far routine and print selected memory afterwards')
    p.add_argument('snapdir')
    p.add_argument('--ghidra', required=True, metavar='SEG:OFF', help='entry in Ghidra seg:off (hex)')
    p.add_argument('--arg', action='append', default=[], metavar='WORD', help='16-bit stack argument (hex), repeatable')
    p.add_argument('--poke', action='append', default=[], metavar='OFF=VAL', help='write i32 at DS:OFF')
    p.add_argument('--peek', action='append', default=[], metavar='OFF', help='read i32 at DS:OFF after the call')
    a = ap.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.INFO, format='%(levelname)s %(message)s')
    try:
        o = Oracle.load(a.snapdir)
        if a.cmd == 'info':
            print(f'DGROUP {o.dgroup:#06x}, load segment {o.load_segment:#06x}, image base phys {o.load_segment << 4:#x}')
            return 0
        for kv in a.poke:
            k, v = kv.split('=')
            o.w32(int(k, 0), int(v, 0))
        seg, off = _parse_addr(a.ghidra)
        ret = o.call_far(seg, off, [int(x, 16) for x in a.arg])
        print(f'returned DX:AX = {ret:#010x}')
        for k in a.peek:
            print(f'DS:{int(k, 0):#06x} = {o.r32(int(k, 0))}')
        return 0
    except OracleError as e:
        log.error('%s', e)
        return 2


if __name__ == '__main__':
    sys.exit(main())
