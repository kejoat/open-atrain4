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
