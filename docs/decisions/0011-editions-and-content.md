# 0011: Editions: German CD as reference, English required, content merged

- Date: 2026-12-04
- Status: accepted (owner)

## Decision

- **Reference edition: German CD** (the owner's own copy). All comparison tests and "identical" claims refer to it
  first.
- **Must also work:** the English editions (floppy and/or CD *C.E.O.*). Builds are recognised by the EXE hash; each
  supported build has its own table of offsets and differences.
- **Second priority (only if cheap):** French CD and other languages; the owner cannot play or check them.
- **Content from other editions is merged:** if another edition has content the German CD lacks (e.g. the floppy-only
  maps Como and Vancouver), the importer adds it when the player imports that edition too (several sources can be
  imported). Gameplay or feature differences between editions become selectable options in the extras menu, never
  silent changes to vanilla.
- The Korean *A-Train IV* (1994, `A4K.EXE`, other engine lineage) is a **research aid only**, not a supported edition:
  it uses the same save/map file set and sizes (`AV`/`MB`/`MH`/`MA`/`MR`/`AP`/`AS`/`AT`/`DB`/`DC`/`DR`/`PB`/`SB`) and a
  nearly identical dialogue text file, but other graphics formats (`.DD9`/`.DDT`, Japanese file names like `SYARYO` =
  vehicles), so comparing the two builds can help decode formats and rules. A Japanese edition is not available.

## Consequences

An edition comparison (EXE diff by function, data files, maps, texts) is part of the reverse-engineering backlog; its
results decide which differences become options.
