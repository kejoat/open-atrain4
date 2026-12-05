# Super Project: editor support and placement in the game (design draft)

Status 2026-12-05: **planned, later** (package M9.15 in [`../roadmap/m9.md`](../roadmap/m9.md)). Owner decision 2026-12-05:
work on the Super Project, including its RE, waits until after 1.0. Owner decision E10 (b): the Super Project is editable
in the map editor ([`map-editor.md`](map-editor.md) section 10). Binding: ADR 0008
(Extras are off by default, Classic behaviour is the default), ADR 0009 (vanilla bit-exact). Everything here is derived
from the specs; items without a spec confirmation are marked *hypothesis*.

## 1. What is known

| Topic | Fact | Source |
|---|---|---|
| Projects | p = 0 Starlight (state `DS:0x1C02`, data `0x1C04…0x1C18`), p = 1 Mag-Lev (state `DS:0x1C1A`, data `0x1C1C…0x1C30`); state 0 none, 1 under construction, 2 finished | transport.md 6.3 |
| Stored data | direction (3 or 5), project level, head cell (`0x1C0C/0E`, `0x1C24/26`), end cell (`0x1C08/0A`, `0x1C20/22`), cost lines | transport.md 6.3 |
| Progress | one cell per working day (Starlight 16:00, Mag-Lev 15:00, main-loop steps 15/14); a blocked cell is retried the next working day | transport.md 6.3, main-loop.md |
| Placement dialog | direction buttons, a point on the reduced map (`DS:0x5830/0x5832`) gives the start cell, level 3 or 4 by `5051:02be`/`0312`, survey `5051:0d38` | transport.md 6.3 *(code)* |
| Costs | five lines (right of way, R&D, foundations, infrastructure, misc) times 2,500 (Starlight) / 3,750 (Mag-Lev); booked by `book_expense(0, total)` on ACCEPT | transport.md 6.3, 7 |
| Vehicles | slots 50/51, models 53/54, 5 cars, created on completion at the last cell; cannot be sold or removed; state field 0 until the first stop | transport.md 2.1, 6.3, 6.2, AT layout |
| Line protection | `454e:175a` refuses track changes on the project line; `4fa9:0600` / `5051:11b4` decide blocked cells and terrain class | transport.md 3.8.2, 6.3 |
| Completion map edits | portal sprite 0x08 at start and last cell on level + 1; guideway pieces 0x64-0x67, marker 0x1C, supports 0x37/0x0F | transport.md 6.3 |
| Reset | new game resets both projects (`5051:000c`) | economy.md 12 |
| News / messages | message (0x16, 0x39) when no level is free; news and messages around the project are not yet listed | transport.md 6.3; manual-rules.md 3.3 |

Verified: the construction step against the oracle (4,309 steps on three maps). Not verified: the dialog, ACCEPT, a
competitor blocking the path, the run of a finished project train in a longer game (transport.md section 9 open list).

## 2. RE gaps (SP.0, before any code)

1. **How the player places it in the original.** The owner believes it happens on the minimap; the spec only says a
   point is picked on the reduced map (`DS:0x5830/0x5832`). *Hypothesis:* the cursor on the reduced map sets the start
   cell and the survey is recomputed on every move (manual-rules.md 3.3 says the estimate recomputes when the cursor
   moves). Needed: mapping from reduced-map pixels to the start cell, whether the main map offers any placement,
   how the line is drawn as preview, how the direction button changes it.
2. Whether rotation exists beyond the two directions (3 and 5, i.e. the two diagonal axes) and what happens at the
   map edge.
3. Exact fields of the save record (offsets of `0x1C02…0x1C30` in AV.DAT, which are saved, which are runtime only).
4. Behaviour when a competitor or the player blocks the path mid-build (manual: work halts) and any news or message
   text and ids tied to start, halt, completion.
5. Effects after completion ("many positive effects": growth bonus, revenue, maintenance); which code applies them.
6. Whether the ACCEPT refusal rules (same cell and direction) have more cases; cash-check failure message.
7. Oracle runs: dialog and ACCEPT as DOSBox test, the whole line to completion, project train in service.

## 3. (a) Editor part (Classic, E10 b)

Tool "Super Project" in the editor (M9.3 shell), through editor commands with undo (E2):

- **Set** a project p: direction, level, start cell; the editor either leaves it in state 0 (nothing built), in state 1
  with progress (head cell; the line pieces written by the same step function as the game, run n times in free mode),
  or in state 2 (finished: whole line, portals at both ends, slot 50/51 vehicle with 5 cars at the last cell).
- **Clear**: remove the line pieces and reset state, vehicle slot and portals; state 0 is also the default on new maps.
- **Stage and progress**: a slider 0..n cells (n from the survey); the editor shows cost lines and the booked cost is
  not charged (free flag).
- **Vehicles** (slots 50/51): only present in state 2; model 53/54 fixed, name and schedule editable like other
  vehicles (M9.8 rules).

Validator rules (M9.10, format tier plus buildable tier) so that the original still loads and runs the map:
state in {0,1,2}; both projects never share start cell and direction; head and end cells inside 0..127 and consistent
with direction and progress; line cells free of buildings, stations and tracks at levels L and L+1 and terrain class
not 4; pieces exactly as the step function writes them (replay check); slot 50/51 present iff state 2 and its cars,
model and d[0..5] match the project; portals 0x08 present iff state 2; state 1 requires cost and level fields set;
other vehicle in slots 50/51 is an error. Save as of an original map only (E8), so original folders stay vanilla.

## 4. (b) Remake extra: place the Super Project on the main map (Extras, off by default)

Option in the Extras menu (ADR 0008), off by default; with it off the original reduced-map dialog is the only way.

- **Ghost preview**: with the cursor on the main map, show the exact footprint of the line from the start cell in the
  chosen direction to the map edge (or to the first blocked cell), the level L, supports, and the cells it occupies.
- **Per-cell validity**: green when the cell passes the step rules (3. of transport.md 6.3: free at L and L+1, `MA` 0,
  terrain class not 4), red for blocked cells with a tooltip naming the reason; the line is valid only if no cell is
  red before the edge (the original halts, and level 3 / 4 selection as in `5051:02be`).
- **Rotation**: only the two directions the original has (3, 5) *(hypothesis: no more)*; key to toggle.
- **Cost display**: the five cost lines and the total from the survey, recomputed while the cursor moves, shown with the
  current cash; ACCEPT disabled when `cash_check_afford` would fail.
- **Command**: `super_project_place {project, start cell, direction}` in the command layer (M8.0), same function as the
  dialog's ACCEPT (checks, `book_expense`, state 1), so it is replayable, scriptable by mods and testable headless.
  Classic behaviour is the default: with the extra off the dialog path and its results stay bit-exact.
- Preview code is a pure function over the map (no mutation), shared with the editor tool.

## 5. Package rows

| # | Package | Needs | Done when |
|---|---|---|---|
| SP.0 | RE: section 2 gaps into transport.md / saves.md / `labels.csv`, DOSBox oracle for dialog and ACCEPT | Ghidra, oracle | spec sections marked *(verified: oracle)*; hypotheses resolved or listed |
| SP.1 | `sim`: `super_project_place` command, survey and cost, state serialisation | SP.0, M8.0 | oracle comparison: cost lines, ACCEPT bookings and first N steps equal the original on the 12 maps |
| SP.2 | Editor tool, free-mode step replay, vehicles 50/51 | SP.1, M9.3 | undo restores state hash; replay of the step function reproduces edited lines |
| SP.3 | Validator rules of section 3 | M9.10, SP.2 | a good and a bad fixture per rule; all original maps report no errors |
| SP.4 | Main-map placement extra (ghost, colours, cost) | SP.1, M8.0, M9.3 | off by default; with it on, the resulting state equals the dialog path for the same input (test); render test of the ghost on synthetic data |
| SP.5 | DOSBox acceptance | SP.3 | an editor map with a finished and a half-built project loads in the original, builds on, train runs |

## 6. Open questions

- Which placement the original really uses (section 2.1) and whether the main-map extra needs the reduced map too.
- Allow the extra while a project of the same kind already exists (state 1)? Original: only in state 0.
- Should editor-made half-built projects keep a competitor-halt state? Needs SP.0 item 4.
