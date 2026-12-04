# 0004: Installer imports the player's original game once

- Date: 2026-12-04
- Status: accepted (owner); technical details marked *proposed* are refined in M0/M10

## Context

The remake ships no original data (copyright). Every player needs their own copy of the original game as the source of
the raw data. Playing should afterwards not depend on a CD in the drive or a mounted image.

## Decision

- **Input:** the player provides one original edition as the source, any of:
  - the CD in a drive,
  - a CD image (ISO, BIN/CUE, MDF/MDS),
  - a folder with an existing installation or copied game files.
  Supported editions are recognised by file hashes (first the German CD, later the English floppy release and others).
  Unknown or incomplete sources are rejected with a clear message listing what is missing.
- **Installer/importer:** takes that source and creates a **finished installation** of the current release:
  - copies exactly the files the remake needs (game data, maps, the EXE for its rule tables and texts) into the
    installation's data folder;
  - verifies them against the known hashes and records the edition;
  - extracts the CD-audio music into **FLAC** files (lossless), so no CD or image is ever needed afterwards; floppy
    editions have no CD audio (their music is AdLib/Sound Blaster synthesizer music played from the game files),
    which the remake plays through an OPL synthesizer emulation at runtime; when CD and floppy editions are both
    imported, the CD music is used;
  - runs completely offline and never uploads or shares any game data.
- **Two ways to start it (*proposed*):**
  - the release installer (Windows: setup program; Linux: package/AppImage) offers the import as its last step;
  - the game itself runs the same importer on first start if no imported data is found, also available as a command
    line (`--import <source>`).
  Both use the same code (module `Content`/importer), so there is only one implementation to test.
- **Installer UI and automation (owner, 2026-12-04):** on Windows a proper graphical installer (standard wizard:
  install folder, choose source: CD drive / image file / folder, progress, result); on Linux the same import dialog
  inside the game on first start. Every step is also **fully scriptable without clicks** (silent mode with
  command-line parameters for target, source and options, exit codes, a log file), so tests in the sandbox and CI run
  unattended. *Proposed:* Inno Setup for the Windows wizard (familiar look, built-in silent mode), calling the game's
  importer (`OpenA4 --import <source> --silent`) for the import step.
- **Updates:** installing a newer release keeps the imported data and the player's saves, options and mods; a re-import
  is only needed if a new release requires more original files.
- The runtime reads only the imported copy (plus mods); it never needs the CD again.

## Consequences

The format readers for CD images (ISO9660, CUE/BIN, MDF/MDS) are needed in the importer from M0. The importer gets
its own tests with synthetic images (no game data in CI). The player-facing installation guide lives in the release
documentation.
