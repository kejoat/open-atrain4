# Tooling for reverse engineering

Everything is installed **inside the repo** in the git-ignored folder `local/` by
[`scripts/setup-re-tools.ps1`](../scripts/setup-re-tools.ps1) (idempotent, SHA-256 pinned, no admin rights, no
PATH/JAVA_HOME changes, nothing in AppData). After a fresh clone:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\setup-re-tools.ps1 -Verbose
```

Requires `uv` (Python installer) and Windows 10+ (`tar.exe`). Installed 2026-12-04.

| Tool | Version | Location | Source / verification |
|---|---|---|---|
| Eclipse Temurin JDK | 21.0.13.1+2 | `local/tools/jdk` | adoptium.net, SHA-256 `bbebea14…ad4fbf2` |
| Ghidra | 12.1.4 | `local/tools/ghidra` | NSA GitHub release, SHA-256 `ddac49f9…87d2d4db` |
| GhidraMCP (Ghidra plugin) | 2.0 | `local/tools/ghidra/Ghidra/Extensions/GhidraMCP` | LaurieWired/GhidraMCP release 2.0 (SHA-256 `ebf904fd…6b5f2e72`); bundled source = repo source |
| Python | 3.13.14 | `local/tools/python` | via `uv python install --install-dir` (headless mode needs ≤ 3.13) |
| GhidraMCP (MCP server) | 2.0.0 | `local/tools/ghidramcp` (venv) | wheel from the same release (= repo source); `pyghidra 3.1.0` + `jpype1 1.5.2` from Ghidra's own `Ghidra/Features/PyGhidra/pypkg/dist` |

Ghidra is configured in `local/tools/ghidra/support/launch.properties`: `JAVA_HOME_OVERRIDE` → our JDK,
`application.settingsdir` / `application.cachedir` → `local/ghidra/settings` and `local/ghidra/cache`.
GhidraMCP 2.0 only works with **Ghidra 12.1.4**; update both together (versions and hashes are at the top of the
setup script).

## Headless Ghidra as an MCP server (no GUI)

Any MCP client (e.g. an AI coding assistant) can drive Ghidra through GhidraMCP without the GUI. Server command, run
from the repository root:

```text
local/tools/ghidramcp/Scripts/ghidra-mcp.exe --headless --binary original/drive_c/INFOGRAM/A4/_.EXE.orig
    --project local/ghidra/projects/a4 --project-name a4 --ghidra-install-dir local/tools/ghidra
```

- First start imports and auto-analyzes the unpatched EXE (~80 s); later starts open the saved project in ~2 s.
- 28 tools: program info, list functions/strings/segments/xrefs, decompile, disassemble, read memory, and
  rename/retype/comment. Changes are **saved to the project** when the server stops.

## Looking at it yourself (GUI)

Start `local\tools\ghidra\ghidraRun.bat` and open `local\ghidra\projects\a4\a4.gpr`: it shows all names and comments
added so far. A project can only be open once: **stop the MCP server (or close the GUI) first**, otherwise the
other side reports "project is locked".

## Text export for parallel analysis

A Ghidra project can be open only once, so parallel agents cannot all use the MCP server. Instead, export everything
once to text and let the agents search it (Grep/Read) without Ghidra:

```powershell
local\tools\ghidramcp\Scripts\python.exe original\tools\ghidra\export.py --project-copy
```

- `--project-copy` copies the project to `local/tmp/m1-5/project-copy` (lock files left out) and opens the copy; the
  script refuses to open `local/ghidra/projects/a4` while `a4.lock` exists. Without `--project-copy` it only works
  when nobody holds the project. Names/comments the live MCP session has not saved yet are **not** in the copy.
- Output in `local/re/export/` (rebuilt from scratch each run): `functions/<seg>_<off>[_<name>].txt` (header with
  Ghidra `seg:off`, image offset, name, size, callers/callees, then disassembly and decompiled C), `index.tsv`,
  `strings.tsv`, `calls.tsv` (direct calls only; indirect/far-pointer calls are missing). `--only 1177:14de,...`
  re-exports single functions without rewriting the tsv files; `-v` for debug logging.
- Measured 2026-12-04: 1011 functions, 4 decompiler failures (marked `decompile: failed` in the header and the
  index, the listing is still there), 258 strings, 4203 calls, about 6 minutes, 14 MB. A few functions take the
  decompiler over a minute (16-bit code); `--timeout` sets the limit per function (default 60 s).
- **Clean-room note:** the export contains decompiled game code. It lives only in `local/` (git-ignored, checked
  with `git check-ignore local/re/export`) and must never be committed, pasted into docs or the remake. Only
  names, addresses and facts derived from it are public (ADR 0009). The script refuses `--out` outside `local/`.

## Labels

[`docs/re/labels.csv`](re/labels.csv) (`address,name,comment`, Ghidra `seg:off`) is the reviewable public list of
names. Sync with `original/tools/ghidra/labels.py` (same Python, same `--project`/`--project-copy` options):

- `labels.py export`: adds every user-defined function/data name of the project that is missing in the CSV (comment
  `image 0x...` for functions), keeps all existing rows and comments, sorts by address, reports conflicts (same
  address, different name; the CSV name is kept unless `--prefer-ghidra`). Rows are never dropped.
- `labels.py import`: applies the CSV to the project (renames functions, creates labels) and saves it. Needs an
  **unlocked** project: stop the MCP server first. Use `--dry-run` to test, or `--project <copy dir>` to try it on a
  copy. Addresses outside the program's memory (e.g. `7448:dd74`) are reported and skipped.
- The saved project currently holds no user-defined names (the earlier names were only in the live session or the
  CSV), so run `import` once after stopping the MCP server, then `export` to confirm the round trip (tested on a
  copy: 59 names applied, export identical).

## Security review (2026-12-04)

Before installation both downloads were checked: all text files read or scanned for prompt-injection phrases,
invisible/Unicode-tag characters (none), process execution, encoded payloads and unexpected network targets (none;
only loopback). MCP tool descriptions are plain and factual. Release packages were compared with the source.
Repeat this check for every update.
