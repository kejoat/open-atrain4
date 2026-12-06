# Game UI work packages: windows, panels, tools, sound

The remake's map screen runs the simulation, the System menu, messages and a bank, but the owner's play test showed
what is missing or looks different from the original: the bottom-bar windows (Umsatz, Bericht in the original's form,
Filialen, Wachstum, Börse, Bank in `A4.FMT` form), the vehicle windows (buy, place, schedule), the left sub-menus, the
right panel's vehicle grid and info, the construction tool UI (tool windows, map cursor, preview) and all sound and
music. The behaviour is specified in [`../spec/ui.md`](../spec/ui.md) sections 8–19 (inventory in 8.1); the sim side
in [`../spec/transport.md`](../spec/transport.md), [`../spec/economy.md`](../spec/economy.md) and
[`../spec/city-and-market.md`](../spec/city-and-market.md). Track line: [`dependencies.md`](dependencies.md).

**Exit:** every window, panel and tool of ui.md 8.1 that the original uses exists in the remake, is drawn from its
`A4.FMT` record with the original renderer rules, matches a capture of the original at Classic 640×480 pixel for pixel
(palette indices recovered from the RGB values; moving parts such as the map view and the clock masked), and triggers
the same commands, messages and sounds; a scripted game on Berlin (build a line with two stations, buy and place a
train, set a schedule, open every bottom-bar window, take a loan, buy shares, buy a subsidiary) gives the same
simulation state hash as the same command journal run headless.

Status 2026-12-05: **G8 done** (Börse, commands `stock_open` / `stock_close`). **G0b done** (window framework,
registry with a stub per window, number printer, the new sim commands); still open from G0b: the renderer parts G0a has now specified (`P` widgets, `I`/`J` pictures, bar chart)
and the text input window 19, which needs the grid widget (registry entry `text_input` is a stub). Already there
before: `ui::FmtRenderer` (frame, boxes, lines, texts, hit boxes; no `I`/`J`
pictures, no `P` widgets), the desktop with background stack, hover, cursor and event poll, the map screen frame, the
message box, the System menu with the list windows, the remake's own windows (`app_window.hpp`: bank, report, options,
speed, pause, extras, info), the command layer with every construction, vehicle, schedule, share and bank command, the
VOC reader and the platform audio output. **G12 (sound and music):** `audio/sound_board.hpp` (clips, voices, music
rules, `music_volume` / `effects_volume` settings; the hooks still open for G8, G10, G11 and the news show are listed
in ui.md 18.3).

G1 (left sub-menus) status 2026-12-05: **done** in `src/app/src/windows/left_panel.cpp`: BUSSE & ZÜGE, BAUEN / PROJEKT
are non-modal windows (pictures `MENUC1B` / `MENUC3B` / `MENUC4B`, grids of ui.md 9, cells send
0x100 + k through the registry; the toggle buttons close them, BAUEN / PROJEKT switch the lower panel). Framework additions:
`GameWindow::on_map_redrawn` (the map redraw paints over x >= 32, so windows over it repaint) and `GameApp::press` offers
the event to open windows first like the poll. SYMBOLLEISTE (`DS:0x0EE4`, issue #29) is
`Settings::quick_menu`: the map screen draws `MENUQK` and polls its cells instead of the text panels (`ui::left_panel_hits`,
no window), 0x80..0x83 are ignored, and Optionen swaps the panels at once (`GameApp::apply_quick_menu`). The closed lower
panel keeps `MENUC4A` after PROJEKT (`DS:0x0EEE`, also in a full redraw). Open: the map view does not clip at x 128 (the
picture covers it).

G2b (stations and bus stops) status 2026-12-05: **done** in `src/app/src/tools/station_tools.cpp` (tool windows 33 / 38:
type icons 0x3EA + T, footprint, price at (104, 274) with the dash of a refused position, `station_tool`) and
`src/app/src/windows/station_window.cpp` (map click → window 85 / 86 / 87, `station_stage`). Framework addition:
`WindowContext::network()` (read-only transport model, default from `GameSession::network()`). The `I` pictures of the tool
windows and the office rows are drawn since 2026-12-05 (ui.md 2.10, `src/ui/src/tile_picture.cpp`). Open: the station rename (needs a command), the status texts of `3c1f:095a`.
G3 (vehicles and schedules) status 2026-12-05: **implemented on the G2a branch** (`feat-ui-g3`): purchase 32 / 37,
placement 31 / 36 with reversal marks, schedules 34 / 39 with windows 28 and 23, pixel and behaviour tests on
synthetic data; framework additions identical to G13's (`WindowContext::network()` / `vehicle_texts()`,
`GameSession::network()`, `vehicle_texts.hpp`). Open: model pictures, stop-list editing (no sim command), renaming
(no command), the exact look of window 23 (ui.md 16.4 remake note).

## Reference material

- **Captures of the original:** one per window and state, taken in Windows Sandbox (DOSBox, raw 640×480) and kept
  locally next to the other captures (game screenshots are never committed). Every package compares against them.
  Missing captures are requested from the coordinating session; agents do not use the sandbox themselves.
- **Oracle:** the Unicorn runner on the memory snapshots (`original/tools/oracle/unicorn_runner.py`) runs single
  routines of the original. Already used for the number printer (ui.md 8.2). Content hooks that only compute values
  (totals, chart scales, fees) are cheap to check this way; whole windows are not (the original reads `A4.FMT` from
  disk and saves backgrounds in EMS), so pixels are checked against the captures.

## File split (so 3–5 packages can run in parallel)

`game_app.cpp` stays the screen owner and gets **one** change (G0): its `dispatch` hands every window, panel and tool
event to a registry. After G0 no package edits `game_app.cpp`, `game_app.hpp`, `texts.cpp` or a shared `CMakeLists.txt`.

| Path | Content | Owner |
|---|---|---|
| `src/app/include/oa4/app/windows/game_window.hpp` | `GameWindow` interface (open, update → keep / close, daily / hourly refresh, modal or not), `WindowContext` (desktop, session, `FmtRenderer`, fonts, palette switch, sound board, `issue(command)`, message queue) | G0 |
| `src/app/src/windows/registry.cpp` (+ `window_manager.cpp`, `stubs.cpp`, `factories.hpp`) | table event code → factory, **pre-filled by G0 with one entry per window of ui.md 8.1**, each pointing to a stub in its own file | G0 (later packages do not edit it) |
| `src/app/src/windows/<name>.cpp` (+ `tests/app/windows/<name>_test.cpp`) | one window or panel each: `sales_bar`, `report`, `subsidiaries`, `growth`, `stock_market`, `bank`, `left_panel`, `vehicle_panel`, `text_input`, `options`, `speed`, `pause_program`, `quit`, `info`, `map_window_options` (20–22, 27, CODES; the right panel itself: `map_panel` + `game_app_panel.cpp`), `station_window` (86 / 87, map click) | the package of that window |
| `src/app/src/tools/<name>.cpp` (+ tests) | `tool_session` (G2a), `track_tools`, `station_tools`, `building_tools`, `super_project`, `vehicle_tools`, `schedule_tools` | G2a / G2b / G2c / G3 |
| `src/app/src/audio/sound_board.cpp` | VOC clips, voice clips, music state machine (ui.md 18) | G12 |
| `src/ui/src/fmt_widgets.cpp`, `fmt_pictures.cpp`, `number_print.cpp`, `bar_chart.cpp` | `P` widgets, `I`/`J` pictures, the number printer, the month bar chart | G0 |
| `src/sim/...` | new commands: G0 **declares all of them** (`report_open`, `subsidiary_market_open`, `growth_open`, `subsidiary_buy`, `subsidiary_sell`, `super_project_start`) ; the three openings run their sim effect (ui.md 8.4), the Super Project command is refused with `not_specified` until G2c fills in its sim file (G6 implemented the trade commands) | G0, G6, G2c |

`src/app/src/{windows,tools,audio}/*.cpp` and `tests/**/*_test.cpp` are globbed, so new files need no CMake edit.
Window texts come from `A4.FMT` and the EXE string tables of the edition; remake-only strings live in the window's own
file (de + en), not in `texts.cpp`. The integrating session merges package branches; a package that needs a shared file changed asks
for it in its report instead of editing it.

## How to add a window (after G0b)

1. Find the window's entry in `src/app/src/windows/registry.cpp` (name, trigger event, first `A4.FMT` id, opening
   command). Do not edit the table; if an entry is missing, ask the integrating session.
2. Replace the body of the entry's factory in its own file (`src/app/src/windows/<name>.cpp` or
   `src/app/src/tools/<name>.cpp`, declared in `windows/factories.hpp`): return your `GameWindow` subclass
   (`oa4/app/windows/game_window.hpp`) instead of `make_stub_window` / `make_legacy_window`. Helper classes stay in
   the same file (anonymous namespace); a second file in the same folder is picked up by the CMake glob.
3. `open()` draws the `A4.FMT` records with `draw_fmt(ctx, id, at)` after `set_hit_offset(origin)` (the hit origin of
   the spec, e.g. (32, 192) for the bank) and returns `Step::keep`; `on_event()` gets the hit ids (1000 + record
   index, grid ids) and returns `Step::close` to close. Esc and a right click close a modal window without reaching
   `on_event`; `close_rule()` = `any_event` for banners. The default `close()` restores the drawn windows in reverse
   order; the manager then redraws the map.
4. Everything else goes through `WindowContext`: `issue(command)` for every state change (never write the
   `GameState` directly, so replays stay identical), `message` / `own_message`, `play_sound`, `set_palette`,
   `open_window(name)` for a child window (e.g. `text_input`), `session()` for reading values.
5. Non-modal windows (`modal()` = false, the Umsatz bar) keep the hit offset at (0, 0); their ids are polled with the
   map screen's tables and `on_day` / `on_hour` refresh them. Numbers use `ui::draw_number` with the wrapper of the
   spec (`ui/number_print.hpp`).
6. Remake-only strings live in the window's file (de + en); tests go to `tests/app/windows/<name>_test.cpp` (globbed).
   The registry test (`tests/app/windows/window_framework_test.cpp`) checks that every entry still opens and closes.
7. **Map tools** (G2a): derive from `tools::MapToolWindow` (`src/app/src/tools/tool_session.hpp`). It draws window
   k + 30 at (16, 16), adds the map view (right of the window) as event 0xA0 in held mode, hands the tool the
   screen cell (x, ys) under the mouse (`on_cursor`, `on_press`, `on_release`), handles the mode buttons 0x3E8 /
   0x3E9, and offers `show_outline`, `mark_buttons` (the green marks of `1822:1362`), `show_price` and `build` (issue
   + the original's message + map repaint). Framework hooks it uses: `GameWindow::on_poll`,
   `WindowContext::check`, `map_viewport`, `paint_map`.

## Packages

Sizes: S < 300, M 300–800, L > 800 lines of C++ and tests. "Pixel test" = the remake's Classic 640×480 frame in that
state against the capture of the original, identical in every unmasked pixel.

| # | Package | Needs | Done when | Size |
|---|---|---|---|---|
| G0a | **RE remainder for the renderer** (docs only): `I`/`J` pictures (`2282:3422`), `P` widgets 0–13, 20, 73–83 (`1822:16e8`, `1822:2568`), the month bar chart (`1822:26e0`), the tool cursor outline (`1e54:0818`), the button mark routines (`1822:1326`, `1822:1340`) | Ghidra, oracle | ui.md 2.3 / 8 / 16.3 complete for these, values that can run alone checked in the oracle *(verified: oracle)* | M |
| G0b | **Window framework**: registry and stubs, `GameWindow` / `WindowContext`, modal loop semantics of the original (own event loop per window, close in reverse order, map redraw on close, view-bounds changes per open window), number printer (ui.md 8.2 table as unit test), text input window 19 (8.3), the new command declarations, `dispatch` routed through the registry | G0a for widgets / pictures / chart (can start with the rest) | every bottom-bar, sub-menu and tool event reaches its stub; number printer test passes the oracle vectors; window 19 pixel test; existing app tests green | L |
| G1 | **Left panel sub-menus** (ui.md 9): 0x80 / 0x82 / 0x83 toggles, `MENUC1B` / `MENUC3B` / `MENUC4B`, the three grids → tool events, quick panel `MENUQK`, map view left edge 128, hover | G0b | pixel tests: each sub-menu open (upper, Bauen, Projekt) and the quick panel, with and without hover; behaviour test: every grid cell sends 0x100 + k | M |
| G4 | **Umsatz sales bar** (ui.md 11): stages 0–3, non-modal, map view shrinks, clip with open sub-menu, series / period buttons, daily refresh, cash / SOLL / STEU, graph | G0b (G0a chart) | pixel tests for stages 1, 2, 3 (and stage 3 with the Bauen menu open); refresh test across a day; values = oracle of `4e91:0542` | M |
| G5 | **Bericht** (ui.md 12): five windows 73–77 at their positions, charts, values, Esc-only close, `report_open` command (balance sheet recompute), the annual report on 1 April uses the same windows; removes the own report window | G0b (G0a chart) | pixel test of the report on the Berlin start and after a year; lock-step check of `report_open` (loan limit after opening = original) | M |
| G9 | **Bank in `A4.FMT` form** (ui.md 15.2): windows 83 / 84, `ENTRBANK.VOC`, existing logic moved into `windows/bank.cpp` | G0b | pixel tests: bank open, after a digit change, with a loan; existing bank tests green | S |
| G12 | **Sound and music** (ui.md 18): sound board on the platform audio output, `TURNPAGE` / `STOCK` / `ENTRBANK` / `NEWS` / `DIGIT` clips, message-box voice (played before the wait, Esc / right click stops), music state machine with tracks 1–11, speed > 61 rule, loop, options MUSIK value, mute for headless runs | G0b (sound board interface) | unit tests of the music state machine against the trigger table; a headless run logs the same trigger sequence as a scripted original run (DOSBox log, requested capture); audible check by the owner | M |
| G13 | **Right panel vehicle grid and info** (ui.md 10): number grid with on-map colouring, TRAIN / BUS choice, follow vehicle, vehicle info at stage 3 | G0b | pixel test against the Berlin capture with a vehicle chosen (TYP / KM/H / ST / PASSAGIERE / KOST / ERTRAG); stage 2 and stage 1 tests | M |
| G2a | **Tool session and track tools** (ui.md 16.1–16.3): session loop, tool windows 30, 35, 50, 51, 54, map cursor footprints and XOR outline, held-mode drag with preview, build / remove mode, price box, Esc / right click end; issues `track_drag` / `track_slope` | G1, G0a cursor | pixel tests: each tool window, cursor on flat and raised cells, a drag in progress; behaviour: the issued commands equal the original's inputs for scripted drags (compare with the M9.1 oracle cases) | L |
| G7 | **Wachstum** (ui.md 14): window 80, graph, bars, counts, city / company name edit, `growth_open` | G0b | pixel test (Berlin start); lock-step check of `growth_open` | M |
| G8 | **Börse** (ui.md 15.1): hours check, `STOCK.256` on `PLTJ.COL`, windows 81 / 82, list paging, quantity entry, buy / sell, restore of screen and palette, news 0x26 on close | G0b, G12 for the clip (optional) | pixel tests: market open, a row chosen, buy confirmation; behaviour: `shares_buy` / `shares_sell` issued with the original's quantities | M |
| G10 | **System-menu windows in `A4.FMT` form** (ui.md 17): 93 options, 10 speed, 11 pause program (+ banner 15 when it fires), 13 quit confirmation, banner 27 fast forward, 20 / 21 / 22 map-window windows; the remake's Extras keep their own content in the same look | G0b | pixel tests per window against the System-menu captures; settings round trip unchanged | M |
| G2b | **Stations and bus stops** (ui.md 16.2, 16.6): tool windows 33, 38 with type icons and validation status, station / bus-stop window 86 / 87 from a map click (position rule, name edit, expand / reduce) | G2a | pixel tests of both tool windows, both station windows; behaviour: `station_tool` / `station_stage` issued as in the M9.1 oracle cases | M |
| G2c | **Buildings, land, airport, port, Super Projects** (ui.md 16.2, 16.5): windows 40–49, 52, 53, 55, 56, variant icons, storey rows of the office tool, land rectangle; `super_project_start` command after the RE of `5051` dialog inputs | G2a | pixel tests of every window; behaviour: `building_place` / `land_buy` inputs as in the building-tool oracle cases; Super Project start compared with the original in the oracle | L |
| G3 | **Vehicles and schedules** (ui.md 16.4): purchase 32 / 37, placement 31 / 36 (reversal marks), schedules 34 / 39 with window 28 (months) and 23; finishes the RE of `36bd` (button map, stop list editing, statistics fields) | G2a (cursor), G13 (grid widget) | pixel tests: each window in buy / sell / place / remove / schedule states; behaviour: `vehicle_*` and `schedule_*` commands equal the original's for a scripted session | L |
| G6 | **Filialen** (ui.md 13): RE of `5388` (prices, fees, buy placement, the byte tables), sim commands `subsidiary_market_open` (the list rebuild with its RNG draws), `subsidiary_buy`, `subsidiary_sell`, windows 78 / 79 | G0b | lock-step: opening the window and buying / selling give the original's state and RNG position; pixel tests of list and detail in both modes | L |
| G11 | **Spielinfo** (ui.md 17): windows 5–9 (overview map at 1/8 and 1/4, line map, schedule diagram, name bar), music track 7, BMP export (29, 59, 92) | G0a (widget 83), G12 | pixel tests per sub-window; BMP export writes the same file as the original (oracle or DOSBox, requested) | L |

G6 status (2026-12-05): done. Windows 78 / 79 match the Como capture pixel for pixel (VERK, empty FABRIK); buy and
sell (`sim/city/trading.hpp`) reproduce the original's runs in the Unicorn oracle (bookings, refusals, the sales limit,
the construction-check quirk, the one draw of a buy); the session now loads and saves the subsidiary table (AV) and the
window's choices (AV 0x017C…0x0182). Open: the track drag. The factory demolition matches the original in a lock-step run
(Seattle, Vancouver; issue #55).

G10 status (2026-12-05): done for 93, 10, 11 + 15, 13, the text input 19 and the BMP export window 29 / 59 / 92 (ui.md 17); the pixels were checked against the captures by eye (no PNG reader in the tests, the captures are local), the behaviour by unit and app tests. Open: the music / effects volume row of Optionen (needs the G12 settings fields), the MUSIK buttons calling `audio()->play_music`, windows 20 / 21 / 22 / 27 (right-panel buttons, not System-menu windows), captures of window 19, 29 and banner 15 for the hypotheses of ui.md 17.

New-game list (owner report 2026-12-05, branch `feat-map-list-import`): *Neues Spiel* lists the maps of every imported
edition (German CD + English floppy: 12, the floppy's Como and Vancouver after the CD's ten, shared maps once) and mod
maps; a list longer than ten rows gets the original-style scroll column (ui.md 5.4, remake extra; mouse wheel too).
This also closes the "more than ten mod maps" limit. Ten or fewer entries stay pixel-identical.

## Parallel groups

At most 5 packages at a time, each in its own worktree and files (table above):

1. **Wave 0:** G0a (RE, docs only) and G0b (framework) in parallel; G0b leaves the widget / picture / chart parts
   until G0a has specified them.
2. **Wave 1 (after G0b):** G1, G4, G5, G9, G12. G4 and G5 need the bar chart from G0a.
3. **Wave 2:** G2a (needs G1), G7, G8, G10, G13.
4. **Wave 3:** G2b, G2c (both need G2a), G3 (needs G2a and G13), G6, G11.

Sim files: only G0b declares commands; G6 owns the subsidiary trading sim code and G2c the Super Project start, which
are in different files. Captures needed per wave are requested before the wave starts.

## Open RE questions (also in the spec sections)

Resolved by G0a (2026-12-05, ui.md 2.8–2.11, 8.1, 8.4, 10, 11, 15.1, 16.4, 18.2): charts and grids, `P` widgets,
`I`/`J` pictures, the sales bar rows and graph, the schedule and Börse button maps, news 0x26, right-panel refresh and
0xDF, windows 89–91 (unreachable) and 85 (used), music 9 (never) and 11 (weekend), the three opening side effects
(oracle). Still open:

- The tool cursor outline `1e54:0818` and the per-mode details of the building pictures (`2282:4072`).
- Filialen (G6, 2026-12-05, ui.md 13, city-and-market.md 3.5): resolved except the drag of the list track
  (`337a:022a`) and the stack word the first market row's growth divides by.
- The growth graph's data and the population factor of Wachstum.
- The meaning of `DS:0x0FA4` (blocks the TRAIN / BUS toggle at stage ≤ 2) and of Börse event 0x40 (`DS:0x16C2` = 8,
  a market crash; the remake leaves it out).
- A remake-against-original lock-step of `report_open`, `subsidiary_market_open` and `growth_open` once the commands
  exist (G5, G6, G7); the oracle has fixed the state right after opening.
