# OpenA4

<p align="center"><img src="website/src/assets/screenshots/remake-map-widescreen.webp" alt="OpenA4 running the map Como in 1920x1080 widescreen: menus at the left, the city map filling the window, vehicle panel at the right, report buttons at the bottom" width="800"></p>
<p align="center"><sub>Screenshot: A IV Network$ © Artdink 1995 (German edition, running in OpenA4 at 1920x1080)</sub></p>

<p align="center">
<a href="https://github.com/sponsors/kejoat"><img src="https://img.shields.io/badge/Sponsor-GitHub-EA4AAA?logo=githubsponsors&logoColor=white" alt="Sponsor on GitHub"></a>
<a href="https://ko-fi.com/kejoat"><img src="https://img.shields.io/badge/Support%20on-Ko--fi-FF5E5B?logo=ko-fi&logoColor=white" alt="Support on Ko-fi"></a>
<a href="https://paypal.me/kejoat"><img src="https://img.shields.io/badge/Donate-PayPal-00457C?logo=paypal&logoColor=white" alt="Donate via PayPal"></a>
</p>
<p align="center"><sub>Donations (GitHub Sponsors, Ko-fi, PayPal) are voluntary and support development. The game stays free.</sub></p>

<h3 align="center"><sub>Full guide, game manual and modding docs (English and German)</sub><br>
Wiki (English): <a href="https://kejoat.github.io/open-atrain4/">kejoat.github.io/open-atrain4</a><br>
Wiki (Deutsch): <a href="https://kejoat.github.io/open-atrain4/de/">kejoat.github.io/open-atrain4/de</a></h3>

## What is OpenA4?

OpenA4 is a free, open-source remake of the 1995 railway-tycoon game **A-Train IV** (*A IV Network$*, US title
*C.E.O.*, Artdink/Infogrames) that runs natively on current Windows and Linux PCs, in widescreen and at any resolution.
It contains no game data: you need **your own copy of the original** and import it once. Supported are the
**German CD**, the **US *C.E.O.* CD** (also the standalone install with `NETPLAY.EXE`), the **English floppy** release
(build A and v1.122) and the **German floppy** v1.06, as CD image, disk images, an installed folder or a CD drive. Each
works alone; combined, the floppy maps Como and Vancouver are added to a CD. The French CD is recognised but cannot be
imported yet. **Classic mode** plays like the original (simulation and screen checked against the original's own code,
see [parity list](docs/roadmap/parity-1.0.md)); **Modern mode** adds optional extras, widescreen and easy modding.
Features, manual and modding guides are in the [wiki](https://kejoat.github.io/open-atrain4/); the project is released
under the AGPL-3.0 (see [License](#license)).

## Install

> **OpenA4 1.1 is out** (December 2026; [release notes](docs/release-notes/1.1.0.md)): download it from the [latest release](https://github.com/kejoat/open-atrain4/releases/latest). You can also
> [build it yourself](docs/building.md).

**1. Download.** Open <https://github.com/kejoat/open-atrain4/releases/latest>, scroll to **Assets** and pick the file
for your system:

| System | File | Notes |
|---|---|---|
| Windows 10/11 (64-bit) | `OpenA4-<version>-setup-x64.exe` | installer, no administrator rights needed |
| Linux (64-bit, e.g. Ubuntu 24.04+, Debian 13, Fedora 40+) | `OpenA4-<version>-x86_64.AppImage` | one file, no install |
| macOS | no ready-made package | build from source; CI builds it but macOS is best effort and untested by the owner (see [Building](docs/building.md)) |

**2. Start it.** Version 1.1 is not code-signed, so your system shows a warning the first time. That is expected:

- **Windows:** double-click the setup. If a blue "Windows protected your PC" window appears, click **More info**, then
  **Run anyway**. The setup asks for your copy of the original (folder, CD image or drive), checks it and imports it
  while installing (step 3 then happens inside the setup). Start *OpenA4* (Modern) or *OpenA4 Classic* (the original
  picture, 640x480) from the Start menu or the desktop shortcuts. Classic is chosen per launch: to leave it, close the game and start
  *OpenA4* again. A Classic run uses the original rules only: no fixes, no tweaks, no mods, and it leaves your
  Modern settings untouched.
- **Linux:** make the file runnable once: right-click it, *Properties*, *Permissions*, tick *Allow executing as
  program* (or in a terminal: `chmod +x OpenA4-*-x86_64.AppImage`), then double-click it. For Classic run it with `--classic` (or use the *OpenA4 Classic* action of
  its desktop entry where your desktop shows it).
- **macOS:** if you built it yourself, Gatekeeper may block the app; right-click it, choose **Open**, then **Open**
  again.

**3. Point it at your original game.** The Windows setup does this for you; otherwise (Linux, macOS, or when the setup
imported nothing) OpenA4 shows the *import* screen on the first start:

<p align="center"><img src="website/src/assets/screenshots/remake-import-screen.webp" alt="The OpenA4 import screen with the buttons to choose a CD image or a game folder and the Import button" width="560"></p>

1. Add your original: pick your **CD drive**, **Choose a CD image ...** (`.iso`, `.cue`/`.bin` and similar) or
   **Choose a game folder ...** (an installed copy or the files of a floppy version; floppy disk images `.ima`/`.img`/`.vfd`
   work too). An installed CD edition alone lacks maps, videos and music, so add the CD or its image as a second source.
   A CD in a drive imports without its music; use an image to get it.
2. Click **Import**. OpenA4 checks and copies the files (offline; your original is only read, never changed). This is
   done once; afterwards the game needs no CD.
3. Click **Start the game** and you are at the title screen (<a href="website/src/assets/screenshots/remake-title-menu.webp">picture</a>; screenshot: A IV Network$ © Artdink 1995). Saves and settings live in `%APPDATA%\OpenA4` (Windows)
   or `~/.local/share/OpenA4` (Linux).

The Windows setup also offers a **portable mode** (everything stays in a folder next to the program). Details and
supported editions: [installer guide](docs/installer.md), [edition comparison](docs/editions.md) and the website page
[Install and import](https://kejoat.github.io/open-atrain4/remake/install/).
Deutsch: [Installieren und importieren](https://kejoat.github.io/open-atrain4/de/remake/install/).

---

## More: repository overview

This repository is also the reverse engineering of **A-Train IV** (*A IV Network$* / *C.E.O.*, Artdink 1995): file
formats, simulation rules and tools, the basis of the remake.

> Requires your own copy of the original game. This repository contains no game data.
> Not affiliated with or endorsed by Artdink or Infogrames; all trademarks belong to their owners.

- **Everything known about the game** (formats, mechanics, memory, code, cheats, tools): [`original/README.md`](original/README.md);
  specifications of the remake: [`docs/spec/`](docs/spec/)
- **Play the original** in DOSBox Staging (German CD, extra floppy maps on drive C:): `original\A4.cmd`; set up or
  repair with `powershell -ExecutionPolicy Bypass -File original\Install.ps1` (needs your media in `original\cd\` and
  `original\floppy\`).
- Plans and decisions: [`docs/`](docs/); the wiki sources are in [`website/`](website/).

This is a personal project: you are welcome to use it under the license below, but issues and pull requests may go
unanswered.

## License

[AGPL-3.0-only](LICENSE) for this project's own code and documentation. A commercial license under other terms
is available on request, see [COMMERCIAL.md](COMMERCIAL.md). Contributions: [CONTRIBUTING.md](CONTRIBUTING.md).
Versions published before 2026-12-04 remain available under the GPL-3.0. The original game and its data remain the
property of their owners and are not covered. Third-party libraries and their notices:
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Building

Windows: `.\build.ps1` (configure, build and test with the CMake preset `windows-debug`; `-Preset windows-release`
for a release build); Linux: `./build.sh` (`linux-gcc-debug`). CI builds Windows and Linux (with sanitizers) and macOS
(best effort). Requirements and all presets: [`docs/building.md`](docs/building.md). Run the result with `openA4`
(first start: import screen, see above) or `openA4 --data <imported data folder or game folder>`; the installers are
described in [`docs/installer.md`](docs/installer.md). Release packages (Windows installer, Linux AppImage) are built
for every version tag and published on the [Releases page](https://github.com/kejoat/open-atrain4/releases). For reverse engineering, the Ghidra
toolchain is set up by `scripts\setup-re-tools.ps1` (see [`docs/tooling.md`](docs/tooling.md)); everything generated lands
in the git-ignored `local\` folder.
