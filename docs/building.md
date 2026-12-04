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
sudo apt install -y build-essential gcc g++ clang clang-tidy clang-format cmake ninja-build git curl zip unzip tar pkg-config autoconf autoconf-archive automake libtool python3
# window systems and devices for SDL3 (vcpkg's X11/Wayland ports use the system libraries; ADR 0015)
sudo apt install -y libx11-dev libxext-dev libxcursor-dev libxi-dev libxfixes-dev libxrandr-dev libxrender-dev libxtst-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev libudev-dev
sudo apt install -y libltdl-dev libtool-bin gettext autopoint gperf bison flex python3-venv
```

```bash
./build.sh                                # configure + build + test, preset linux-gcc-debug
./build.sh all linux-clang-sanitize       # Clang with AddressSanitizer + UndefinedBehaviorSanitizer
./build.sh build linux-gcc-release
```

Under WSL, set `appendWindowsPath=false` in `/etc/wsl.conf` (section `[interop]`) so Windows tools in the PATH do not
interfere. If Ubuntu is not the default WSL distribution, call it by name: `wsl -d Ubuntu -- ./build.sh`.

**Running the viewer on Linux/WSL:** WSLg (Windows 11) provides a Wayland and an X11 display, so
`local/build/linux-gcc-debug/src/viewer/openA4-viewer` opens a normal window; SDL picks Wayland first. If that fails
(e.g. no GPU acceleration in the VM), try `SDL_VIDEO_DRIVER=x11` or `SDL_RENDER_DRIVER=software`. Sound goes to
WSLg's PulseAudio server (SDL's PulseAudio/PipeWire backends load the system's `libpulse`/`libpipewire` at runtime;
if neither is installed SDL falls back to ALSA). Without a working audio device the viewer logs a warning and runs
silently. `--headless` needs no display at all.

## Running the viewer

`openA4-viewer` (`local/build/<preset>/src/viewer/`) currently shows a test pattern through the platform/render core:
palette ramp in a centred 640×480 frame, 1-pixel checkerboards in the corners (non-integer scaling shows as moiré),
a game-drawn cross-hair cursor and an ImGui diagnostics panel (window size, scale k, canvas, mouse in canvas pixels,
fps; aspect mode and zoom can be switched live). Keys: Esc quit, T test tone, R raw mouse (relative mode) on/off,
F11 fullscreen. Options: `--frames <n>` (exit after n frames), `--fps <n>`, `--no-vsync`, `--headless`, `--tone`,
`--log-level`, `--log-file`, `--crash-dir`, `--help`, `--version`. `--log-level debug,sdl=trace` also shows SDL's own
messages.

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

Third-party libraries come from vcpkg (`vcpkg.json`): spdlog, cpptrace, Catch2, libFLAC (BSD-3-Clause, with
libogg; CD audio to FLAC in the importer, [`installer.md`](installer.md)), **SDL3** (zlib; window, input, audio,
presentation; used only by `src/platform`) and **Dear ImGui** (MIT; tool UIs) with its SDL3 platform and SDL_Renderer
backends (ADR [0015](decisions/0015-presentation-sdl-renderer.md)). On Linux, SDL3 is built with its default features (X11, Wayland,
ALSA, PulseAudio, PipeWire, D-Bus, udev); the first build compiles PulseAudio's dependencies (glib, JACK, ...) and
takes a while, later builds use the vcpkg binary cache. The development packages above must be installed. The edition manifests
`data/editions/*.tsv` are compiled into the `content` module; editing or adding one re-runs CMake configure
automatically.

Besides the unit tests, CTest runs `viewer.smoke-headless` (`openA4-viewer --headless --frames 3 --tone`: SDL's
dummy video and audio drivers with the software renderer, so it needs no display or sound card; LeakSanitizer
suppressions for system libraries in `tests/viewer/lsan.supp`) and `cli.selftest-crash.{segv,abort,exception}`: `openA4-cli selftest-crash <kind>`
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
| `linux` | `build.sh` with `linux-gcc-debug` and `linux-clang-sanitize` (Ubuntu 24.04, with the SDL3 window-system packages) |
| `macos` | `macos-clang-debug` (AppleClang), build + unit tests, allowed to fail (ADR 0005) |

vcpkg binary packages and downloads are cached with `actions/cache` (key: OS, preset, hash of `vcpkg.json`, which
contains the vcpkg baseline). Locally:

```bash
py -3 -I -m unittest discover scripts/ci          # guard unit tests
py -3 -I scripts/ci/check_no_game_data.py --all    # every tracked file (or --base <rev> for a diff)
py -3 -I scripts/ci/make_known_hashes.py           # regenerate/extend the hash list from the local game copies
```
