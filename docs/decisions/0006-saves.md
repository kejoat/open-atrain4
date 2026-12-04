# 0006: Saves: original format + sidecar, never break old saves

- Date: 2026-12-04
- Status: accepted (owner)

## Context

The owner wants: vanilla behaves exactly like the original; saves from the original game load in the remake; new
releases never break old saves; ideally remake saves load in the original game again. Save files are small
(~150 KB), so format performance is irrelevant.

## Decision

- **Canonical save = the original's file set** (`AV/MB/MH/MA/MR/AP/AS/AT/DB/DC/DR/PB/SB/CE/CI/CJ.DAT` per slot folder),
  written byte-compatible, **plus a sidecar `OPENA4.JSON`** with everything the original has no place for: remake save
  version, release, edition, active rule options and mods (with versions and hashes), random-generator state if the
  original does not store it, view settings.
- **Original → remake:** every save and map of the original game loads in the remake (always supported, tested).
- **Remake → original:** a save made in vanilla mode loads in the original game (the original ignores the extra
  file; checked once in DOSBox at M5). Saves with options or mods also load there, but the original then plays them
  with its own rules. If a later feature (e.g. a mod adding new vehicle types) cannot be represented in the original
  files, its extra data goes into the sidecar and the save is marked "remake only".
- **Old saves never break:** the sidecar carries a save-format version; every release can load all saves of earlier
  releases (migration steps per version). A **save-compatibility test suite** keeps saves from each release and must
  load them in every newer release (CI).
- **Newer saves:** loading a save from a newer release shows a warning ("made with version X; may not work
  correctly") and loads it if possible; it never crashes.
- Fallback: if full compatibility with the original turns out to be impossible (decided at M5 with the decoded format),
  the remake switches to its own versioned format but keeps importing original saves; this ADR is then superseded.
