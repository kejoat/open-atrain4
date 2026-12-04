"""Sync user-defined names between the Ghidra project and docs/re/labels.csv (address,name,comment).

  export  Ghidra -> CSV: add every user-defined function/data name that is missing, keep all existing rows and
          comments, report conflicts (same address, different name; CSV wins unless --prefer-ghidra), sort by address.
  import  CSV -> Ghidra: rename the function / create the label at each address. Writes to the project, so it needs
          an unlocked project (stop the MCP server first); `--project-copy` only changes a throw-away copy.

Run: local\\tools\\ghidramcp\\Scripts\\python.exe original\\tools\\ghidra\\labels.py export --project-copy
"""
from __future__ import annotations

import argparse
import csv
import logging
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import _project as P  # noqa: E402

log = logging.getLogger("labels")
CSV_PATH = P.REPO / "docs" / "re" / "labels.csv"


def sort_key(addr: str):
    try:
        seg, off = addr.split(":")
        return int(seg, 16), int(off, 16), addr
    except ValueError:
        return 1 << 30, 0, addr


def read_csv(path: Path) -> list[dict]:
    with path.open(newline="", encoding="utf-8") as fh:
        rows = list(csv.DictReader(fh))
    for r in rows:
        r["address"] = r["address"].strip().lower()
    return rows


def write_csv(path: Path, rows: list[dict]) -> None:
    with path.open("w", newline="", encoding="utf-8") as fh:
        w = csv.writer(fh, lineterminator="\n")
        w.writerow(["address", "name", "comment"])
        for r in sorted(rows, key=lambda r: sort_key(r["address"])):
            w.writerow([r["address"], r["name"], r.get("comment") or ""])


def ghidra_user_names(program) -> dict[str, tuple[str, bool]]:
    """address -> (name, is_function) for every user-defined primary symbol."""
    from ghidra.program.model.symbol import SourceType
    out = {}
    for s in program.getSymbolTable().getAllSymbols(True):
        if s.getSource() != SourceType.USER_DEFINED or not s.isPrimary():
            continue
        if s.getSymbolType().toString() not in ("Function", "Label"):
            continue
        a = s.getAddress()
        if not a.isMemoryAddress():
            continue
        out[P.fmt_addr(a)] = (s.getName(), s.getSymbolType().toString() == "Function")
    return out


def do_export(args) -> int:
    rows = read_csv(args.csv) if args.csv.exists() else []
    by_addr = {r["address"]: r for r in rows}
    proj = P.prepare_project(args.project, args.project_copy)
    with P.open_program(proj, args.ghidra_dir) as (program, _):
        names = ghidra_user_names(program)
    added = conflicts = 0
    for addr, (name, is_func) in names.items():
        row = by_addr.get(addr)
        if row is None:
            img = P.image_offset(addr)
            comment = f"image 0x{img:05X}" if is_func and img is not None else ""
            rows.append({"address": addr, "name": name, "comment": comment})
            added += 1
        elif row["name"] != name:
            conflicts += 1
            log.warning("conflict at %s: csv=%s ghidra=%s (%s)", addr, row["name"], name,
                        "using ghidra" if args.prefer_ghidra else "keeping csv")
            if args.prefer_ghidra:
                row["name"] = name
    in_csv_only = sum(1 for a in by_addr if a not in names)
    write_csv(args.csv, rows)
    log.info("ghidra user-defined names: %d; added %d; conflicts %d; csv rows not (yet) in project: %d; "
             "rows written: %d", len(names), added, conflicts, in_csv_only, len(rows))
    return 0


def do_import(args) -> int:
    rows = read_csv(args.csv)
    proj = P.prepare_project(args.project, args.project_copy)
    with P.open_program(proj, args.ghidra_dir) as (program, project):
        from ghidra.program.model.symbol import SourceType
        from ghidra.util.task import TaskMonitor
        fm, symtab = program.getFunctionManager(), program.getSymbolTable()
        space = program.getAddressFactory().getDefaultAddressSpace()
        done = skipped = 0
        tx = program.startTransaction("import labels.csv")
        try:
            for r in rows:
                try:
                    addr = space.getAddress(r["address"])
                except Exception:
                    addr = None
                if addr is None or not program.getMemory().contains(addr):
                    log.warning("skip %s %s: address not in program", r["address"], r["name"])
                    skipped += 1
                    continue
                f = fm.getFunctionAt(addr)
                if f is not None:
                    if f.getName() != r["name"]:
                        f.setName(r["name"], SourceType.USER_DEFINED)
                        done += 1
                else:
                    s = symtab.getPrimarySymbol(addr)
                    if s is None or s.getName() != r["name"]:
                        symtab.createLabel(addr, r["name"], SourceType.USER_DEFINED)
                        done += 1
            ok = True
        except Exception:
            ok = False
            raise
        finally:
            program.endTransaction(tx, ok)
        if done and not args.dry_run:
            program.save("import labels.csv", TaskMonitor.DUMMY)
    log.info("applied %d names, skipped %d%s", done, skipped, " (dry run: not saved)" if args.dry_run else "")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("export", "import"):
        sp = sub.add_parser(name)
        P.add_project_args(sp)
        sp.add_argument("--csv", type=Path, default=CSV_PATH)
        if name == "export":
            sp.add_argument("--prefer-ghidra", action="store_true", help="on conflict overwrite the CSV name")
        else:
            sp.add_argument("--dry-run", action="store_true", help="apply but do not save")
    args = ap.parse_args()
    P.setup_logging(args.verbose)
    try:
        return do_export(args) if args.cmd == "export" else do_import(args)
    except P.ProjectError as e:
        log.error("%s", e)
        return 2


if __name__ == "__main__":
    sys.exit(main())
