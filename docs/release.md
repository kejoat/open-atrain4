# Release process

How an OpenA4 version goes from `main` to a GitHub Release. Decisions behind it: ADR
[0013](decisions/0013-releases.md) (semantic versions; no public packages before the owner approves 1.0) and ADR
[0018](decisions/0018-installers.md) (Inno Setup installer, AppImage, one version number, signing through the SignPath
Foundation). Building the packages by hand: [`building.md`](building.md) "Release packages".

**Roles.** Anyone may prepare a release branch. Only the **owner** pushes a `v*` tag and publishes a release; the CI
workflow creates a **draft** and never publishes anything by itself.

## Pieces

| Piece | Where |
|---|---|
| Version number | `project(OpenA4 VERSION x.y.z)` in `CMakeLists.txt`, the only place; `--version`, title corner, logs, crash reports, saves and package names follow it |
| Release notes | `scripts/release/changelog.py`: the Conventional Commits since the previous `v*` tag, grouped (breaking changes, features, fixes, performance, documentation; `--all` adds build/CI/test/style/chore). Standard library only, tests in `scripts/release/test_changelog.py` |
| Packages | `.github/workflows/package.yml` (reusable): Windows installer and AppImage, each smoke-tested |
| Draft release | `.github/workflows/release.yml`, on a pushed `v*` tag (or a manual dry run): version check, game-data guard, release notes, packages, `SHA256SUMS.txt`, draft release |
| Download page | the website's install page, `website/src/content/docs/remake/install.mdx` and `de/remake/install.mdx` |

Commit subjects follow Conventional Commits (`type(scope): text`, types `feat fix perf docs refactor build ci test
style chore`); a `!` after the type/scope or a `BREAKING CHANGE:` footer puts the commit under "Breaking changes".
Subjects that do not follow the convention still appear, under "Other changes".

## Checklist

### 1. Ready to release

- [ ] For **1.0**: the owner approves (ADR 0013) and the blockers of [`roadmap/parity-1.0.md`](roadmap/parity-1.0.md)
      are closed; the "Should" rows still open go into the release notes as known issues.
- [ ] `main` is green in CI, including a manual run of the package jobs:
      `gh workflow run ci.yml --ref main`, then install and start both artifacts once.
- [ ] Test order check passes: `.\build.ps1 test -BuildDir local\build\rel -Shuffle -Repeat 10 -TestRegex shuffled`
      (building.md "Test order").
- [ ] Lua version as decided (ADR [0019](decisions/0019-lua-version-for-1.0.md): 5.5 for 1.0, overlay port on the
      newest 5.5.x).
- [ ] No open security findings ([`design/mod-security.md`](design/mod-security.md)).

### Dry run (any time, no tag)

`release.yml` also has a manual trigger that runs every step except creating the draft release. The version check
compares against the CMake version, the notes cover everything up to the run's commit, and the packages, the notes and
`SHA256SUMS.txt` stay as workflow artifacts (`release-notes`, `openA4-windows-installer`, `openA4-linux-appimage`,
`release-dry-run`). Run it before tagging and look at the artifacts and the step summary:

```powershell
gh workflow run release.yml --ref main -f dry_run=true
```

A manual run with `dry_run=false` is refused; only a pushed `v*` tag creates a draft. Release builds always run on
GitHub-hosted runners (signing needs them): `release.yml` calls `package.yml` without its self-hosted inputs, so the
`USE_SELF_HOSTED*` repository variables of `ci.yml` do not apply. Check workflow files with actionlint before pushing.

### 2. Version bump (branch, like every change)

```powershell
git switch -c chore-release-1.0.0 origin/main
# CMakeLists.txt: project(OpenA4 VERSION 1.0.0 ...)
py -3 -I scripts/release/changelog.py --version 1.0.0          # preview the notes
git commit -am "chore(release): 1.0.0"
```

Merge into `main` (fast-forward), push, wait for CI. Pre-releases use the same version with a suffix on the tag only
(`v1.0.0-rc.1`; CMake keeps `1.0.0`); the workflow marks them as pre-release.

### 3. Tag (owner)

```powershell
git switch main; git pull --ff-only
git tag -a v1.0.0 -m "OpenA4 1.0.0"
git push origin v1.0.0
```

The tag push starts `release.yml`. It stops with an error when the tag does not match the CMake version, when tracked
files look like game data, when a package fails its smoke test, or when a release for the tag exists already.

### 4. Review the draft (owner)

- [ ] On GitHub, Releases: the draft has `OpenA4-<v>-setup-x64.exe`, `OpenA4-<v>-x86_64.AppImage` and `SHA256SUMS.txt`.
- [ ] Edit the notes: a short summary on top (highlights, known issues from the parity list, minimum systems: Windows 10
      x64, glibc 2.39+ for the AppImage), keep the generated list below. For 1.0 the generated list covers the whole
      history; shorten it to the highlights if it is too long to read.
- [ ] Install the setup on a clean Windows (e.g. Windows Sandbox) and the AppImage in WSL or a VM: import an own copy
      of the game, start a new game, save and load.
- [ ] Compare the downloaded files with `SHA256SUMS.txt`.
- [ ] Publish. Never move or re-use a published tag; a broken release gets a new patch version.

A failed or wrong draft: delete the draft and the tag on GitHub (`git push origin :refs/tags/v1.0.0`, `git tag -d
v1.0.0`), fix on `main`, tag again.

### 5. After publishing

- [ ] Website download page: replace "No download or installer yet" on `remake/install.mdx` (EN and DE) with the link to
      `https://github.com/kejoat/open-atrain4/releases/latest`, the SmartScreen / `chmod +x` notes and the minimum
      systems; push to `main` (the Pages workflow deploys it).
- [ ] `README.md`: link to the latest release.
- [ ] Bump `main` to the next development version only when the next release is planned (the version names the last
      release until then).

## Code signing (prepared, not active)

Until signing is set up the Windows installer is unsigned and SmartScreen warns about an unknown publisher; the release
job prints a warning. The owner applies to the **SignPath Foundation** shortly before 1.0 (ADR 0018). Steps then:

1. Check the conditions of the free open-source plan (OSI licence: AGPL-3.0 qualifies; ask whether the commercial
   licence offer of ADR 0017 is acceptable; builds only from this public repository on GitHub-hosted runners;
   a code-signing policy page on the website naming the people who approve releases).
2. In SignPath: project `openA4`, artifact configuration for the Inno Setup `.exe` (and optionally the inner
   `openA4.exe` / `openA4-cli.exe` before ISCC packs them, which needs a second signing round inside `package.yml`),
   signing policy `release-signing` with manual approval by the owner.
3. Repository secret `SIGNPATH_API_TOKEN` and repository variables for the organisation id and project slug (values
   only in GitHub, never in the repository).
4. `release.yml`: a job between `package` and `release` that submits the `openA4-windows-installer` artifact with
   SignPath's GitHub action (pinned by commit SHA), waits for the signed file and uploads it; the `release` job takes
   that artifact instead. Then set the repository variable `OPENA4_REQUIRE_SIGNING` to `true`, so an unsigned
   installer can never reach a release again.
5. The AppImage stays unsigned (owner decision 2026-12-05); `SHA256SUMS.txt` is the integrity check.
