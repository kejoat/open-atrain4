"""Export every function of the Ghidra project as text for parallel (Ghidra-free) analysis.

Output (git-ignored, derived from the game, NEVER commit): local/re/export/
  functions/<seg>_<off>[_<name>].txt   header + disassembly + decompiler C
  index.tsv     address, image_offset, name, size, n_callers, n_callees, decompile, file
  strings.tsv   address, string
  calls.tsv     caller, call_site, callee, callee_name (direct calls only)

Run: local\\tools\\ghidramcp\\Scripts\\python.exe original\\tools\\ghidra\\export.py --project-copy
"""
from __future__ import annotations

import argparse
import logging
import re
import shutil
import sys
import time
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import _project as P  # noqa: E402

log = logging.getLogger("export")
DEFAULT_OUT = P.REPO / "local" / "re" / "export"


def safe(name: str) -> str:
    return re.sub(r"[^A-Za-z0-9_.-]", "_", name)[:80]


def tsv(s) -> str:
    return str(s).replace("\t", " ").replace("\r", " ").replace("\n", " ")


def export(program, out: Path, only: set[str] | None, timeout: int) -> dict:
    from ghidra.app.decompiler import DecompInterface
    from ghidra.program.model.listing import CodeUnit
    from ghidra.program.model.symbol import SourceType
    from ghidra.util.task import ConsoleTaskMonitor

    monitor = ConsoleTaskMonitor()
    listing = program.getListing()
    fm = program.getFunctionManager()
    symtab = program.getSymbolTable()

    funcs = list(fm.getFunctions(True))
    log.info("%d functions in program", len(funcs))
    name_of = {P.fmt_addr(f.getEntryPoint()): f.getName() for f in funcs}

    # Pass 1: direct call graph (cheap, needed for caller lists in headers).
    calls: list[tuple[str, str, str]] = []
    callers = defaultdict(set)
    callees = defaultdict(set)
    for f in funcs:
        fa = P.fmt_addr(f.getEntryPoint())
        for ins in listing.getInstructions(f.getBody(), True):
            if not ins.getFlowType().isCall():
                continue
            for ref in ins.getReferencesFrom():
                if ref.getReferenceType().isCall():
                    ta = P.fmt_addr(ref.getToAddress())
                    calls.append((fa, P.fmt_addr(ins.getAddress()), ta))
                    callees[fa].add(ta)
                    callers[ta].add(fa)

    dec = DecompInterface()
    dec.openProgram(program)
    fdir = out / "functions"
    fdir.mkdir(parents=True, exist_ok=True)

    index, stats = [], {"ok": 0, "failed": 0, "skipped": 0}
    t0 = time.time()
    for n, f in enumerate(funcs, 1):
        addr = P.fmt_addr(f.getEntryPoint())
        if only is not None and addr not in only:
            stats["skipped"] += 1
            continue
        seg, off = addr.split(":") if ":" in addr else (addr, "0")
        sym = f.getSymbol()
        default = sym is None or sym.getSource() == SourceType.DEFAULT
        fname = f"{seg}_{off}.txt" if default else f"{seg}_{off}_{safe(f.getName())}.txt"
        img = P.image_offset(addr)
        size = f.getBody().getNumAddresses()

        # Disassembly.
        lines = []
        for ins in listing.getInstructions(f.getBody(), True):
            a = ins.getAddress()
            raw = bytes(b & 0xFF for b in ins.getBytes()).hex(" ")
            line = f"{P.fmt_addr(a)}  {raw:<20} {ins}"
            c = ins.getComment(CodeUnit.EOL_COMMENT)
            if c:
                line += f"    ; {c.replace(chr(10), ' ')}"
            s = symtab.getPrimarySymbol(a)
            if s is not None and s.getSource() != SourceType.DEFAULT and a != f.getEntryPoint():
                lines.append(f"{s.getName()}:")
            lines.append(line)

        # Decompile (16-bit code sometimes throws; mark and continue).
        status, csrc = "ok", ""
        try:
            res = dec.decompileFunction(f, timeout, monitor)
            if res.decompileCompleted() and res.getDecompiledFunction() is not None:
                csrc = str(res.getDecompiledFunction().getC())
            else:
                status = "failed"
                csrc = f"// DECOMPILE FAILED: {res.getErrorMessage()}\n"
        except Exception as e:  # Java exceptions arrive as Python exceptions via JPype
            status = "failed"
            csrc = f"// DECOMPILE FAILED: {type(e).__name__}: {e}\n"
            log.warning("decompile failed at %s (%s): %s", addr, f.getName(), e)
        stats["ok" if status == "ok" else "failed"] += 1

        cl = sorted(callers[addr])
        ce = sorted(callees[addr])
        hdr = [
            f"// ghidra:      {addr}",
            f"// image:       0x{img:05X}" if img is not None else "// image:       ?",
            f"// name:        {f.getName()}" + ("  (default name)" if default else ""),
            f"// size:        {size} bytes",
            f"// decompile:   {status}",
            f"// callers({len(cl)}): " + ", ".join(f"{a} {name_of.get(a, '?')}" for a in cl),
            f"// callees({len(ce)}): " + ", ".join(f"{a} {name_of.get(a, '?')}" for a in ce),
        ]
        if f.getComment():
            hdr.append("// comment:     " + f.getComment().replace("\n", " "))
        body = "\n".join(hdr) + "\n\n/* ---- disassembly ---- */\n" + "\n".join(lines) + \
               "\n\n/* ---- decompiled ---- */\n" + csrc
        (fdir / fname).write_text(body, encoding="utf-8", newline="\n")
        index.append((addr, f"0x{img:05X}" if img is not None else "", f.getName(), size,
                      len(cl), len(ce), status, f"functions/{fname}"))
        if n % 100 == 0:
            log.info("%d/%d (%.0fs)", n, len(funcs), time.time() - t0)

    if only is None:
        with (out / "index.tsv").open("w", encoding="utf-8", newline="\n") as fh:
            fh.write("address\timage_offset\tname\tsize\tn_callers\tn_callees\tdecompile\tfile\n")
            for row in index:
                fh.write("\t".join(tsv(c) for c in row) + "\n")
        with (out / "calls.tsv").open("w", encoding="utf-8", newline="\n") as fh:
            fh.write("caller\tcall_site\tcallee\tcallee_name\n")
            for a, site, t in calls:
                fh.write(f"{a}\t{site}\t{t}\t{tsv(name_of.get(t, ''))}\n")
        stats["calls"] = len(calls)
        stats["strings"] = export_strings(program, out)
    return stats


def export_strings(program, out: Path) -> int:
    n = 0
    with (out / "strings.tsv").open("w", encoding="utf-8", newline="\n") as fh:
        fh.write("address\tstring\n")
        for d in program.getListing().getDefinedData(True):
            if not d.hasStringValue():
                continue
            v = d.getValue()
            if v is None:
                continue
            fh.write(f"{P.fmt_addr(d.getAddress())}\t{tsv(v)}\n")
            n += 1
    return n


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    P.add_project_args(ap)
    ap.add_argument("--out", type=Path, default=DEFAULT_OUT, help="output dir (inside local/)")
    ap.add_argument("--only", help="comma-separated seg:off list: re-export just these functions (index/strings/"
                                   "calls are not rewritten)")
    ap.add_argument("--timeout", type=int, default=60, help="decompiler timeout per function (s)")
    args = ap.parse_args()
    P.setup_logging(args.verbose)
    out = args.out.resolve()
    if (P.REPO / "local") not in out.parents:
        ap.error("--out must be inside local/ (git-ignored; the export contains decompiled game code)")
    try:
        proj = P.prepare_project(args.project, args.project_copy)
        only = {a.strip().lower() for a in args.only.split(",")} if args.only else None
        if only is None and out.exists():
            shutil.rmtree(out)  # full run: drop stale files of renamed functions
        out.mkdir(parents=True, exist_ok=True)
        t0 = time.time()
        with P.open_program(proj, args.ghidra_dir) as (program, _):
            stats = export(program, out, only, args.timeout)
    except P.ProjectError as e:
        log.error("%s", e)
        return 2
    log.info("done in %.0fs: %s", time.time() - t0, stats)
    return 0


if __name__ == "__main__":
    sys.exit(main())
