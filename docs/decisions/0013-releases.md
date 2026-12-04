# 0013: Versions and releases

- Date: 2026-12-04
- Status: accepted (owner)

- **Version numbers:** semantic versioning `MAJOR.MINOR.PATCH` (e.g. 0.4.2). Before 1.0 the numbers only mark
  development steps.
- **Until 1.0:** builds are made and tested **locally on the owner's PC only**; code may be committed and pushed to
  GitHub, but no release packages are published.
- **1.0** is published only when the owner judges the remake complete and OK. Releases are then GitHub Releases with
  the Windows installer and the Linux package.
- **Update check:** optional "new version available" notice in the game (reads the GitHub Releases list), **off by
  default**; never downloads or installs anything by itself.
