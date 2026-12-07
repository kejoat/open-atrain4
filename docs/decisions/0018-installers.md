# 0018: Release packages: Inno Setup on Windows, AppImage on Linux, the import in the game

- Date: 2026-12-05
- Status: accepted (Claude, milestone M10; owner decisions still open are listed at the end)

## Context

ADR [0004](0004-installer-and-data-import.md) fixes what an installation is (the programs plus the player's own
imported copy of the original, never shipped game data) and proposed Inno Setup for a Windows wizard that imports.
ADR [0013](0013-releases.md) fixes semantic versions and that no package is published before 1.0; ADR
[0017](0017-license-agpl-dual.md) the licence (AGPL-3.0-only plus commercial licences), so every tool that ends up in
or builds a package must allow both. M10 needs: a Windows setup, a Linux package, the import step on the first start,
one version number.

## Options considered

**Windows installer**

| Tool | Licence | Notes |
|---|---|---|
| **Inno Setup 7** | Inno Setup License (permissive, "any purpose, including commercial applications"); the author asks commercial users to buy a licence, not required | one script file, standard wizard (DE + EN), per-user install without admin rights, built-in silent mode, uninstaller; Windows only (fine for CI on `windows-latest`) |
| WiX Toolset 6 | MS-RL, plus the *Open Source Maintenance Fee*: organisations that earn revenue with it are asked to pay | MSI (good for company deployment), but XML-heavy, needs a separate UI layer for a wizard; the fee model is awkward next to the commercial licence |
| NSIS | zlib | scriptable, but an older script language, weaker per-user/uninstall defaults |
| CPack (NSIS/WiX generators) | BSD | only a front end for the above |

**Linux package**

| Format | Notes |
|---|---|
| **AppImage** | one file for every mainstream distribution, no root, no store account; built from the CMake install layout with the pinned `appimagetool` + type-2 runtime |
| .deb | native on Debian/Ubuntu only, versioned dependencies per release, a second package for Fedora (.rpm) |
| Flatpak | best desktop integration and sandboxing, but needs a manifest, a runtime and Flathub review (a publication, ADR 0013) |

**Where the import runs**: an import page in the Windows wizard (Pascal script around `openA4 --import`) *and* the
in-game dialog, or the in-game dialog only.

## Decision

- **Windows: Inno Setup 7** (`packaging/windows/openA4.iss`, built by `packaging/windows/build-installer.ps1`):
  - English and German wizard, per-user install by default (no administrator rights; "for all users" selectable),
    Start-menu entry, optional desktop shortcut, uninstaller, `MinVersion` Windows 10, x64.
  - Installs `openA4.exe`, `openA4-cli.exe`, the MSVC runtime DLLs app-local (`InstallRequiredSystemLibraries`), the
    icon, and in `docs\` the `LICENSE`, `COMMERCIAL.md`, `README.md`, `THIRD_PARTY_NOTICES.md` and `licenses\` with the
    licence text of every linked library, as vcpkg recorded it for this build.
  - **Portable mode** is a task: it adds `portable.txt` next to the program (ADR 0012) and then creates no uninstaller
    and no Start-menu entry; the wizard refuses Program Files and Windows folders for it (not writable).
  - Silent: `/VERYSILENT /SUPPRESSMSGBOXES [/CURRENTUSER] [/DIR=...] [/TASKS=portable]`; the uninstaller never removes
    saves, settings or the imported game (`%APPDATA%\OpenA4`).
- **Linux: AppImage** (`packaging/linux/build-appimage.sh`), x86_64, built on Ubuntu 24.04. `.deb` and Flatpak can be
  added later from the same install layout if players ask for them.
- **The import runs in the game, not in the installer.** The installer's last page offers to start OpenA4; the game
  finds no imported data and shows the import screen. One implementation and one UI for Windows and Linux (and the
  portable mode), and the import can be repeated from the game at any time. Unattended:
  `openA4 --import <source> [--import <source2>] [--no-audio]` (into the player data folder, JSON result, exit codes of
  `openA4-cli import`). This replaces the *proposed* wizard import of ADR 0004.
- **Import screen: Dear ImGui**, not the original window style: before the import the original's fonts, palettes and
  window pictures do not exist on the machine, so an original-style screen cannot be drawn. It offers detected CD
  drives, a CD-image file dialog, a game-folder dialog and a typed path (several sources can be combined, e.g. an
  installed copy plus the CD image), runs the importer in the background with a progress bar per stage (check, copy,
  FLAC), can cancel, and explains every outcome in German or English (system language until a language is set).
  Every edition with a full manifest is importable; editions known by their EXE only are named as "recognised, not
  importable yet".
- **The data folder** is `<player data folder>/data` (`%APPDATA%\OpenA4\data`, `~/.local/share/OpenA4/data`, or
  `userdata/data` in portable mode); `--data` still overrides it.
- **One version number**: `project(OpenA4 VERSION x.y.z)` in `CMakeLists.txt`. It reaches `--version`, the title
  screen corner (an overlay, so canvas screenshots stay comparable with DOSBox), logs, crash reports, save sidecars and
  the package names (the packaging scripts ask `openA4 --version`). `vcpkg.json` no longer carries a version.
- **On Windows `openA4.exe` is a GUI program** (no console window from the Start menu); started from a console it
  attaches to it, so `--help`, `--version` and `--import` still print there.
- **CI** builds both packages only on manual runs (`workflow_dispatch`), smoke-tests them (silent install, `--version`,
  first start without data, uninstall) and keeps them as CI artifacts for 7 days. Nothing is attached to a GitHub
  Release or uploaded elsewhere (ADR 0013); only a version tag makes a draft release (amendment below).
- **Tool pinning**: Inno Setup 7.1.1, appimagetool 1.9.1 and the type-2 runtime 20251108 are downloaded by URL and
  checked against SHA-256 hashes (in `ci.yml` and `build-appimage.sh`).

## Consequences

- No code signing: Windows SmartScreen warns about an unknown publisher on the first runs of the setup; Linux users
  must `chmod +x` the AppImage. Fine for the pre-1.0 artifacts, an owner decision before 1.0 (below).
- The AppImage needs glibc 2.39 or newer (built on Ubuntu 24.04: Ubuntu 24.04+, Debian 13, Fedora 40+, current Arch);
  older systems need a build on an older base or a Flatpak.
- The packages contain no game data; the CI guard keeps checking that nothing of the game is committed, and the
  packaging scripts only copy what `cmake --install` lists.
- A CD in a drive imports without music (raw CD-audio reads are not implemented, docs/installer.md); the import screen
  says so and recommends an image.
- The programs are shipped with debug information (RelWithDebInfo) for better crash reports; stripping or separate
  symbol packages can come later.

## Owner decisions 2026-12-05

- **Code signing:** via the **SignPath Foundation** (free for open-source projects); apply shortly before 1.0 (their conditions
  must be checked then). Until then the pre-1.0 artifacts stay unsigned.
- **Linux packaging for 1.0: AppImage only** (no .deb, no Flatpak).

They settle open decisions 1 (Windows signing; AppImage GPG signing is not part of it) and 3 below.

## Amendment 2026-12-06: draft releases from version tags

- Status: prepared by Claude (release preparation M10); takes effect only when the owner pushes a `v*` tag.
- The package jobs moved into the reusable workflow `package.yml`; `ci.yml` still runs them only manually (CI
  artifacts, 7 days). New `release.yml`, triggered **only** by a pushed `v*` tag: checks that the tag names the CMake
  version, runs the game-data guard, writes release notes from the Conventional Commits (`scripts/release/changelog.py`),
  builds and smoke-tests both packages and creates a **draft** GitHub release with them and `SHA256SUMS.txt`.
  Publishing stays a manual owner step, so ADR 0013 holds: nothing becomes public before the owner publishes 1.0.
- Signing hook: the release job warns while the installer is unsigned; the repository variable
  `OPENA4_REQUIRE_SIGNING` = `true` makes it fail until the SignPath step exists. Process: [`../release.md`](../release.md).

## Amendment 2026-12-07: the setup wizard imports the game (issue #172)

- Status: decided by the owner (issue #172, high priority): a windowed wizard that imports the game data during
  setup instead of on the first start.
- **Still Inno Setup** (no MSI, no own installer program): custom pages in `[Code]` for the game sources and the check
  result, the standard folder, task and Ready pages for options and the summary, the install page's progress bar for
  the import. Pages, log and parameters: [`installer.md`](../installer.md#the-windows-setup-wizard).
- **One import implementation:** the wizard runs `openA4-cli import --probe` (before installing: the CLI and its
  runtime DLLs are extracted to `{tmp}`) and `openA4-cli import --json-progress` (after installing) and only reads
  their line-based JSON. Detection, completeness and the import rules stay in `oa4::content` (`probe_sources` shares
  them with `run_import`).
- **Language:** English or German following Windows (`ShowLanguageDialog=auto`); the welcome page switches by
  restarting setup with `/LANG=xx`, because Inno Setup cannot change the language of a running wizard.
- **Unusable sources** are shown and skipped; *Next* is blocked only when nothing is usable. An empty source list
  installs without importing, and the game's first-start import screen stays the fallback (other platforms, failed
  or skipped imports).
- **Unattended:** `/SOURCES="a;b"` (all must be usable); a failed import gives exit code 10 + the importer's code.
- **Log:** `SetupLogging=yes`; setup log + importer logs are joined into `OpenA4-setup-<time>.log` next to the setup exe,
  or `%TEMP%` when that folder is read-only.
- **Uninstall** keeps saves, settings and the imported data without asking (unchanged; documented).

## Open owner decisions

1. **Code signing** for the Windows installer and programs: a certificate from a CA (roughly 100-400 EUR per year,
   with a hardware token or cloud HSM), Microsoft's Trusted Signing service (about 10 USD per month where it is open
   to individuals), or the free plan of the SignPath Foundation for open-source projects (which has conditions); and
   whether to sign the AppImage (GPG). Until then: unsigned.
2. **Inno Setup licence**: the author asks commercial users to buy a licence. OpenA4's own releases are not commercial;
   if a commercial licensee of OpenA4 builds installers with this script, that is their matter. Buying one to support
   the tool is optional.
3. Whether to offer **.deb** or **Flatpak** in addition to the AppImage for 1.0.
