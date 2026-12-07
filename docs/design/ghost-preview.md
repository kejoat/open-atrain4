# Ghost preview and removal highlight (post-1.0 item P2)

Remake extra, display only: no rule changes, nothing in saves. Owner idea 2026-12-05, built ahead of 1.0 (owner
decision 2026-12-05: post-1.0 extras may be built now).

## What the player sees

- **Placing** (rail, road, tunnel, bridge, monorail drags and slopes, stations and bus stops, every building and
  project tool 10–18, airport, port, land): the object as it would come out is drawn **semi-transparent** at the
  cursor, under the original's XOR outline. A drag shows the whole line, an office tower its chosen storeys.
- **Refused**: the same object **tinted red**, without any text on hover: as in the original, the reason is the
  message box a click shows (issue #77). When the object cannot even be computed (blocked ground), the footprint cells
  are tinted red instead.
- **Multi-cell buildings** (#118, #139): the ghost stands on the original's cursor cell, which moves in steps of the
  building's size ([`../spec/ui.md`](../spec/ui.md) 16.3), so it is the whole building the click puts there.
- **Building tools on an occupied site** (#78; hotel, office, leisure, landmarks, factories, airport, …, over a town
  building, a landmark, a station): the building's own sprite at its real footprint, **red**, drawn as if the site were
  clear. Before #78 only the cursor cell was tinted red, because the free run refuses an occupied site just like the
  click. Only track on the level, water and slopes still give the red footprint. The price box keeps the original's
  `-` there.
- **Build over** (P1, Optionen *Überbauen (Shift)* on, Shift held; [`../spec/transport.md`](../spec/transport.md)
  3.8.5g): the replacement as it would stand (normal when it goes through, red when refused). A multi-cell town
  building the new one touches is bought whole (P1b, #22), so the ghost shows all its cells cleared, also those
  outside the new building; `building_sketch` clears it whole for the red picture too. The tool window's own
  price box (the white field under BAUEN / ENTFERNEN) shows the **total** – building, land, purchase and removal of
  the replaced buildings – also when the cash cannot pay it (the vanilla box shows `-` for a cash refusal). Pressing or
  releasing Shift updates the cursor cell at once, without moving the mouse. With the extra off (the default) Shift
  does nothing: that is why the owner's build 7 showed neither a ghost nor a cost over town buildings.
- **Removing**: the part that would disappear is **highlighted** (amber tint, mixed with what stays behind it); red
  when the removal would be refused. The demolish tool (#81, ui.md 16.7) tints what goes **green**
  (`GhostStyle::remove_ok`) instead of amber; refused it is red like every removal. The rail / road tools, which show no cursor before a press in
  the original, highlight the piece a click would remove.
- **Hovering a track tool before the press** (#31; rail, road, bridge, monorail, tunnel): the original shows only the
  mouse arrow (verified 2026-12-06, headless DOSBox: rail, S-Bahn, tunnel). The ghost shows the **start piece** a press
  on that cell begins the line with: the same `track_drag` command with length 0, pointing the way of the tool's last
  drag (direction 1 before the first drag; an axis for the axis-only tools), for the tunnel the whole tunnel that way;
  red when the start checks or the cash refuse it (e.g. a bridge or monorail start on the ground; the click then
  shows the start check's message `0x14/0x4E` or `0x4F`; in a Modern run the monorail tool explains instead where a
  line may start, #134, transport.md 3.8.2). It stays while a pressed line has not left its start cell. The
  tunnel tool above ground shows nothing (the tool refuses that click itself, `0x14/0x39`). Slopes already showed
  their footprint and ghost.
- **Super projects** (#32): the line of the dialog's pick as it stands **once finished** (elevated track, guideway,
  supports, both portals); see [`super-project.md`](super-project.md) 7.
- **Growing / shrinking** (owner addition 2026-12-05): in the station window of a large station, resting the mouse on
  **VERGR / EXPAND** shows the platforms the next stage adds, on **VERKL / REDUCE** highlights what the smaller stage
  takes away (red when refused); the window itself is never drawn over. Track extensions (drags from an
  existing line) and the office tower's storey choice are ordinary placements and show the same way.

## Option

`Optionen` → remake section → **BAUVORSCHAU / BUILD PREVIEW** (EIN / AUS), stored in `openA4.json` as
`extras.ghost_preview`. On by default in the remake; the vanilla reference keeps the original's cursor:

- a Classic run (KLASSISCH, `--classic`) turns it off for that run, like a preset (#92: Optionen has no Classic row);
- an `openA4.json` without the key reads it as `!classic_canvas`.

With the option off no code path of the preview runs (`WindowContext::ghost_preview()` is checked first), so the
tool screens are pixel-identical to the original's (test `[ghost][vanilla]`).

## How it works

No second rule set and no second sprite path:

1. **Validation on a copy.** `sim::cmd::preview(command, target, free, inspect)` is `validate()` (which runs the one
   `apply()` on copies of the state, the transport network and the city) plus a callback that sees the copy after the
   command. `Simulation::preview` mutes mod hooks like `check()`. `GameSession::preview_map` turns the copy's map
   layers into a `world::MapData` (`app::network_map_data`, the same conversion `map_data()` uses).
2. **Real rendering.** `app::render_preview` (`src/app/src/windows/map_preview.cpp`) finds the cells whose picture
   can differ (`changed_cells`: a byte of MB, MR, MH or MA, or the cell's DB / DR catalogue row), takes the canvas
   columns of their diamonds ± 32 px over the whole view height (so towers and tall sprites fit) and lets the game's
   `MapRenderer` draw that band from the current map and from the copy's map (with the magnifier and the tool's clip).
   The pixels that differ are the object.
3. **Refusals.** When the command is refused, the tool asks for the same command with `free = true` — the map
   editor's path of the same validation, without the cash, booking and material tests. If that passes, its picture is
   drawn red; otherwise the footprint is tinted. No reason text is drawn: the click shows the original's message box.
   A building command (`building_place`,
   `building_replace`) whose free run fails too gets its picture from `sim::city::building_sketch` (#78) on copies of
   the city and the network (`WindowContext::preview_network`): every cell of the area at the ground pick's level whose
   sprite the build mode does not keep (anything but ground, fields, houses, water, below the ground) becomes own land,
   a tower there loses its storeys, then the free click runs. Display only; nothing of the game changes.
4. **Drawing** (`src/app/src/tools/ghost.{hpp,cpp}`). The canvas is 8-bit indexed, so there is no alpha:
   - `PaletteMixer` computes each mix as the palette entry nearest (squared RGB distance) to the mixed colour, once per
     pair, cached for the current screen palette (a new palette - hour, season - builds a new cache). Mixes:
     `half(a, b)` 50:50, `red(a)` / `amber(a)` 45 % towards (240, 32, 32) / (255, 192, 48).
   - Styles: place = `half(after, map)`; refused place = `half(red(after), map)`; remove = `half(amber(map), after)`;
     refused remove = `red(map)`; demolish (#81) = `green(map)`, 45 % towards (48, 208, 64); footprint = `red(map)`.
   - Without a palette (test contexts) a checkerboard dither replaces the mixes (the new pixel on even `x + y`, the map
     or a fallback ink on odd).
   - Every changed canvas pixel is saved and restored exactly. The layers stack ghost picture → XOR outline;
     `MapToolWindow` lifts them top-down and paints them bottom-up on every change, so the XOR outline is never
     broken. A successful build repaints the map (`hide_outline` lifts everything first).

Cost: one extra copy-and-run of the command per cursor cell (the price preview already does one) plus two renders of
a column band; refusals one more of each.

## Code

| Where | What |
|---|---|
| `sim/commands/execute.hpp` | `cmd::preview` |
| `sim/simulation.hpp` | `Simulation::preview` |
| `app/session.hpp` | `GameSession::preview_map`, `network_map_data` |
| `app/windows/map_preview.hpp` | `MapPreview` (a `render::GhostPicture` with the result), `render_preview` |
| `app/windows/game_window.hpp` | `WindowContext::ghost_preview`, `preview_map` |
| `render/ghost.hpp` | `PaletteMixer`, `SavedPixels`, `draw_ghost`, `tint_points`, `changed_cells`, `render_ghost_picture` (shared with the map editor) |
| `sim/city/buildings.hpp` | `building_sketch` (a refused building as if its site were clear, #78) |
| `app/src/tools/ghost.hpp` | `plan_ghost`, `building_sketch_preview`, `GhostOverlay` |
| `app/src/tools/building_tools.cpp` | price box with the build-over total (also on a cash refusal), #78 |
| `editor_ui/ghost.hpp` | the map editor's ghost (`EditorGhost`, #65): dry run with `Document::try_command(c, &after)`, the same pixels |
| `app/src/tools/tool_session.cpp` | `MapToolWindow::show_ghost`, layering with the outline |
| `app/src/tools/track_tools.cpp` | hover start piece of the straight drags (`show_start_ghost`, #31) |
| `app/src/windows/station_window.cpp` | VERGR / VERKL hover preview |
| `tests/app/tools/building_tools_test.cpp` `[ghost]`, `tests/sim/city_buildings_test.cpp` `[ghost]` | building ghost valid / red on a town building (hotel, office tower), Shift total without moving, total on a cash refusal, hover unchanged with the extras off (#78); `building_sketch` |
| `tests/app/tools/ghost_preview_test.cpp` | mixes, styles and restore, changed cells, station tool valid / refused / removal, rail drag, hover start piece of every track tool valid / refused and its direction (#31), station stages, super-project finished line (#32), vanilla identity |

## Open points

- The super projects (windows 55 / 56) have no map cursor of their own: the dialog draws the finished line through
  its own `GhostOverlay`s (`app/src/tools/super_project.cpp`: the chosen pick's full ghost stays until ANNEHMEN or cancel, the hovered line is a second overlay at a quarter strength, `GhostStyle::place_faint`, #80; `WindowContext::preview_network`,
  `sim::transport::project_finished_line`; SP.4 and #32 in [`super-project.md`](super-project.md) 7). It follows
  BAUVORSCHAU like every ghost, no switch of its own (decision in super-project.md 6).
- The hover start piece of the track tools guesses the direction (the last drag's); a press shows the real line as
  soon as the mouse leaves the start cell.
- Vehicle placement tools are not covered (vehicles are not map objects in the layers).
