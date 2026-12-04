# Building OpenA4

OpenA4 is C++20 with CMake, Ninja and vcpkg (ADR [0001](decisions/0001-language-cpp.md)). vcpkg, its caches and all
build output live inside the repository in the git-ignored folder `local/` (`local/tools/vcpkg`, `local/cache/`,
`local/build/<preset>/`); the build scripts set them up on first use.

## Windows

Requirements: **Visual Studio Build Tools 2026** (or newer) with the C++ workload (includes CMake, Ninja, Windows SDK,
AddressSanitizer) and Git. Example installation in an admin PowerShell:

```powershell
winget install --id Microsoft.VisualStudio.BuildTools -e --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended --add Microsoft.VisualStudio.Component.VC.Llvm.Clang --add Microsoft.VisualStudio.Component.VC.Llvm.ClangToolset"
```

Build and test (loads the Visual Studio environment itself, no developer prompt needed):

```powershell
.\build.ps1                               # configure + build + test, preset windows-debug
.\build.ps1 build -Preset windows-release
.\build.ps1 test -Preset windows-asan     # with AddressSanitizer
.\build.ps1 clean -Preset windows-debug
```

## Linux

Requirements (Debian/Ubuntu):

```bash
sudo apt install -y build-essential gcc g++ clang clang-tidy clang-format cmake ninja-build git curl zip unzip tar pkg-config autoconf automake libtool python3
```

```bash
./build.sh                                # configure + build + test, preset linux-gcc-debug
./build.sh all linux-clang-sanitize       # Clang with AddressSanitizer + UndefinedBehaviorSanitizer
./build.sh build linux-gcc-release
```

Under WSL, set `appendWindowsPath=false` in `/etc/wsl.conf` (section `[interop]`) so Windows tools in the PATH do not
interfere.

## Presets

| Preset | Compiler | Purpose |
|---|---|---|
| `windows-debug` | MSVC | development |
| `windows-release` | MSVC | optimised build with debug info |
| `windows-asan` | MSVC | AddressSanitizer |
| `linux-gcc-debug` / `linux-gcc-release` | GCC | development / optimised |
| `linux-clang-sanitize` | Clang | AddressSanitizer + UndefinedBehaviorSanitizer (mandatory test run, ADR 0001) |

An optional build folder allows parallel builds: `.\build.ps1 -BuildDir local\build\x` or
`./build.sh all <preset> local/build/x`. New modules use `openA4_add_module()` (`cmake/OpenA4Options.cmake`); tests
named `tests/<module>/*_test.cpp` are found automatically.

All targets compile with warnings as errors; `.clang-format` and `.clang-tidy` define formatting and static analysis.

Third-party libraries come from vcpkg (`vcpkg.json`): spdlog, cpptrace, Catch2 and libFLAC (BSD-3-Clause, with
libogg; CD audio to FLAC in the importer, [`installer.md`](installer.md)). The edition manifests
`data/editions/*.tsv` are compiled into the `content` module; editing or adding one re-runs CMake configure
automatically.

Besides the unit tests, CTest runs `cli.selftest-crash.{segv,abort,exception}`: `openA4-cli selftest-crash <kind>`
crashes on purpose and `tests/cli/check_crash_report.cmake` checks the crash report (scopes with values, last log
lines, stack trace; minidump on Windows). The `segv` variant is skipped under MSVC AddressSanitizer, which handles
access violations itself. Log levels for any run can be set with the environment variable `OPENA4_LOG`
(e.g. `OPENA4_LOG=debug,sim=trace`); the unit tests ignore it.

## Continuous integration

`.github/workflows/ci.yml` runs on every push/PR to `main` (and manually), with outdated runs cancelled:

| Job | What |
|---|---|
| `guard` | `scripts/ci/check_no_game_data.py` on the changed files: rejects files over 1 MB, game/disc-image extensions, sha256 of known game files (`scripts/ci/known_game_file_hashes.txt`, hashes only) and mentions of where game copies come from; plus the guard's unit tests |
| `format` | `clang-format --dry-run --Werror` over `src/` and `tests/` with a pinned **clang-format 21.1** (pip), same major as local development |
| `windows` | `build.ps1` with `windows-debug` and `windows-asan` |
| `linux` | `build.sh` with `linux-gcc-debug` and `linux-clang-sanitize` (Ubuntu 24.04) |
| `macos` | `macos-clang-debug` (AppleClang), build + unit tests, allowed to fail (ADR 0005) |

vcpkg binary packages and downloads are cached with `actions/cache` (key: OS, preset, hash of `vcpkg.json`, which
contains the vcpkg baseline). Locally:

```bash
py -3 -I -m unittest discover scripts/ci          # guard unit tests
py -3 -I scripts/ci/check_no_game_data.py --all    # every tracked file (or --base <rev> for a diff)
py -3 -I scripts/ci/make_known_hashes.py           # regenerate/extend the hash list from the local game copies
```
