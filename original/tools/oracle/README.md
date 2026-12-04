# Oracle: function-level differential tests (M1.4)

Runs routines of the original in the Unicorn CPU emulator (16-bit real mode) on a snapshot from
`original/tools/dosbox/snapshot.py` and compares them with our own Python reference implementations.
Snapshots and result files stay in `local/` (git-ignored).

Setup (once; everything stays inside the repo folder):

    $env:PIP_CACHE_DIR = "$PWD\local\cache\pip"
    local\tools\python\cpython-3.13.14-windows-x86_64-none\python.exe -m venv local\tools\oracle-venv
    local\tools\oracle-venv\Scripts\python.exe -m pip install --require-hashes -r original\tools\oracle\requirements.txt

Run:

    local\tools\oracle-venv\Scripts\python.exe original\tools\oracle\fuzz_tax.py [-v] [-n 10000] [--seed 1] [--snapshot DIR]
    local\tools\oracle-venv\Scripts\python.exe original\tools\oracle\unicorn_runner.py call SNAPDIR --ghidra 1177:2a52 --peek 0x13B8

- `unicorn_runner.py`: library + CLI. `Oracle.load(snapdir)`, `w32/r32` (DS-relative), `call_far(ghidra_seg, off)`,
  `run(cs, ip, stop)`. CS = Ghidra segment - 0x1000 + load segment (DGROUP - 0x6444). Any INT raises `OracleError`.
- `ref_tax.py`: integer-exact reference of the tax block. `fuzz_tax.py`: random + edge vectors through both.
- Limits: no hardware/DOS/BIOS/EMS, no timing; only pure computation routines. The snapshot's data segment content
  (other variables) is whatever the snapshot holds.
