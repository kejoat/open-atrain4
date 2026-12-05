# open-atrain4

Reverse engineering and open-source reimplementation of **A-Train IV** (*A IV Network$* / *C.E.O.*, Artdink 1995):
file formats, simulation rules and tools, toward a moddable widescreen remake.

> Requires your own copy of the original game. This repository contains no game data.
> Not affiliated with or endorsed by Artdink or Infogrames; all trademarks belong to their owners.

- **Play the original:** `original\A4.cmd` (German CD in DOSBox Staging, extra floppy maps Como/Vancouver on drive C:).
  Set up or repair with `powershell -ExecutionPolicy Bypass -File original\Install.ps1`.
- **Everything known about the game** (formats, mechanics, memory, code, cheats, tools): [`original/README.md`](original/README.md)
- Planning and decisions for the modernized version: [`docs/`](docs/)
- **Documentation / Website** (English + German, for players: how the game works, tips, modding):
  <https://kejoat.github.io/open-atrain4/> (once published); sources in [`website/`](website/)

This is a personal project: you are welcome to use it under the license below, but issues and pull requests may go
unanswered.

## License

[AGPL-3.0-only](LICENSE) for this project's own code and documentation. A commercial license under other terms
is available on request, see [COMMERCIAL.md](COMMERCIAL.md). Contributions: [CONTRIBUTING.md](CONTRIBUTING.md).
Versions published before 2026-12-04 remain available under the GPL-3.0. The original game and its data remain the
property of their owners and are not covered. Third-party libraries and their notices:
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Setup

After cloning: copy the game media to `original\cd\` and `original\floppy\`, run `original\Install.ps1`; for reverse
engineering also `scripts\setup-re-tools.ps1` (Ghidra toolchain, see [`docs/tooling.md`](docs/tooling.md)).
Everything generated or installed lands in the git-ignored `local\` folder.

Building the remake (work in progress): [`docs/building.md`](docs/building.md).
Play the slice: `openA4` (on the first start it imports your own copy of the original from a CD drive, a CD
image or the game folder; [`docs/installer.md`](docs/installer.md)) or `openA4 --data <imported data folder or game folder>`.
Release packages (Windows installer, Linux AppImage) are built only as short-lived CI artifacts (never published) until 1.0.
