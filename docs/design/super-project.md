# Super Project: editor support and placement in the game (design draft)

Status 2026-12-06: **RE done (SP.0); SP.1 (sim + game dialog), SP.2 (editor commands), SP.3 (validator), SP.4
(ghost line and main-map pick) and the build-over extra (issue #33) done**, SP.5 open (package M9.15 in [`../roadmap/m9.md`](../roadmap/m9.md);
section 7 below). Owner decisions 2026-12-05: E10 (b), the Super Project is editable in the map
editor ([`map-editor.md`](map-editor.md) section 10); the post-1.0 work, including this RE, may start now (this replaces
the earlier "only after 1.0"). Binding: ADR 0008 (Extras are off by default, Classic behaviour is the default), ADR 0009
(vanilla bit-exact). The behaviour is specified in [`../spec/super-projects.md`](../spec/super-projects.md) (cited as
*SP n* below); this file only plans the remake side.

## 1. What is known (summary of the spec)

| Topic | Fact | Spec |
|---|---|---|
| Projects | p = 0 **HGV** (manual: Starlight; English build EURO-TGV), p = 1 **Schwebebahn** (Mag-Lev); 12 saved words each at `DS:0x1C02` / `0x1C1A` (AV `0x12CA…0x12F9`); state 0 none, 1 building, 2 finished | SP 1, 2 |
| Placement in the original | **only in the dialog** (windows 55 / 56): two direction buttons (d = 3 or 5, the two diagonal axes; no other rotation) and a click on the reduced map (rows 6…126). The click picks the 45° diagonal through the cursor; the line always starts on the edge of the reduced map (row 6, or column 0 / 127) and runs to the opposite map edge: 248 start positions per direction. The main map offers nothing | SP 4.2 |
| Stored point | P = start cell − (0, 6) (reduced-map row), not a line cell; head cell H = start at ACCEPT | SP 2, 4.2 |
| Level | L = 3 if levels 3 and 4 are free along the line, else 4 if 4 and 5 are free, else refused (message 0x16/0x39); track at L + 1, guideway at L | SP 4.3 |
| Costs | survey **from P** (a parallel diagonal three columns away, usually five cells longer: quirk), five i16 lines, total = i16 sum × 2,500 / 3,750; a sum above 32,767 gives a **negative total that ACCEPT credits** (quirk; one real pick on the Berlin start) | SP 4.4 |
| ACCEPT | refused when the other project has the same direction and P (any state); `cash_check_afford`; L > 0; `book_expense(0, total)`; state 1 | SP 4.5 |
| Construction | Mon–Fri, HGV 16:00, Schwebebahn 15:00: one cell per call; a blocked cell is retried silently every working day; no cancel; a blocked start cell stalls for good (quirk) | SP 5 |
| Completion | portals 0x08 at start and last cell (L + 1), slot 50 / 51 with model 53 / 54, five cars at the last cell | SP 6 |
| Effects | the train (earns only with a station on the line); HGV window news 0x2D (one-shot, at ACCEPT) and 0x55 (repeats weekly on opening the finished window: phase +1 and A-IV price rise, quirk); nothing else | SP 4.6, 7 |
| Line guard | rail tools cannot change the guideway part; **tunnel parts are not protected** (quirk) | SP 7 |

Verified: dialog 6,000 oracle cases, 3,000 arithmetic cases, 1,004 complete lines on three maps, and a DOSBox run on
Berlin (pick, cost lines, cash refusal, ACCEPT, one cell per working day, completion, trains, news) (SP 10).

## 2. RE gaps of the earlier draft – resolved

1. Placement: the dialog's reduced map only (item above); pixel ↔ cell mapping, preview and direction in SP 4.2.
2. Rotation: only d = 3 / 5; at the map edge the line ends (step returns 1) and the portal is set there (SP 4.2, 5.2).
3. Save record: all 24 words are saved; offsets in SP 2 (saves.md corrected, it called them "stock orders").
4. Blocking mid-build: silent retry, no message or news; there is no competitor in the simulation (SP 5.3). News ids:
   0x2D and 0x55 (HGV only); messages 0x39 (unsuitable site / duplicate) and 0x0C (cash).
5. Effects after completion: SP 7 (no hidden growth bonus or maintenance).
6. ACCEPT rules: SP 4.5 (also the stale-words duplicate case and the negative total).
7. Oracle and DOSBox runs: SP 10. Remaining small open points: SP 11.

## 3. (a) Editor part (Classic, E10 b)

Tool "Super Project" in the editor (M9.3 shell), through editor commands with undo (E2):

- **Set** a project p: direction flag, start position (one of the 248 edge positions per direction; P = start − (0,
  6)), level (computed by the SP 4.3 rule on the current map; refuse the tool action like the original when no level
  is free), and a stage:
  - state 0: only the words (L = −1 or the chosen level, cost lines from the survey);
  - state 1 with k cells: replay the build step (SP 5.2) k times from H = start in free mode (no booking); a blocked
    cell ends the replay and the project waits there, as in the game;
  - state 2: replay to the edge, then the completion (SP 6: portals, slot record).
- **Clear**: remove the replayed pieces (the extra track piece behind the start included), the supports, the portals,
  the slot 50/51 record; state 0, L = −1. State 0 is also the default on new maps.
- **Stage slider** 0..n cells (n = cells to the edge from the replay, not the survey n); cost lines shown, not booked.
- **Vehicles** (slots 50/51): only in state 2; model 53/54 fixed; name and schedule editable like other vehicles (M9.8
  rules).

Validator rules (M9.10, format tier plus buildable tier) so that the original loads and continues the map: state ∈ {0,
1, 2}; flag ∈ {0, 1}; start on an allowed edge position and P = start − (0, 6); L ∈ {3, 4} (−1 allowed in state 0); the
level rule of SP 4.3 is applied when the tool creates a project, the validator does not re-check it (the original never
does) but the replay must reproduce the stored pieces; H on the line and inside the map; the two projects differ in (flag, P) (else the
second ACCEPT would have been refused); slot 50/51 holds the project train iff state 2 (model, five cars on the line,
d values as SP 6 or a running state on the line); portals 0x08 iff state 2; warnings: negative total (SP quirk 2), a
start cell that stalls for good (SP 5.3), cells ahead of H that are blocked now. Save as of an original map only (E8),
so original folders stay vanilla.

## 4. (b) Remake extra: place the Super Project on the main map (Extras, off by default)

Option in the Extras menu (ADR 0008), off by default; with it off the original dialog is the only way.

- **Cursor → pick**: a cursor cell C determines the pick uniquely: walk back from C against d to the first allowed
  start position (row 6, or column 0 for d = 5 / 127 for d = 3). Cells on rows 0…5 or 127 cannot be picked (the
  original never offers them).
- **Ghost preview**: the line from that start to the map edge, at level L + 1 (track) and L (guideway), with the
  supports where SP 5.2 step 5 would put them.
- **Per-cell validity**: red where SP 4.3 fails at L or L + 1 (with the reason: building/tower, track, sprite);
  amber for the start-cell stall (SP 5.3) and for `MA` ≠ 0 cells that pass the level check but would stall the step;
  green otherwise. Valid when the level rule gives a level.
- **Rotation**: key toggles d = 3 / 5 (the original has no other axis).
- **Cost display**: the five lines and the total exactly as the original computes them – from the survey from P
  (quirk 1, not the ghost cells) with the i16 wraps (quirk 2) – next to the current cash; ACCEPT disabled when
  `cash_check_afford` would fail.
- **Command**: `super_project_pick {project, flag, start}` (new) and the already declared `super_project_start
  {project}` (G0, [`../roadmap/game-ui.md`](../roadmap/game-ui.md); = ACCEPT) in the command layer (M8.0), the same
  functions as the dialog path, so the result is replayable, scriptable by mods and testable
  headless. Classic behaviour stays bit-exact with the extra off.
- Preview code is a pure function over the map (no mutation), shared with the editor tool.

## 5. Package rows

| # | Package | Needs | Done when |
|---|---|---|---|
| SP.0 | RE ([`../spec/super-projects.md`](../spec/super-projects.md)) | Ghidra, oracle, DOSBox | **done 2026-12-05** |
| SP.1 | `sim`: pick (cursor geometry and start positions), level rule, survey and i16 cost lines, ACCEPT, build ticks, completion, news 0x2D/0x55 hooks, state serialisation | SP.0, M8.0 | oracle comparison on the 12 maps: every start position × direction × project gives the same words, messages and bookings; whole lines to completion equal the original (pieces, slot, portals) |
| SP.2 | Editor tool, free-mode step replay, vehicles 50/51 | SP.1, M9.3 | undo restores the state hash; replayed lines equal the original step function |
| SP.3 | Validator rules of section 3 | M9.10, SP.2 | a good and a bad fixture per rule; all original maps report no errors |
| SP.4 | Main-map placement extra (cursor → pick, ghost, colours, cost) | SP.1, M8.0, M9.3 | off by default; with it on, the resulting state equals the dialog path for the same pick (test); render test of the ghost on synthetic data |
| SP.5 | DOSBox acceptance | SP.3 | an editor map with a finished and a half-built project loads in the original, builds on, the train runs |

## 7. Implementation (2026-12-05)

- **sim** (`sim/transport/super_project.hpp`): reduced-map geometry (`reduced_line`, `reduced_pick`), allowed starts,
  `pick_through_cell` (SP.4), blocked test, terrain class, level rule, survey from P, i16 cost lines and total, the
  dialog steps (direction, pick with the Schwebebahn quirk, ACCEPT plan), build step with the project supports
  (`Builder::project`), completion, the main-loop ticks 14 / 15 (`World::on_super_projects`, Mon–Fri 15:00 / 16:00),
  the editor replay, the line guard in the rail tools' piece writer (`454e:175a`, stored L and P of both projects in
  every state) and a pure preview with per-cell validity. The 24 words live in `GameState::super_projects` and are
  saved at the AV offsets of SP 2; the new game sets L = −1 for projects in state 0. Commands `super_project_pick`,
  `super_project_start` (books category 0, a negative total credits, HGV news 0x2D) and `super_project_open` (HGV news
  0x2D / 0x55, also the weekly repeat of quirk 7 through the news tables).
- **game dialog** (`app/src/tools/super_project.cpp`, ui.md 16.5): windows 55 / 56 with the direction mark, the
  network-map colours of the reduced map, hover line (XOR 0x90, hypothesis), pick line 0xB7, the cost lines and total,
  the state labels; input is ignored outside state 0.
- **editor** (`editor/super_project_commands.hpp`): `set_super_project {project, flag, x, y, state, cells}` (start
  cell S; replay in free mode on a copy, nothing changes when refused) and `clear_super_project {project}`; one undo
  step each; `project_line_cells` gives the line length. Editor shell tool **P** (`editor_ui/super_project_tool.hpp`):
  a click sets the chosen project on the line through the cell (clear + set, one undo step), the right button clears
  it, the panel chooses project, direction, stage and cells and shows the words, total and line length. The cursor
  shows the ghost line of a click (SP.4, `SuperProjectTool::preview` = `project_preview`): the line's cells as
  diamonds on its track level, in the brush colour, the marker colour where the level rule fails, the selection colour
  where the build step would wait.
- **validator** (SP.3): F-PROJECT-RECORD, B-PROJECT-WORDS (oddity: L 0 in zeroed records is allowed), F-PROJECT-TRAIN,
  B-PROJECT-LINE, B-PROJECT-DUPLICATE, B-PROJECT-STALL, B-PROJECT-NEGATIVE ([`../modding/map-rules.md`](../modding/map-rules.md)).
- **SP.4** (2026-12-06): `pick_through_cell`, `project_preview` (for a refused pick it tests the cells on level 3 or
  4, whichever runs farther before its first failing cell: `cell_level`) and `project_finished_line` (#32, below) in
  `sim`; no rule of their own. In the game the dialog (windows 55 / 56) draws
  the ghost through the P2 machinery ([`ghost-preview.md`](ghost-preview.md)): `WindowContext::preview_network` runs
  `project_finished_line` on a copy of the network and renders before / after with the real map painter
  (`GameSession::preview_network`); the style comes from `check(super_project_pick)` (refused: red; the message
  text only after a click, as in the original), the per-cell flags of `project_preview` tint the cells' diamonds on the track level (red: level
  rule fails, amber: the build step would wait). The stored valid pick (L > 0) keeps its **full ghost until ANNEHMEN or cancel** (#80;
  its own `GhostOverlay`), and the hovered line is drawn beside it in a second overlay at a quarter strength
  (`GhostStyle::place_faint`; refused hovers stay red; in full while no pick is stored; a hover equal to the pick adds
  nothing), so both stay distinguishable. Nothing outside state 0 or over the window; closing the window or ACCEPT (state 1) lifts both. Switches: the ghost follows **BAUVORSCHAU** (P2, display only); the
  main-map pick is the new Extras switch **PROJEKT AUF KARTE / PROJECT ON MAP** (`extras.project_map`, off by
  default): a cell of the main map outside the window (picked on the plane of level 4) gives the pick through
  `pick_through_cell`, drawn as the hover line on the reduced map too; a click issues the same `super_project_pick` as
  the reduced map, R turns the direction (= the other direction button). With both off nothing of it runs (test
  `[project][vanilla]`). While the main-map cursor hovers a pickable cell the window's own cost fields show that
  pick's estimate (ui.md 16.5; issue #18), with PROJEKT ÜBERBAUEN also the buy-out panel's ABLÖSE / MIT ABLÖSE.
- **Finished line** (#32, 2026-12-06): the ghost is the line **as it stands once finished**, not only up to the first
  cell where the build would wait. `project_finished_line` runs the game's build step (5.2) from S to the edge with
  its step-3 test left out (one flag in the same function, `build_step(…, through)`), then the completion (6: both
  portals, the slot record); the cells the step-3 test refuses now (blocked at L, track at L + 1, `MA` ≠ 0, terrain
  class 4, the start-cell rule) get their track pieces back afterwards, so the obstacle stays in the picture, tinted
  red / amber by `project_preview` as before. With nothing in the way the copy equals the game's replay plus completion
  byte for byte (test). A refused pick shows its whole line on `cell_level` in red. The project builds no stations:
  stations the player has on the line are obstacles (terrain class 4) and stay as they are. The editor tool P still
  shows its cell diamonds (open). Tests: `tests/app/tools/ghost_preview_test.cpp` (valid / refused render, chosen ghost stays while hovering elsewhere and goes on cancel / ACCEPT (#80), main-map pick = dialog pick,
  vanilla identity), `tests/sim/super_project_test.cpp`, `tests/editor_ui/super_project_tool_test.cpp`.
- **Build over** (issue #33, 2026-12-06; spec [SP 12](../spec/super-projects.md)): Optionen **PROJEKT ÜBERBAUEN /
  PROJECT BUILDS OVER** (`extras.sp_build_over`, off by default, rule-changing, last row of the extras next to
  *Überbauen (Shift)*). The pick and ACCEPT commands carry `build_over`; the buildings on the line that the building
  tools' extra P1 may replace are priced with P1's figures (`city::project_line_buy_out`), the level rule reads a copy
  without them, ACCEPT books them like P1 and clears the cells at once (`book_bought`, `clear_bought`, shared with
  `building_replace`); the dialog shows a panel below the window with the buy-out and the total with it, and the ghost
  shows the line as after the purchase. Saves: `"remake_extras": ["sp_build_over"]`.
  **Land** (issue #42, owner decision 2026-12-06): ACCEPT also buys the line's empty cells that are not own land yet,
  so the town's growth cannot build there before the construction arrives (growth never builds on own land). Cells
  and price follow the land tool (tool 19, transport.md 3.8.5f) as one drag over them, booked like it (cash, land
  assets); the panel's middle row GRUNDSTÜCKE / LAND shows the price, included in MIT ABLÖSE. One shared helper
  computes buildings and land (`city::project_line_buy_out`, land part `project_line_land`), so the dialog, the hover
  estimate (#18) and the commands agree; `apply_buy_out` / `book_land` apply it. The level rule ignores the land (it
  blocks or frees nothing). Objects the player later places on the bought cells stop the construction as in the
  original (5.3).

Verification: unit tests on synthetic tables (`tests/sim/super_project_test.cpp`, `tests/editor/super_project_test.cpp`,
`tests/save/super_project_av_test.cpp`); local oracle comparison of the remake against the original routines
(`local/tmp/sp1/cmp_sp.py`, `openA4-cli construction-step` 'S' frames): see the results below; headless DOSBox round
trip (`tests/app/super_project_roundtrip_test.cpp` with `A4_TEST_SP_*`, local scripts).

| Oracle comparison (12 maps: MAP01–MAP10 of the German CD, Como and Vancouver) | Cases | Equal |
|---|---|---|
| whole lines: every start position × direction × project (pick, ACCEPT, steps to the edge or a stall, completion; 12 state files, 24 words, messages, afford, bookings, news, step count) | 11,904 (3,216 completed, 8,614 refused picks) | 11,904 |
| random build steps on random heads and levels | 29,192 | 29,192 |
| cursor → P of the dialog (DS:0x5830/0x5832 after a click) | 3,600 | 3,600 |
| line guard `454e:175a` on finished lines and random cells | 4,800 | 4,800 |

**DOSBox round trip** (headless instance 13, vanilla `_.EXE`, Berlin): the remake started a new game, picked the
Schwebebahn at P (108, 0) with d = 5 (L 4; cash raised once like the trainer, the line costs 45,971,250 units), built
three cells (1–3 April, H (109, 9)) and saved. The original loaded that save and built on one cell per working day at
15:00 on exactly the remake's dates (4 April (110, 10) … 23 May (127, 45)), finished on Monday 26 May with slot 51
model 54 running; its save of 5 May (state 1, H (120, 30)) loaded in the remake, which built on and finished on the same
day with the same head. Scripts: `local/tmp/sp1/rt.ps1`, the test above.

## 6. Decisions and open questions

- Half-built project that stalls for good (blocked start cell, SP 5.3) in the editor: **allowed with the warning
  B-PROJECT-STALL**, the original produces it too. *Decided by Claude, pending owner review.*
- Negative-total quirk: **kept in vanilla; owner decision 2026-12-06: it is a bug, fixed by the option
  `fix.construction.super_project_cost`** (System → Patches, off by default, part of *ALLES EIN* / Fix all; spec 4.4).
- Validator "pieces equal the replay": an exact replay needs the map without the project, which a loaded map does not
  have, so **B-PROJECT-LINE checks a piece on L + 1 on every line cell S..H and the portals iff state 2**; the editor
  tool itself only builds by replay. *Decided by Claude, pending owner review.*
- Commands: **`super_project_pick {project, flag, x, y}`** (x = −1: the direction button alone) and
  **`super_project_open {project}`** (the HGV window's news) next to `super_project_start`. *Decided by Claude, pending
  owner review.*
- `clear_super_project` removes supports below L only on line cells whose levels below L hold nothing but supports (the
  build step writes them only where no other track stood). *Decided by Claude, pending owner review.*
- SP.4 switches: the ghost of the dialog follows BAUVORSCHAU (display only, like every P2 ghost); the main-map pick
  is its own Extras switch PROJEKT AUF KARTE (off by default, ADR 0008); the cursor picks on the plane of level 4 (the
  track level of the usual L = 3); a refused pick's ghost uses level 3 or 4, whichever runs farther. *Decided by
  Claude, pending owner review.*
- Build over (issue #33): **buildings bought and removed at ACCEPT, not when the construction reaches them** (the
  price paid is the price shown, the cleared own-land cells are safe from the town's growth until the step arrives, no
  saved list of paid cells; a building that grows on the line after ACCEPT waits as in the original); the window's own
  cost lines and GESAMT stay the original's and a panel below it adds ABLÖSE and MIT ABLÖSE; the buy-out adds in 32
  bits next to the five lines (which keep the cost fix option's rule). *Decided by Claude, pending owner review.*
- #32 switch: the finished-line ghost **is the BAUVORSCHAU ghost** of the dialog, no option of its own (a P2 ghost
  always shows the object as it would come out; the earlier ghost differed only where the build would wait, and a
  second switch for that would only lengthen the Optionen list). Off in Classic with BAUVORSCHAU. *Decided by Claude,
  pending owner review.*
- Open: the main-map extra while the other project is not in state 0 (original: each project only in its own state 0;
  the two are independent; proposal: allowed).
