# Map editor (design proposal, M9)

Status: **proposal, 2026-12-05**. Owner decisions are collected in section 10 (E1–E10); once taken they become an
ADR and this page is updated. Work packages: [`../roadmap/m9.md`](../roadmap/m9.md).

Binding inputs: [`../plan.md`](../plan.md) 2 and 5b (editor = mode of the game executable, edits through commands,
saves original-format map folders that load in the original), ADR 0003 (logging, crash reports), 0006 (original
files + `OPENA4.JSON` sidecar), 0008 (mod packages), 0009 (vanilla bit-exact, clean room, no game data in the repo),
0012 (de/en, per-user data folder), 0015 (SDL_Renderer + Dear ImGui backends; ImGui only for tools and the editor).
Format and rule sources: [`../spec/formats/maps.md`](../spec/formats/maps.md),
[`../spec/formats/saves.md`](../spec/formats/saves.md), [`../spec/transport.md`](../spec/transport.md),
[`../spec/city-and-market.md`](../spec/city-and-market.md), [`../spec/manual-rules.md`](../spec/manual-rules.md),
[`mod-api.md`](mod-api.md) section 7 (maps as data mods).

## 1. Goals and non-goals

Goals:

1. **An editor map plays in the remake and in DOSBox** (plan.md M9). Everything the editor writes is a byte-valid
   `MAPnn` folder of the original: 13 raw files, exact sizes, values in the ranges the original's code handles.
2. **The editor changes the map with the game's own rules.** Track, road, station, vehicle and catalogue changes go
   through the same `sim` functions the game's tools use (catalogue setters `1f6e:00aa` / `1f6e:037e`, construction
   commands of M9.1), so the editor cannot create a state the game's code would not understand.
3. **Undo/redo for every change**, including the hidden side effects (DC counts, catalogue rows, AP/PB shifts).
4. **Validator** that answers "will this load and run in the original?" before saving or packaging, and tells what
   is wrong, where (cell, level, record) and which spec rule it breaks.
5. **Sharing without game data:** maps made from the blank template can be packaged as data mods (mod-api.md 7);
   maps derived from the original maps stay local (E5).

Non-goals for M9: new sprites or buildings (art replacement is a mod matter, mod-api.md D6), map sizes other than
128 × 128, scenario goals or triggers beyond the original's (Lua mods, M8), random map generation (later, optional),
editing a running game ("sandbox mode", later), multiplayer editing.

## 2. How comparable projects do it

| Project | What it offers | What we take |
|---|---|---|
| **OpenTTD scenario editor** | separate editor mode on the game's renderer; landscaping toolbar (raise, lower, level, clear, buy land, trees, signs), random or manual towns and industries, roads and waterways; **no railways or airports** because the editor has no company; a "generate map" step for size and climate; scenario start year as a setting | editor as a mode of the game; landscaping tools with the "base grows with the peak" propagation; scenario settings as a separate panel. Unlike OpenTTD we allow rails, stations and vehicles because the A IV map format stores them and the original maps contain them |
| **OpenRCT2 scenario editor** | a **staged workflow**: object selection → landscape editor → inventions → options → objective → save; the object selection decides which objects the park may contain (capacity) | the **catalogue manager** plays the role of object selection: the map's DB/DR catalogue has fixed capacity (512 / 1024 stacks) and the player should see and manage it; a final "save" step that runs the validator first |
| **Tiled** | layers, stamp brush, tile palette, custom properties, an undo stack built on Qt's `QUndoStack` | palette of cell stacks, stamps, a property inspector; Qt's undo model: commands with an id and `mergeWith()` for compression, macros (`beginMacro`/`endMacro`) for grouped edits |
| **General undo practice** (Qt undo framework, command pattern literature) | command objects with do/undo; merge consecutive small commands (typing, drags); store minimal state, not whole snapshots | brush strokes and drags are one **transaction** = one undo step; undo data is a minimal byte diff (section 6) |

Sources: section 11.

## 3. Architecture

```mermaid
flowchart TB
  App["app (openA4): title menu / --editor; ImGui panels, input, overlays"]
  Editor["editor (new library, no SDL/ImGui): Document, commands, transactions, undo, journal, validator, exporters"]
  Render["render: MapRenderer, camera, satellite; + pick_cell() (pure)"]
  Sim["sim: MapLayers + catalogue setters, transport Network, city tables, construction commands (free flag)"]
  Save["save: SaveSet, AV codec, sidecar, new game"]
  Content["content: VFS, map packages (M8)"]
  World["world: MapData, exe tables"]
  Cli["cli: map new / validate / export / pack / rules"]
  App --> Editor & Render
  Cli --> Editor
  Editor --> Sim & Save & Content & World
  Render --> World
```

- **`editor`** is a library like `sim`: no SDL, no ImGui, fully testable headless. It links `sim`, `save`, `world`,
  `content`, `core`; never `render`, `ui` or `platform`. The ImGui panels live in `app` (or a small `editor_ui`
  library if `app` grows too large); `openA4-cli` uses the same library for validate/export.
- **`Document`** = the editable state, the single source of truth while editing:
  `sim::transport::Network` (MapLayers MB/MR/MH/MA/DB/DR/DC, vehicles AT, stations AS, stops SB, AP, PB),
  the `save::AvImage` (scenario fields, subsidiaries, loans, stock records), the city tables the validator needs
  (rebuilt, not stored), the map metadata (`map.json` content, section 5.3) and the **provenance** (blank template,
  original map with its hash, imported package).
- **Rendering:** after each command the document produces a `world::MapData` from the changed buffers
  (`MapData::from_files`, ~124 KB copy) and the existing `MapRenderer` draws it, so the editor shows exactly what the
  game shows (pixel-identical with overlays off). Overlays (cursor cell, brush footprint, grid, validation markers,
  height numbers, landclass or catalogue heat maps) are drawn with the ImGui draw list on top, never into the 8-bit
  framebuffer.
- **Picking** `render::pick_cell(viewport, map, screen point, working level)`: inverse of the projection of
  maps.md ("The isometric view": `X = (x − vx)·32 + (y & 1)·16 + ox − 16`, `Y = (y − vy − 1)·8 + oy`, level L drawn
  16·L pixels higher); candidates are tested front to back against the cell's terrain diamond at its corner heights
  (maps.md "Corner heights"); with a working level set (underground or elevated building) the diamond at that level
  is used. In the 180° view the result is mirrored back to map coordinates (maps.md "180° view"). Pure function,
  unit-tested.
- **Shared rules:** the editor never writes MB/MR/DB/DR/DC directly. Cell-type changes use the `1f6e:00aa` setter
  (today `city::detail::set_sprite`, to be promoted to a public `sim` API), track changes use
  `MapLayers::set_track_sprite` (`1f6e:037e`, transport.md 3.6a), construction uses the M9.1 commands with the
  *free* flag (no `cash_check_afford`, no booking, no RNG mix counter increment, transport.md 9). Only editor-only
  operations (heights, raw AV fields, expert sprite edits) are implemented in `editor`, each with its validator rule.
- **Logging (ADR 0003):** modules `editor`, `editor.cmd`, `editor.validate`, `editor.io`; every command logs at
  DEBUG with its parameters and at WARN/ERROR with cell, level, record and values when refused; `LOG_SCOPE` around
  every command and validator run; the crash report adds the current tool, document provenance and the last 20
  journal entries.

## 4. Validity rules per object type

Tiers: **F** = format (the original loads it and its code works on it; breaking it means stale buffers, reads outside
tables or corrupted catalogues), **B** = buildable (a player could have built it with the game's tools; the shipped
maps break some of these on purpose, e.g. portals and pre-built towns), **R** = remake-only data (ignored by DOSBox,
shown as information). The validator reports F as error, B as warning (E3), R as info.

### 4.1 Terrain (`MH.DAT`; maps.md "Heights", "Corner heights", "Terrain")

- F: one byte per corner point, `y × 128 + x`; bits 0–5 = height in quarter levels 0…63 (level = bits 2–5, level 3 =
  normal ground = value 12, levels 0–2 underground); bits 6–7 = per-cell value (water/animation frame, slope sub-step
  of slope track pieces, road check transport.md 3.6).
- F: per cell the four corners (own point, right neighbour, and the top/bottom points at `x + (y & 1)`, y ∓ 1) must
  differ by at most 4 quarters (one level); otherwise the original draws **no terrain** for the cell
  (maps.md Terrain step 2). Raising a point therefore propagates to the neighbours until every affected cell is
  within the spread (OpenTTD-style "the base grows with the peak").
- B: cells with track, stations, buildings or towers keep their heights (cell_free, transport.md 3.8.2: a corner above
  4·L makes a cell unbuildable); terrain tools refuse such cells unless they are cleared first. Slope pieces need MH
  bits 6–7 = sub-step 0…3 along their 4 cells (transport.md 3.8.3); terrain tools keep bits 6–7.
- Water: cells whose type has `DB(3) = 0x34` with all corners below 12 are drawn as water by the sprite, not the
  terrain (maps.md Terrain step 1); ids 0x70–0x77 take their frame from MH bits 6–7. The water tool sets both the
  cell type (from the catalogue) and the corner heights; exact stacks of shore cells are taken from M9.0 findings.
- Implemented in M9.4 (`src/editor/terrain.*`, command `terrain`): the brush points are pinned (shifted, set, or
  clamped mid-range of their neighbours for smooth) and every other corner point is clamped into
  [max(d − 4·dist), min(d + 4·dist)] over the pinned points, the smallest change that keeps the spread; cells count as
  occupied when they have a DR sprite, an MA byte or a DB sprite other than ground 0–6, scatter 0x30–0x32, water
  0x34/0x35/0x70–0x77, soil 0x36 or the buildable ids 0xB3/0xBC/0xBD. Water sets DB(3) = 0x34 and the corners to the
  water height (< 12); shore stacks stay open (M9.0).

### 4.2 Cell types and the DB catalogue (`MB`, `MR` bits 12–13, `DB`, `DC`; maps.md, saves.md 8)

- F: cell type = `MB + ((MR >> 12) & 3) << 8` must be **< 512** (DB has 512 rows; 512…1023 would read past `DB.DAT`
  into `DC` in the original's memory). MR bit 13 is therefore always 0.
- F: a row is a stack of 16 sprite ids (`0xFF` = nothing). Rows are shared: the setter reuses the lowest row with the
  same 16 sprites, else the lowest free row (count 0, never row 0), then adjusts DC. A row with count 0 that a cell
  still uses is corruption (the next setter call may overwrite it). **DC must equal the recount** (E7).
- F: cell type 0 draws no sprites and no terrain part in some branches (maps.md per-cell procedure: "cell type ≠ 0");
  the editor never paints type 0 (it is the "void" row).
- F: catalogue capacity: at most 511 distinct non-void stacks in use. A paint that would need a 512th refuses with
  a message (counts shown in the catalogue panel).
- B: sprite ids that are empty in the sprite sheets (e.g. 0x96–0xA7 outside the tower rule, maps.md) draw nothing;
  allowed only in expert mode.

### 4.3 Ground variants and buildings (maps.md "Sprite selection", city-and-market.md 1.5, 3.2)

- Scatter ids 0x30–0x32 and mode-1 ids (0xB3, 0xB8, 0xBC, 0xBD) choose their picture from the coordinates: placing
  the id is enough. Forests (0xB8) keep their growth stage in MR bits 14–15 (0…3, city-and-market.md 1.7); scatter kind 6
  reads the same bits.
- Multi-cell buildings (mode-2 ids 0xAA–0xAC, 0xAE, 0xAF, 0xB2, 0xBE, 0xBF) take the piece from
  `(x, y − 2·level)` modulo the footprint w × h (`DS:0x3714`). B: the editor places the **whole footprint** aligned to
  the pattern; a partial footprint is a warning (it draws, but the turnover check `152e:2b36` fails, so the building
  earns nothing as a subsidiary, city-and-market.md 3.2).
- Factories 0x38/0x3B, subsidiary buildings (categories of city-and-market.md 3.2): F for the subsidiary table in AV
  (512 entries **sorted by category**, counts per category at AV `0x0E14`, x/y at AV `0x0994`); the editor inserts
  and removes entries like `subsidiary_alloc`/`subsidiary_free` (`1177:27f4`/`28da`).
- Material piles: DR sprites 0xFB–0xFE (1–4 units) only on cell levels whose DB sprite is 0x01 or 0x0B
  (city-and-market.md 1.8).
- Derived data: landclass (MR bits 10–11) is recomputed by the original block by block every hour; the editor
  recomputes it for the whole map on save of an edited document (E8 (c)); unchanged documents are never rewritten, and original map folders are never overwritten ("Save as" only). City-block statistics are not stored (rebuilt on load).

Implemented in M9.5 (`src/editor/catalogue`, `src/editor_ui/panels/catalogue_panel`): commands `set_cell_stack`
(whole stack with the `1f6e:00aa` lookup: equal row among row 0 and the used rows, else the lowest free row ≥ 1, the
row chosen before the old one is released; refuses the void stack and, when full, names the counts),
`set_crop_stage`, `set_material_pile`, `place_factory` (sprite + category-0 entry), `add_subsidiary` /
`remove_subsidiary` (alloc/free semantics); game buildings go through `building_place` in free mode (whole
footprints, subsidiary entries), and its catalogue message (0x23, 0xD1) becomes a `catalogue_full` refusal with the
counts. Every command checks its preconditions before writing, so a refusal changes nothing. `catalogue_problems()`
checks the F rules of 4.2 (type < 512, DC = recount for DB and DR, no used row with count 0); the tests run it after
every command. Not yet: DC repair on save (E7, with the writer M9.11).

### 4.4 Office towers and `MA.DAT` (maps.md "Office towers", saves.md 9, city-and-market.md 1.5/1.6)

- Tower = DB sprite 0x96–0xA7 at the ground level L (normally 3) plus the MA byte: bit 7 = town building,
  bits 4–6 = target storeys, bits 0–2 = storeys built (drawn storeys n = built + 1), bit 3 = protected.
- F: built ≤ 7; the storeys and roof must stay within levels 0…15 (L + n + 1 ≤ 15); no other DB sprites above the
  tower in the same stack (quirk: they would be drawn 16 pixels too low).
- B: built ≤ target (else the hourly scan never grows it but the roof rule shows "complete"); bit 3 only when a
  subsidiary of categories 18–20 or a player building is on the cell; MA = 0 on cells without a tower sprite
  (town growth reads it).
- Tool (M9.6, `SetTower` / `RemoveTower`, `src/editor/tower.*`): sprites 0x96–0xA1 and 0xA7 only (0xA2–0xA6 have extra
  cells: building tool); refuses built > target, a roof above level 15 (also at the target height), anything else on
  the cell, and track. A protected tower owns the subsidiary entry of `building_category(sprite)` (12, 13, 18, 19;
  counter 2, last year 100 like the building tool); an unprotected tower and a removed tower have none. The test
  `tower_problems()` checks this link; the random-edit test keeps rules 4.4 green.

### 4.5 Tracks and roads (`MR` bits 0–9, `DR`, `DC`; transport.md 3, 3.6a, 3.8)

- F: track entry < 1024, DR rows of 12 levels (levels 0…11; nothing above level 11). Same catalogue rules as 4.2 with
  the track setter's quirks (a freed row is filled with 0xFE, entry 0 can be freed: quirk 17). Capacity 1,023 rows.
- F: every piece's kind (`DS:0x1D32`) is one of −99, −98, −8…13 (rule F-TRACK-KIND; −2…−8 are bridge and tunnel
  support pieces, transport.md 3.1). *Planned, not in the catalogue yet:* following every piece with `route_next`
  (transport.md 3.3) and warning about one-sided connections (a vehicle would block there).
- B (the game's build rules, transport.md 3.8.2/3.8.3, verified against the original in M9.1): the editor's rail,
  road, tunnel, bridge, monorail and slope tools *are* the game's tools (`track_drag`, `slope_tool` in free mode), so
  everything they build is buildable by definition, combining, switches, level crossings and supports included.
- Map-edge portals: piece 0x08 (kind −1), where vehicles leave and re-enter (transport.md 4.5). Not buildable by a
  player; the editor places them only in the **format tier** (E3) and only in the edge band, the two outermost
  columns and rows (x or y 0, 1, 126, 127): the shipped maps have portals there, also at x = 126 one cell inside
  (an English floppy map, level 4). Rule B-PORTAL-EDGE warns about portals elsewhere.
- Format tier also offers a raw track piece (`set_track_piece`: any piece of a known kind through the track setter,
  with the AP/PB records kept in step, never on a station's cells, no junction at x = 0).

### 4.6 Stations and bus stops (`AS` 60 × 60, `SB` 40 × 52; saves.md 6, transport.md 3.8.4, 4.8)

- F: tables dense (records in use first, a record is in use when byte 0 = x ≠ 0, so **no station anchor at x = 0**);
  at most 60 stations and 40 stops; no two records of a table with the same key (F-STOP-DUPLICATE); a built station
  (platform word ≠ 0) has its station track piece 0x80…0x83 at anchor + c, a bus stop its sprite 0xD8…0xDF at its
  cell and level (F-STOP-PIECE, needs the EXE tables); the platform word (+0x3A/0x3B) is 0x0001, 0x0075 or 0x1D75
  (stages 1, 3, 4 of `DS:0x4872`/`DS:0x4880`) or 0 after a refused build (F-STOP-STAGE); name 16 characters of the
  game font (`set_stop_name` converts UTF-8 with the font's umlaut codes and refuses what the font cannot show);
  schedule nibbles/PM bits only for slots that exist (AS: 32 vehicles, SB: 20 buses; M9.8: `schedule_set` refuses
  empty slots and the Super Project slots, so the editor writes no others).
- B (manual-rules.md 4.2/4.3, transport.md 3.8.4a–b, verified in M9.1): the station / bus-stop tool and EXPAND /
  REDUCE are the game's (`station_tool`, `apply_station_stage` in free mode), so their stations are buildable by
  definition. Raw pieces and portals (format tier) never touch a station's cells.

### 4.7 Junction choices (`AP` 100 × 7, `PB` 150 × 23; saves.md 7, transport.md 3.5)

- F: records in the order the game created them (it appends at the first free record, `1f6e:0f3c`/`0fa2`); the list
  ends at the first record with byte 0 = 0 (again: no key with x = 0), capacity 100 / 150; no key twice
  (F-JUNCTION-DUPLICATE); a record only on a junction piece of its table at its level: AP on a rail switch 0x50…0x5F,
  PB on the road junction 0x8E (F-JUNCTION-CELL; known oddity: two German CD maps have one such PB record each,
  one English floppy map seven PB and two AP records). Removing a junction removes its record (shift down,
  like the game). Choices default to 0 ("most direct line").
- B: every junction piece at x ≥ 1 has its record, as the game's tools create it (B-JUNCTION-RECORD; known oddity:
  one English floppy map has eleven road junctions without a PB record). The editor keeps the records in step:
  through the game's tools, through `set_track_piece`, and with `repair_junctions` (removes records off junction
  pieces and duplicates, adds missing ones with choices 0, keeps the others with their choices).

### 4.8 Vehicles and schedules (`AT` 52 × 64; transport.md 2, 4.1, 6.1, 6.2)

- F: slot ranges: 0…29 trains (models 1…42), 30…49 buses (43…52), 50/51 only the Super Project trains (models 53/54,
  created by the project state machine; E10 (b): editable in a later package, [`super-project.md`](super-project.md); until then not editable). Model 0 = empty slot. Cars 1…5 (train dialog 2…5, buses
  1); flags 0x20 for freight models 33…42 plus `DS:0x00B2[slot] << 2`; speed delay from `DS:0x007A[model]`; name
  NUL-terminated (17 characters); state 1 (bought) or 2 (on the map).
- F: an on-map vehicle's cars stand on consecutive cells along the path follower (transport.md 4.3), on pieces its
  class may use (6.2: trains kinds 1, 10, 11; monorails 2; buses 6 and 2), not on slopes, 0x8E or switches
  0x50–0x5F; no two vehicles share a cell; no car within look-ahead reach of an off-map cell near a portal
  (transport.md 9). The slope / switch / kind list is the **placement** rule of the clicked cell (the game's tool
  enforces it, the editor uses that tool); a running train stands on slopes, switches and crossings too, so the
  validator checks what holds for every state the game produces: F-VEHICLE-PIECE (each car on a piece its class can
  drive, `route_next` has an exit, portals count) and F-VEHICLE-CHAIN (car j + 1 on a neighbour cell of car j, or on
  its cell while the train shrinks into a portal), both with the EXE tables, plus F-VEHICLE-OVERLAP. The look-ahead
  rule near portals is not checked (no shipped map or run reached it, transport.md 9).
- B: flag bit 5 exactly for the freight models (B-VEHICLE-FLAGS); departure nibbles 0…11, 14 or 15 for the vehicles
  that exist (B-SCHEDULE-DEPARTURE: 12 / 13 have no UI path). Neither fires on the shipped maps nor on remake saves
  with running vehicles (checked 2026-12-05 with the German, French, US and English floppy maps).
- Schedules: departure hour nibble + PM bit per vehicle in each AS/SB record (saves.md 6); 14/15 = special; default
  0xEE. Month mask AT `0x23`. AP bits / PB fields per slot (4.7).

### 4.9 Scenario fields (`AV.DAT`; saves.md 4, 11; economy.md 12)

| Field | AV | What the original does with it at **new game** | Editor |
|---|---|---|---|
| scenario number | `0x0000` (≠ 0 marks a used slot) | **overwritten with the slot number** nn of `MAPnn`; nn selects the profile: outside A-IV holder `D728` (0/2000/3000/2000/4000 for 1/2/3/4/≥5), A-IV share count (6,000 … 500), news 10/34 off in 5, divisor of `DS:1B0A` | "scenario profile" = target slot; written as nn |
| name | `0x0020`, 16 characters + 4 zero bytes | shown in the map list (18-byte head read) and kept | text field, game charset check |
| date | `0x0006…0x0010` | **overwritten**: 1 April year 1, 0:00 | remake-only option (E6) |
| cash | `0x13B4` | **overwritten**: 12,500,000 units | remake-only option (E6) |
| Stammkapital, profit, loans | `0x183C`, `0x1840`, `0x182C`, `0x1858…` | divided by 4; due dates and rates (`0x12AA`) kept | entered as start values, stored ×4 |
| economy phase, first stock price, CE/CI/CJ | `0x0012`, stock records | reset by `events_reset` | not editable for maps |
| map windows, zoom, deepest level | `0x003E…0x0044`, `0x0054`, `0x005C` | kept | "start camera" |
| subsidiaries, statistics, stock records, economy index | `0x0194…`, `0x0EA8…`, `0x12A6` | kept | subsidiaries via 4.3; others read-only until their meaning is known |
| check value, random words, unused ranges | `0x0046…0x0053`, saves.md 4.3 | not read | check value computed (saves.md 4.5), unused bytes 0 |

Fields marked "open" in saves.md 4.2 are copied from the template (E4) and never edited.

### 4.10 The folder

- F: all 13 files with exactly their sizes (saves.md 1). The original reports only the **last** file's error (AV);
  a missing or short file silently keeps the previous map's bytes in memory, so the validator treats any size
  difference as an error. The optional `MAP` marker is written as an empty file. `OPENA4.JSON` next to the files is
  tolerated by the original for saves (verified 2026-12-05); for map folders it is assumed the same (to confirm in
  M9.13).
- F: the original finds maps as `X:MAP01…MAP10` relative to the current directory of the chosen drive; on drive C of
  the installed game that is `C:\INFOGRAM\A4\MAPnn` (original/README.md: Como and Vancouver are installed that way).
  So at most **10 maps per drive**, and the slot number is the scenario profile.

## 5. Data flow

### 5.1 Open

`MAPnn`/`SAVnn` folder → `SaveSet::read` (every file issue reported) → `Network::load_records` +
`MapLayers::load_raw` + AV codec → `Document`. Provenance: the 13 files are hashed and compared with the edition
database (`data/editions/*.tsv`); a match marks the document "derived from original map *name*". A save opened in the
editor drops CE/CI/CJ and the running-game fields on export as a map (saves.md 11). Packages open read-only from the
VFS and are copied into the user's editor folder on first change.

### 5.2 Edit

Tool → command (parameters only) → `Document::execute` inside a transaction → `sim`/`editor` functions change the
buffers → the undo memento records the byte diff → validator re-checks the touched cells/records incrementally → the
render cache is refreshed. Every command is appended to the journal (JSON lines), which replays deterministically.

### 5.3 Save and export

- **Save rule (E8):** original map folders stay vanilla and read-only; every edit is saved under a new name or folder ("Save as"), each edited copy being a separate start point. Edited documents get the land class of the whole map recomputed on save; unchanged documents are never rewritten.
- **Editor save** = `MAPnn`-style folder in the per-user data folder (`editor/maps/<name>/`, ADR 0012) + `OPENA4.JSON`
  with a `map` object: `name`/`description` (de, en), `author`, `license`, `profile` (slot 1…10), `remake_only`
  (start cash, start date), `provenance` (origin, base map hash), `editor` (release that wrote it). Autosave every
  few minutes into `editor/autosave/`.
- **Export to DOSBox**: validator without F errors → write the 13 files into a chosen `MAPnn` (the local helper copies
  into the DOSBox drive C, `original/drive_c/INFOGRAM/A4/MAPnn`, after asking before overwriting).
- **Scenario as save** (E6): the same state written as a `SAVnn` folder (16 files, CE/CI/CJ reset state, SAV marker,
  saves.md 2.6) with the chosen start date and cash, so the original starts it with exactly these values ("load
  game" instead of "new game").
- **Mod package**: `maps/<folder>/` with the 13 files + `map.json` (= the `map` object) inside a mod (mod-api.md 7,
  8.3); refused for documents derived from original maps (E5) and for files whose hash matches a known original map.
  No preview pictures in packages (a preview rendered from the sprites is game data); the mod browser renders
  previews at runtime.

## 6. Commands, transactions, undo/redo

- **Command** = plain struct (`kind`, parameters such as cell, level, sprite stack, model, slot) with `execute(Document&)
  → Result` (ok / refused with reason). Commands never store undo data themselves.
- **Undo by state diff (memento):** the editable state is small (MB 16 K, MR 32 K, MH 16 K, MA 16 K, DB 8 K, DR 12 K,
  DC 3 K, AP/PB/AS/SB/AT ≈ 13 K, AV 7 K: ≈ 124 KB). Before a transaction the document marks its buffers; at commit
  it compares old and new bytes and stores the changed runs (offset, old bytes, new bytes). Undo writes the old runs,
  redo the new ones. This captures every side effect of the shared setters (catalogue reuse, DC, AP/PB shifts,
  subsidiary sorting) without a hand-written inverse per command, which is where command-pattern undo usually breaks
  (E2).
- **Transactions** group a mouse-down … mouse-up stroke or a drag into one undo step (Qt `beginMacro`/`endMacro`
  equivalent); the view updates live during the stroke. A refused step inside a stroke ends the stroke's effect at
  that cell but keeps the earlier cells.
- **Limits:** history bounded by memory (default 256 MB, at least 200 steps), shown in the History panel with the
  command names; saving does not clear the history; the dirty flag compares with the saved state hash.
- **Journal:** commands with parameters, for replay tests, bug reports (support bundle) and the crash report.

Implemented in M9.2 (`src/editor`): `Document` (open, `create_blank` = E4 (a), `create_cleared_copy` = E4 (b)),
`Command` = a sim player command in free mode (`SimCommand`; bank, shares and pace commands are refused) or an
editor-only edit (`set_height`, `set_cell_sprite` / `set_track_sprite` through the shared catalogue setters,
`set_building_state`, `set_map_name`); `begin`/`commit`/`rollback` (nested pairs join the outer transaction),
`undo`/`redo`, `dirty()` = state hash differs from the saved one (or the map info changed), `Journal` as JSON lines
(`begin`, `cmd`, `commit`, `rollback`, `undo`, `redo`; refused commands are journaled and replay as refusals),
`Autosaver` (interval, only when dirty). The sidecar's `map` object carries `provenance` (`origin` blank / original /
cleared_copy, `base_sha256`, `base_name`); a folder without it opens as `original` (E5: local only). The city
statistics and block inputs are rebuilt after every change and never stored; the subsidiary table is kept in step
with AV `0x0194…0x0E3D`. Scenario settings (M9.9, `scenario.hpp`): commands `set_map_name`, `set_scenario_profile` (slot 1..10; `save::scenario_profile` lists outside holder, A-IV shares, volume divisor, news), `set_start_camera` (window, cell, zoom, level), `set_loan` (slot, start amount stored x 4, rate, due date; the sum in AV `0x182C` follows), `set_stammkapital` (x 4), `set_economy_index`. Remake-only start cash/date and the de/en description live in `map.json` (`remake_only`, `description`, each with `"dosbox_ignores": true`); `editor::new_game(doc, remake_only)` runs the saves.md 11 new game and honours them only when asked. The shell's scenario tool (key C, `editor_ui/scenario_tool.hpp`) edits every one of these values; Apply runs the changed fields' commands as one undo step (all or none) and writes the remake-only options into the map info. E7 is implemented: `save()` of an edited document repairs DC counters that differ from the recount (`dc_repairs()`, a log warning per counter; F-DC-MISMATCH is a warning on edited documents, info on unchanged originals). The remake-only unlimited catalogue of E7 is M9.16 (`Document::set_unlimited_catalogue`, `save/catalogue_ext.hpp`, saves.md 13): the undo image carries the extension as a 14th entry, a map beyond 511 stacks has derived counts (no F-DC-MISMATCH, `R-UNLIMITED-CATALOGUE` instead), saving compacts it back into DB.DAT's rows whenever 511 suffice. **File format of such maps (decided by Claude 2026-12-05, pending owner review):** the original's files for everything that fits plus the OPENA4.JSON object `catalogue` (ADR 0006 sidecar), AV.DAT scenario word 0 on disk so the original lists an empty slot instead of misreading the cells (saves.md 13). Alternatives considered: a separate binary sidecar file (one more file type for the same data), or the type's high bits in MR bit 13 (the original would read past DB into DC: a silent misread). Not yet: provenance lookup in the edition database (a folder without editor provenance counts as an original).

Writers and export (M9.11, `export.hpp`; CLI `openA4-cli map export <folder|package> --as map|save|package [--out]`
and `map dosbox <folder> --drive-c <dir> --slot n`; shell *Datei > Exportieren*): every export runs the validator first
and is refused while it reports errors (the findings go to the Validation panel). `export_map` writes the `MAPnn` folder
(13 files, `MAP` marker, `OPENA4.JSON`; a save document is written as a map without CE/CI/CJ) and checks it with
`validate_folder`; a folder name other than the profile's `MAPnn` is a note. `export_scenario_save` runs the saves.md 11
new game with the remake-only start cash and date and writes the result as a `SAVnn` folder, so DOSBox starts with those
values through "load game" (E6 (c)). `copy_to_dosbox` copies a written map folder into `<drive C>/INFOGRAM/A4/MAPnn`
(slot 1..10; the shell writes the map into `<user>/editor/dosbox/<name>` first; the drive-C folder is a stored setting).
`export_package` writes `mod.json` + `maps/<folder>/` (13 files + `map.json` with name, description, scenario and
`remake_only`) as a folder or a zip (libzip, `mods/zip_writer.hpp`) and checks the result with the package reader and the
original-file guard (`mod validate`); it is refused for documents derived from an original map (E5) and for any file
equal to a known original file. Files of zero bytes only (up to 64 KiB) are not counted as original files: an original
map without towers has an all-zero `MA.DAT`, and every own map without towers would otherwise be rejected.
`import_package_map` opens a package map read-only (provenance blank, Save as copies it). Targets are protected: never
below `original/cd` or `original/floppy`, a folder with a map the editor did not write is never overwritten, an
existing editor folder only with `--force` / the overwrite checkbox.

Vehicles and schedules (M9.8, `vehicle_commands.hpp`, `vehicle_tools.hpp`; shell `editor_ui/vehicle_tool.hpp`): buying,
selling, placing, removing and reversing are the game's commands in free mode (`vehicle_buy` with the dialogs' ranges,
`vehicle_place` = the placement of transport.md 6.2 with its first vehicle step, `vehicle_remove` with the tool of the
vehicle's class, `vehicle_reverse` at once instead of the game's marks at tool close), and so are the schedules
(`schedule_set` for the departure nibble, PM and TURN bits of one station, `schedule_months` for AT 0x23,
`schedule_stop` for the schedule window's stop-list edits with the game's router, which also rewrites the AP / PB
choices). Editor-only: `set_vehicle_name` (UTF-8 converted to the game font, 1–17 characters, then the game's
`vehicle_rename`) and `set_junction_choice` (one AP bit or PB 2-bit field of a slot at an existing record; the game sets
them only through the router). Both refuse empty slots and slots 50/51 (E10). Helpers: `vehicle_level` (the click
level: working level, else the highest track level, else ground), `vehicle_at`, `place_command`, `remove_command`,
`reverse_command`, `schedule_entry`, `junction_choices`. The [Sch] palette entry of the UI sketch (section 8) is the
*Schedule* part of the vehicle tool's panel. Exported maps carry AT / AS / SB / AP / PB as they are (the new game of
saves.md 11 keeps vehicles, stations and junctions); `tests/editor/vehicle_test.cpp` checks the bytes.

Tracks, roads and stations (M9.7, `transport_commands.hpp`, `transport_tools.hpp`; shell `editor_ui/transport_tool.hpp`):
the rail, road, tunnel, bridge, monorail, slope, station / bus-stop, EXPAND / REDUCE and demolish tools send the game's
own commands (`track_drag`, `track_slope`, `station_tool`, `station_stage`) in free mode, built from a map cell and a
level (V = L, ys = y − 2L, so level L of the game's start search is the picked cell); a drag is the line start + k·d
nearest to the release cell. Demolish tries, in order, the station or stop there, a portal (format tier), slopes, the
tools of the piece's kind as one-cell remove drags (one connection per click, the neighbours stay; tunnels as a whole)
and a building, and takes the first that changes the map (`Document::try_command`, a dry run on a copy, also used for
the cursor preview). Editor-only commands: `set_portal`, `set_track_piece` (format tier, E3), `set_stop_name`,
`repair_junctions`. The strictness (E3 (c)) is switched in the tool panel, not the status bar; there is no inspector
marker for format-only edits yet.

## 7. Limits of the original format (what cannot be expressed)

| Limit | Value | Source |
|---|---|---|
| map size | 128 × 128 cells, fixed | maps.md |
| heights | 16 levels in quarter steps (0…63), at most one level difference inside a cell | maps.md Heights, Terrain |
| track levels | 0…11 (DR has 12 levels) | maps.md, transport.md 3.1 |
| distinct cell stacks / track stacks | 511 / 1,023 in use at the same time | saves.md 8 |
| stations / bus stops | 60 / 40, none with x = 0 | saves.md 6 |
| vehicles | 30 trains, 20 buses, 2 Super Project trains | transport.md 2.1 |
| junction records | 100 rail (AP), 150 road (PB) | saves.md 7 |
| subsidiaries | 512 | city-and-market.md 3.1 |
| art | only the 512 sprite ids of the player's `TILE.DAT`/`T0n.X32`; new pictures only through mods (remake only) | sprites.md, mod-api.md 7 |
| map list | 10 slots per drive; the slot number is the scenario profile | saves.md 1, 11 |
| start values | cash and date fixed at new game; phase, events, A-IV shares reset | saves.md 11 |
| texts | name 16 characters in the game charset; no description field; station names 16, vehicle names 17 | saves.md 4.2, 5, 6 |
| goals | none per map: win at 19 billion DM, loss at cash ≤ 0, year 1000 or takeover | economy.md 11, city-and-market.md 7 |
| rules | no per-map rule values; rule patches and scripts are mods (remake only) | mod-api.md |
| derived data | city blocks not stored; landclass refreshed hourly by the game | city-and-market.md 1.9 |

Everything beyond these limits is remake-only (`map.json`, mods) and marked as such in the editor.

### 7.1 Rules audit against the game's current rules (#242, 2026-12-07)

The editor builds with the **original's (Classic) rules** (`RuleOptions::modern_construction` stays off in the editor's
network) and the original's building grid. It does **not** offer free placement (#195): that way every saved map is
original-compatible and the tools cannot lay out what the original's code would refuse. The Modern rules of the game
therefore do not widen what the editor builds:

| Game rule (Modern) | Editor |
|---|---|
| player portals on the top and bottom rows too, `in_portal_band` (#133, #218) | the editor's `set_portal` and the validator rule `B-PORTAL-EDGE` use the same band (before: edge columns and rows only, so a portal the game builds drew a warning) |
| S-Bahn / monorail from any platform (#199), station on S-Bahn track (#203) | not offered: Classic start only on monorail or on the fifth platform of a twice-expanded station, as the original's tool |
| easier tunnels and bridges (#202, #194) | not offered: the editor's tunnel and bridge tools run the original's rule |
| EXPAND refuses water and map edge (#141) | not applied: the original has no such test, a map maker may expand over the edge band where the original would |

Where the editor offers more than a player can build, it says so by the **strictness** tier: `Game rules` (default)
= what a player can build; `Format only` = also what the shipped maps hold (portals, raw track pieces, REDUCE on a
small station). The script command `map edit` applies the same tiers (`--strictness`, default `game_rules`): before
#240 a script could EXPAND a small station, which the GUI refuses and the validator warns about (`B-STATION-SIZE`).


## 8. UI sketch

ImGui panels docked around the game's map view (native resolution, ADR 0007; the game's frame is not shown in the
editor). Left: tool palette; right: inspector and catalogue; bottom: validation, history, status.

```
+--------------------------------------------------------------------------------------------------------+
| File  Edit  View  Map  Validate  Help         [BERLIN-2 *]  profile MAP03   E:0 W:3   DOSBox: OK       |
+-------+------------------------------------------------------------------------+----------------------+
| TOOLS |                                                                        | INSPECTOR  (41, 77)  |
| [Sel] |                                                                        | type 0x01C  DC 214   |
| [Hgt] |                                                                        | L15 ..  L4 FF        |
|  ^ v  |                    game map view (MapRenderer)                         | L3 01  L2 36 ..      |
|  = ~  |                   + ImGui overlays: cursor, brush,                     | track 0x07A  DC 9    |
| [Gnd] |                     grid, markers, heat maps                           |  L3 4A (rail, k=1)   |
| [Bld] |                                                                        | MH 0x0C  corners     |
| [Twr] |                                                                        |  12 12 12 12         |
| [Rail]|                                                                        | MA 0x00   lclass 2   |
| [Road]|                                                                        +----------------------+
| [Tun] |                                                                        | CATALOGUE            |
| [Brg] |                                                                        | DB 287/511 ######--  |
| [Mono]|                                                                        | DR 402/1023 ####---  |
| [Stn] |                                                                        | [palette of stacks]  |
| [Bus] |                                                                        | find usages  pick    |
| [Veh] |                                                                        +----------------------+
| [Sch] |                                                                        | SCENARIO             |
| [Scn] |                                                                        | name  [BERLIN-2    ] |
|       |                                                                        | slot  [3 v] effects  |
| level |                                                                        | loans, camera ...    |
| [ 3 ] |                                                                        | remake-only: cash,   |
| brush |                                                                        |  date (DOSBox: no)   |
| [3x3] |                                                                        |                      |
+-------+------------------------------------------------------------------------+----------------------+
| VALIDATION: W 4.5 one-sided track (52,18) L3 | W 4.3 partial footprint (77,40) | HISTORY: 31 steps    |
| cell (41,77) L3   view 180°:off  D=15   zoom full   strictness: game rules        Ctrl+Z / Ctrl+Y     |
+--------------------------------------------------------------------------------------------------------+
```

- **Panel layout (#242):** the dock is rebuilt when the UI scale or the work-area size changes. Its minimum sizes come
  from text metrics (`CalcTextSize` of the longest tool row, the undo/redo bar, a 48-character finding row; floor =
  the point sizes times the scale), not from fixed fractions; the map keeps 40 % of the width and 50 % of the height
  and the panels scroll when they do not fit. Pure part: `dock_fractions_px`, `dock_size_changed` in `ui_scale`.
- **Validation panel (#242):** live findings (`EditorShell::findings`, cached by the document's state hash, not
  recomputed while a stroke is open), grouped by severity with count badges (also in the tab title), "Fix next"
  (`fix_next`: errors, warnings, info; cycles). **Undo/redo bar** at the top of the Tools panel: buttons, tooltip with the
  step label and key, "n / m steps".
- **Input conventions (#242 B):** the editor takes the game's. Ctrl + click is the secondary action (remove, lower, take
  up; the pipette in the Ground tool), Shift + click builds over (the Building tool demolishes the cell first, same step),
  E / Q change the working level, Alt + wheel too, the plain wheel zooms (`wheel_use`, `click_intent` in `tools.hpp` are
  the pure rules the ImGui code and the script share). Deliberate differences: Ctrl works on everything, not only on
  own buildings; no reserve click; the Station and Rail/Road tools keep the plain wheel for their choice (#65, #71). The
  old keys (right button, Page Up / Down, Ctrl + wheel) stay for one more version, collision-free, and log at DEBUG
  (`Shortcut::legacy`, `ClickIntent::legacy`, `WheelUse::legacy_level`); they go after the next version.
- **Key table (#242 B):** `shortcut()` has no key list of its own: it asks `app::KeyAction::editor_*` of `keymap.hpp`
  (context `editor`, `editor_station`, group *map editor*; keymap.cpp is part of `app_texts` so the editor can link
  it). The game's keybindings window lists and rebinds them, the editor reads the player's overrides at start
  (`set_key_overrides` in `run_editor_mode`), F1 (the table's `help` action without its game-only H) opens the editor's
  ImGui key help generated from the same rows, plus the deliberate differences and the old keys. The game's own help
  window skips the editor group. H = Height tool, so the key-table tests treat the editor contexts as separate from
  the game's "anywhere" keys.
- **Tooltips and look:** tool buttons, the level and brush sliders and the undo/redo bar show their keys (`tool_tooltip`,
  `level_tooltip`, `brush_tooltip`, key labels from the table). `ImGuiStyle::DisabledAlpha` = `ui::kDisabledOpacity`
  (30 %, #209) every frame.
- Ctrl+Z/Ctrl+Y/Ctrl+S; Space + drag or middle drag pans.
- Strictness switch "game rules / format only" (E3) in the status bar; format-only edits get a marker in the
  inspector.
- Texts de + en through the remake's text system; ImGui font with the needed characters (umlauts).

## 9. DOSBox acceptance (M9.13)

**Procedure** (headless first, vanilla `_.EXE`, never on the owner's desktop): build the test maps with the editor's
command layer (`openA4-cli map edit`, scripts in `tests/acceptance/m913/`, building.md "Editor scripts"), `map
validate` and `map export --as map` (M9.11), copy each folder into a headless instance's drive C
(`original/tools/headless/headless.ps1 start --id N`; `map dosbox --drive-c local/headless/N/drive_c --slot n`; slot
n = the scenario profile the original applies), `a4 --id N dos`, *Neues Spiel*, drive selector to C:, pick the slot,
dismiss the intro; let it run (a right click every 10 s closes news covers), read date, cash, the vehicle table and
the station statistics through the REST API (`AT`/`AS`/`SB` buffers of saves.md 1); *Spiel sichern* into a `SAVnn`;
load that save in the remake (`map validate`, `save roundtrip`, `openA4 --headless --load n --frames 1800
--save-slot m`). To locate a crash, point INT 0 at a `JMP $` at `0000:04F0` through the REST API before picking the
slot: a divide error then stops there and the stack holds the faulting CS:IP (Ghidra segment = runtime + 0xE5D in this
build). Captures, snapshots and saves stay in `local/` (game data); only counts and hashes are recorded here.

**Result 2026-12-05 (branch `test-m913`): passed after one fix**, with the open points below.

| Map (script) | Export hash (13 files) | Original (DOSBox) | Remake |
|---|---|---|---|
| M913 NEUSTADT (`neustadt.jsonl`, blank, slot 3): hill, lake, double-track line, 2 stations (EXPAND), 2 trains, road with 2 bus stops and a bus, schedules, 4 towers, factory | `2b344ea6…` | new game, 6.5 months: no error, both trains and the bus shuttle, stations board (99 tens/month), cash 125.0 → 124.98 M DM (one blocked-train news −5 M in an earlier run with both trains on one track) | new game: 1 year, outcome running, 2,462 arrivals; the original's save (19 Oct, year 1) loads, round trip identical, validator clean, runs 18 days and saves |
| M913 KANTENFALL (`kantenfall.jsonl`, blank, slot 4): portal line with a station and a train 5 cells before the portal, tunnel, slope + bridge, all 50 slots bought, 16/17-character names | `f70fa936…` | 1 year 4 months: no error, the train drains into the portal and comes back, station revenue 5,445–8,712/month, cash 125 → 127.4 M DM | 1 year, outcome running; the original's save (5 Aug, year 2) loads, round trip identical, runs and saves |
| M913 COMO-2 (`como-2.jsonl`, the player's Como edited and saved as new, E8; slot 1 of the instance's own drive C, copied by hand because `map dosbox` never overwrites an original map) | `611b7211…` | new game, 2.3 months: no error, the 8 original trains run, stations board (revenue up to the 30,000 cap), cash 125.0 → 126.7 M DM by 26 May, 64.9 M after the June taxes | 1 year, outcome running, cash like the unedited Como (6.9 vs 7.0 M units); the original's save (8 Jun) loads, round trip identical, runs and saves |

Checks: no crash or error dialog (after the fix), vehicles move along their schedules (head cells change, stops and
reversals at the termini, portal round trip), stations board passengers, cash and books plausible, original saves
load in the remake. The "scenario as save" export of NEUSTADT (`SAV09`) loads in the original with 1 April year 1 and 125.0 M DM, the vehicles running. With the fix, the blank template (E4 a) is confirmed
in DOSBox, the condition E4 set for making it the default.

**Bug found and fixed:** the blank template (E4 a) had 0 in AV words the original needs: zoom `0x0054/0x0056` = 0
made the first map draw stop with **"run-time error R6003 – integer divide by 0"** (`map_camera_clamp` `1e19:025e`,
`32 / zoom`); the camera limits `0x00A0…0x00AE` = 0 left the top bar undrawn, palette bank `0x003A` = 0 and economy
phase `0x0012` = 0 gave wrong colours and a crisis news. The template now writes the value all 12 CD maps share (or the
most common one) for 27 words (`template.cpp` `kAvMapDefaults`), and the new validator rule **F-AV-ZOOM** refuses an
export with a zoom outside 1..2.

**Observations (game behaviour, not export bugs):** two trains on one track, or a train placed into a busy original
network, get blocked at 8:00 and raise news 3 (−5 M DM a week, transport.md 4.7); a map started from a slot other
than its profile gets that slot's profile (MAP05 → profile 5: the outside A-IV holder takes over within a year in both
the original and the remake), which the export already notes.

**Pixel comparison (2026-12-06, branch `test-m913-pixels`): passed.** The maps were rebuilt from the scripts (same
export hashes as above) and started in headless instances 56/57 with **`start --patch tick-gate`** (test-only patch,
the only change to the vanilla EXE; it adds a gate before each tick's simulation and does not change the drawing).
Procedure per map: close the gate (`tickgate.py --port P stop --no-wait`) while the new-game list or the intro cover is
open, dismiss the cover, so the game stops at tick 1 (1 April 00:00); move the mouse off the map; raw capture
(`headless.ps1 snap`) and memory snapshot (`snapshot.py --port P save`) of the frozen screen; then `run 3120` (10:00,
daylight) and for each further position poke the camera `DS:0x0E94` / `0x0E98`, press `5` (clamp and full redraw,
ui.md 4.4), `run 3`, capture and snapshot again. The remake renders each snapshot with `map render --from-snapshot`
(runtime layers, camera and palette of that moment), compared in the main view x 32..479, y 16..447 (193,536 pixels):

| Map | Camera positions (start camera at 00:00, then 10:00) | Identical pixels |
|---|---|---|
| M913 NEUSTADT | (36, 12), (34, 16), (85, 60), (8, 60) | 4 × 193,536 (100 %) |
| M913 KANTENFALL | (50, 60), (66, 60), (88, 30), (10, 20) | 4 × 193,536 (100 %) |
| Como (unedited, the player's MAP01) | (90, 56), (8, 0), (5, 60), (60, 30) | all but 2 + 28 (at (8, 0)) and 14 (at (60, 30)) |
| M913 COMO-2 | (90, 56), (12, 4), (5, 60), (60, 30) | all but 4 (at (12, 4)) and 14 (at (60, 30)) |

In total 3,096,576 pixels, 62 differ, none from a remake drawing error:

- **34 pixels no cell draws**, in pairs (x, y), (x − 2, y + 1) at the top corner of house sprite 0x1AF (its row 0
  column 14 and row 1 column 12 are transparent, and the neighbours' sprites are transparent there too). The original
  does not clear the view before a redraw, so these pixels keep the previous picture: all 14 of Como (60, 30) equal
  the capture taken before that redraw. The remake's game view also draws over the previous frame; only `map render`
  starts from a black canvas, so it shows them black.
- **28 pixels of the top line y = 16** at camera row 0: the original draws row −1 (maps.md "Redraw of a screen
  rectangle"), reading the cell from outside the map; the remake skips negative rows by design.

Right after the start (tick 1) the runtime layers equal the exported files byte for byte (`MB`, `MR`, `MH`, `MA`,
`DB`, `DR`; only `AT` differs by the first vehicle steps), so the original loads exactly what the editor wrote; a
render from the exported NEUSTADT folder itself (night palette `PLT1.COL` bank 7) differs from the start capture only
in the 381 pixels of the train that had moved one cell.

**Tooling fix:** the earlier "wrong picture" of `map render --from-snapshot` came from snapshots taken while the game
was running free: in two of them the EMS page frame held other pages at that moment (`MB`: 16,384 of 16,384 bytes
differ from the map, `MH` too in one), the third caught a palette fade (`DS:0x1F2A` all zero, a black picture). The
snapshot reader is now `world::MemorySnapshot` (`oa4/world/memory_snapshot.hpp`, unit-tested): it reads `MB`, `MR`,
`MH` through their far pointers and refuses a snapshot in which one of them differs from the map file in more than half
of its bytes (`--no-layer-check` overrides); a black palette is reported as a warning. Snapshots for comparisons are
taken at the tick gate, where the frame always holds the layers.

**Open:** the blank template's ground is sprite 0, which both the original and the remake draw as bare brown land;
whether a greener default is wanted is open. Seen in the captures (drawn the same by both programs): the terrain
tool's hill on NEUSTADT looks terraced, with bare brown flat cells between the green slopes; the raise/lower tool
got the option "smooth hill" for this (#151, default off): the pinned brush points follow a smoothstep dome that falls
to nothing one cell past the brush edge (integer maths, so journals replay), the propagation joins the base as before.

## 10. Open decisions for the owner

| # | Question | Options | Recommendation | Decision (owner, 2026-12-05) |
|---|---|---|---|---|
| E1 | Where the editor runs | (a) mode of `openA4` (`--editor`, title-menu entry; plan.md 5b); (b) separate `openA4-editor` executable; (c) inside `openA4-viewer` | **(a)**: one installation, same renderer and data; the `editor` library keeps (b) cheap if wanted later | **(a)** |
| E2 | Undo mechanism | (a) inverse operation per command; (b) byte-diff mementos + command journal | **(b)**: the state is ~124 KB, diffs are tiny, and the shared setters' side effects (catalogue, DC, AP/PB shifts) are undone exactly without extra code | **(b)** |
| E3 | How strict the tools are | (a) only the game's build rules; (b) format validity only; (c) both, switchable, default game rules | **(c)**: the shipped maps themselves contain things a player cannot build (portals, towns); format errors stay impossible in both modes | **(c)** |
| E4 | Template for new maps | (a) blank template synthesized from the spec (zeros + documented defaults; open AV fields set to the value all 12 shipped maps share); (b) copy of one of the player's maps with the content cleared; (c) both | **(c) at first, (a) as the default once a DOSBox check confirms it**: (a) is needed for shareable maps (no original bytes inside), (b) is the safe fallback while AV fields are still open | **(c), then (a)** |
| E5 | Sharing edits of original maps | (a) local only, packaging refused; (b) later: delta packages ("patch against the player's MAPnn with hash …", applied at load time); (c) allow | **(a) now, (b) as a later package**; (c) would publish game data (ADR 0009). Copy/paste of regions from an original map marks the document as derived; copying single stacks (16 sprite ids) does not | **(a)**; the owner: "we do not ship original maps, but players should be able to edit their favourite game map if they want to (we don't care if someone else publishes maps, but not in our repo)". Editing the player's own original maps locally is a supported use case; the project never ships or hosts original maps or packages derived from them; (b) delta packages stay a possible later feature |
| E6 | Start cash and start date | (a) original behaviour only (fields ignored, shown as fixed); (b) remake-only options in `map.json`; (c) (b) plus the "scenario as save" `SAVnn` export so DOSBox honours them too | **(c)**: the player sees in the editor which variant DOSBox will use | **(c)** |
| E7 | DC counts on save | (a) keep the stored values; (b) always recount; (c) keep them while they equal the recount, otherwise repair and report | **(c)**: unchanged original maps stay byte-identical (Göteborg, Como, Vancouver have small mismatches, saves.md 8), but an edited map never carries a count that could free a used row | **(c)**, owner decision 2026-12-05: vanilla keeps the original rules, the 511 catalogue stacks and the DC counters (repair and report when wrong). Remake-only option, off by default, to switch to a **limitless catalogue**; maps saved with it are marked remake-only and do not load in DOSBox (M9.16). Explanation given earlier: the 511-type limit is a limit on distinct catalogue stacks (distinct DB rows), not on the number of buildings placed, and it comes from the original file format |
| E8 | Landclass (MR bits 10–11) on save | (a) leave as is; (b) recompute the edited blocks; (c) recompute the whole map | **(c)** (changed from the recommendation by the owner's rule): the original map folders stay vanilla and read-only in the editor; edits are saved under a new name or folder ("Save as"), so each edited copy is a separate start point. In edited documents the land class of the whole map is recomputed on save; opened, unchanged documents are never rewritten | **(c)**, with the Save-as rule |
| E9 | Stations before their RE is done | (a) wait for M9.0/M9.1; (b) offer "stamp a station from a template" earlier | **(a)**: a stamp cannot be checked against the build rules and would need throw-away code; terrain/ground/towers come first anyway | moot: M9.0/M9.1 were done before M9.7, stations use the game's tool |
| E10 | Super Project state and slots 50/51 | (a) not editable (cleared on new maps, kept on opened ones); (b) editable | **(a)**: they are a state machine with construction progress the player starts in the game | **(b)**: Super Project editable; becomes a future package, see [`super-project.md`](super-project.md) |

## 11. Sources

- OpenTTD scenario editor: <https://wiki.openttd.org/en/Manual/Scenario%20editor>; landscaping toolbar:
  <https://wiki.openttd.org/en/Manual/Landscaping>
- OpenRCT2 editor stages and objectives: <https://openrct2-docs.readthedocs.io/en/latest/playing/getting_started/index.html>,
  <https://forums.openrct2.org/topic/695-ardes-guide-to-making-randomly-generated-scenarios/>
- Qt undo framework (command ids, `mergeWith`, macros): <https://doc.qt.io/qt-6/qundocommand.html>,
  <https://doc.qt.io/qt-5.15/qundo.html>
- Command objects and undo (lecture notes): <https://www.cs.cmu.edu/~bam/uicourse/05631fall2022/SSUI-14-undo-command%20objects.pdf>
