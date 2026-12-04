r"""Optional patches for _.EXE of A IV Network$ (German CD version, 463185 bytes).

usage:
  python a4patch.py [EXE] status            show which patches are applied
  python a4patch.py [EXE] apply  NAME...    apply patches (NAME or 'all'); keeps _.EXE.orig as backup
  python a4patch.py [EXE] revert NAME...    restore the original bytes of these patches

EXE defaults to ..\drive_c\INFOGRAM\A4\_.EXE (next to this script's folder).
'all' means the gameplay patches (bank-open, no-tax) for `apply` and every patch for `revert`. The test patches
tick-gate and rng-gameclock (comparison runs, tools\dosbox\tickgate.py) are only applied when named.
Offsets are image offsets (file offset minus the MZ header size). Every patch checks the original bytes first
and refuses to touch bytes that the DOS loader relocates. Background: ..\README.md, ..\..\docs\spec\main-loop.md.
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
GAMEPLAY = ('bank-open', 'no-tax')   # what 'apply all' means (Install.ps1)


def assemble(base, items):
    """Tiny two-pass assembler for hand-written 16-bit code: items are raw bytes, label names (str) or
    (short-jump opcode, label) tuples. base = offset of the first byte in its code segment."""
    def build(labels, final):
        out = b''
        for it in items:
            if isinstance(it, str):
                labels[it] = base + len(out)
            elif isinstance(it, tuple):
                if final and it[1] not in labels:
                    raise ValueError(f'undefined label {it[1]}')
                rel = labels.get(it[1], base + len(out) + 2) - (base + len(out) + 2)
                if not -128 <= rel <= 127:
                    raise ValueError(f'short jump to {it[1]} out of range')
                out += bytes([it[0], rel & 0xff])
            else:
                out += it
        return out
    labels = {}
    build(labels, False)    # pass 1: label addresses (jump sizes are fixed, so one pass settles them)
    return build(labels, True)


# --- tick-gate: replaces the speed busy-wait in main_loop (image 0x1B55..0x1BC3, segment 1177 = image 0x1770, so
# cs:03E5..0453) with a gate that the harness tools\dosbox\tickgate.py controls through the REST API. Its variables
# live in the block itself (code segment), found in memory by the signature "A4TG" followed by:
#   GATE (u8)    0xFF = run free (throttled by the game speed like the original), 0 = stop before the next tick's
#                simulation part, N = 1..254: run N more ticks, then stop
#   STOPPED (u8) 1 while waiting at the gate, else 0
#   TICKS (u32)  +1 on every tick (every pass of the main loop), gated or free
# AX and CX are saved; ES and flags are clobbered, as by the original block (the code at 0x1BC4 reloads ES and
# relies on no register).
TG_START, TG_END = 0x1B55, 0x1BC4
TG_CS = TG_START - 0x1770
TG_SIG = b'A4TG'
TG_DELAY = 7000     # inner loop count per missing speed step: ~= the original's 1000 iterations x 7 instructions


def _tick_gate():
    code_len = 94                                   # fixed by the code below (asserted)
    sig = TG_CS + code_len
    gate, stopped, ticks = sig + 4, sig + 5, sig + 6
    w = lambda v: struct.pack('<H', v)              # noqa: E731
    code = assemble(TG_CS, [
        b'\x50', b'\x51',                           # push ax / push cx
        'top',
        b'\x2e\x80\x3e' + w(gate) + b'\xff',        # cmp byte cs:[GATE],0FFh
        (0x74, 'free'),                             # je free
        b'\x2e\x80\x3e' + w(gate) + b'\x00',        # cmp byte cs:[GATE],0
        (0x75, 'go'),                               # jne go
        b'\x2e\xc6\x06' + w(stopped) + b'\x01',     # mov byte cs:[STOPPED],1
        'wait',
        b'\xfb', b'\xf4',                           # sti / hlt (idle until the next interrupt, ~55 ms at most)
        b'\x2e\x80\x3e' + w(gate) + b'\x00',        # cmp byte cs:[GATE],0
        (0x74, 'wait'),                             # je wait
        b'\x2e\xc6\x06' + w(stopped) + b'\x00',     # mov byte cs:[STOPPED],0
        (0xeb, 'top'),                              # jmp top   (re-check: the new value may be 0FFh = run free)
        'go',
        b'\x2e\xfe\x0e' + w(gate),                  # dec byte cs:[GATE]
        (0xeb, 'count'),                            # jmp count
        'free',
        b'\x8e\x06\x5e\x61',                        # mov es,[615Eh]
        b'\x26\x83\x3e\xba\x0d\x00',                # cmp word es:[0DBAh],0     input event pending: no delay
        (0x75, 'count'),                            # jne count
        b'\x8e\x06\x62\x61',                        # mov es,[6162h]
        b'\xb8\x50\x00',                            # mov ax,50h
        b'\x26\x2b\x06\xaa\x0f',                    # sub ax,es:[0FAAh]         80 - game speed
        (0x7e, 'count'),                            # jle count
        'outer',
        b'\xb9' + w(TG_DELAY),                      # mov cx,TG_DELAY
        'inner',
        (0xe2, 'inner'),                            # loop inner
        b'\x48',                                    # dec ax
        (0x75, 'outer'),                            # jnz outer
        'count',
        b'\x66\x2e\xff\x06' + w(ticks),             # inc dword cs:[TICKS]
        b'\x59', b'\x58',                           # pop cx / pop ax
        b'\xe9' + w((TG_END - 0x1770 - (TG_CS + code_len)) & 0xffff),   # jmp near 1177:0454 (image 0x1BC4)
    ])
    assert len(code) == code_len, len(code)
    blob = code + TG_SIG + b'\xff\x00' + bytes(4)
    return blob + b'\x90' * (TG_END - TG_START - len(blob))


def tick_gate_layout():
    """Image offsets of the tick-gate variables (used by tools\\dosbox\\tickgate.py)."""
    sig = TG_START + _tick_gate().index(TG_SIG)
    return {'sig': sig, 'gate': sig + 4, 'stopped': sig + 5, 'ticks': sig + 6, 'start': TG_START, 'end': TG_END}


PATCHES['tick-gate'] = (
    'TEST: gate before every simulation tick (stop / run N ticks / run free) for tools\\dosbox\\tickgate.py',
    [(TG_START, bytes.fromhex(
        '66c746f4020000008e065e6126833eba0d00755b8e06626126833eaa0f507d4f66c746fc00000000eb2290668346f801'
        '66817ef8e8030000730d668b46f466d1e0668946f4ebe4668346fc01b850008e066261262b06aa0f993b56fe72117705'
        '3b46fc760a66c746f800000000ebc1'), _tick_gate())])

# --- rng-gameclock: bios_ticks_since_start (113c:000e, image 0x13CE) returns the game clock instead of the BIOS
# tick count since start-up, so the real-time term T in random_range becomes
#   T = hour * 312 + sub_tick  (game ticks since midnight, 0..7487; DX:AX = 0:T)
# read when random_range is called. The rest of the old routine stays as dead code; ES and flags are clobbered as
# before, BX/CX are preserved. bios_ticks_set_base stores the value at start-up, which nothing reads any more.
PATCHES['rng-gameclock'] = (
    'TEST: random numbers no longer depend on real time (RNG time term = game ticks since midnight)',
    [(0x13ce, bytes.fromhex('c80800005132e4cd1a8956fc894efe598b46fe8b4efc894ef8'), b''.join([
        b'\x8e\x06\xa2\x61',            # mov es,[61A2h]            segment table entry -> DGROUP
        b'\x26\xa1\xb2\x0f',            # mov ax,es:[0FB2h]         hour 0..23
        b'\x69\xc0\x38\x01',            # imul ax,ax,312
        b'\x26\x03\x06\xb4\x0f',        # add ax,es:[0FB4h]         sub-hour tick 0..311
        b'\x33\xd2',                    # xor dx,dx
        b'\xcb',                        # retf
        b'\x90' * 5,
    ]))])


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
        names = list(GAMEPLAY) if cmd == 'apply' else list(PATCHES)
    for n in names:
        if n not in PATCHES:
            raise SystemExit(f'unknown patch {n!r}; known: {", ".join(PATCHES)}')
    with open(exe, 'rb') as f:
        d = bytearray(f.read())
    if len(d) != EXE_SIZE:
        raise SystemExit(f'{exe}: {len(d)} bytes, expected {EXE_SIZE} (German CD version of _.EXE)')
    hdr, relocs = header(d)

    if cmd == 'status' or not names:
        for n, p in PATCHES.items():
            print(f'{n:13} {state(d, hdr, p):8}  {p[0]}')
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
    with open(exe, 'wb') as f:
        f.write(d)
    for n in names:
        print(f'{n}: {state(d, hdr, PATCHES[n])}')


if __name__ == '__main__':
    main(sys.argv[1:])
