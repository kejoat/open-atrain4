#!/usr/bin/env python3
"""Run the original AdLib driver ADLIBM.COM in an x86 emulator and print the OPL2 register writes it makes.

The floppy edition plays NW<n>.ADD through ADLIBM.COM (INT F0h). This tool loads the .COM and one music file into
Unicorn (CPU emulation only, no DOS), makes the same driver calls as the game (init, load, reset, volume 127, start)
and calls the tick function once per 60 Hz timer interrupt. Output: one "tick reg value" line per OPL write; the
writes of the start-up calls carry tick 0. It is the reference the C++ port (src/formats/src/adlib_music.cpp) is
tested against (tests/formats/adlib_music_test.cpp, A4_TEST_ADLIB_TRACE).

Needs the `unicorn` package (a venv under local/tools, e.g. local/tools/oracle-venv). Reads the user's own files only.

    py -I adlib_trace.py ADLIBM.COM NW1.ADD 600 [--noloop] > nw1.trace
"""
import argparse
import logging
import struct
import sys

from unicorn import UC_ARCH_X86, UC_HOOK_INSN, UC_MODE_16, Uc
from unicorn.x86_const import (UC_X86_INS_IN, UC_X86_INS_OUT, UC_X86_REG_AX, UC_X86_REG_BP, UC_X86_REG_BX,
                               UC_X86_REG_CS, UC_X86_REG_CX, UC_X86_REG_DI, UC_X86_REG_DS, UC_X86_REG_DX,
                               UC_X86_REG_EFLAGS, UC_X86_REG_ES, UC_X86_REG_SI, UC_X86_REG_SP, UC_X86_REG_SS)

LOG = logging.getLogger("adlib_trace")

DRIVER_SEG = 0x1000  # the .COM is loaded at 1000:0100
SONG_SEG = 0x2000
INT_ENTRY = 0xF1F  # the INT F0h handler inside the .COM (AH selects the function)
SENTINEL = 0x0500  # a byte inside the PSP area holding HLT: the fake IRET returns here
STACK_TOP = 0xF000
OPL_ADDR, OPL_DATA = 0x388, 0x389

REG = {"bx": UC_X86_REG_BX, "cx": UC_X86_REG_CX, "dx": UC_X86_REG_DX, "si": UC_X86_REG_SI, "di": UC_X86_REG_DI,
       "bp": UC_X86_REG_BP}


def trace(com: bytes, song: bytes, ticks: int, loop: bool) -> list:
    uc = Uc(UC_ARCH_X86, UC_MODE_16)
    uc.mem_map(0, 0x100000)
    uc.mem_write(DRIVER_SEG * 16 + 0x100, com)
    uc.mem_write(SONG_SEG * 16, song)
    uc.mem_write(DRIVER_SEG * 16 + SENTINEL, b"\xf4")
    writes = []
    state = {"reg": 0, "tick": 0}

    def on_out(_uc, port, _size, value, _data):
        if port == OPL_ADDR:
            state["reg"] = value & 0xFF
        elif port == OPL_DATA:
            writes.append((state["tick"], state["reg"], value & 0xFF))

    uc.hook_add(UC_HOOK_INSN, on_out, None, 1, 0, UC_X86_INS_OUT)
    uc.hook_add(UC_HOOK_INSN, lambda *_: 0, None, 1, 0, UC_X86_INS_IN)  # the chip never reports a busy status

    def call(ah: int, **regs) -> None:
        for seg in (UC_X86_REG_CS, UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_SS):
            uc.reg_write(seg, DRIVER_SEG)
        sp = STACK_TOP - 6
        uc.mem_write(DRIVER_SEG * 16 + sp, struct.pack("<HHH", SENTINEL, DRIVER_SEG, 0x0002))  # IP, CS, FLAGS
        uc.reg_write(UC_X86_REG_SP, sp)
        for name, reg in REG.items():
            uc.reg_write(reg, regs.get(name, 0))
        uc.reg_write(UC_X86_REG_AX, ah << 8)
        uc.reg_write(UC_X86_REG_EFLAGS, 0x0002)
        uc.emu_start(DRIVER_SEG * 16 + INT_ENTRY, DRIVER_SEG * 16 + SENTINEL, count=2_000_000)

    # what the game does (floppy _.EXE 24ea7, 24f2a, 24b2a..24b54)
    call(0x02)  # init / stop everything
    call(0x06, dx=SONG_SEG, si=0)  # load song
    call(0x08, dx=SONG_SEG, si=0)  # instrument bank pointer (file start + the word at 0x38 = 0)
    call(0x04)  # reset hardware
    call(0x0A, dx=0x2000, cx=0x7F, si=0)  # volume 127 for every voice
    call(0x0A, dx=0xA0 if loop else 0x80, cx=0, si=0)  # start (0x80) with looping (0x20)
    for t in range(ticks):
        state["tick"] = t
        call(0x00)  # tick
    return writes


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("com", help="ADLIBM.COM")
    ap.add_argument("song", help="NW<n>.ADD")
    ap.add_argument("ticks", type=int, help="60 Hz ticks to run")
    ap.add_argument("--noloop", action="store_true", help="start without the loop flag (music 5, 6, 7, 10)")
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.WARNING, format="%(levelname)s %(message)s")
    try:
        with open(args.com, "rb") as f:
            com = f.read()
        with open(args.song, "rb") as f:
            song = f.read()
    except OSError as e:
        LOG.error("cannot read input: %s", e)
        return 1
    writes = trace(com, song, args.ticks, not args.noloop)
    LOG.info("%d register writes", len(writes))
    for tick, reg, value in writes:
        print(tick, reg, value)
    return 0


if __name__ == "__main__":
    sys.exit(main())
