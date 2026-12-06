"""Pick the ctests that a change can affect (build.ps1 -Changed, build.sh OPENA4_CHANGED=1; docs/building.md).

Changed files = `git diff <merge-base with --base>` (committed and uncommitted) plus untracked files. They map to source
modules (src/<dir>, tests/<dir>); every module that links a changed one (transitively, read from the CMakeLists files)
counts as affected. Selected are the Catch2 cases whose source file is in tests/<affected dir> or is itself a changed
file, and the CMake-level tests of the affected executables (cli.*, viewer.*, app.*, fuzz-smoke.*). Changes the map
cannot place (CMake files, presets, vcpkg, shared test headers, unknown paths) select the whole suite; pure docs or
website changes select nothing.

Writes a ctest -I file (test numbers) and exits with 0 (run the selection), 10 (run everything) or 11 (nothing to run).
"""

from __future__ import annotations

import argparse
import json
import logging
import re
import subprocess
import sys
from pathlib import Path, PurePosixPath

log = logging.getLogger("affected_tests")

EXIT_SELECTION, EXIT_ALL, EXIT_NONE = 0, 10, 11

# Paths no ctest reads: changing them needs no test run (the guard and website jobs of CI cover them).
IGNORED_PREFIXES = ("website/", ".github/", "ci/", "original/", "packaging/", "installer/", "scripts/ci/", "docs/")
IGNORED_FILES = {".gitignore", ".gitattributes", ".clang-format", ".clang-tidy", "LICENSE"}
# Non-module paths that tests read, mapped to the module directories whose tests use them.
EXTRA_MAP = {
    "docs/modding/": {"cli"},  # cli.*-doc tests compare generated tables with these pages
    "examples/mods/": {"scripting", "cli"},
    "data/schema/": {"mods", "cli"},
    "data/editions/": {"content"},
}
# Modules whose code the libFuzzer targets (fuzz-smoke.* ctests, tests/CMakeLists.txt) link.
FUZZ_MODULES = {"core", "formats", "content", "mods", "save", "scripting", "sim", "editor", "world"}
# CMake-level tests by name prefix -> module directory.
PREFIX_DIRS = {"cli.": "cli", "viewer.": "viewer", "app.": "app"}


def module_graph(source_dir: Path) -> dict[str, set[str]]:
    """Directory under src/ -> directories it links (oa4::<module> references in its CMakeLists.txt)."""
    owner: dict[str, str] = {}
    texts: dict[str, str] = {}
    for cml in sorted(source_dir.glob("src/*/CMakeLists.txt")):
        d = cml.parent.name
        texts[d] = cml.read_text(encoding="utf-8")
        owner[d] = d
        for name in re.findall(r"openA4_add_module\(\s*([A-Za-z0-9_]+)", texts[d]):
            owner[name] = d
        for name in re.findall(r"add_library\(\s*oa4::([A-Za-z0-9_]+)\s+ALIAS", texts[d]):
            owner[name] = d
    deps: dict[str, set[str]] = {}
    for d, text in texts.items():
        deps[d] = {owner[m] for m in re.findall(r"oa4::([A-Za-z0-9_]+)", text) if m in owner} - {d}
    return deps


def dependents(changed: set[str], deps: dict[str, set[str]]) -> set[str]:
    """The changed directories plus every directory that links one of them, transitively."""
    result = set(changed)
    grew = True
    while grew:
        grew = False
        for d, ds in deps.items():
            if d not in result and ds & result:
                result.add(d)
                grew = True
    return result


def classify(files: list[str], module_dirs: set[str]) -> tuple[str | None, set[str], set[str]]:
    """(reason to run everything or None, directly changed module dirs, changed *_test.cpp files)."""
    dirs: set[str] = set()
    test_files: set[str] = set()
    for f in files:
        p = PurePosixPath(f)
        parts = p.parts
        extra = next((ds for prefix, ds in EXTRA_MAP.items() if f.startswith(prefix)), None)
        if extra is not None:
            dirs |= extra
        elif f.startswith(IGNORED_PREFIXES) or f in IGNORED_FILES or (len(parts) == 1 and p.suffix == ".md"):
            continue
        elif len(parts) >= 3 and parts[0] == "src" and parts[1] in module_dirs:
            dirs.add(parts[1])
        elif len(parts) >= 3 and parts[0] == "tests" and parts[1] == "fuzz":
            dirs.add("fuzz")
        elif len(parts) >= 3 and parts[0] == "tests" and parts[1] in module_dirs:
            if "fuzz" in parts[2:-1]:
                dirs.add("fuzz")
            elif p.name.endswith("_test.cpp"):
                test_files.add(f)
            else:
                dirs.add(parts[1])  # helpers and data of that module's tests
        elif len(parts) >= 3 and parts[0] == "tests" and parts[1] == "acceptance":
            continue  # local-only acceptance runs on the owner's game data, not part of ctest
        else:
            return f"{f} is not mapped to a module", dirs, test_files
    return None, dirs, test_files


def test_dir_of(path: str) -> tuple[str, str] | None:
    """('<dir>', 'tests/<dir>/...') for a compiled-in source path (absolute, or relative under a compiler cache)."""
    norm = path.replace("\\", "/")
    idx = norm.rfind("/tests/")
    rel = norm[idx + 1 :] if idx >= 0 else norm if norm.startswith("tests/") else None
    if rel is None:
        return None
    parts = rel.split("/")
    return (parts[1], rel) if len(parts) >= 3 else None


def select(ctest_tests: list[dict], catch_files: dict[str, str], affected: set[str], test_files: set[str]) -> list[int]:
    """1-based ctest numbers of the selected tests."""
    fuzz = "fuzz" in affected or bool(affected & FUZZ_MODULES)
    chosen = []
    for number, t in enumerate(ctest_tests, start=1):
        name = t["name"]
        if name in catch_files:
            hit = test_dir_of(catch_files[name])
            keep = hit is None or hit[0] in affected or hit[1] in test_files
        elif name.startswith("fuzz-smoke."):
            keep = fuzz
        elif name == "oa4_tests.shuffled":
            keep = False  # opt-in whole-suite check (build.ps1 -Shuffle)
        else:
            prefix = next((d for pre, d in PREFIX_DIRS.items() if name.startswith(pre)), None)
            keep = prefix is None or prefix in affected
        if keep:
            chosen.append(number)
    return chosen


def git(source_dir: Path, *args: str) -> str:
    out = subprocess.run(["git", "-C", str(source_dir), *args], capture_output=True, text=True, encoding="utf-8")
    if out.returncode != 0:
        raise SystemExit(f"git {' '.join(args)} failed: {out.stderr.strip()}")
    return out.stdout


def changed_files(source_dir: Path, base: str) -> list[str]:
    merge_base = git(source_dir, "merge-base", base, "HEAD").strip()
    files = set(git(source_dir, "diff", "--name-only", merge_base).split())
    files |= set(git(source_dir, "ls-files", "--others", "--exclude-standard").split())
    log.info("%d changed file(s) since %s (merge base of %s)", len(files), merge_base[:10], base)
    return sorted(files)


def ctest_list(ctest: str, build_dir: Path) -> list[dict]:
    out = subprocess.run([ctest, "--test-dir", str(build_dir), "--show-only=json-v1"], capture_output=True, text=True,
                         encoding="utf-8")
    if out.returncode != 0:
        raise SystemExit(f"ctest --show-only failed in {build_dir}: {out.stderr.strip()}")
    return json.loads(out.stdout)["tests"]


def catch_sources(ctest_tests: list[dict]) -> dict[str, str]:
    """Catch2 test name -> source file, from the --list-tests JSON of every test executable ctest runs."""
    exes = {t["command"][0] for t in ctest_tests if t.get("command") and Path(t["command"][0]).stem == "oa4_tests"}
    result: dict[str, str] = {}
    for exe in sorted(exes):
        out = subprocess.run([exe, "--list-tests", "--reporter", "json::verbosity=high"], capture_output=True,
                             text=True, encoding="utf-8")
        if out.returncode != 0:
            raise SystemExit(f"{exe} --list-tests failed ({out.returncode}): {out.stderr.strip()[:500]}")
        for t in json.loads(out.stdout)["listings"]["tests"]:
            result[t["name"]] = t.get("source-location", {}).get("filename", "")
    return result


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--source-dir", type=Path, required=True)
    ap.add_argument("--build-dir", type=Path, required=True)
    ap.add_argument("--ctest", default="ctest", help="ctest executable (default: from PATH)")
    ap.add_argument("--base", default="origin/main", help="compare against the merge base with this ref")
    ap.add_argument("--out", type=Path, required=True, help="ctest -I file to write")
    ap.add_argument("--verbose", "-v", action="store_true")
    args = ap.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="affected tests: %(message)s")

    args.out.unlink(missing_ok=True)
    deps = module_graph(args.source_dir)
    files = changed_files(args.source_dir, args.base)
    for f in files:
        log.debug("changed: %s", f)
    reason, dirs, test_files = classify(files, set(deps))
    if reason:
        log.info("full suite: %s", reason)
        return EXIT_ALL
    affected = dependents(dirs, deps)
    if not affected and not test_files:
        log.info("no test reads the changed files: nothing to run")
        return EXIT_NONE
    tests = ctest_list(args.ctest, args.build_dir)
    chosen = select(tests, catch_sources(tests), affected, test_files)
    log.info("modules %s, test files %s: %d of %d tests", ",".join(sorted(affected)) or "-",
             ",".join(sorted(test_files)) or "-", len(chosen), len(tests))
    if not chosen:
        return EXIT_NONE
    # -I <file>: "start,end,stride,number,number,...": start 0 selects no range, only the listed numbers.
    args.out.write_text("0,0,0," + ",".join(map(str, chosen)) + "\n", encoding="ascii")
    return EXIT_SELECTION


if __name__ == "__main__":
    sys.exit(main())
