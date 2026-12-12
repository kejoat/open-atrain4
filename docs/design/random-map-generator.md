# Random map generator (design draft, issue #265)

Status: **implemented** (G1 to G9 done, G10 documentation and test pass; generator version 7), see "Final state" at the
end. The text up to the owner decisions is the original design draft. Goal of the issue: generate new maps from parameters (size, terrain,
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
| `city_size` | main city area: small, medium, large (#449; plateau 14 / 28 / 40 % of the box, capped to fit) | medium | enum |
| `opt_towns` | option check box: towns or villages | on | bool |
| `opt_vegetation` | option check box: vegetation (forest, fields) | on | bool |
| `opt_network` | option check box: transport network (towns connected, first stations) | off | bool |

With all three boxes off the result is the **empty map** (terrain and water only); that is the base of every generated map. Factories and material sites are not generated in v1.
| `difficulty` | maps to start money and start date (remake-only fields) | normal | easy, normal, hard |
| `slot` | scenario slot 1..10 for the `AV` profile (decided at export time, see 6) | 10 | 1..10 |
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
4. **Land cover** (only with `opt_vegetation`): forests and scatter via `set_cell_stack`/`set_crop_stage`.
5. **Towns** (only with `opt_towns`): candidate scoring, placement, blocks, towers (`SetTower` with target storeys, protected flag only
   where the building tool would set it), subsidiary entries through `add_subsidiary` semantics; small sizes give villages.
6. **Network** (only with `opt_network`, after towns): towns connected as MST; tracks and stations via the **game's own tools**
   (`building_place`, station build in game-rules mode), so junction records and catalogue rows are created exactly as in
   play. If a step is refused, the generator drops that link instead of forcing it.
7. **Vegetation** is stage 4 and runs only with `opt_vegetation`; stage order is heights, water, vegetation, towns, network.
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

## 6. Where it lives (owner decision 4 and 5)

There is **no separate "Random map" entry in the game menu**. The flow is: generate (or build) the map in the editor,
save it, then start it in the game.

1. **Editor, "New map" dialog:** next to "blank" and "copy of original" a third choice "Generate". Parameter form with the
   four check boxes (empty map, towns or villages, vegetation, transport network), a small **preview** (1 cell = 2 pixels,
   heightfield and water only, no game art), seed field with a dice button; "Generate" replaces the document as one
   undo step and the player keeps editing as usual. The player saves it as a normal editor map.
2. **Game, "New game" > "Own maps":** the New game window lists a second list "Own maps" with the maps the editor saved
   in the per-user folder. Today (checked in `src/app`) the window lists only the data folder's maps and mod maps, so
   this list is a step of its own (G8, #416). Starting from it needs no DOSBox.
3. **DOSBox export:** the original's New game map dialog can switch to drive **C:**, which has its own `MAP01` to `MAP10`
   slots, so the CD maps stay untouched and up to 10 own maps fit. The slot number decides the scenario profile. The
   export asks for the slot and never overwrites without asking; wording as in
   [`map-editor.md`](map-editor.md) 5 ("Copy to DOSBox ..." and slots). The optional "scenario as save" `SAVnn` button
   carries start cash and date. Remake-only is the default; DOSBox export is optional.
4. **CLI:** `openA4-cli map generate --params <file|inline> --seed N --out <folder> [--slot N] [--export map|save|package]`
   stays, for scripts, CI and modders.

All entry points share one function `generate(params) -> Document`; the UI only collects parameters.

## 7. Modern-only policy

- **Classic mode stays untouched**: the original ten map slots and the original scenario profiles keep working with
  original data only. A generated map never replaces or edits a slot of the player's original folders.
- The feature is **Modern**: the editor dialog and the "Own maps" list are Modern. A generated map that fits the original's format (it always does by construction) *can* be exported to a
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
  and no `fast-math`), no unordered containers in the output path, sub-seed per stage. Seeds are reproducible **only within one release** (owner decision 1): no frozen old generator versions. The generator version is part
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

## 9. Step plan (small issues, each one agent-sized; milestone 1.1)

| # | Issue | Depends on | Result |
|---|---|---|---|
| G1 | [#409](https://github.com/kejoat/open-atrain4/issues/409) `mapgen` skeleton: parameters + JSON, PRNG, sub-seeds, CLI `map generate` (blank map) | editor | determinism harness, golden test scaffold |
| G2 | [#410](https://github.com/kejoat/open-atrain4/issues/410) Heightfield, water, shores, lakes, rivers: the empty map | G1 | empty-map option, water share and rivers tests |
| G3 | [#411](https://github.com/kejoat/open-atrain4/issues/411) Vegetation option, catalogue budget guard | G2 | forest share, stack budget |
| G4 | [#412](https://github.com/kejoat/open-atrain4/issues/412) Towns or villages option | G2 | spacing and flatness tests |
| G5 | [#413](https://github.com/kejoat/open-atrain4/issues/413) Transport network option | G4, transport tools | connected towns, first stations |
| G6 | [#414](https://github.com/kejoat/open-atrain4/issues/414) Scenario fields, seed, preview thumbnail | G4 | scenario and export check |
| G7 | [#415](https://github.com/kejoat/open-atrain4/issues/415) Editor "New map > Generate" dialog with check boxes | G2..G6 | UI, DE/EN texts |
| G8 | [#416](https://github.com/kejoat/open-atrain4/issues/416) "Own maps" list in the New game window | editor save | play saved maps without DOSBox |
| G9 | [#417](https://github.com/kejoat/open-atrain4/issues/417) DOSBox export to drive C slot with prompt, SAVnn button | G6 | own maps in the original |
| G10 | [#418](https://github.com/kejoat/open-atrain4/issues/418) Test pass (rule 13) and player guide `docs/modding/random-maps.md` | all | findings, docs |

G1 and G2 already give a usable empty map; G3 to G5 are independent options after it and can be reordered by priority.

## Owner decisions (2026-12-09)

1. **Seeds** are reproducible only within one release.
2. **Remake-only map by default**, plus the optional `SAVnn` "scenario as save" export button for DOSBox, as for
   hand-made maps.
3. **Generation options**, each a check box: empty map (terrain and water only), towns or villages, vegetation
   (forest, fields), transport network.
4. **No "random map" menu entry.** Generate or build in the editor's New map dialog, save, then "New game" offers the
   list "Own maps" (G8). CLI `map generate` stays.
5. **DOSBox export** goes to a slot of drive C: (`MAP01` to `MAP10`, CD maps untouched); the slot decides the scenario
   profile; the export asks for the slot and never overwrites without asking.

## G2 implementation notes (#410, generator version 2)

- **Heightfield** (`src/mapgen/src/heightfield.cpp`): integer value noise (4 octaves, gain 1/4, domain warp) mixed with a
  region mask (island, coast half-plane, inland, archipelago, river valley), edge falloff to sea at the used box
  (`extent`), sea level found by bisection so that the share of water cells inside the box is within 3 points of
  `water_share` (rivers included). Land rises in quarter levels from the ground (12): the lowest quarter of the land
  above the sea is the plain, hills reach 3 / 7 / 12 levels (gentle / medium / steep). Water is 8, 4 or 0 quarters
  (shallow to deep). A relaxation pass keeps every cell within 4 quarters without turning land into water.
- **Rivers:** cheapest path from higher land to the nearest water (uphill costs, jitter for bends), carved 3 points
  wide at height 8; with `water_share` 0 there is no mouth, so no rivers. Lakes are the basins below sea level.
- **Applied through commands:** corner heights as `terrain set` (greedy discs of equal height, then single points),
  open water as `terrain water` discs, then `set_cell_sprite` for the stacks, all in one bulk transaction
  (`Document::begin_bulk`: image and hash are refreshed once at the commit; 4 s in a debug build).
- **Stacks as in the shipped maps** (measured on an original map, no game data stored): a slope has soil `0x36` on
  levels 0..2 and nothing above (the game draws slopes from the heights; the editor tool's soil on the ground level
  renders black in the map view); a flat raised cell has soil up to its level and `0x00` on it; a water cell has `0x34`
  on level 3 and soil only on as many underground levels as its lowest corner has levels (8..11: two, 4..7: one,
  0..3: none); **shore cells** (some corners on land, lowest corner below the ground) carry the water sprite too.
  Water share counts these shore cells, like the original's picture.
- **Provenance** `generated` (`Origin::generated`): shareable like blank, written to OPENA4.JSON, survives save/open.
- **Vegetation (G3, version 4):** stage `vegetation` runs only with `opt_vegetation`, on flat open land inside the used
  box (the ground tool's rule: never slopes, water, tracks or buildings; every surface goes through the editor's
  `surface_commands`). Forest: the highest values of a clustering noise (period 14 cells), as many cells as `forest_share`
  % of the land (at most 85 % of the flat land); growth stage from the rank inside the forest (tall inside, young at the
  edge, a quarter of the cells one stage off). Fields: patches of a second noise (period 9) on about 9 % of the remaining
  flat land. Scatter ids `0x30..0x32` are not placed (their meaning is unclear: `0x30` is also the passage track sprite).
  Budget guard: a surface on a level not used yet adds a catalogue row; no new (surface, level) combination is started once
  440 rows are in use, such cells stay open land. Version history: 2 heightfield, 3 smoother hills and meandering rivers,
  4 vegetation.
- **Options:** with all three options off the result is the empty map; G3..G5 add stages after the water stage, so
  until they exist every option set gives the same terrain.
- `state_hash()` still covers only the 13 game files (it drives dirty detection and caches); the golden tests hash
  the files and the stored parameters differ per run anyway.

## G5 implementation notes (#413, generator version 6)

- Stage `network` (`src/mapgen/src/network.cpp`) runs after towns, only with `opt_network` and at least two towns. It
  works through the game's own tools: `track_drag_command` (rail and road), `auto_station_command` (stations, bus
  stops), executed as sim commands in free mode, one transaction per link (a refused link is rolled back).
- **Roads:** Kruskal over the town pairs by distance; each pair of different components gets an A* route (road: odd
  directions, 90 degree corners; cost for fields and houses, forest and slopes excluded) from the nearest road cell of
  one component (or a free cell near the town centre) to a straight road cell of the other, so side roads join as T
  junctions the game creates itself. The route is cut into straight drags; the game combines the pieces at the turns.
- **Rail:** one starting line from the best connected town to its nearest neighbour on the same road tree, rail
  headings with 45 degree turns, on cells the roads left free; a station at both ends (large type for cities), a bus
  stop in every connected town.
- **Checks:** a start/refused cell is avoided and the route retried (6 attempts, 3 end cells); after the drags the pieces
  are checked for drivability (each step's two pieces have the facing side, via `route_next`); a link that still fails
  is dropped and logged (`links_dropped`). Catalogue budget: 500 DB / 1000 DR rows.
- **Forest, water (v9, #430):** forest on a route is cleared with the ground tool inside the link's transaction. The
  A* also has a bridge step for roads at ground level 3 (heading along an axis, water within reach): four flat cells
  take the slope tool's ramp, an elevated road (road tool at level 4) crosses the shore slopes, the road-bridge drag
  spans the water (up to 40 cells), then elevated road and a ramp down on four flat cells of the far shore. Every part
  is a sim command; a refused bridge rolls the link back. Measured over 5 regions x 3 seeds (8 towns, medium hills,
  3 rivers, 15 % forest): connected towns 58 -> 104 of 120.
- **Rail bridges, gentle slopes (v11, #451):** the bridge step is the same for rail: slope tool (rail variant), rail
  tool at level 4 over the shore, rail-bridge drag over the water, ramp down; same limits (axis headings, 40 water
  cells, 12 elevated land cells per shore, ground level 3), rollback on refusal. When a route finds no flat way, a
  second A* may cross land cells whose lowest corner is at the normal level or one below (cost +30 per cell); the build
  levels them with the terrain tool (`level` to 12 on the four corners, neighbours follow within the spread rule, a
  refusal such as an occupied neighbour rolls the link back) and puts open ground on them. Measured over 5 regions x 3
  seeds (8 towns, medium hills, 3 rivers, 15 % forest): connected towns 88 -> 106 of 120, archipelago 9 -> 19 of 24
  (measured at 20 % water; the preset needs its 55 % water share to be islands). The terrain tool leaves soil on the
  slopes it creates, which renders black; after a levelled link `repair_black_cells` puts every stack right again
  (slopes carry nothing on level 3 and above), and `black_cell` is checked on every map of the connection-share test.
- **Limits:** lines run on the towns' ground level; terraces above level 3 are not crossed (no tunnels), and a link
  between towns on different levels is not built. Monorail is never built. No vehicles.
  Needs the game's transport tables: with empty tables nothing is built; tests use the synthetic tables of
  `tests/sim/build_test_util.hpp`, the renders in the issue use the real EXE.

## Final state (G10, #418)

| Step | State |
|---|---|
| G1 to G4 (skeleton, empty map, vegetation, towns) | done, merged |
| G5 transport network (#413) | done: roads between towns, one rail line with two stations, bus stops; needs the game's tables (`--exe`) |
| G6 scenario fields, camera, preview (#414) | done: name, slot, difficulty bundle, start camera on a town, `THUMB.PNG` |
| G7 editor dialog (#415) | done: File > Generate map ..., preview, busy spinner, clean undo history |
| G8 Own maps list (#416) | done separately (New game > OWN MAPS) |
| G9 DOSBox export (#417) | done: slot table, backup, `SAVnn`; CLI `map generate --drive-c` |
| G10 test pass and docs (#418) | docs written (wiki "Generate a random map" EN/DE, `docs/modding/random-maps.md` + `.de.md`); the independent test pass follows |

Differences from the draft: the dialog is File > Generate map ... (there is no "New map" dialog with a third choice);
`opt_network` is off by default; start cash and date come from `difficulty` into `map.remake_only`; scatter ids
`0x30..0x32` are not placed; the generator needs no `--exe` except for the network.

### Known limits

- Terrain and forest character differ from the shipped maps: #426.
- Towns: one or two large dense cities (towers among blocks, business buildings, parks, a few protected towers, a plaza for stations) among medium towns and villages (#429). The shipped maps' cities are still larger and have a road pattern.
- The network crosses water by road and rail bridges, clears forest (#430) and levels gentle slopes (#451), but not
  hills above level 3 (no tunnels), so towns behind steep hills or on far-apart islands can stay unconnected.
- The Own maps list shows `THUMB.PNG` as a 16 x 16 picture left of each name (#431); the editor writes it on every Save as / Save. Hovering a row shows the picture at 128 x 128 left of the list with the name, start money and start date (#434).
- No vehicles, factories or material sites; the start camera assumes the Classic 448 x 432 view.
- Seeds are reproducible only within one release (owner decision 1).
