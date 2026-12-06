# Map format notes for map makers

What a map is, what the original game accepts, and what only OpenA4 can do. You do not need this to use the editor
([`map-editor.md`](map-editor.md)); it explains *why* the editor refuses things. The full specification is
[`../spec/formats/maps.md`](../spec/formats/maps.md) and [`../spec/formats/saves.md`](../spec/formats/saves.md).

## A map is a folder of 13 files

The folder is called `MAPnn` (`nn` = 01 to 10). The files are raw memory images with fixed sizes; the game loads them
without a header or checksum, so a wrong size or value is not reported but misreads memory.

| File | Bytes | Content |
|---|---|---|
| `MB.DAT`, `MR.DAT` | 16,384 / 32,768 | per cell: type (low byte) and track entry plus type bits |
| `MH.DAT` | 16,384 | height of every corner point |
| `MA.DAT` | 16,384 | per cell: building and tower growth state |
| `DB.DAT`, `DC.DAT` | 8,192 / 3,072 | catalogue of cell stacks (512 rows of 16 pictures) and how often each is used |
| `DR.DAT` | 12,288 | catalogue of track stacks (1,024 rows of 12 levels) |
| `AP.DAT`, `PB.DAT` | 700 / 3,450 | route choices at rail switches (100) and road junctions (150) |
| `AS.DAT`, `SB.DAT` | 3,600 / 2,080 | railway stations (60) and bus stops (40) |
| `AT.DAT` | 3,328 | vehicles (52 slots) |
| `AV.DAT` | 7,168 | scenario values: name, scenario number, camera and zoom, loans, economy, subsidiaries |

The map is 128 x 128 cells. Ground is level 3; levels 0 to 2 are underground; heights go in quarter levels from 0
to 63. Cells are drawn as isometric diamonds, so a cell's four corners must not differ by more than one level.

## What the scenario number does

`AV` holds the scenario number 1 to 10, which is also the slot `MAPnn`. At a new game the original overwrites date,
cash and some tables with its own values and applies the **scenario profile** of that number (outside A-IV shareholder,
A-IV share count, volume divisor, news). So:

- A map cannot carry its own start cash or date in the original: use the scenario save (`SAVnn`) export for that.
- A map copied into another slot gets that slot's profile.
- Description text and goals do not exist in the original; a map is won at 19 billion DM, lost at cash 0, year 1000
  or a takeover.

## The three kinds of rules

| Tier | Meaning | Reported as |
|---|---|---|
| **Format** (`F-`) | The original loads the map and its code works on it. Breaking a rule means stale buffers, reads outside tables or a damaged catalogue (for example R6003 for a zero zoom). | error, export refused |
| **Buildable** (`B-`) | A player could not build it with the game's tools; the shipped maps break some of these on purpose (portals, finished towns). | warning |
| **Remake-only** (`R-`) | Data DOSBox ignores. | info |

The list of rules, generated from the program: [`map-rules.md`](map-rules.md). A test in the build keeps that page
identical to the program's list, so it is always current. To regenerate it after changing the rules:
`openA4-cli map rules` and paste the table between the markers.

## The catalogue

Every cell points to one *stack* of up to 16 pictures (`DB`), every track cell to one stack of 12 levels (`DR`).
Stacks are shared, and `DC` counts how many cells use each. The game's setter reuses an equal stack, else takes the
lowest free row. Consequences the editor handles for you:

- at most 511 different cell stacks (row 0 is the empty row) and 1,023 track stacks;
- a stack that cells still use must have a count above 0, or the next paint may overwrite it;
- counts are recounted when an edited map is saved (unchanged original maps keep theirs byte for byte).

Unlimited catalogue (OpenA4 only, roadmap M9.16, option `tweak.unlimited_catalogue`, off by default): the catalogue
may grow past 511 stacks. A map that needs more keeps the original's files for what fits and stores the rest in the
`"catalogue"` object of `OPENA4.JSON` (layout: [`spec/formats/saves.md`](../spec/formats/saves.md) 13); it is marked
remake-only, `AV.DAT` word 0 is written as 0 (the original lists an empty slot), the exports and the DOSBox copy refuse
it, and the validator reports `R-UNLIMITED-CATALOGUE`. A map that fits 511 stacks is saved in the original's format.

## Remake-only extras (`OPENA4.JSON`, `map.json`)

Besides the 13 files an editor map folder has `OPENA4.JSON` (where the map came from: blank template, original map
with its hash, or cleared copy; this decides whether it may be packaged). A package map also has `map.json` (name,
description in German and English, scenario slot, `remake_only`). Start cash and start date are remake-only options in
that file; DOSBox ignores them (see the scenario save export in the editor guide).

## Copyright

A map folder made on top of an original map contains the game's data and stays on your PC. Mod packages are compared
against the sizes and hashes of every known original edition and refused when a file matches. Original maps are never
written by the editor; "Save as" always makes a new folder.
