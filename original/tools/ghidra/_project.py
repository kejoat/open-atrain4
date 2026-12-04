"""Shared helpers: open the Ghidra project (or a copy of it) headless through PyGhidra.

Run scripts with local\\tools\\ghidramcp\\Scripts\\python.exe (has pyghidra + jpype). Everything Ghidra writes
(settings, cache) goes to local/ghidra via launch.properties; nothing lands in AppData.
"""
from __future__ import annotations

import contextlib
import logging
import shutil
import sys
from pathlib import Path

log = logging.getLogger("ghidra")

REPO = Path(__file__).resolve().parents[3]
DEFAULT_PROJECT = REPO / "local" / "ghidra" / "projects" / "a4"
DEFAULT_COPY = REPO / "local" / "tmp" / "m1-5" / "project-copy"
GHIDRA_DIR = REPO / "local" / "tools" / "ghidra"
PROGRAM = "/_.EXE.orig"
LOCK_FILES = ("a4.lock", "a4.lock~")


class ProjectError(RuntimeError):
    """User-facing problem (locked project, missing files)."""


def is_locked(project: Path) -> bool:
    return any((project / name).exists() for name in LOCK_FILES)


def add_project_args(ap) -> None:
    ap.add_argument("--project", type=Path, default=DEFAULT_PROJECT,
                    help="project dir containing a4.gpr (default: local/ghidra/projects/a4)")
    ap.add_argument("--project-copy", type=Path, nargs="?", const=DEFAULT_COPY, default=None,
                    metavar="DIR", help="copy the project to DIR (default local/tmp/m1-5/project-copy) and open the "
                                        "copy; required while the MCP server holds the lock")
    ap.add_argument("--ghidra-dir", type=Path, default=GHIDRA_DIR, help="Ghidra install dir")
    ap.add_argument("-v", "--verbose", action="store_true")


def prepare_project(project: Path, copy: Path | None) -> Path:
    """Return the project dir to open. Never opens a locked original."""
    project = project.resolve()
    if not (project / "a4.gpr").is_file():
        raise ProjectError(f"no Ghidra project at {project} (a4.gpr missing)")
    if copy is None:
        if is_locked(project):
            raise ProjectError(
                f"{project} is locked (a4.lock): the ghidra MCP server or the GUI has it open. Stop it, or use "
                f"--project-copy to work on a copy (changes of the live session that were not saved yet are "
                f"not in the copy).")
        return project
    copy = copy.resolve()
    if REPO not in copy.parents:
        raise ProjectError(f"copy target must be inside the repo: {copy}")
    if copy == project or project in copy.parents:
        raise ProjectError("copy target must not be the project itself or inside it")
    if copy.exists():
        shutil.rmtree(copy)
    log.info("copying project to %s", copy)
    shutil.copytree(project, copy, ignore=shutil.ignore_patterns(*LOCK_FILES))
    return copy


@contextlib.contextmanager
def open_program(project: Path, ghidra_dir: Path):
    """Start the JVM, open project + program; yields (program, project)."""
    if not (ghidra_dir / "support" / "launch.properties").is_file():
        raise ProjectError(f"Ghidra not found at {ghidra_dir}; run scripts/setup-re-tools.ps1")
    try:
        import pyghidra
    except ImportError:
        raise ProjectError("pyghidra missing: run with local\\tools\\ghidramcp\\Scripts\\python.exe") from None
    pyghidra.start(install_dir=ghidra_dir)
    proj = pyghidra.open_project(str(project), "a4", create=False)
    try:
        with pyghidra.program_context(proj, PROGRAM) as program:
            yield program, proj
    finally:
        proj.close()


def fmt_addr(addr) -> str:
    """Ghidra address -> 'ssss:oooo' (lowercase, as in labels.csv)."""
    return str(addr).lower()


def image_offset(addr_s: str) -> int | None:
    """seg:off -> image offset per docs/spec/main-loop.md (seg*16+off-0x10000)."""
    try:
        seg, off = addr_s.split(":")
        return int(seg, 16) * 16 + int(off, 16) - 0x10000
    except ValueError:
        return None


def setup_logging(verbose: bool) -> None:
    logging.basicConfig(level=logging.DEBUG if verbose else logging.INFO,
                        format="%(asctime)s %(levelname)s %(message)s", datefmt="%H:%M:%S", stream=sys.stderr)
