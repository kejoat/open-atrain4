# Ghost preview and removal highlight (post-1.0 item P2)

Remake extra, display only: no rule changes, nothing in saves. Owner idea 2026-12-05, built ahead of 1.0 (owner
decision 2026-12-05: post-1.0 extras may be built now).

## What the player sees

- **Placing** (rail, road, tunnel, bridge, monorail drags and slopes, stations and bus stops, every building and
  project tool 10–18, airport, port, land): the object as it would come out is drawn **semi-transparent** at the
  cursor, under the original's XOR outline. A drag shows the whole line, an office tower its chosen storeys.
- **Refused**: the same object **tinted red**, with the **reason** in a small white box beside the mouse (the
  original's message text, the one a click would show; the remake's own `HIER NICHT MÖGLICH.` / `NOT POSSIBLE HERE.`
  when the original has none). When the object cannot even be computed (blocked ground), the footprint cells are
  tinted red instead.
- **Removing**: the part that would disappear is **highlighted** (amber tint, mixed with what stays behind it); red
  with the reason when the removal would be refused. The rail / road tools, which show no cursor before a press in
  the original, highlight the piece a click would remove.
- **Hovering a track tool before the press** (#31; rail, road, bridge, monorail, tunnel): the original shows only the
  mouse arrow (verified 2026-12-06, headless DOSBox: rail, S-Bahn, tunnel). The ghost shows the **start piece** a press
  on that cell begins the line with: the same `track_drag` command with length 0, pointing the way of the tool's last
  drag (direction 1 before the first drag; an axis for the axis-only tools), for the tunnel the whole tunnel that way;
  red with the reason when the start checks or the cash refuse it (e.g. a bridge or monorail start on the ground:
  the start check's message `0x14/0x4E` or `0x4F`). It stays while a pressed line has not left its start cell. The
  tunnel tool above ground shows nothing (the tool refuses that click itself, `0x14/0x39`). Slopes already showed
  their footprint and ghost.
- **Super projects** (#32): the line of the dialog's pick as it stands **once finished** (elevated track, guideway,
  supports, both portals); see [`super-project.md`](super-project.md) 7.
- **Growing / shrinking** (owner addition 2026-12-05): in the station window of a large station, resting the mouse on
  **VERGR / EXPAND** shows the platforms the next stage adds, on **VERKL / REDUCE** highlights what the smaller stage
  takes away (red + reason when refused); the window itself is never drawn over. Track extensions (drags from an
  existing line) and the office tower's storey choice are ordinary placements and show the same way.

## Option

`Optionen` → remake section → **BAUVORSCHAU / BUILD PREVIEW** (EIN / AUS), stored in `openA4.json` as
`extras.ghost_preview`. On by default in the remake; the vanilla reference keeps the original's cursor:

- choosing *Klassisch 640×480* turns it off (and back on when the Classic canvas is left), like a preset;
  the player can still switch it on in Classic afterwards;
- `--classic` turns it off for the run;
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
   drawn red; otherwise the footprint is tinted. The reason comes from the first (non-free) result's message pair,
   resolved and wrapped like a message box (`ui::resolve_message`).
4. **Drawing** (`src/app/src/tools/ghost.{hpp,cpp}`). The canvas is 8-bit indexed, so there is no alpha:
   - `PaletteMixer` computes each mix as the palette entry nearest (squared RGB distance) to the mixed colour, once per
     pair, cached for the current screen palette (a new palette - hour, season - builds a new cache). Mixes:
     `half(a, b)` 50:50, `red(a)` / `amber(a)` 45 % towards (240, 32, 32) / (255, 192, 48).
   - Styles: place = `half(after, map)`; refused place = `half(red(after), map)`; remove = `half(amber(map), after)`;
     refused remove = `red(map)`; footprint = `red(map)`.
   - Without a palette (test contexts) a checkerboard dither replaces the mixes (the new pixel on even `x + y`, the map
     or a fallback ink on odd).
   - Every changed canvas pixel is saved and restored exactly. The layers stack ghost picture → XOR outline → reason
     box; `MapToolWindow` lifts them top-down and paints them bottom-up on every change, so the XOR outline is never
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
| `app/src/tools/ghost.hpp` | reason box, `plan_ghost`, `GhostOverlay` |
| `editor_ui/ghost.hpp` | the map editor's ghost (`EditorGhost`, #65): dry run with `Document::try_command(c, &after)`, the same pixels |
| `app/src/tools/tool_session.cpp` | `MapToolWindow::show_ghost`, layering with the outline |
| `app/src/tools/track_tools.cpp` | hover start piece of the straight drags (`show_start_ghost`, #31) |
| `app/src/windows/station_window.cpp` | VERGR / VERKL hover preview |
| `tests/app/tools/ghost_preview_test.cpp` | mixes, styles and restore, changed cells, station tool valid / refused / removal, rail drag, hover start piece of every track tool valid / refused and its direction (#31), station stages, super-project finished line (#32), vanilla identity |

## Open points

- The super projects (windows 55 / 56) have no map cursor of their own: the dialog draws the finished line through
  its own `GhostOverlay` (`app/src/tools/super_project.cpp`, `WindowContext::preview_network`,
  `sim::transport::project_finished_line`; SP.4 and #32 in [`super-project.md`](super-project.md) 7). It follows
  BAUVORSCHAU like every ghost, no switch of its own (decision in super-project.md 6).
- The hover start piece of the track tools guesses the direction (the last drag's); a press shows the real line as
  soon as the mouse leaves the start cell.
- Vehicle placement tools are not covered (vehicles are not map objects in the layers).
