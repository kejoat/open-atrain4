# Random map generator (design draft, issue #265)

Status: **draft for the owner**, no code yet. Goal of the issue: generate new maps from parameters (size, terrain,
water share, number and size of towns, materials) in the original map format, using the editor core.

The generator is a **producer of editor documents**: it never writes map bytes itself. It emits editor commands
(the same ones the tools and the journal use), so every generated map is a normal map that passes the validator,
exports to `MAPnn`/`SAVnn`/package like a hand-made one and loads in the original.

## 1. What a generated map must contain

Facts from [`../modding/map-format.md`](../modding/map-format.md), [`map-editor.md`](map-editor.md) 4 and 7, and
[`../modding/map-rules.md`](../modding/map-rules.md).

| Need | Constraint | Layer / rule |
|---|---|---|
| Size | fixed 128 x 128 cells; "size" can only mean the **used region** (island, margin of water), not the grid | maps.md; limits table |
| Heights | one byte per corner (`MH`), 0..63 quarter levels, ground = level 3 = 12; the four corners of a cell differ by at most 4 quarters | `F-TERRAIN-SPREAD` |
| Water | water stack (`DB(3)=0x34`) with all corners below 12; shore stacks come from the catalogue findings (M9.0); water tool sets stack and corners together | map-editor.md 4.1 |
| Cell types | type < 512, at most 511 distinct cell stacks and 1,023 track stacks, DC counts equal the recount | `F-CELLTYPE-RANGE`, `F-CATALOGUE-UNCOUNTED`, `F-DC-MISMATCH` |
| Forests, scatter | ids `0xB8` (forest, growth stage in MR bits 14-15), scatter `0x30..0x32`; picture comes from the coordinates | map-editor.md 4.3 |
| Towns | office towers `0x96..0xA7` plus `MA.DAT` byte (bit 7 town, target and built storeys, within level 15); blocks of town buildings; no `MA` byte without a tower | `F-TOWER-RANGE`, `F-TOWER-STACK`, `B-TOWER-GROWTH`, `B-MA-NO-TOWER` |
| Subsidiaries | at most 512, sorted by category, counts in `AV` | `F-SUBSIDIARY-TABLE` |
| Initial rails, stations | optional; stations 60, bus stops 40, none at x = 0, dense records, station piece at the anchor; junction records for every switch; edge portals only in the edge band | `F-STOP-*`, `F-JUNCTION-*`, `B-PORTAL-EDGE` |
| Vehicles | optional; placed on drivable pieces in order | `F-VEHICLE-*` |
| Scenario | `AV`: name (16 chars), slot 1..10 = scenario profile, zoom 1 or 2, camera | `F-AV-*` |
| Start money, date | **not storable in the original map**; remake-only options in `OPENA4.JSON`/`map.json`, honoured by DOSBox only via the "scenario as save" `SAVnn` export | map-format.md, E6 |
| Land class | recomputed on save of an edited document; nothing to generate | E8 |

Consequences: the generator stays inside 128 x 128, plans against the catalogue budget (511 stacks), keeps
generated content in the **Modern** feature set (section 7) and treats start money and date as remake-only data.

## 2. Techniques (short survey)

- **Heightmap:** fractal value or gradient noise (fBm: several octaves, lacunarity 2, gain 0.5), optionally
  domain-warped for less regular coasts; shaped by a **mask** (radial falloff for an island, a half-plane for a
  coast, a ridge for a valley) so the edge of the map is sea or flat land. Used by OpenTTD's "TerraGenesis", Cities:
  Skylines heightmaps and most roguelike world generators. Fast, deterministic from a seed, tunable by a few scalars.
- **Quantisation for this format:** the game stores quarter levels and allows at most one level (4 quarters)
  between neighbouring corners. Generate a float field, quantise to quarters, then run a **relaxation pass** that
  clamps each corner into the range allowed by its neighbours (the editor's terrain tool already does this
  propagation, `src/editor/src/terrain.cpp`); never write corners directly.
- **Sea level and water share:** pick the sea level as the quantile of the height histogram that gives the wanted
  water share; fill by flood from the map edge so inland basins become lakes only if wanted. Coastline = the
  contour; shore cells get the catalogue's shore stacks.
- **Rivers:** pick sources on high ground, walk downhill (steepest descent over the quantised field, with a small
  random tie-break), carving a 1-2 corner wide channel; stop at sea or lake; fill depressions first (priority-flood)
  so rivers never end in a pit. Carving goes through the water command so the spread rule holds. Bridges are the
  player's job.
- **Forests and scatter:** a second noise field thresholded on flat, non-water cells with a density gradient;
  clustered by multiplying with a low-frequency mask (Poisson-disc is not needed at this scale).
- **Town seeding:** towns need flat land near water or a river, spaced apart. Score every candidate cell
  (flatness, distance to coast or river, distance to existing towns, size of the flat patch), choose by
  weighted random with a minimum distance (best-candidate sampling); grow each town as a blob by repeated random
  expansion along a grid of streets, then raise towers in the centre (larger, taller) and low buildings at the
  edge. Optional **transport-aware seeding** (as in Transport Fever / OpenTTD): connect towns in a minimum
  spanning tree plus a few extra edges, and place the first stations in the largest towns. Towns in A-IV are
  office towers whose storeys grow in the simulation, so a town is a set of towers with target storeys, not a road
  network; that keeps the generator simple.
- **Quality checks:** connectivity (every town reachable over buildable land, otherwise add a land bridge or drop
  the town), flat-land share, town spacing, catalogue budget. A failed check retries with the next sub-seed.

## 3. Inputs

One parameter set, stored as JSON, also written into `OPENA4.JSON` of the result so the map can be regenerated.

| Parameter | Meaning | Default | Range |
|---|---|---|---|
| `seed` | 64-bit integer; empty = random, shown to the player | random | any |
| `region` | landscape preset: `island`, `coast`, `inland`, `archipelago`, `river_valley` | `coast` | enum |
| `extent` | used part of the 128 x 128 grid (the rest is sea or flat edge) | 100 % | 50..100 % |
| `water_share` | share of cells under water | 25 % | 0..70 % |
| `hills` | roughness / height amplitude | medium | flat, gentle, medium, steep |
| `rivers` | number of rivers | 2 | 0..6 |
| `forest_share` | share of land with forest | 10 % | 0..40 % |
| `towns` | number of towns | 6 | 2..16 |
| `town_size` | mix: small, mixed, large (tower count and storeys) | mixed | enum |
| `materials` | factories and material sites (issue text: "materials"): count of each kind | few | none, few, many |
| `start_rails` | pre-built network: none, towns connected, plus stations | none | enum |
| `difficulty` | maps to start money and start date (remake-only fields) | normal | easy, normal, hard |
| `slot` | scenario slot 1..10 for the `AV` profile | 10 | 1..10 |
| `name` | 16 characters | `RANDOM <seed>` | |

`difficulty` is only a convenience bundle: easy = more cash and bigger towns, hard = the opposite. The exact
values are a balancing decision to take after play-testing, not in this draft.

## 4. Pipeline

All stages are pure functions of `(parameters, seed)`; each draws from its **own sub-seed** (`hash(seed, stage)`), so
changing one parameter changes only the stages after it that use it, and adding a stage never reshuffles the others.

1. **Blank document** from the blank template (`write_blank_map`, E4 a): no original byte inside, so the result may
   be shared and packaged.
2. **Heightfield:** noise, region mask, quantise, relax (section 2). Output: a list of `terrain` commands (set
   height per region or per corner batch), never raw bytes.
3. **Sea level, water, rivers:** `water` commands; shore stacks via the catalogue API.
4. **Land cover:** forests and scatter via `set_cell_stack`/`set_crop_stage`.
5. **Towns:** candidate scoring, placement, blocks, towers (`SetTower` with target storeys, protected flag only
   where the building tool would set it), subsidiary entries through `add_subsidiary` semantics.
6. **Materials and factories:** `place_factory`, `set_material_pile` on valid sites (levels whose DB sprite allows it).
7. **Optional network:** towns connected as MST; tracks and stations via the **game's own tools** (`building_place`,
   station build in game-rules mode), so junction records and catalogue rows are created exactly as in play. If a
   step is refused, the generator drops that link instead of forcing it.
8. **Scenario:** name, slot, camera at the largest town, zoom; remake-only start cash and date from `difficulty`.
9. **Validate and fix:** run the validator (game-rules strictness). Errors mean a generator bug: the run fails with the
   rule id and cell (log per ADR 0003), it never emits the map. Warnings are reported; `B-*` warnings are treated as
   bugs in tests.
10. **Save:** the editor's normal save (E8: land class recomputed, DC recounted), written as an editor map with
    provenance `generated`, parameters and seed.

Budget guard: before step 4 the generator counts distinct stacks and caps variety (for example a limited set of
forest and scatter variants) so the 511-stack limit cannot be hit.

## 5. Same path as every other map

- The generator lives in a library `mapgen` that depends on `editor` (documents, commands, validator, export) and on
  `core`; it does **not** link `sim` internals beyond what the editor already exposes.
- It builds a `Document`, calls `Document::execute` for each command (so the journal of the generated map is a
  complete, replayable script) and ends with the editor's save. The CLI's `map edit --script` already runs such a
  journal, so a generated map is also reproducible as a script.
- Output is an editor map folder (13 files + `OPENA4.JSON` with a `map` object, `profile`, `remake_only`,
  `provenance: generated`). Export to `MAPnn` for DOSBox, scenario save `SAVnn` (for start cash and date) and mod
  package use the existing `map export` / `map dosbox` code unchanged. A generated map has no original bytes, so
  packaging is allowed (E5 does not apply).
- The only generator-specific validation is **extra, in tests**: determinism and quality metrics (section 8). The
  rules themselves stay in `validator.cpp` and the generated table in `map-rules.md`.

## 6. Where it lives

1. **Editor, "New map" dialog** (primary): next to "blank" and "copy of original" a third choice "Generate". Parameter
   form, a small **preview** (minimap-style render at 1 cell = 2 pixels from the heightfield and water only, fast,
   no game art needed), seed field with a dice button, "Generate" replaces the document; the result is a normal,
   fully undoable document (the generation is one undo step) the player can keep editing.
2. **Game menu, "Random map"** (Modern): same dialog, then "Play": generates into the per-user editor map folder,
   exports into a free scenario slot of the remake's own map list and starts it. Needs no DOSBox and no slot limit
   because the remake lists maps from folders.
3. **CLI:** `openA4-cli map generate --params <file|inline> --seed N --out <folder> [--slot N] [--export map|save|package]`
   for scripts, CI and modders. Exit codes as in `map edit`; `--verbose` logs stage timings and metrics.

The three entry points share one function `generate(params) -> Document`; the UI only collects parameters.

## 7. Modern-only policy

- **Classic mode stays untouched**: the original ten map slots and the original scenario profiles keep working with
  original data only. A generated map never replaces or edits a slot of the player's original folders.
- The feature is **Modern**: the menu entry is hidden in Classic; the editor dialog is available because the editor is
  Modern. A generated map that fits the original's format (it always does by construction) *can* be exported to a
  `MAPnn` for DOSBox, flagged by the editor's usual "start cash and date are ignored" notice.
- Features beyond the original's limits (unlimited catalogue, extra buses, larger town counts than 512 subsidiaries)
  are **not used** by the generator in v1, so every output stays original-compatible and `R-UNLIMITED-CATALOGUE` /
  `R-EXTRA-BUSES` never fire.
- No new art: only the player's own sprite ids, no game data in the repository (ground rule 1). Generator tests use
  the blank template and synthetic expectations, not original maps.

## 8. Determinism and tests

- **Determinism:** same release + same parameters + same seed gives the **identical 13 files** on every platform.
  Rules: own PRNG (`splitmix64`/`xoshiro256**`, not `std::mt19937` distributions, whose output differs between
  standard libraries), integer or carefully ordered float math (noise in fixed point or with `-ffp-contract=off`
  and no `fast-math`), no unordered containers in the output path, sub-seed per stage. The generator version is part
  of the stored parameters; a change that alters output bumps it, old maps keep their files.
- **Golden tests:** for a fixed set (for example 6 seeds x 3 regions) the SHA-256 of each of the 13 files is stored in
  the tests; changes are intentional and reviewed. Cross-platform CI (Windows and Linux) compares them.
- **Validator test:** for 200+ random seeds and all presets (nightly, smaller set per push) `validate` reports no
  error and no `B-*` warning; the existing "random-edit" style of test is the model.
- **Metric tests:** water share within +-3 points of the request, every town on flat land, towns at least N cells
  apart, every town connected (if requested), catalogue use below 90 % of 511, run time below a budget (target
  under 2 s).
- **Round trips:** generate -> save -> open -> validate; generate -> `map export` -> `map validate`; generate ->
  `map dosbox` -> original loads it (DOSBox check by an independent test agent, rule 13).
- **Failure injection:** a deliberately tiny stack budget must produce a clean refusal message, not a corrupt map.

## 9. Step plan (small issues, each one agent-sized)

| # | Issue (proposed title) | Depends on | Result |
|---|---|---|---|
| G1 | `mapgen` library skeleton: parameters struct + JSON, PRNG, sub-seeds, CLI `map generate` writing a blank map | editor | determinism harness, golden test scaffold |
| G2 | Heightfield: noise, region masks, quantise and relax, via `terrain` commands | G1 | hills, island/coast presets; validator green |
| G3 | Sea level, water share, shore stacks, lakes | G2 | water share test |
| G4 | Rivers (priority-flood + descent carving) | G3 | rivers test |
| G5 | Forests and scatter, catalogue budget guard | G3 | forest share, stack budget |
| G6 | Town placement scoring + towers + subsidiary entries | G3 | towns, spacing and flatness tests |
| G7 | Factories and material sites | G6 | materials parameter |
| G8 | Scenario fields, `difficulty` -> start cash and date (remake-only), preview thumbnail | G6 | scenario and export check |
| G9 | Editor "New map > Generate" dialog with preview and one-step undo | G2..G8 | UI, German and English texts |
| G10 | Game menu "Random map" (Modern) and map list entry | G9 | play without DOSBox |
| G11 | Optional start network (MST rails and first stations through the game's tools) | G6, transport tools | `start_rails` |
| G12 | Test agent pass (rule 13): plausibility, DOSBox acceptance, 640x480 and widescreen, player-view notes | all | findings as issues |
| G13 | Docs: `docs/modding/random-maps.md` (player guide EN/DE), wiki notes | G9 | documentation |

G1-G6 already give a playable result; G7+ are refinements and can be reordered by priority.

## Open questions for the owner

1. **Reproducible seeds across releases.** Should a seed keep producing the *same* map in later releases (we freeze
   each generator version and keep old ones, more code) or only within one release? Recommendation: only within a
   release; maps are saved as files anyway, and the version stored in the parameters tells which release made them.
2. **Start money and date.** The original cannot store them in a map. Should the generator always also offer the
   `SAVnn` scenario export, or is remake-only `map.json` enough? Recommendation: remake-only by default, plus the
   `SAVnn` export button (E6 c), as for hand-made maps.
3. **Pre-built network.** Should random maps start empty (player builds everything, like the shipped maps' spirit)
   or optionally with towns connected? Recommendation: empty by default; the optional network is the last step (G11)
   and can be dropped if it proves fragile.
4. **Menu placement.** Is "Random map" in the Modern game menu wanted in 1.1 or only the editor dialog and CLI first?
   Recommendation: editor and CLI first (G1-G9), the game menu entry (G10) right after, since it is a thin layer.
5. **Slot handling for DOSBox export.** The original has only 10 slots and the slot is the scenario profile. Should a
   generated map take the next free slot automatically? Recommendation: never overwrite automatically; the export
   asks for the slot and refuses occupied original slots, as `map dosbox` does today.
