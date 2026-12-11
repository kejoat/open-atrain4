# Map editor guide

Make your own map, check it, and play it in OpenA4 or in the original game (DOSBox). German version:
[`map-editor.de.md`](map-editor.de.md). Background on the file format: [`map-format.md`](map-format.md). Every check the
editor does: [`map-rules.md`](map-rules.md).

You need OpenA4 (the editor is a mode of it) and, to see the game's real graphics, your own copy of the game
(`--data <folder>`). Without game data the editor draws plain preview graphics; everything still works.

## 1. Quick start: a first map in 10 minutes

1. Start the editor: `openA4 --editor` (a new blank map), or in the game: title screen, System menu, **Map editor**.
   Add `--data <your game folder>` to see the real graphics.
2. Press **H** (terrain), hold the left mouse button and drag: a hill rises.
3. Press **R** (rail), press on one cell, release on another far away: a track is built. Press **A** (stations) and
   click at the track end to build a station; do the same at the other end.
4. Press **V** (vehicles), choose a train, buy it, click on the track next to a station: the train is placed.
5. **File > Save as ...**, give the map a name (at most 16 characters).
6. **File > Export > Copy to DOSBox ...** (section 5).

Undo is Ctrl+Z, redo Ctrl+Y. Nothing is final until you save.

## 2. Open, new, save

| Menu | What it does |
|---|---|
| File > New blank map (Ctrl+N) | Flat ground, nothing built. Contains no game data, so the result can be shared (section 6). |
| File > Generate map ... | The random map generator: a form for region, seed (with a **Random** button), water share, hills, rivers, forest, number and size of towns, the check boxes **Empty map** (terrain and water only), **Towns and villages**, **Vegetation**, **Transport network**, and the scenario fields (name, difficulty = start cash, slot). **Generate** builds the map on a worker thread (a spinner shows it is working, the editor stays responsive) and shows the 256 x 256 preview (heights and water). **Open this map** makes it the open document: unsaved, with an empty undo history, saved like any map with Save as. Changing a field marks the preview as outdated. The same seed and settings give the same map in the same release. Start it later from New game > Own maps. |
| File > New: cleared copy of this map | The open map with everything built removed. |
| File > Open ... (Ctrl+O) | A `MAPnn` or `SAVnn` folder, or one of the "known maps" in the list. |
| File > Save (Ctrl+S), Save as ... (Ctrl+Shift+S) | Writes into `<user data>/editor/maps/<name>/`. |

- **The original maps are read-only.** You can open and change them on screen, but only *Save as* writes: the original
  folder is never touched. The status line says "read-only".
- A map made from an original map is **derived** and stays on your PC: you cannot make a mod package of it (it would
  contain the game's data). Maps from **New blank map** have no such limit.
- Autosave runs every 3 minutes into `<user data>/editor/autosave/`.
- `<user data>` is `%APPDATA%\OpenA4` on Windows, `~/.local/share/OpenA4` on Linux, `userdata` next to the program in
  a portable install.

## 3. The screen

| Area | Use |
|---|---|
| Left: **Tools** | Tool buttons, then the chosen tool's pictures and settings (brush size and working level only where the tool uses them). |
| Right: **What is here?** | The cell under the pointer in words: "Field, level 3, flat. Owned by: nobody. Track / road: none." |
| Bottom: **Validation** | The checker's messages (errors, warnings, info). |
| Bottom: **History** | The undo steps; click one to go back to it. |

The **Tools** panel starts with an **Undo / Redo** bar (the tooltip names the step and the key, the line below counts
the steps). The **Validation** tab shows the counts as `(errors|warnings|info)`; the panel groups the messages by
severity (errors first), **Fix next** jumps to the next message that has a cell, and while you drag a stroke the list
waits and is refreshed when you let go.

Panels dock and move; View > Reset panel layout restores the default.
The panel sizes follow the text: they are rebuilt when you change the UI scale (View > UI scale, Ctrl+Plus/Minus) or
the window size, so labels fit at 100 to 250 %. On a very small window the map keeps 40 % of the width and long
messages scroll sideways. The editor starts in the **simple mode**, made
for players: pictures with names, the game's rules, plain words. **View > Expert mode** (Ctrl+E) shows the technical
side as well (section 4a); the editor remembers the choice.

| Key | Action | Key | Action |
|---|---|---|---|
| S, H, G, B, T | Select, Terrain, Ground, Building, Town | R, W, A, D, V | Rail, Road, Stations, Demolish, Vehicles |
| Ctrl+Z / Ctrl+Y | Undo / redo | Ctrl+S, Ctrl+Shift+S, Ctrl+O, Ctrl+N | Save, Save as, Open, New |
| Ctrl+E | Expert mode on/off | | |
| E / Q or Alt + mouse wheel | Working level up / down (as in the game) | `[` `]` | Brush smaller / larger |
| Mouse wheel | Zoom (normal / half size) | F1 | Key help |
| Arrow keys, middle mouse drag | Scroll | Esc | Cancel the current stroke or drag |
| F2 | Overlays on/off | Ctrl+G | Cell grid |
| F5 | Half size | F6 | 180 degree view |
| F7 | The game's mesh | F8 / F9 | Deepest visible level (look underground) |
| F11 | Fullscreen | Ctrl+Plus / Minus / 0 | Panel size (0 = automatic) |

**The mouse follows the game** (#242). Hold **Ctrl** and click to *remove* instead of build (demolish, lower the
land, pick up a vehicle, clear a town house; in the Ground tool Ctrl + click is the pipette that takes the ground
type). **Shift + click** builds over what stands there (the Building tool removes the building on the cell first, in the
same undo step). **Alt + wheel** changes the working level, the plain **wheel zooms**; in the Station and Rail/Road
tools the plain wheel turns the choice (station type, slope), so Alt + wheel is the level and F5 the zoom there.
Hovering a tool, the level slider or the brush slider shows what it does and its key.

**F1** (or Help > Key help) opens the key help: every key and mouse binding of the editor, generated from the game's
central key table, so it cannot drift from the real keys. The editor's rows live in that table under the context *map
editor* (and *map editor (station tool)*), so the game's keybindings window (Optionen > Tastenbelegung) lists and
**rebinds** them; the editor reads your own keys when it starts. H is the Height tool in the editor, so only F1 opens
the help there.

Differences from the game, on purpose: Ctrl + click works on everything on the map (the game only removes your own
buildings), Shift + click replaces a building without a question or an option, the left button keeps painting while
held, and the map editor has no "reserve" click (Alt + click).

**Old keys for one more version:** the right button still removes (and in the Ground tool is still the pipette), Page
Up / Page Down still change the level and so does Ctrl + wheel. Each logs a line at debug level when used and is
removed after the next version; use Ctrl + click, E / Q and Alt + wheel instead.

Disabled controls (tools that come later, buttons without anything to do) are drawn at 30 % like in the game.

The **working level** is the height at which tracks, bridges and vehicles are placed. Normal ground is level 3.
Tracks use levels 0 to 11; bridges and monorail need level 4 or higher; tunnels a level inside the terrain.
The level keys step through "surface", 0, 1 ... 15 without wrapping: E from the surface goes to level 0, Q from level 0 back to the surface.
Language (German/English): View > Language.

## 4. The tools

One mouse stroke or drag is **one** undo step. A refused action changes nothing: the reason stands at the pointer
before you click (for example "Only on flat land." or "A track or road lies here. Demolish first.") and in the status
line.

| Tool | How to use | Good to know |
|---|---|---|
| **Terrain** (H) | Raise, lower, level, smooth, set height, water; round brush (`[` `]`); right button swaps raise and lower. Strength *gentle / medium / strong*, the height as a level by name (*sea floor*, *shore*, *normal land* = level 3, *hill 1* to *12*), water *shallow / deep / very deep* (expert mode: quarter levels). The **Smooth hill** switch (raise and lower, off by default) builds a dome with even slopes of a quarter or two per cell around the brush instead of one steep step, so hills are no longer terraced; the larger the brush, the flatter the hill | Heights 0 to 63 quarter levels; neighbouring corners follow so that no cell is steeper than one level. Cells with track, buildings or towers keep their height: clear them first. Water sets the water picture and lowers the corners. |
| **Ground** (G) | Pick a ground type in the Tools panel: *open land*, *farmland*, *forest* (choose its growth stage; new forest is tall forest), *bought land* (the player's own land, needed for building material). Paint with the brush; the right button takes the ground type under the pointer | The editor builds the cell exactly like the game's own maps, from the type and the cell's height. Fields, forests, bought land and houses lie only on **flat** cells; slopes are drawn by the game from the heights. When the terrain tool tilts a cell, it loses its field, forest, bought land or open land (the game draws the slope); a slope that becomes flat gets open land, and a flat cell that is raised or lowered keeps its ground type on the new level. Ground under a track or road only in expert mode. A bar shows the map memory once it is 90 % full. |
| **Building** (B) | Picture lists in the Tools panel: the buildings of the game's building tools (landmarks included) and building material; right click demolishes | Multi-cell buildings are always placed whole, on the ground (brush size and working level do not apply and are hidden). A ghost shows the building first. Building material only on bought land or a factory yard. The aquarium, marina and port need water with a land side (click at the shore of a lake), the two ski resorts a slope falling one level per cell; their pictures show such a site. |
| **Town** (T) | What the town builds by itself: *small houses* and *apartment blocks* painted with the brush (right button: open land again), and the town's high-rises: left click places one on flat land, right click removes it. Set *storeys now* and *grows up to*, *keeps growing* and *owned by the player's company* | Built storeys never exceed the target; a roof must stay below level 15 ("The high-rise is too tall for this place"). The landmarks are in the building tool, with their fixed height. |
| **Rail** (R), **Road** (W) | Press on the start cell, release on the end cell. Modes: track, tunnel, bridge, monorail (rail only), slope; the mouse wheel (rail: also R) turns the slope. The slope list shows an arrow for the direction it rises (*upper left*, *lower left*, *lower right*, *upper right*). Right button removes | These are the game's own tools without cost, so they build exactly what the game builds. Roads, road bridges and tunnels run only along the cell axes. |
| **Stations** (A) | Pick the station or stop in the picture list; R, Shift+R or the mouse wheel turns it; point at the straight rails (road) and it turns to them by itself. A ghost shows it before the click, red with the reason when it does not fit. Train station at one end of five straight rails; bus stop next to a road; Expand / Reduce; rename in the list (16 characters) | At most 60 stations and 40 bus stops. Only a large station (type 4 to 7, the city station) can be expanded; a small one (type 0 to 3, country station) keeps its size, as in the game. |
| **Demolish** (D) | One click removes the station, one track connection, a tunnel, a slope or a building under the pointer | Click again for the rest of a switch. |
| **Vehicles** (V) | Pick a slot (trains 0 to 29, buses 30 to 49, and the buses 21 to 30 as slots 52 to 61, #382), buy a model, click on a track to place it; right click takes it off the map; *Reverse* turns it. The schedule part sets months, stop list and departure times | Trains have 2 to 5 cars. Place on a free piece of straight track, never on a switch or junction. Slots 50 and 51 (Super Project) are read-only. A map with buses 21 to 30 needs the Modern rule *Up to 30 buses* in the game and is not playable in the original; the validator warns (`R-EXTRA-BUSES`) because the MAPnn export drops these buses. |
| **Super Project** | Two pictures (*High-speed rail*, *Maglev*), the line direction as an arrow (*lower left* / *lower right*), progress *planned / building / finished*. Left click sets the line through the cell, right click removes it | The line is built with the game's build step. Expert mode: direction `d = 3` / `d = 5`, stage 0 to 2 and the raw record values. |
| **Scenario** (C) | Map name, *Plays like map* (Berlin, Goeteborg, Seattle ... with a line on what it means for shareholders and news), start view (*Use the current view*), loans as an amount in DM, interest in percent per year and a due date; start cash and start date apply to the remake only | *Apply* is one undo step. Expert mode: the target slot as a number, zoom and deepest level of the start view, Stammkapital, economy index, loans in units of 10 DM and the raw interest value. |

## 4a. Expert mode

**View > Expert mode** (Ctrl+E; an "Expert" mark in the menu bar) shows more; it unlocks nothing dangerous while the
strictness stays on *Game rules*:

| Where | What expert mode adds |
|---|---|
| Ground | The **Catalogue** panel: the raw cell stacks with hex values and usage counts (DC), "Find cells using entry", stacks of another of your maps, a custom stack sprite by sprite, the unlimited catalogue (section 8). Choosing a stack there paints the raw stack; choosing a ground type paints the type again. Right click then copies the raw stack. Ground under tracks and roads. |
| Building, Town | Town high-rises, raw factories (sprite 0x38 / 0x3B) and subsidiary entries in the building tool; the special tower sprites 0xA0, 0xA1, 0xA7 and the MA byte with the storey preview in the town tool; high-rises also on sloped cells (the format allows it). |
| Rail, Road, Stations | The **strictness** choice, map-edge portals, raw track pieces (hex), "Repair AP/PB records". |
| Pictures | The raw numbers on the tiles (type, sprite id). |
| What is here? | Becomes the **Inspector**: cell type, track entry, height, corners, building state (MA), land class, the sprites of every level. |
| Refusals | The technical message behind the sentence (command, cell, level, rule). |

**Strictness** (expert mode, in the tool panel of the rail, road and station tools): *Game rules* (default) lets you
build only what a player can build. *Format only* also allows map-edge portals and raw track pieces, which exist on the
original maps. Either way the editor cannot write something the original cannot load. Leaving expert mode returns to
*Game rules*.

## 5. Export to the original game

Check first: the **Validation** panel must show no errors. Export is refused while errors exist; warnings are fine.

| File > Export | Result |
|---|---|
| **Copy to DOSBox ...** | Writes the map into `INFOGRAM\A4\MAPnn` of your DOSBox drive C. Choose the drive-C folder, then click a slot in the list: it shows which of `MAP01` to `MAP10` are free, which hold your own maps and which belong to the game (never overwritten). An own map is replaced only with the **Replace** button (the CLI needs `--force`); "Back up the replaced folder first" copies it to `INFOGRAM\BACKUP` beforehand. "Also write as save SAVnn" adds the scenario save for start cash and date. |
| **Map folder MAPnn ...** | A folder with the 13 map files, to copy by hand. |
| **Scenario as save SAVnn ...** | A saved game of day 1 with the start cash and date set in the map (a plain map cannot carry them: the original always starts with its own values). |
| **Mod package ...** | A shareable folder or `.zip` (section 6). |

Command line, same result:

```
openA4-cli map export <folder> --as map --out MAP03
openA4-cli map dosbox <map folder> --drive-c <DOSBox drive C folder> --slot 3 [--force] [--backup] [--save-slot 1]
openA4-cli map dosbox --list --drive-c <DOSBox drive C folder>      # slots, state, profile
openA4-cli map generate --seed 7 --slot 4 --out <folder> --drive-c <DOSBox drive C folder> [--replace-slot] [--backup] [--save-slot 1]
```

**Slots.** The original loads maps from the folders `MAP01` to `MAP10` and has no more slots. The slot number is also
the **scenario profile**: it decides who holds the outside A-IV shares, how many shares there are, the volume divisor
and some news (slot 5 switches two news items off). The editor takes the number from the map; copying into another
slot gives the map *that* slot's profile, and the export prints a note. Copying into a slot **replaces** that
`MAPnn`: keep a copy of the original folder first.

**What the original needs.** All 13 files with their exact sizes, cell corners at most one level apart, at most 511
different cell stacks, zoom values 1 or 2 and a sane camera. The editor keeps to this, and the validator checks it
again before every export.

**The blank-template crash (`F-AV-ZOOM`).** A map whose zoom fields are 0 stops the original with
*"run-time error R6003 - integer divide by 0"* at the first map draw (the game divides by the zoom); camera limits of
0 leave the top bar undrawn. The editor's blank template fills these fields with the values all 12 shipped maps share,
and rule `F-AV-ZOOM` refuses an export with a zoom other than 1 or 2. You only meet the error with maps from other
tools.

**Starting your map in OpenA4 (Modern):** the maps you saved with File > Save are in the **New game** window. The
last row of the first screen reads **OWN MAPS >>** (`EIGENE KARTEN >>`); click it for the list of your maps (rows
`OWN <name>` / `EIGENE <name>`, sorted by the shown name; the drive box shows U:). A map with a blank or default name
(`NEW MAP`) or the same name as another shows its folder name. Only real maps are listed; the last row **<< ORIGINAL
MAPS** goes back. With no maps yet the list says to save one in the editor. Start cash and start date set in the editor
are used. A saved folder that is not a complete valid map is left out of the list (the log names the reason).
Classic lists only the original's ten slots.

**Starting your map in DOSBox:** start the game, **Neues Spiel / New game**, switch the drive in the map dialog to
**C:**, pick your slot, dismiss the intro. The game starts on 1 April year 1 with the original's start cash.

## 6. Sharing a map

Only a map made from **New blank map** can be shared. **Export > Mod package** writes a folder or `.zip` with
`mod.json` and `maps/<folder>/` (13 files and `map.json` with name, description and scenario). Fill in author and
licence. The package is checked and refused if the map is derived from an original map or if any file is identical to
a file of an original edition. It goes into the `mods` folder like any mod ([packages](packages.md)). It does not
carry start cash or date to DOSBox. Users of the original game copy an exported `MAPnn` folder as in section 5 and
need no mod.

## 7. Scripts: build a map without the GUI

```
openA4-cli map edit --blank --profile 3 --name "MY MAP" --script my.jsonl --out out/MY-MAP --exe <_.EXE>
openA4-cli map validate out/MY-MAP --exe <_.EXE>
openA4-cli map export out/MY-MAP --as map --out MAP03
```

One JSON object per line; every line is one undo step; `#` starts a comment line. Example:

```
{"cmd": "set_map_name", "name": "MY MAP"}
{"cmd": "set_start_camera", "window": 0, "x": 36, "y": 12, "zoom": 1, "level": 15}
{"cmd": "terrain", "tool": "raise", "x": 95, "y": 95, "radius": 7, "strength": 8, "height": 12}
{"tool": "rail", "from": [40, 29], "to": [60, 69], "level": 3}
{"tool": "station", "bus": false, "type": 1, "at": [40, 30], "level": 3}
{"tool": "place", "slot": 0, "at": [42, 33], "level": 3}
```

More commands: `set_scenario_profile` (`slot` 1 to 10), `set_loan` (`slot`, `amount`, `rate`, `year`, `month`, `day`),
`set_stammkapital` (`amount`), `set_economy_index` (`value` 5 to 220). `--exe <_.EXE>` makes the construction tools use
the game's tables (needed to build what the game builds). If a line is refused nothing is saved unless you add
`--keep-going`. The tool rules of the editor apply (`--strictness game_rules`, the default: no portals or raw track
pieces, no EXPAND or REDUCE of a small station; `--strictness format_only` allows what the shipped maps contain). A complete example script is `tests/acceptance/m913/neustadt.jsonl` in the source tree.

### Random maps from the command line (work in progress)

```
openA4-cli map generate --seed 4242 --params my-params.json --out out/RANDOM
openA4-cli map validate out/RANDOM
```

`map generate` writes an editor map folder (the same files as `map edit`) from a parameter set; the result always
passes `map validate`. `--params` takes a JSON file or inline JSON (starting with `{`); `--seed`, `--slot` and `--name`
override it. Without a seed one is drawn and printed on the first line (`seed N`), so a run can be repeated: the same
release, parameters and seed give identical files. The parameters (see `docs/design/random-map-generator.md`, section
3) are stored in `OPENA4.JSON` under `map.generator`. Unknown keys and out-of-range values are refused with the field
name (exit code 2). The generator is built up in steps; it makes terrain, water, vegetation, towns and the transport
network so far.

Scenario of a generated map: the name (default `RANDOM <seed>`, cut to 16 characters) and the slot (scenario profile)
are set as for any map. The start camera of both map windows looks at the best town (the second window at the second
town), or at land near the middle when there are no towns, never at open water. `difficulty` (easy, normal, hard) sets
the remake-only start cash (20, 12.5 and 7.5 million units of 10 DM) and the start date (1 April year 1) in
`OPENA4.JSON` under `map.remake_only`; DOSBox ignores these (use the "scenario as save" export). The seed is stored as
a decimal string in `map.generator.parameters.seed`, so the map can be regenerated. Next to the 13 files `map generate`
writes `THUMB.PNG`, a 256 x 256 preview (one cell = 2 x 2 pixels, heightfield and water only, no game pictures) for the
map lists and the Generate dialog.

### Driving the editor window from a script (play-tests, screenshots)

`openA4 --editor [folder] --headless --editor-script steps.jsonl` runs the real editor shell (panels, tools, choice
lists) without a mouse, e.g. for screenshot series at several scales. It is a second script format next to the one
above: one JSON object per line, `#` comments, and the run ends with the script (`--frames N` stays an upper limit).
A line with `"cmd"` is an editor command in the journal's format and is one undo step; a line with `"do"` is a step:

```
{"do": "tool", "name": "ground"}              # select height ground building town rail road station demolish vehicle super_project scenario
{"do": "brush", "size": 3}                    # also: level (null = ground), mode (expert), lang (de/en), scale (UI percent, 0 = auto)
{"do": "pick", "list": "ground", "index": 2}  # a tile of a picture list; lists: ground stage building(+group) town station stop slope piece project direction
{"do": "click", "x": 20, "y": 20}             # the current tool at a cell; "ctrl": true = remove, "shift": true = build over, "button": "right" = the old remove key
{"do": "key", "key": "E"}                     # a key through the key table (letters, digits, F1..F9, PageUp, PageDown, Escape, [ ]); also "ctrl", "shift", "alt"
{"do": "wheel", "delta": 1, "alt": true}      # a wheel step: Alt = working level, plain = zoom, "ctrl" = the old level key
{"do": "drag", "x": 20, "y": 20, "x2": 26, "y2": 20}
{"do": "panel", "name": "history"}            # tools inspector catalogue validation history
{"do": "frames", "n": 3}                      # let the UI settle before a picture
{"do": "shot", "file": "a.png"}               # the map picture after the next frame; "window": true = the whole window
{"do": "expect", "tool": "ground", "dirty": true, "status": "text"}   # fail the script when it differs; also "zoom", "level" (null = ground), "help", "tooltip": "rail" + "contains": "R"
{"do": "undo"}   {"do": "redo"}   {"do": "save_as", "folder": "out"}
{"do": "generate", "params": {"seed": "4242", "opt_network": true}}   # the generator (section 2) as a new unsaved map; same keys as `map generate --params`
{"do": "generate_dialog", "params": {...}}    # open the Generate map dialog filled with these parameters (no seed = a random one)
{"do": "generate_run"}   {"do": "generate_accept"}   # press Generate (worker thread); wait for it and open the result (needs generate_dialog first)
```

A refused click fails its step (`"allow_refusal": true` goes on); the first failure stops the run with exit code 1 and
a log line `file:line: step -> reason`. The window size and so the aspect ratio is the run's `--window 2560x1080`; the
panel scale (DPI) is a `scale` step or `--ui-scale`. End a script with `frames` before the last `shot`.

## 8. The catalogue and its limits

| Limit | Value |
|---|---|
| Map size | 128 x 128 cells, fixed |
| Different cell stacks / track stacks in use | 511 / 1,023 |
| Stations / bus stops | 60 / 40 |
| Vehicles | 30 trains, 20 buses |
| Rail / road junction records | 100 / 150 |
| Subsidiaries | 512 |
| Map name | 16 characters |
| Pictures | the original's 512 sprites only; new pictures only through mods (OpenA4 only) |

Equal stacks are shared, so ground variants cost little. The ground tool shows a "map memory" bar from 90 % on, the
Catalogue panel (expert mode) always `used / 512`; when it is full the editor refuses the paint ("The map's catalogue
is full."; expert mode adds "511 of 511 stacks in use").

**Unlimited catalogue (OpenA4 only, roadmap M9.16).** The Catalogue panel's check box *Unlimited catalogue
(remake-only)* (in the game: Gameplay tweaks → `tweak.unlimited_catalogue`; off by default) lifts the 511 limit up to
32,768 stacks; the counts are then recounted on every save. A map that really needs more than 511 stacks is saved with
the original's files for what fits and the rest in the `"catalogue"` object of `OPENA4.JSON` (format:
[`spec/formats/saves.md`](../spec/formats/saves.md) 13); it is marked remake-only, and its `AV.DAT` scenario number is
written as 0, so the original lists the slot as empty instead of misreading the map. As long as 511 stacks suffice the
map is compacted and saved as plain original files, so the option alone never changes a byte. The validator reports
such a map as `R-UNLIMITED-CATALOGUE`; the MAPnn and scenario-save exports, mod packages and the DOSBox copy refuse it,
and OpenA4 loads it only with the option on (a save carries the option). Switching the option off again works once the
map is back to 511 stacks or fewer.

## 9. Testing in DOSBox

- Run `openA4-cli map validate <folder> --exe <_.EXE>` once: it adds the checks that need the game's own tables.
- Start small: one line, two stations, one train. Let it run for a game month before adding more.
- Two trains on one track block each other (news "blocked", a weekly fine of 5 million DM). Use double track.
- Do not place a train right on a switch or portal; a few cells away is safe.
- Test from the slot of the map's profile: another slot applies *that* slot's profile.
- Start cash and date set in the editor are ignored by a plain map; use the SAV export to test them.

## 10. Troubleshooting

| Problem | Cause and fix |
|---|---|
| Export refused, "blocked by errors" | Read the Validation panel; each message names the rule ([`map-rules.md`](map-rules.md)), the cell and what is wrong. |
| "run-time error R6003" at the first map draw | Zoom field 0 (`F-AV-ZOOM`). Export a map made with the current editor. |
| Terrain change refused | A cell of the brush has track, building or tower: demolish it first. |
| Paint refused, "The map's catalogue is full" | 511 different cell stacks in use: reuse ground types and buildings that are already on the map. |
| Ground not painted, "Only on flat land" | Fields, forests, bought land and houses need a flat cell; level it with the terrain tool. |
| Station cannot be built | It needs five straight rails and the cursor at one end of the building row. |
| Vehicle cannot be placed | Wrong track kind for the model, a switch or junction, or an occupied cell; the status line names it. |
| Mod package refused: derived | The map comes from an original map. Build it on a blank map instead. |
| Mod package refused: equals an original file | One file is identical to the game's. Change the map. |
| Strange start values in DOSBox | The slot's profile applied; copy into the profile's own slot. |
| Only grey diamonds on screen | No `--data`: preview graphics. Add `--data <game folder>`. |
| Lost work | Look in `<user data>/editor/autosave/`. |

For a bug report attach the log and, after a crash, the crash report (it names the current tool and the last journal
entries).

## For the website (later)

Pages that should go to the website: this guide (sections 1 to 6, 9 and 10 as the player page "Make your own map"),
the limits table of section 8, the rules list [`map-rules.md`](map-rules.md) as a reference page, and the German
version. Sections 7 (scripts) and [`map-format.md`](map-format.md) belong on the modder pages. Screenshots of the
editor panels are a separate topic and are not part of these docs.
