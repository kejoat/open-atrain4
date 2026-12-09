# Transport: tracks, vehicles, stations, passengers and freight (German CD build)

Work package M6 RE ([`../plan.md`](../plan.md) M6, [`../roadmap/dependencies.md`](../roadmap/dependencies.md)),
including the follow-up on purchase, placement, construction prices, station expansion and the Super Projects.
Behaviour description in our own words (clean-room rule, ADR 0009). Source: static analysis of `_.EXE.orig`
(sha256 `1348…f1ccd`, Ghidra text export + capstone), the snapshot `m3-berlin-start` (new game *Berlin*, 1 April
year 1, 10:00) and Unicorn runs of the original routines on that snapshot (`original/tools/oracle/`), 2026-12-04.

Markers: *(code)* read from the instructions, very likely right; *(verified: oracle)* the original routine was run in
the Unicorn emulator and matched the rule every time (count given); *(verified: lock-step)* the rule is part of the
tick-by-tick comparison of section 4.9 (original `vehicle_step` against a model of this text, every byte of AT, AS,
SB, MR, DR, DC and the bookings after every tick); *(manual)* from
[`manual-rules.md`](manual-rules.md); *(hypothesis)* interpretation. Nothing here was checked by playing in DOSBox
yet (see *Requested in-game checks*).

Conventions as in [`economy.md`](economy.md): Ghidra addresses `SSSS:OOOO`, image offset = file offset − 0x5E00;
`DS:X` = DGROUP; `5c31:X` / `6a1a:X` are the two far data segments. Money is i32 in units of 10 DM. Divisions
truncate toward zero. "u16 MUL/DIV" means the original does the step in 16 bits and keeps only the low 16 bits of a
product – such overflows are part of the rule. Map cells (x, y) and the stagger rule are those of
[`formats/maps.md`](formats/maps.md); record layouts complete [`formats/saves.md`](formats/saves.md) sections 5–7.

## 1. Overview and tick order

- **One vehicle slot per tick**: `vehicle_step(slot)` (`4390:00e4`, image `0x339E4`) runs as step 11 of the main
  loop, after the clock and the hourly/daily jobs of the same tick, for `slot = DS:0x0FA8`; the slot index then
  advances by 1 mod 52 (step 18) ([`main-loop.md`](main-loop.md)) *(code)*. A slot is therefore served every
  **52 ticks = 10 game minutes**; all vehicle counters below count these **turns**.
- Consequence: at 0:00 the daily roll (per-vehicle counters cleared, day accounts rolled, station hour fields
  cleared, station upkeep) happens **before** the vehicle of that tick moves; at sub-tick 0 of every hour
  `check_game_end` runs in the same tick **after** the vehicle (step 17) *(code)*.
- `vehicle_step` is also called once from the vehicle placement tool (`42b4:0000`, call at `42b4:04fe`) outside the
  round robin, with the speed delay and countdown forced to 0 for that call: the freshly placed vehicle makes its
  first move at once (6.2) *(code)*. (Ghidra merged `42b4:0000…07c5` into the unrelated `4fa9:03ba`; the real entry
  is `42b4:0000`, image `0x32B40`.)
- The transport code calls **no random numbers** in the normal flow; the only path to the RNG is the blocked-vehicle
  news (section 4.7) *(code)*. Section 9 lists everything that matters for bit-exact runs.

## 2. Vehicle classes, slots and model tables

### 2.1 Slots *(code)*

52 records of 64 bytes at `5c31:8A18 + 0x40·slot` (= `AT.DAT`).

| Slots | Use | Stations | Junction choices |
|---|---|---|---|
| 0…29 | trains: passenger (models 1…30), **monorail (31, 32)** and freight (33…42), all bought in the train dialog (6.1) | AS (60 records) | AP bit per slot |
| 30…49 | buses (`BUS 01…20`) | SB (40 records) | PB 2-bit field per slot |
| 50, 51 | the two **Super Project** trains: slot 50 = HGV (manual: Starlight, model 53), slot 51 = Schwebebahn (Mag-Lev, model 54), created by the project code when the line reaches the map edge ([`super-projects.md`](super-projects.md) 6); class 3 | AS, but see quirks 4.6 | AP bit per slot |

Monorails are ordinary train slots; there is no separate monorail slot range *(code: `33d2:0006`, `5051:1250`)*.

### 2.2 Model ids and class *(code)*

Model id = AT byte `+0x01` (0 = empty slot). `vehicle_class(model)` (`1e54:03f6`): 1…30 passenger trains → class 0
(rail), 31…32 monorails → class 2, 33…42 freight trains → class 0, 43…52 buses → class 1 (road), ≥ 53 → class 3
(the Super Project trains 53/54 in slots 50/51; rail tables without slopes, 3.3).

### 2.3 Model tables (DGROUP, indexed by model id 0…52) *(code; values verified: snapshot)*

| Table | Type | Meaning |
|---|---|---|
| `DS:0x00EA + 2m` | u16 | base price (see 6.1) |
| `DS:0x0158 + 2m` | u16 | **fare** factor (revenue, 4.6); the dialog shows fare / 4 |
| `DS:0x01C6 + m` | u8 | **capacity per car** (passengers; 0 for freight models) |
| `DS:0x007A + m` | u8 | **speed delay** 0…2 (copied to AT `+0x1D` at purchase, 4.2) |
| `DS:0x07C0 + 4m`, `DS:0x0A3C + 4m` | far ptr | model name / category text (dialog only) |

Example (Berlin trains, model 18): price 6000, fare 990, capacity 220, delay 0. Buses: 43 = price 500, fare 120,
capacity 50 (matches the manual's TYPE-S *(manual)*).

## 3. Track and road network

### 3.1 Cell data used by vehicles *(code)*

A vehicle stands on a cell and a **level** 0…11. The track piece there is the DR sprite
`t = DR[(MR & 0x3FF) × 12 + level]` (`1f6e:0536`, 0xFF above level 11, see maps.md). Its **track kind**
`k = (signed) DS:0x1D32[t]`:

| k | Sprites | Meaning (*hypothesis* from the code paths) |
|---|---|---|
| 1 | 0x40–0x43, 0x48–0x5F | rail: straight, curves, switches |
| 2 | 0x60–0x63, 0x68–0x6F | monorail |
| 3 | 0x64–0x67 | monorail-related (not used by the movement tables) |
| 4 | 0x70–0x73 | rail slope |
| 5 | 0x45, 0x47 | rail piece drawn in two halves (bridge/tunnel mouth) |
| 6, 7 | 0x8C–0x92, 0x78–0x7B | road |
| 8 | 0x74–0x77 | road slope |
| 9 | 0x7C–0x7F | rail (other set) |
| 10, 11 | 0x80–0x83 | rail (station track pieces) |
| 12 | 0x85, 0x87 | level crossing, **open** (rail and road) |
| 13 | 0x89, 0x8B | level crossing, **closed** |
| 0 | everything else incl. 0xFF, 0x84/0x86/0x88/0x8A | no track (dead end) |
| −1 | 0x08 | **map-edge portal** (vehicles leave and re-enter the map, 4.5) |
| −2…−8, −98, −99 | other ids | not drivable (treated like 0) |

Material stock (section 5.3) is stored as DR sprites 0xFB–0xFE (1–4 units) on yard cells.

### 3.2 Directions *(code; table values verified: snapshot)*

Eight directions 0…7; the neighbour of (x, y) in direction d (`1e54:0466`) is
`x' = x + DX[(y & 1)·9 + d]`, `y' = y + DY[d]` with `DX` = i16 `DS:0x02A2` (even rows 0, −1, −1, −1, 0, 0, 1, 0;
odd rows 0, 0, −1, 0, 0, 1, 1, 1) and `DY` = i16 `DS:0x02C6` (−2, −1, 0, 1, 2, 1, 0, −1). So 0/4 are screen
north/south, 2/6 west/east (the diagonals of the grid), and the **odd directions run along the cell axes** (the
"straight" track directions; stations require them).

### 3.3 Transition tables `route_next(class, t, d)` (`1e54:0288`) *(code)*

Result r (signed byte → i16): −1 = no connection; otherwise the new direction is `r & 7` and `r / 16 == 2` marks a
**junction** (choice point). Tables are byte arrays in DGROUP, 8 entries per sprite (one per incoming direction):

| Class | Kind k | Entry |
|---|---|---|
| 0 rail | 1, 5 | `DS:0x37D8 + 8t + d` |
| 0 rail | 4 | `DS:0x3AD8 + 8·((t − 0x70)/2) + d` |
| 0 rail | 9 | `DS:0x3618 + 8t + d` |
| 0 rail | 10, 11 | `DS:0x35F8 + 8t + d` |
| 0, 1 | 12 | `DS:0x3B20 + 8·((t − 0x84)/2) + d` |
| 0, 1 | 13 | `DS:0x3B30 + 8·((t − 0x88)/2) + d` |
| 1 road | 6 | `DS:0x3688 + 8t + d` |
| 1 road | 7 | `DS:0x3638 + 8t + d` |
| 1 road | 8 | `DS:0x3AD8 + 8·((t − 0x74)/2) + d` |
| 2 monorail | 2 | `DS:0x36D8 + 8t + d` |
| 3 | 1, 5, 10–13 as class 0; 4 and 9 give −1 | — |

Any other (class, kind) gives −1. The remake reads these tables from the user's EXE (game data, not code).

### 3.4 Slopes *(code)*

The level byte of a car holds the level in bits 0–3 and a **slope sub-step** a = 0…4 in bits 4–7. On slope pieces
(kind 4 rail, 8 road) the step sign per (sprite, direction) is the signed byte `DS:0x495E + 4t + d/2` (kind 4) or
`DS:0x494E + 4t + d/2` (kind 8): +1 climbing, −1 descending, 0 flat. Rules in 4.3.

### 3.5 Junction choices: AP and PB *(code)*

- Trains (slots < 30 and > 49) at a junction: `AP` record for the cell key (x, y, level) (`1f6e:0c26`); choice bit =
  bit (slot % 8) of byte `3 + slot/8` (`1f6e:0cfe`); no record → no choice. Bit = 1: new direction = r + 1 if the
  junction sprite t < 0x58, else r − 1 (mod 8); bit 0 or no record: r.
- Buses (slots 30…49): `PB` record (`1f6e:0c92`); field = (byte `3 + slot − 30` >> (((r & 7)/2)·2)) & 3
  (`1f6e:0d58`): the shift comes from the junction's **outgoing** default direction r & 7 (the `route_next` result),
  not from the incoming direction d *(code: the follower passes r & 7)*, i.e. one 2-bit field per pair of default
  directions. 1 → r + 2, 2 → r − 2, else r (mod 8). Then the road check
  (3.6) is applied to that direction, then to r, r + 2, r − 2 in this order; the first passing direction wins; if none
  passes, r is used.
- Default (all maps): every choice 0 = "the most direct line" *(manual)*. Setters: `1f6e:0d9e`, `0e74`, `0f3c`,
  `0fa2`, `1006`, `1094` (indirect callers; PB setter bug see saves.md 7).

### 3.6 Road check `road_can_enter(x, y, level, d, class)` (`1177:355e`) *(code)*

Cell (x', y') = neighbour(d). Pass if the piece at (x', y', level) has kind 6, 7, 12 or 13, or kind 8 with
`MH(x', y')` bits 6–7 = 0; or, if level > 0 and the piece there is none of these, the piece at level − 1 has kind 8
and `MH` bits 6–7 = 3 (descending slope). In addition `route_next(class, that piece, d)` must not be −1.

### 3.6a Track setter and catalogue `set_piece(x, y, L, t)` (`1f6e:037e`) *(code; verified: lock-step)*

Used by crossings (3.7), material stock (5.3) and all construction tools. The DR catalogue has 1,024 entries of 12
bytes (one per level), the DC counts of track entries are the u16 at `5c31:0x4146 + 2e` (DC entries 512…1535):

1. x or y outside 0…127 → −2, nothing changes. e = MR entry of the cell; list = copy of DR row e; if list[L] = t
   already → return e (no change).
2. list[L] = t. **Search** the lowest e' in 0…1023 with (e' = 0 or count[e'] ≠ 0) whose row equals list → reuse it.
3. Not found: the lowest e' ≥ 1 with count[e'] = 0 is the **free entry**; none (e' would be 1024) → −1, nothing
   changes. The free entry is chosen *before* the old entry is released, so a row freed by this call is not reused by
   it.
4. count[e] −= 1 (no guard); if it is now < 1 (signed): the whole row e is filled with **0xFE** and count[e] = 0 – also
   for e = 0.
5. New row (step 3): list is copied into row e'. count[e'] += 1; the cell's MR entry bits (0…9) = e' (`1f6e:05a6`).

The order is fixed: release (step 4) **before** the copy (step 5) *(code: `1f6e:04a3…0514`)*. It only matters for a
**damaged count**, an entry e still used by cells but with count[e] = 0. The setter has no special case for it: step 2
ignores row e (count 0), step 3 may return e itself as the lowest free entry, step 4 decrements to 0xFFFF (−1 < 1),
fills row e with 0xFE and sets count 0, step 5 copies list. Result: with e' = e row e = list and count[e] = 1; with
e' ≠ e row e = 0xFE × 12, count 0 (other cells still pointing at e then show 0xFE pieces). Never a 0xFF wipe, never a
skipped decrement; writing the new row before the release (which turns e' = e into a wiped row) is a deviation
*(code; verified: lock-step model, which applies exactly this order)*. No shipped map tested starts with a damaged
count (MR usage against DC: only surplus counts, e.g. Vancouver entry 0 with 13,799 for 13,798 cells, Como entry 0
15,280 / 15,247 and entry 8 63 / 61), and no setter call in the 30-day runs of Vancouver and Como released an entry
with count 0, so the case is decoded but not exercised.

### 3.7 Level crossings *(code)*

- Closing: before moving, rail vehicles of models 1…30 and 33…42 (not monorails, not buses) look up to 4 cells ahead
  with the path follower in look-ahead mode (4.3, mode 1). Whenever the next cell's piece is 0x85 or 0x87 (open
  crossing), that cell's piece is replaced by `0x88 + (t & 3)` (0x89 / 0x8B, closed) through the track setter
  `1f6e:037e` (3.6a), and the cell is redrawn. The look-ahead continues while the
  follower returns 0 or "crossing" and stops at any other result.
- Opening: after a successful move, for the same vehicle classes, if the cell **vacated by the last car** holds a
  kind-13 piece, it becomes `0x84 + (t & 3)` (0x85 / 0x87).
- Buses refuse to enter pieces 0x88–0x8B (result "blocked", 4.3). A bus therefore waits while a train passes.

### 3.8 Building track, roads and stations

#### 3.8.1 Tools *(code: per-tool handler table at `2142:064a`, dispatcher `2142:000a`)*

Event `0x100 + k` opens tool k (`DS:0x0E8E` = k, −1 when no tool is open). Every tool with a map cursor has a mode
byte `DS:0x1002 + k`: **0 = build, 1 = remove** (buttons 0x3E8/0x3E9; the drag tools mirror it in `5c31:D77E`).

| k | Handler | Tool |
|---|---|---|
| 0, 5 | `454e:1262` | rail / road track; variant `DS:0x107A` / `DS:0x107C`: 0 = flat straight drag, 1…4 = the four slope pieces |
| 1, 6 | `42b4:0000` | place / remove trains / buses on the map (6.2) |
| 2, 7 | `33d2:0006`, `3465:000e` | buy / sell trains, buses (6.1) |
| 3, 8 | `3c1f:0000` | train station / bus stop (type `DS:0x108A` / `DS:0x1092`) |
| 4, 9 | `36bd:0178`, `36bd:1afe` | train / bus schedule windows |
| 10…18, 22, 23 | `2282:000a` | buildings, subsidiaries, towers, ski slopes, water projects, airport (22), port (23) (3.8.5) |
| 19 | `2282:2f5e` (event 0xA0 through `2282:000a`) | land: buy / sell a rectangle (3.8.5f) |
| 20 | `454e:1262` | **tunnel** (Project menu), rail or road by `DS:0x107E` |
| 21 | `454e:1262` | **bridge** (Project menu), rail or road by `DS:0x1080` |
| 24 | `454e:1262` | **monorail track** (Project menu) |
| 25, 26 | `5051:003c`, `5051:0918` | Super Projects HGV / Schwebebahn ([`super-projects.md`](super-projects.md)) |

The track tools set the piece kinds they work with (`454e:1262`): main kind `5c31:032E`, slope kind `5c31:04C2`,
second kind `5c31:1A6E`, third kind `5c31:1ADE` (−9 = none) and the route class `5c31:DE7A`:
rail (k 0, k 21 rail) 1/4/5/9, class 0; road (k 5, k 21 road) 6/8/7/−9, class 1; tunnel rail −3/−9/5/−9, tunnel
road −4/−9/7/−9 (so the tunnel pieces are kind 5 = sprites 0x45/0x47 and kind 7 = 0x79/0x7B); monorail 2/−9/−9/−9,
class 2.

#### 3.8.2 Straight drag: rails, roads, tunnels, bridges, monorail (`454e:0006`) *(code; verified: oracle)*

One click on the map (event 0xA0 in the handler `454e:1262`, straight variant) runs `454e:0006`: it picks the start
cell and level, checks them, lets the player choose the end cell (the mouse is followed until the next click), then
walks the cells from start to end and changes each one. Messages are `show_message(a, b)` (`403b:00e6`), written
here as (a, b). Tool parameters: main / slope / second / third kind and route class as in 3.8.1; the **variant** is
0 for rail, rail bridge (tool 21 with `DS:0x1080` = 0) and tunnel, 1 for road and road bridge, 2 for monorail (which
also sets the flag `5c31:1D42` = 1).

**Start cell and level.** The cursor gives a screen cell (x, ys); a map cell at level L is (x, ys + 2L) (each level
shifts the picture by two rows). With V = min(view level, 11) (`DS:0x0ED4 + 2·5c31:0326`):

1. Tunnel: L0 = the level of the tunnel view (`DS:0x0ED4 + 2·5c31:1AE4`). Other tools: L0 = the highest level
   l ≤ V whose cell (row ys + 2l ≤ 127) has a track piece, a `DB` sprite, or lies inside the terrain (l < ground
   level) (`1f6e:075a`); L0 is kept only if the occupancy of that level (3.8.2b) is 0x80, 0x82, 0x83, 0x84, 0x85 or
   0xFE and its `DB` sprite is not 0xFF, else L0 = −1 (`1f6e:07e8`).
2. L1 = the highest level l ≤ V (rows ≤ 127) where the piece at l is of the tool's main, second or third kind or a
   station track (10, 11), or the slope kind with `MH` bits 6–7 = 0, or (only when the piece at l has kind 0) where
   the piece at l − 1 is the slope kind with `MH` bits 6–7 = 3 (the top end of a slope); the search stops with −1 at
   the first level whose piece has any other non-zero kind (`1f6e:0996`).
3. If L1 ≥ L0: L = L1 and the **start kind** k0 = kind of the **last piece the search read**: the piece found, the
   slope piece at l − 1 for a slope top, and when nothing matched (L1 = L0 = −1) the stopping piece or the lowest piece
   read (0xFF if no row was read); else L = L0 and k0 = "none" *(code; verified: oracle, M9.1)*.

**Start checks** (in this order; the first failing one shows its message and ends the click):

- Remove mode: rail and road tool: refused when k0 is 5 or 7 (tunnel pieces) or none of main/second/third – a level
  crossing (12, 13) is always accepted; tunnel tool: k0 must be 5 or 7; bridge and monorail tool: k0 must be main,
  second or third. Message (0x14, 0x28).
- Both modes: L in 0…11, else (0x14, 0x39).
- Tunnel: at least one corner height of the start cell ≥ 4L (the level lies inside the terrain), else (0x14, 0x39).
- Other tools by variant: 0: k0 not 6, 8, 7 or 2 (road, road slope, road tunnel, monorail); 1: k0 not 1, 4, 5 or 2;
  message (0x14, 0x4F). 2 (monorail): k0 must be 2 or 11 (else (0x14, 0x4F)); if the cell is a station track cell of
  the fifth track (platform lookup `1f6e:1a4e` returns 2 with track index 4, 3.8.4a) it is accepted, any other station
  cell → (0x17, 0x61); a cell that is no station track cell must hold monorail (kind 2), else (0x14, 0x4E).
- Bridge and monorail: the **clearance** C = `1f6e:0b48`(x, y, L) must be > 0 and L ≥ 4, else (0x14, 0x4E) in build
  mode, (0x14, 0x28) in remove mode. C = L − (the highest level l ≤ L whose occupancy (3.8.2b) **of the same cell
  (x, y)** is not 0; levels with y + 2l > 127 count as empty – the routine walks a screen column for its bound but
  reads the cell itself; −1 if none). So C > 0 means "level L itself is free air". C is computed for every tool at
  the clicked cell and also used below for the level crossings of all cells (only when C = 0, i.e. the drag starts
  on the ground) *(code; verified: oracle, M9.1)*.

**Where a monorail line can start** (S-BAHN, tool 24; issue #134) *(code; verified: oracle 2026-12-07, `454e:0006` on
the Seattle snapshot)*: the start cell must already hold monorail (kind 2) or be the **fifth track** of a large station
(type ≥ 4) expanded twice (stage 4: row 7, platform 5), and the level must be free air at L ≥ 4 (clearance) – so only an
elevated station at level 4 or higher works. Open flat land at any cursor level gives (0x14, 0x4F) "Diese Operation
können Sie nicht durchführen" (the cell has no monorail and no station track); another track of a station gives
(0x17, 0x61) "Die S-Bahn ist unbedingt an Bahnsteig 5 anzuschließen"; a fifth track or monorail below level 4 or
without free air gives the bridge text (0x14, 0x4E). Accepted (oracle: stage-4 station of type 4 at level 5, a drag
from the middle cell of row 7 along it): the drag turns the station track it crosses into monorail 0x61 / 0x63 (3.8.2
step 1) and goes on at that level. The line never changes level (no monorail slopes), and the price is flat (1,250,000 DM
per drag, below). **Modern** (`app/tools/track_tools.cpp`): a refused start with (0x14, 0x4F) or (0x14, 0x4E) shows the
remake's own text instead (Text `monorail_start`: "S-Bahn nur ab Bahnsteig 5 eines zweimal erweiterten
Hochbahnhofs oder an ihrer Strecke", speaker 0x14 = BAULEITER like the original's refusal, three lines at most); the platform text 0x61 stays; the hover ghost is red as before. Classic shows the
original's messages.

**Where a bridge can start** (BRÜCKE, tool 21; issue #194) *(code; verified: oracle 2026-12-07, `454e:0006` on the
Seattle snapshot, 8 directions × 3 shores each, plus DOSBox for the window)*: the bridge tool has no rule of its own
about water at the start. The press must find a level L ≥ 4 that is **free air at the clicked cell** (clearance > 0),
which in practice means **the end of an elevated line** of the tool's kind: rail (main 1, slope top 4, second 5, third
9 = bridge pieces) for the rail bridge, road for the road bridge (a rail piece makes the road bridge's level search
stop: (0x14, 0x39); a road piece under the rail bridge gives (0x14, 0x4F)). The cursor names a screen cell, and the
track at level L is drawn on the screen cell 2L rows up; so with the owner's geometry - an elevated line at level 4
whose last pillar stands on the shore - the press must be on the **track end** itself. A press on the ground or the
water below it (16 pixels lower), or with the view level below the line (V < L), finds the ground level 3 (kept, no
free air) and gives (0x14, 0x4E) "ACHTUNG, DIE BRÜCKE MUSS ERHÖHT UND ÜBER DEM WASSER SEIN"; a press on the first water
cell at level 4 gives (0x14, 0x4E) or (0x14, 0x39) by what the screen column meets above it. (On a screen-vertical
line, d = 0 or 4, the screen cell below the end is the deck of the line's own neighbour cell, so the press there
starts from that cell instead.) From the track end the drag
may go in **every direction** the tool allows (rail bridge 8, odd d → bridge pieces 0x7D / 0x7F, even d → the plain
diagonal rail 0x40 / 0x42 with bridge pillars 0x3D; road bridge the four axes), with **any length ≥ 1**; no maximum
other than the 128-step reach of the end search and the price. There is no "straight elevated piece first" rule
beyond the start: the start cell may hold any piece of the tool's kinds (straight, curve, switch, slope top). The
cells are then written at L by 3.8.2b: land cells (ground level ≥ 3, including the start cell on the shore) are
skipped silently, low cells (ground < 3) get the bridge piece, pillars under two of every three cells counted from the
start. The preview price covers all s + 1 cells; the booking is (cost + land) × built / visited, so the skipped land
cells are not paid. **Modern** (`app/tools/track_tools.cpp`): a refused bridge start with (0x14, 0x4E) shows the
remake's own text (Text `bridge_start`: "BRÜCKEN BEGINNEN AM ENDE EINER HOCHSTRECKE ODER MIT BAUEBENE (UMSCHALT +
MAUSRAD)."); Classic shows the original's message. Modern's build level (#400, "Build at a chosen height" below) lets a
bridge start on the shore without an elevated line.

**Why platform 5** (issue #199) *(code; verified: oracle 2026-12-07, Unicorn on the Seattle snapshot)*: nothing about
the track of row 7 differs – all five track rows are the same station pieces at the station's level (0x80 / 0x82, an
entrance piece 0x81 / 0x83 in rows 1…5 only). Row 7 is special only in the station code: (1) the drag's start check and
its per-cell conversion name track index 4; (2) the EXPAND check accepts the S-Bahn straight (`DS:0x47DA[o]`) in row 7
only, so a station can be expanded onto an existing line; (3) the rebuild of a stage leaves S-Bahn cells of row 7 alone
when it stamps the kept rows, while rows 1…5 are always stamped again with station track. So an S-Bahn in rows 1…5
would turn back into station (rail) track at the next EXPAND or REDUCE, under a waiting monorail; row 1 is also the
rail line the station was built on. Further facts of the original: the start check accepts only start kind 2 or 11
(0x82 / 0x83), so a station of orientation 1 or 2 (track 0x80) can never be the start of a line, only a station the line
is dragged through along its row 7 (`t = 0x80` → 0x61); the conversion writes 0x61 for 0x80 and 0x63 for anything else
(fine for row 7, which has no entrance piece); a drag across the rows (along c) still turns the row-7 cell it crosses
into an S-Bahn straight along the rows and skips every other station cell. The monorail itself only needs kind-2 track
(`route_next`, class 2) and stops by position: `station_at` (4.6) compares the car with the row centres of rows 1…7, so
a monorail on any track row stops and earns there.

**Modern: S-Bahn on any platform** (`tweak.monorail_any_platform`, #199; Modern only, off by default, group *Strecken / Routes*):
with the switch on and `RuleOptions::modern_construction`, the start check accepts every track row (platform 1…5) of a
station, still with the level ≥ 4 and free-air rule (so only elevated stations); a drag **along the rows** (d & 3 =
a & 3) turns the station track of rows 1…5 it passes into the S-Bahn straight of the row's axis (0x80 / 0x81 → 0x61,
0x82 / 0x83 → 0x63); a drag across the station still leaves those rows alone (row 7 as the original). The station
code keeps such a line in every Modern run (3.8.4a, *S-Bahn track in a station*, #203), also after the switch went
off. Consequences for the player: trains can no longer use a converted track (a train standing on a cell keeps that
cell, the drag skips it as any drag does); converting row 1 cuts the station's own rail line. A game with S-Bahn track
in a station track 0…3 is saved with `"remake_extras": ["monorail_station_track"]` (remake-only: the original's
rebuild would turn the track back). Refused starts on open land say Text
`monorail_start_any` ("S-Bahn nur ab einem Bahnsteig eines Hochbahnhofs ab Ebene 4 oder an ihrer Strecke").

**Direction and end cell** (`454e:2120`, UI) *(code; verified: oracle, 3,524 random drags incl. the wrap below,
issue #232)*: the direction d is the screen sector of the cursor cell seen from the start (`1e54:070a`). With the
cells' pixel centres (x·32 + (row & 1)·16, row·8) the routine takes run = x₁ − x₀ (0 counts as 1, i.e. a vertical line
leans right) and rise = y₀ − y₁ (upwards positive) and q = 100·rise / run (32-bit, truncated toward zero) **cut to 16
bits** (signed). Eight sectors (rail, rail bridge, monorail): run ≥ 0 → q > 150: 0, > 25: 7, > −25: 6, > −150: 5,
else 4; run < 0 → q > 150: 4, > 25: 3, > −25: 2, > −150: 1, else 0. Road, road bridge and tunnel (`DS:0x1EBA` = 1)
take the four axis directions by quadrant only: run ≥ 0 → q > 0: 7, else 5; run < 0 → q > 0: 3, else 1. The end: from
the start cell (k = 0) the line is walked along d while the distance to the cursor, max + min/2 of the pixel offsets
(`1e54:0684`, −1 on the cursor cell), still shrinks; the end is the last cell before it grows (no map bounds). So the
end can be the **start cell itself with d ≥ 0**:

- A **vertical drag** of road, road bridge or tunnel picks 7 (up) or 5 (down), but the first step along it is never
  closer (the distance stays equal), so the line stays on the start cell: the road builds the start cell alone in
  that direction, the **tunnel is refused** (0x14, 0x28), because `454e:0006` recomputes the tunnel's direction from
  start to end (−1). Screen-horizontal drags work (left 1, right 5), as do drags along any of the four axes. So the
  original's tunnel tool builds along both grid axes, but a screen-vertical drag never builds a tunnel (#232).
- A vertical drag of more than 40 rows wraps q (82 rows: 65,600 → 64): the rail tool then gets 5 or 7 and stays on
  its start cell too (84 rows: 4 again).

Start = cursor → d = −1: in build mode nothing happens, except the tunnel tool, which shows (0x14, 0x28) (the click
without a drag of 3.8.2 "Tunnel extent"); in remove mode the start cell alone is processed with d = −1.
**Modern** (`app/tools/tool_session.cpp`, `drag_line(..., nearest)`, issue #232): the end is the cell of the allowed
directions nearest to the cursor (Euclidean, at least one step), so vertical drags of road, road bridge and tunnel
choose an axis and build; the sim is the same. Classic follows `454e:2120` exactly. Tunnels have no diagonal
directions in either mode (no diagonal tunnel pieces exist; `drag_price` gives 0 for a diagonal tunnel), so the remake's
"easier tunnels" switch (#202) keeps the same four axis directions as the original's tool.

**Tunnel extent** (`454e:184a`, tunnel tool only): from the clicked cell the line is extended in d and in d + 4 to the
first cell on each side whose four corners are all ≤ 4L (outside the terrain): the clicked cell itself is tested
first, then each step's cell, at most 32 tests per side, and it fails if a step leaves the area 8…120 in x or y. The
drag then runs from the end found in direction d to the end found in direction d + 4 (inclusive). No direction
(d = −1, also in build mode), no valid extent, or both ends equal (e.g. a clicked cell whose highest corner is exactly
4L) → (0x14, 0x28) *(code, verified: oracle)*. Quirk: in build mode
`454e:0006` reads an uninitialised local as the tunnel's "already refused" flag; the caller `454e:1262` leaves 0 there
(the argument slot of its preceding `22f8(0, …)` call), so the tunnel proceeds – a remake simply proceeds.

**The tunnel rule in one place** (issue #202) *(code; verified: oracle on the Göteborg grids and headless DOSBox,
Göteborg new game)*. With L = the cut level of the view (level window; above ground (L > 11) every click gives
(0x14, 0x39)):

- **Where to click:** on a cell with at least one corner ≥ 4L (start check). The clicked cell is the first cell the
  extent tests, so it must lie **inside** the terrain (a corner > 4L): a press on the plateau in front of the hill (all
  corners ≤ 4L) finds both ends on the clicked cell itself and is refused (0x14, 0x28). Only the drag's **direction**
  counts (four axis directions); where the mouse is released does not matter.
- **Portals:** the first cell on each side whose four corners are all ≤ 4L. The ground at a portal may be lower than L
  (the mouth then stands above it); there is no slope or height requirement beyond "not above L". Both mouth cells get
  tunnel pieces too.
- **Along the way:** every cell between the portals has some corner above 4L (that is how the walks stop); there is no
  minimum depth.
- **Length:** at most 31 steps from the clicked cell to each portal (32 tests per side), so a tunnel is at most 63
  steps long and only if clicked in its middle; the walks also fail when a step leaves the area 8…120 in x or y.
- **Track level:** L itself; the tunnel never changes level. Tunnels exist on levels 0…11.
- **What blocks it:** nothing in the walks – water, buildings and other track are not tested. Per cell, a car at L
  skips the cell, a piece of another kind at L stays (the tunnel has a gap there), and existing tunnel pieces stay.
  Super Project lines are not protected (3.8.2b). The piece writer ignores the supports' refusal for the tunnel.
- **Price:** 1,350 × the rail price per step: 27 × 50 × 250 units per step, × (L − 3) above level 3, × 3·(3 − L)
  below (price above); with the original's start cash (125 million DM) a 28-cell tunnel on level 4 (91.1 million DM)
  fits, a 40-cell one on level 5 (263 million DM) does not, and the affordability test refuses the whole drag.

Göteborg check (the owner's report: a straight drag through a large hill shown red and refused): on the central
hill (cell 72, 92, corners 31–32) the oracle builds on levels 3…7 in direction 1 and on 4…7 in direction 3, and
refuses level 3 in direction 3 (no portal within 31 cells); DOSBox shows the same (level 4, direction 1: built, cash
−91,125,040 DM; level 3, direction 3: refused; level 5, direction 3 with 125 million DM: refused for cash, price field
263,250,080 DM). The remake follows the rule above exactly in Classic and Modern; the owner's red line is one of
these refusals (most likely a press in front of the hill, a level that has no portal within 31 cells, or the price).

**One axis only (#322)** *(verified: oracle on the Göteborg grids; the remake's headless run gives the same results)*.
The two axes (d = 1 / 5 and d = 3 / 7) are tested independently, each needing a portal within 32 tests on both sides
(and no step leaving 8…120), so on a long ridge or near the map edge one axis builds and the other is refused
(0x14, 0x28) in the original too. Oracle cases (level, click cell, d = 1 / 3 result): L3 (29, 76) built / refused (the
d = 7 side has no exit in 32 cells); L4 (24, 36) built / refused (the d = 7 side leaves the area); L5 (20, 20) built /
refused (area); L5 (34, 31) refused / built; L3 (72, 92) built / refused (d = 3 reaches row 121). d and d + 4 always give
the same result. **The preview of a refused extent is priced:** the line between the walks' ends (the cell where a walk
gave up included) costs steps = ahead count + back count (L3 (72, 92) d = 3: 29 + 28 = 57 steps = 192,375,000 DM, the
value DOSBox showed in the #202 check); the build then refuses with (0x14, 0x28), nothing is booked. The remake shows
that price too (`plan_drag` fills `price` before the refusal; `track_tools.cpp` shows it for the tunnel tool, #322).
Classic and Modern run the same sim, so a hill without an exit on one axis offers only the other in both modes; the
"easier tunnels" switch lifts the 31-cell limit (below), which is the remake's way past such a ridge.

**Flexible tunnels** (Remake, Modern only, rule switch `tweak.flexible_tunnels`, off by default, issue #202;
`flexible_tunnels_on()` = `RuleOptions::modern_construction` and the switch; Classic never). Three relaxations, each
giving tunnels the original would build from some click (the same pieces 0x45/0x47/0x79/0x7B, price and booking), so
saves stay loadable by the original and nothing is marked remake-only:

1. **Start in front of the hill.** When the clicked cell lies outside the terrain (all corners ≤ 4L), the drag line
   is followed from it in d, over the drag's own length (the cursor end now counts), to the first cell with a corner
   above 4L; the extent walks start there. A line that never enters the terrain (or leaves 8…120 first) is refused
   (0x14, 0x28) and its preview is the drag itself, not valid. A click on the hill works as in the original.
2. **No 31-cell limit.** The extent walks run until a portal is found or a step leaves 8…120 (up to 128 tests).
3. **Above ground.** With a view above ground (view level > 11) the start level is found like the rail tool's
   (L0 rule of "Start cell and level" with V = 11), i.e. the ground level of the cell under the press, and an existing
   tunnel piece there wins (L1 search), so a mouth can be clicked for removal. The cut view keeps the original's level.

The start check "a corner ≥ 4L" is skipped with the switch (the entry search decides). Removal uses the same line:
from a mouth (which lies outside the terrain) in remove mode the tunnel goes as a whole along the drag's axis. The
switch may change in a running game (`MidGame::allowed`: read at every drag). App: the tunnel tool works in the
normal view only with the switch (`track_tools.cpp`); otherwise (0x14, 0x39) as before.

**Build at a chosen height** (Remake, Modern only, issue #400; `DragRequest::height`, `chosen_build_height`; owner
decisions 2026-12-09). *How the original does it* *(code, above)*: track levels are 0…11, the normal ground is level 3,
so the elevated levels are 4…11 (the EBENE window's heights +4 … +32, labels L01 … L08; L12 = view level 15 is the
view above ground, no track level) and the underground levels 0…2 (L−3 … L−1). A rail or road drag starts on the
level the start search finds (L1: track of the tool's kinds, a station track or a slope top; else L0: the ground,
terrain or a `DB` sprite under the press), so an elevated line can only be continued from elevated track, a slope top
or an elevated station, and new elevated track comes from slopes (3.8.3). Under ground the rail and road tools work
when the view is cut at that level (L0 = the soil level the cut shows; headless in the remake: a rail drag at view level
2 on map 2 built seven cells at level 2, 3 × the step price). Pillars, foundations, clearance and the elevated price come from the piece writer and the price formula and
do not depend on how the start was found: supports `0x3F` (rail) / `0x3E` (road) from the ground up to L − 1 with
`0x0F` in the soil, none where a level below is not pillar-free (track, towers: the piece floats as in the
original), refused over low ground (ground level < 3: a bridge is needed); a building whose storeys reach L refuses
the cell (`cell_free`); the cost is ×(L − 3) per step and on the land part.

*The remake's rule:* `height` = 4…11 makes `start_level` use that level **when the press finds no track of the tool's
kinds** (L1 < 0 or L1 < L0); a press on track, a slope top or a station track still snaps to it (the original's L1).
The start kind k0 is the piece at (x, ys + 2·height, height), so a piece of another tool there is refused with the
original's (0x14, 0x4F); a level inside the hill (height < ground level of that cell) or a map row past the edge gives
level −1, i.e. (0x14, 0x39). Everything after the start is the original's drag: the walk, combining, crossings (none
on elevated cells, C > 0), the writer with its supports and refusals, the price and the booking. So the result is
made of original pieces only and the original loads it. The height counts only with `RuleOptions::modern_construction`,
for the rail and road tool, in build mode and when the view shows the level (height ≤ view level); otherwise the
original's start. Joining the elevated line to the ground stays the slope tool's job (a slope rises one level over four
cells: L01 needs one ramp, L08 eight). Below ground the app does not send a height: it cuts the view at the chosen
level (ui.md 16.12) and the original's own start search does the rest. Bridges, tunnels and the monorail are not
affected (their levels come from their own start rules).

*Bridges* (owner request 2026-12-09) take the height too: the rail and road bridge start at the chosen level on a
press that finds no line, e.g. on the shore cell; the start checks are the original's (free air, L ≥ 4), and the walk
skips the land cells and lays the bridge pieces over the low cells with pillars under two of three, at the bridge
price ×(L − 3). Elevated rail or road at the same level, built up to the shore cell, joins the first bridge piece (the
original's combining; the shore cell gets a straight piece and its pillar). The build level of the bridge tool is
L00 … L08 (never underground). *Tunnels* need nothing new: the tunnel tool works on the view's level (the build level
steps it, ui.md 16.12); a tunnel on a level above the ground outside the hill ends in a mouth (kind 5) at that
level, and a rail drag pressed on the mouth snaps to it (L1: the tool's second kind) and goes on as elevated track with
pillars. The mouth itself gets no pillars (the tunnel builder ignores supports, as in the original). The monorail
keeps its rule (only from monorail track or an elevated station's platform): a monorail at a chosen level would need
pieces the original never builds without a station. *(verified: unit tests `tests/sim/build_height_test.cpp`; headless
on map 2, levels 4, 5, 9 and underground 2; a train running over such a line was not checked in a running game - the
pieces are the ones the original's own elevated drags and bridges write.)*

**Per cell** (`454e:0536…09b6`), from the start to the end cell; n = index of the cell (0 = start). First the whole
price (cost + land, 3.8.2 price) is offered to `cash_check_afford` – refused → stop at once, nothing booked (since
nothing is booked during the loop, this happens on the first cell or never). A cell with a car of any vehicle at level
L (`1f6e:0b88`) is skipped. Directions used for combining: a = d and b = d + 4 for inner cells; a = d, b = none for
the start cell; a = d + 4, b = none for the end cell (the start rule wins for a one-cell drag).

- **Build mode.** t = piece at (x, y, L), k = its kind. New piece P (none by default):
  1. Monorail only: if the `DB` sprite at L is not 0xFF, or k is 10 or 11, step 2 is skipped; for k = 10 / 11 on a
     fifth-track cell of a station (as above) P = 0x61 for t = 0x80, else 0x63. Step 3 still runs (a monorail piece
     under a building sprite is combined) *(code; verified: oracle, M9.1)*.
  2. k = 0 (no track): P from the tool's table by d: rail `DS:0x4B2E` (0x40…0x43: d & 3 → 0x40 + (d & 3)), rail
     bridge `DS:0x4B36` (odd d: bridge pieces 0x7D / 0x7F, even d: 0x40 / 0x42), road and road bridge `DS:0x4B3E`
     (odd d only: 0x8C for d = 1, 5; 0x8D for d = 3, 7), monorail `DS:0x4B46` (0x60 + (d & 3)), tunnel
     `0x45 + 0x34·DS:0x107E + (d & 2)` (rail 0x45 / 0x47, road 0x79 / 0x7B).
  3. k = main or third kind: tunnel → no piece; otherwise P = **combine**(t, a, b) (3.8.2a).
  4. k ≠ 0, not main/third, and C = 0 (**level crossing**; C is the clearance of the **clicked cell**, computed
     once before the walk (`454e:02ad`, local reused for every cell) – so a drag starting on the ground makes
     crossings on elevated cells further on, quirk; verified: oracle, M9.1): tools with main kind 1 (rail, rail
     bridge) over road 0x8C with d = 3 or 7 → 0x87, over 0x8D with d = 1 or 5 → 0x85; main kind 6 (road, road
     bridge) over rail 0x41 with d = 3 or 7 → 0x85, over 0x43 with d = 1 or 5 → 0x87. Any other combination leaves
     the cell alone (no right-angle crossing of other pieces, *(manual)*).
- **Remove mode.** P = **uncombine**(t, a, b) (3.8.2a) if k is (not for the tunnel tool) the main kind, or the second
  or third kind, or a tunnel piece of the other road/rail kind (second 5 with k = 7 or second 7 with k = 5); then for
  crossings (k = 12, 13): main kind 1 (rail, rail bridge): 0x87/0x8B with d = 3 or 7 → road 0x8C, 0x85/0x89 with
  d = 1 or 5 → road 0x8D; main kind 6 (road, road bridge): 0x85/0x89 with d = 3 or 7 → rail 0x41, 0x87/0x8B with
  d = 1 or 5 → rail 0x43; finally k = 5 or 7 → P = 0xFF (tunnel pieces always go).
- If P is set: a **switch** P = 0x50…0x5F needs an `AP` record, the road junction P = 0x8E a `PB` record (3.8.2a);
  if the record table is full, message (0x17, 0x33 + route class) and the cell stays as it is; if a record for the
  cell already existed, the cell also stays as it is (no change, not counted). Otherwise the record of the old piece
  is deleted (old t = 0x50…0x5F → `AP`, t = 0x8E → `PB`) – note this happens even if P is again a switch, so a
  record just inserted for a cell whose old switch had no record is deleted at once (quirk) – and, unless the piece
  at L − 1 is a slope (kind 4 or 8; such cells are the top ends of slopes), P is written by the piece writer
  (3.8.2b); a write the writer accepts (0) counts the cell as **built**, also when the full track catalogue kept the
  cell's old stack (3.8.2b step 7). Record changes stay even when the writer refuses (quirk).
- Stop after the end cell (or after the start cell when d = −1); otherwise step to the neighbour in d.

**Booking** see below (built / visited cells).

**Price** (`454e:22f8` → `454e:25ec`) *(verified: oracle, 1,494 + 1,500 random cases with the per-cell helpers
stubbed, plus the land helpers below)*:

```
s    = number of steps from the start to the end cell along d (0 if the end is not reached within 128 steps)
land = Σ over the s+1 cells of cell_free(x, y, L, 1, 1, 0)       (2142:079e: 0 if not buildable, else 1 + p(x,y))
(a, b) = (1, 1) rail/road, (1, 27) tunnel, (50, 1) bridge
tunnel and monorail: an even (diagonal) direction gives s = 0, land = 0
u    = i16(a × b × s)
L > 3: u ×= L − 3, land ×= L − 3      L < 3: u ×= 3·(3 − L), land ×= 3·(3 − L)      L = 3 (ground): unchanged
v    = sign-extended u;  monorail: v = 500 (flat, any length);  tunnel: v ×= 50
cost = (v × 1000) / 4;  remove mode: cost /= 5
shown = cost + land          (cost in 6a1a:9B66, land in 6a1a:641C)
```

So each step of flat ground rail or road costs 250 units (2,500 DM) plus land, a bridge step 50×, a tunnel step
1,350× (×3/×6/×9 on the underground levels 2/1/0), elevated levels L > 3 × (L − 3); removing costs one fifth of the
step cost **plus the full land charge again** (land is not divided) and refunds nothing – e.g. removing a two-step
rail on Berlin costs 100 + 18 = 118 units (1,180 DM) *(code; verified: oracle, play-test)*.

**Booking** (`454e:09d6…0b2f`) *(verified: oracle, see 3.8.2c)*: `cash_check_afford(cost + land)` at the top of
every cell (the same value each time, so in effect once before the first cell); if refused nothing is built and
nothing booked. After the drag, if built ≠ 0: `book_expense(c, (cost + land) × built / visited)` – the product is a
**wrapping 32-bit** multiplication (`59aa:2106`) and the division signed and truncating (`59aa:206c`), so a long
expensive tunnel (shown × built ≥ 2³¹, e.g. 70,875,312 × 36) books a negative amount (quirk; verified: oracle, M9.1)
with `built` = cells the piece writer accepted (3.8.2b, including cells whose new stack the full catalogue refused)
and `visited` = cells walked including skipped ones (s + 1 for a complete drag); c = **0** for rail, rail tunnel,
rail bridge and monorail, **1** for road, road tunnel and road bridge. Track construction therefore books like a
vehicle expense of its category (no `DS:0x1374` construction sum, unlike the building tools of 3.8.5). The price was
computed by the preview (`454e:184a` → `22f8`) for the same start and end before the click.

**Land helpers** *(verified: oracle)*:

- `land_class_price(x, y)` (`2142:0a06`, 2,000/2,000): `p = min(15, (2·A + 3·Clo + Chi + B + 9·m) / 16 + 1)` with
  A/B = low/high nibble of `6a1a:4818[b]`, Clo/Chi of `6a1a:4A18[b]` (block b = (y/8)·16 + x/8, the city tables
  of 5.1) and m = **landclass** = MR bits 10–11 ([`city-and-market.md`](city-and-market.md) 1.9).
- `cell_free(x, y, L, w, h, flags)` (`2142:079e`) over a w × h area (steps: direction 5 inside a row, 3 between
  rows): a cell is unbuildable if a corner is higher than 4L while the level-L sprite is not 0x36/0/1, or the view
  level (window offset `5c31:0326`, level `DS:0x0ED4 + offset` (verified, see [`city-and-market.md`](city-and-market.md))) is < 3 and the sprite is 0xFF, or L > 2 and the sprite is 0x36 (soil), or its class (`2142:09b2`: sprite
  0…6 → 1, 0xB3 → 2, 0xBC → 3, 0xBD → 4, 0xFF → 5, 0x36 → 6, else 0; flag 2: from the track piece instead) is 0, or
  class 5 above a building whose storeys reach L; flag 1 / 4 also refuse an occupied / empty track entry. Result =
  0 if any cell is unbuildable, else 1 + Σ p(x, y). Details *(code: `2142:079e`)*: **w** = cells per row, walked in
  direction 5 from the row start; **h** = rows, each row start one step in direction 3 from the previous one (from
  (x, y)). "Storeys reach L": the class is 5, the cell's ground level g (`31c9:0008`) is < L, and either flag 0x100
  is set or the DB sprite at (x, y, g) is a building sprite 0x96…0xA7 with L ≤ g + 1 + s, s = MA[y·128 + x] bits 4–6
  (the building's storey count, maps.md MA). The corner test uses the four corner heights (& 0x3F) of `31c9:0008`.
  The sum runs over all cells even after a refusal.
- `land_price(x, y, w, h)` (`2142:0b6c`, 800/800): over the (w+1) × (h+1) cells, i.e. `land_price(x, y, a, b)` walks a + 1 rows of b + 1 cells (direction 5 inner, 3 outer) (verified, see [`city-and-market.md`](city-and-market.md))
  Σ p(x, y) for cells whose ground-level sprite is **not 1** (own/cleared land); the scan stops once the sum
  exceeds 3; result = min(sum, 3) × 100 units.
- **Map edge:** none of the three has a range check. Cells past the edge are read like the town growth's candidates
  ([`city-and-market.md`](city-and-market.md) 1.12): sprite, track entry and land class through the aliased MB / MR /
  MH block, the corner heights clamped, the block nibbles of p(x, y) from the DGROUP bytes after the block arrays
  *(verified: oracle M9.1, 1,800 probes on the 12 maps, 1,200 of them at the edges, identical with the two documented
  substitutes of 1.12 / 2 pinned – except reads of DGROUP bytes past `6a1a:4B27`, cells beyond both edges)*.

#### 3.8.2a Combining pieces: switches, curves, junctions (`454e:1c34` build, `454e:1e2e` remove) *(code; verified: oracle)*

Every combinable piece has a **direction set** of up to three directions in which it connects: the table
`DS:0x4B4E`, 39 entries of 3 signed bytes (−1 = unused), sorted ascending. Entries 0…31 belong to the rail pieces
0x40…0x5F, entries 32…38 to the road pieces 0x8C…0x92 (values from the user's EXE; e.g. 0x40 = {0, 4}, 0x41 = {1, 5},
curve 0x48 = {0, 5}, switch 0x50 = {0, 4, 5}, road 0x8C = {1, 5}, 0x8E = {1, 3, 5}, 0x8F = {3, 5}). Straight pieces
connect opposite directions, curves directions three apart, switches a straight plus one curve branch; roads have only
axis directions. The index of a piece t: rail and tunnel tools t − 0x40; road tool t − 0x6C; monorail t − 0x60 (the
monorail pieces 0x60…0x6F use the rail sets); bridge tool rail: t − 0x40 for t < 0x7C, else t − 0x7C (bridge pieces
0x7C…0x7F use the four straight sets), road bridge t − 0x6C. (The rail tool also "combines" pieces of its third kind
9 = 0x7C…0x7F with index t − 0x40 = 60…63, which reads past the table: 3 bytes from DGROUP after it; reproduce by
reading the user's EXE the same way.)

**Connected directions** (`454e:1f18`): the list starts as the piece's set (3 entries) plus two empty slots. Each
direction e of the three is kept only if the neighbour cell N in direction e has, at level L, a piece of the tool's
main, slope or third kind with `route_next(route class, piece, e)` ≠ −1, or has at level L − 1 a piece of the slope
kind with `route_next` ≠ −1 and `MH(N)` bits 6–7 = 3 (the upper end of a slope); otherwise it becomes −1. So branches
that lead nowhere are dropped whenever a cell is changed.

**combine(t, a, b)** (build):

1. Connected list of t; add a, then b (if ≥ 0 and not already among the first three entries) into the first empty
   slot of the five. n = number of entries ≠ −1.
2. Monorail: n > 2 → t unchanged. Road and road bridge: n > 2 → **0x8E** (the road junction, T or cross). Rail and
   rail bridge: n > 3 → t unchanged.
3. Sort the first three entries ascending (signed). If entry 0 is −1 (at most two directions): if entry 1 is also −1
   (one direction e) it becomes (a + 4) & 7 (a straight through piece); otherwise, for the rail and rail-bridge tools
   only, if the two directions are adjacent (differ by 1 mod 8) entry 0 = (a + 4) & 7 (this makes a three-way set).
   Sort again.
4. Look the three entries up in `DS:0x4B4E` (rail-type tools: entries 0…31, first match; road-type tools: 32…38). No
   match → t unchanged. Match i → rail and tunnel tools and the rail bridge 0x40 + i (so a bridge piece combined in a
   bridge drag becomes an ordinary rail piece 0x40…0x43), road tools 0x8C + (i − 32), monorail 0x60 + i.

**uncombine(t, a, b)** (remove): connected list of t; remove a and b (first occurrence among the five); sort the
first three; look up as above; no match → **0xFF** (the cell becomes empty), else the piece of the remaining set.
Removing one branch of a switch therefore leaves the straight or curve that remains; removing a straight leaves
nothing.

**Junction records** (`1f6e:0f3c` / `0fa2` insert, `1006` / `1094` delete; tables of 3.5): a key (x, y, L) is looked
up from the first record until a record with byte 0 = 0 (end of the list); found → "exists"; not found → the new
record is **appended** at that end (not sorted) with its choice bytes zeroed (`AP` 4 bytes, `PB` 20 bytes); no free
record → "full" (`AP` 100, `PB` 150 records: the searches `1f6e:0c26` / `0c92` advance the pointer and stop when it
reaches the table end 0x7C08 / 0x1A5E, so no position after the table is read; an earlier note of a 151st `PB`
position was a misreading – *code*, M9.1). Delete: find the key, shift the following records down by one up to the
first empty record, zero the last one.

#### 3.8.2b Piece writer (`454e:1570`) and supports (`2142:0e7a`) *(code; verified: oracle)*

`write_piece(x, y, L, P)` (P = 0xFF removes) returns 0 on success, −1 if refused (nothing written):

1. **Super Project line** (`454e:175a`): refused if L = (project level + 1) of the HGV or the Schwebebahn (`DS:0x1C06`,
   `DS:0x1C1E`) and either the piece at L − 1 is the project guideway (kind 3), or the piece at L is 0x45 (d = 1) /
   0x47 (d = 7) and walking from the cell in that direction (until x < 1, y < 1, x > 126 or 128 steps) ends on the
   project's picked point P (`DS:0x1C08/0A`, `0x1C20/22`). P lies six rows above the line, so the second case never
   matches: tunnel parts of a project line are not protected (quirk; *verified: oracle*, [`super-projects.md`](super-projects.md) 7).
2. Build (P ≠ 0xFF) with the rail, road or monorail tool: `cell_free(x, y, L, 1, 1, 0)` must be ≠ 0.
3. Bridge and monorail tools: every corner height must be ≤ 4L (the terrain stays below L); bridge tool also: ground
   level (`31c9:0008`) < 3 – **bridge cells exist only over ground lower than the normal level 3** (water, valleys);
   bridge cells over ordinary ground are skipped silently. The manual's "bridges only at level 0, only over water"
   *(manual)* matches this with "level 0" = the first level above ground (L ≥ 4 from the start check) and "water" =
   any ground below level 3.
4. **Supports** `supports(x, y, L, remove)` (below); its refusal (−1) refuses the cell except for the tunnel tool,
   which ignores it.
5. Levels L ≤ 2: a slope piece P (0x70…0x77) clears the `DB` sprite at L + 1 (0xFF); removing (P = 0xFF) a slope
   piece puts back soil: `DB` at L + 1 = 0 for L = 2, else 0x36.
6. The `DB` sprite at L becomes 1 (cleared land) unless it is 0xFF or 0xB3; a 0xB3 also becomes 1 when removing.
   So a **field stays under new track** and becomes own land when the track goes *(verified: oracle, issue #234: a
   rail drag over four Berlin field cells left 0xB3 under the rail, removing it gave 0x01)*; town growth never changes
   a cell with track at its ground level (city-and-market.md 1.3, loops B/C), so a field under track neither grows nor
   declines.
   (`DB` changes go through the cell-type catalogue setter `1f6e:00aa`, saves.md 8, which differs from the track
   setter 3.6a *(code; verified: oracle, M9.1)*: the row of the cell's type with level l replaced is looked up among
   the used rows (type 0 always counts; there is **no** shortcut when level l already holds the sprite); found and it
   is the cell's own type → no change; found elsewhere → the old type is released, then the found count + 1; not
   found → the lowest type ≥ 1 with count 0 (none below 512 → −1, nothing changes) is chosen, the old type released,
   the 16-byte list copied and the new count **set** to 1. A release decrements without a guard and, below 1, fills
   the **first 12** bytes of the row with **0xFF** (levels 12…15 keep their bytes) and sets the count 0.)
7. `set_piece(x, y, L, P)` (3.6a), **its result ignored**; redraw; return 0. With the track catalogue full (−1) the
   cell keeps its old stack, yet the writer reports success: the drag counts the cell as built and books it at the
   full share (quirk, #159; *verified: oracle* – a 3-cell rail drag over cells that each need a new stack, with
   3 / 2 / 1 / 0 free DR rows, writes 2 / 1 / 0 / 0 cells and books the full 518 units every time). The remake does
   the same in Classic and Modern.

**Occupancy** of a level (`1f6e:070e`, used by supports, clearance and the start level): the land class
`DS:0x1C32[DB sprite at l]` if not 0 (0x80 ground surface sprites 0…3, 0x81 water 0x34/0x35, 0x82 soil 0x36, 0x83 =
0xB3, 0x84 = 0xBC, 0x85 = 0xBD, 0xFD towers 0x96…0xA7, 0xF0 station sprites 0xC8…0xD5 and the shaft sprites
0x1E/0x1F, 0xF1 bus-stop sprites 0xD8…0xDF, further classes for other buildings); else 0xFE if l is below the
cell's ground level (inside the terrain), else 0 (air).

**supports(x, y, L, remove)** with the current tool T (stations use pseudo tools, 3.8.4a):

- L = 0: nothing. Rail or road tool, ground level < 3 and L > 2 → −1 (ordinary track cannot cross low ground: use a
  bridge).
- Build: if any level l from the ground level up to L − 1 is not **pillar-free** → return 0 without supports.
  Pillar-free (`2142:0dfe`): no track piece at l and – bridge tool: `DB` sprite 0x34 (water) or 0xFF; Super Project
  pseudo tools 100/101: 0x34 or a buildable sprite; others: buildable sprite class of `cell_free` (0…6, 0xB3, 0xBC,
  0xBD, 0x36, 0xFF).
- Walk down from L − 1: a track piece of positive kind → stop, no supports (return 0); empty air → continue. At the
  first occupied level: bridge tool stops there on soil/inside terrain (0x82, 0xFE) and passes everything else
  (water); tunnel tool stops on 0x82/0xFE and returns −1 on anything else; other tools that are not rail/road/
  monorail/station pseudo tools pass everything; rail, road, monorail and station tools: tower (0xFD) → stop without
  supports, water (0x81) → −1 (the monorail tool is not refused: it **stops** there like on any other occupied level,
  so its supports start at the water level; verified: oracle, M9.1), ground surface (0x80) → continue down, anything
  else → stop.
- Build: every level m from the stop level (≥ 0) up to L − 1 gets: soil (0x82) → piece **0x0F**; inside terrain
  (0xFE) → nothing; else the tool's **support piece**: rail 0x3F, road 0x3E, monorail 0x3C, rail bridge 0x3D, road
  bridge 0x37, Super Project 0x37, station pseudo tools 0x28…0x2D (3.8.4a). Bridge tool: no support piece on cells
  whose running cell count (`5c31:DE86`) is ≡ 2 mod 3 – pillars stand under two of every three bridge cells; soil
  levels still get 0x0F there *(verified: oracle, M9.1)*. `DE86` is set to 0 by every drag of a track tool once its
  start checks passed (`454e:02fe`, before the direction is chosen) and +1 per build-mode cell, also for skipped
  cells, before the write (`454e:075e`); only these two writes exist, and only the bridge supports read it, so each
  bridge drag starts its own pattern (the first cell has count 1).
- Remove: every level m from the stop level up to L − 1 whose piece has kind −2 or −3 (the support pieces 0x28…0x3F
  and 0x0F) is cleared (0xFF).

#### 3.8.2c Verification of 3.8.2–3.8.2b *(verified: oracle)*

`local/tmp/m9-re/cmp_drag.py` runs the original click handler `454e:0006` in Unicorn (UI, sound, message, cursor and
money routines stubbed and recorded; the cursor routine returns the chosen start and end; for tunnels the real preview
`454e:184a` runs) on random scenarios – random start cells (low ground, hills, existing track), 1…8 successive drags
of the rail, road, bridge (both), monorail and tunnel (both) tools in build and remove mode, partly on seeded elevated
pieces – and compares every byte of MB, MR, MH, MA, DB, DR, DC, AP, PB, AS, AT plus all messages, affordability tests
and bookings with a Python model of these sections (`model.py`): **19,700 drags on Berlin, Wien and Seattle, all
identical**, about 3,100 of them changing the map (switches 0x50…0x5F with `AP` records, road junctions 0x8E with
`PB` records, level crossings, supports 0x0F/0x3C…0x3F, bridges 0x7D/0x7F, monorail 0x60…0x63, tunnels
0x45/0x47/0x79/0x7B, removals). Not exercised: the monorail start on a station's fifth track, full `AP`/`PB` tables (the Super
Project line protection was run in SP.0, [`super-projects.md`](super-projects.md) 7).

**Remake against the original (M9.1).** A local script (`local/tmp/m91/cmp_construction.py`, not committed: it needs
the player's files) runs the original routines in Unicorn – the drag `454e:0006` with the real preview `454e:184a`,
the slope tool `454e:0b3c`, the station tool `3c1f:0000` and the station window's click sequence (`3c1f:0e26`, then
`3c1f:1232` without and with apply) – and the remake's commands (`openA4-cli construction-step`) on the same state:
each of the **12 maps** (German CD MAP01…MAP10 and the two floppy-only maps) loaded into a game snapshot with its city
blocks rebuilt by `1bba:0182`, random view levels, cash and tool variants, chains of random commands (drags from
random, seeded elevated and existing-track cells, junction scenarios that build a branch and remove parts of it,
slopes at line ends, station sites with laid or seeded track rows). Compared: every byte of MB, MR, MH, MA, DB, DR,
DC, AP, PB, AS, SB, AT, `5c31:DE6A` / `DE86`, and the messages, affordability tests, bookings and status codes. The
divergences found this way are fixed in the text above (each marked *verified: oracle, M9.1*); the final two runs
(two seeds, all 12 maps, the final rules) gave **169,178 commands, all identical** (slopes: 3.8.3, stations: 3.8.4c):
drags 122,132 (rail 44,912, road 33,614, tunnel 22,432, bridge 14,168, monorail 7,006; 29,967 changing the
map, among them 5,241 combining into a switch / junction / curve and 595 uncombining). Left out: drags
whose walk leaves the map (5 cases; the original reads outside the buffers there) and cursors whose rows would
start above the map.

#### 3.8.3 Slopes (`454e:0b3c`, rail/road variant 1…4) *(code; verified: oracle, M9.1)*

The rail (tool 0) and road tool (tool 5) with the variant v = `DS:0x107A` / `DS:0x107C` = 1…4 (also written to
`5c31:DE6A` when the tool opens) build or remove one slope per click at the cursor screen cell (x, ys); the tool's
kinds and route class are those of 3.8.1. A slope is 4 cells long, rising in direction d = 1, 3, 5, 7 for v = 1…4,
with the piece `P = 0x70 + 4·class + {0, 3, 1, 2}[v − 1]` (rail 0x70…0x73, road 0x74…0x77); the cells' MH bits 6–7
hold the sub-step 0…3 from the low end (`5c31:D720` = MH pointer). Messages are (0x14, b) unless noted.

**Build** (mode 0):

1. A = the cursor cell stepped n times in d, n = 1, 4, 4, 1 for v = 1…4 (A lies just past the top end); B = A
   stepped 5 times in d + 4 (just before the low end). L_A = `1f6e:0996` at A with flag 4 (the first level l, from
   min(view level, 11) down, whose **l + 1** piece of the same map cell is of the tool's main / second / third kind, a
   station track or the slope kind with MH bits 6–7 = 0); L_B = `1f6e:0996` at B with flags 3 (as the drag's start,
   3.8.2). A level is dropped (−1) when `route_next(class, piece read, dir)` = −1 with dir = d for A and d + 4 for B.
   L = max(L_A, L_B): only one end has to connect.
2. L < 0 → `0x48 + class`; L ≥ 11 → 0x64.
3. For each of the 4 cells B + d … B + 4d at level L (map row = screen row + 2L), in order, the first failure shows its
   message and ends the click: (on a click only) the track catalogue test `2142:13b4(4, 1)` (used `DR` entries
   1…1023 + 4 > 1023 → (0x23, 0xD1)); MH bits 6–7 ≠ 0 → 0x4A (already a slope); a piece of non-zero kind at L + 1 →
   0x4B; `cell_free(…, L, 1, 1, 1)` or `cell_free(…, L + 1, 1, 1, 1)` = 0 (flag 1: no piece allowed) → 0x7C;
   occupancy (3.8.2b) at **level 3** = 0x81 (water) → 0x60.
4. Click: price (below), `cash_check_afford(price / 4)`; then for the 4 cells B + kd (k = 1…4): MH := (MH & 0x3F) |
   (k − 1) << 6, `write_piece(x, y, L, P)` (3.8.2b with the rail / road tool); a refused write restores the cell's old
   MH byte. Then `book_expense(0 rail / 1 road, price)` – **always the full price, even if no cell was written**
   (quirk).

**Remove** (mode 1): L = `1f6e:08f8` at the cursor (3.8.4b; < 0 → 0x39); the piece t at (x, ys + 2L, L) must have kind
4·(class + 1) (4 rail, 8 road), else `0x4C + class`; a vehicle (`1f6e:0b88`) on the cell or on the next three cells in
the **variant's** direction d → 0x63 (99) (the slope's own direction is not used here, quirk). The slope's direction
is taken from the piece: `{1, 5, 7, 3}[t mod 4]`; from the clicked cell the tool walks back (direction + 4) up to 4
times, stopping one step past the first cell whose MH bits 6–7 are 0 (the low end); the click then writes the 4 cells
from there as in build step 4 with sub-step 0 (MH bits 6–7 cleared) and P = 0xFF (the writer puts back soil at L + 1
for L ≤ 2 and removes the supports), and books the full removal price the same way.

**Price** (`454e:22f8` second branch, no land part: `6a1a:641C` = 0): `c = 120·(3 − L)` for L < 3, 40 for L = 3,
`40·(L − 3)` above; cost (`6a1a:9B66`) = c × 1000 (/5 when removing) / 4. **Quirk:** the affordability test uses
cost / 4, the booking the whole cost (category 0 for the rail tool, 1 for the road tool).

Verified by the M9.1 oracle comparison (3.8.2c) on the 12 maps: 18,074 slope clicks identical (build 11,581, of them
2,177 building a slope; remove 6,493, 749 removing one), with every refusal message above reached except 0x64, 0x63 and
(0x23, 0xD1), and drags continuing at the top or running into slopes.

#### 3.8.3a How a slope joins track ends, and the remake extra auto-connect *(code; verified: oracle, P3)*

**Which pieces join ends.** The slope is the only piece of the construction tools that must *join* existing track at
an end. Stations lie on 5 cells of existing straight rail (3.8.4b, codes −4 / −5), bus stops on one road piece;
tunnels and bridges are drags, which combine their end cells themselves (3.8.2a).

**The rule of the original** (3.8.3 build step 1, in words): the end B before the low end must hold, at the level the
search finds, a piece that takes a vehicle coming down off the slope (`route_next(class, piece, d + 4)` ≠ −1), or the
end A past the top end the same one level higher (`route_next(class, piece, d)` ≠ −1). One such end is enough; with
none the click shows (0x14, 0x48 + class). There is no fallback to the ground: a slope cannot be laid in open
country. For the pieces the search accepts, `route_next` (German CD tables) is exactly the piece's direction set of
3.8.2a for every rail piece 0x40…0x43, 0x48…0x5F and the road pieces 0x8C, 0x8D, 0x8F…0x92 (a vehicle enters through a
side of the set); the road junction **0x8E** takes all four axis sides (its set {1, 3, 5} in `DS:0x4B4E` only serves
the combine lookup); slopes, tunnel mouths, bridge pieces and station track only their own axis. A level crossing
(kind 12 / 13) routes all four sides but ends the search (any foreign non-zero kind does). So **the end piece needs an
open side toward the slope**: a corner, a road running across, a switch or straight without that side refuse the slope.

**Deliberate and incidental refusals** *(assessment)*. Deliberate: no track at either end (the track is the slope's
only level source), a piece of the other tool, a crossing, a monorail piece; slope tops, tunnel mouths, bridge and
station pieces of the other axis (none of them can branch); rail geometry with no piece (a side 90° off the line, a
three-way set that is no switch, a diagonal dead end that no switch links to the slope – `{0, 1, 5}` joins side 0 to
5, not to 1); all checks of the four cells, money and catalogue. Incidental: an end piece of the tool's main kind
(rail 0x40…0x5F, road 0x8C…0x92) whose side toward the slope is missing although a combined piece exists – the player
gets the same result in the original by hand: a one-step drag from the end toward the slope (combine adds the side), a
remove click on the cell it laid (uncombine empties it, the end keeps its side), then the slope.

**Remake extra auto-connect** *(design decided by Claude, pending owner review: which ends, price, no remake-only mark)* (Optionen RAMPEN ANSCHLIESSEN / AUTO-CONNECT RAMPS, editor slope checkbox, command field
`track_slope.connect`; off = the original). A build click:

1. An end is *openable* when the original's search found a piece of the tool's main kind that the route test dropped.
2. Original level L ≥ 0: the click keeps it; an openable end at that same level (the other end) is opened as well.
   L < 0: an end that can be opened counts as joining; the higher level wins as in the original; ends at that level
   are opened together (then each alone if together fails).
3. Opening is the player's workaround, run by the remake's own construction code on a copy of the network and the
   game state: drag (tool, end cell, side toward the slope, 1 step, window level = the end's level), remove click on
   the cell it laid, then the original slope click. Taken only if both drags worked, the laid cell is empty again, the
   slope is built at L and the new end piece leads a vehicle from the slope to a side the old piece was linked by (a
   lone piece may simply turn). Then the copies replace network and state – one change (in the editor one command,
   one undo step); otherwise the original click runs unchanged (if it refuses, the slope's own refusal at the opened
   level or the missing money is reported).
4. Cost: what the two drags book (3.8.2 price and booking) plus the slope; the price box shows the total and the
   outline adds the opened end cell(s) (command result `index`: bit 0 low end, bit 1 top end).

**Not remake-only.** The result is by construction the state the original produces from the same start with three
ordinary clicks, so saves stay valid for DOSBox. Verified *(oracle, P3)*: a local script runs random end shapes laid
with the original drag routine (4 German CD maps, 600 cases) through the original slope click and the original
workaround in Unicorn and through `openA4-cli construction-step` with `connect`: the 600 plain clicks identical;
156 auto-connected slopes byte-identical to the workaround (MB…AT and the money); the remake declines 27 cases the
workaround builds (the switches that do not link the slope to the line, rule 3) and every case the workaround also
refuses. The oracle's money stub does not lower the cash between the workaround's three clicks, so cases near the
money limit are left out.

#### 3.8.3b Remake extra: auto-connect on removal (issue #228, Modern only) *(remake; owner request 2026-12-07)*

The Optionen switch RAMPEN ANSCHLIESSEN / AUTO-CONNECT RAMPS (3.8.3a) also tidies up after a *remove* drag of the rail
or road tool (command field `track_drag.connect`; off = the original, which leaves the neighbours as they are).
After the removal, for every cell the drag visited and each of its 8 neighbours at the same level: a piece of the
tool's main kind that has a side toward the visited cell, while its own route test (`connected`, 3.8.2a) no longer
finds a way back, loses that side. The new piece is the set-table entry of the remaining sides; when there is none (a
straight would be left with one side: that is how a line ends) the piece stays unchanged. A switch (rail 3 sides)
that becomes a plain piece loses its junction record; the road junction 0x8E, cells with a vehicle and cells above a
slope are left alone. The tidying books nothing and rides in the one command, so it is one undo step. Not remake-only:
the result is a state the original reaches by hand (it has the same pieces), saves stay valid. Test:
`tests/sim/remove_connect_test.cpp`.

#### 3.8.3c Remake extra: a ramp at a chosen build level (issue #401, Modern only) *(remake; owner request)*

`SlopeRequest::height` / `track_slope.height` (-1 = the original) extends the build level of 3.8.2 to the slope
click. The original's search (3.8.3 step 1) wins wherever an end finds track. Only when neither end finds any
track of the tool's kinds (`la_found` and `lb_found` both < 0; the original shows 0x48 + class) and
`kFirstBuildHeight <= height <= kLastBuildHeight`, `height <= view level`, Modern, build mode, the ramp's low end is built
at L = height: a free-standing ramp whose top (L + 1) and foot (L) the player joins with elevated rail or road at that
level (3.8.2, #400). An end that exists but does not connect (a corner, a switch without the side) keeps the original's
refusal, so no ramp ends next to a piece that cannot take it. Impossible spots are refused with the original's
messages: L >= 11 gives 0x64, a cell whose ground is above L or that the piece writer would refuse (blocked supports,
low ground) gives 0x7C and nothing is written (a trial write on a copy runs first, so no half ramp is booked), water
0x60, a slope or piece in the way 0x4A / 0x4B. Pieces, supports (pillars under the four cells), price (`slope_price(L)`,
x (L - 3)) and booking are the original's, so the result loads in the original. Removal ignores the height.
*(verified: unit tests `tests/sim/build_height_test.cpp` [i401]; not played in a running game.)*

#### 3.8.4 Stations *(code; price and map changes verified: oracle)*

- Build price shown by `3c1f:0ab8` (called with 1 when the tool's status code is 0, else with 0 = price 0):
  `tool_price(k, T) × 1000 / 4` (i32; /5 when removing) plus, when building, `land_price(anchor x, anchor y, w, h) / 4`
  (0 when removing); stored in `5c31:D730` / `5c31:1AE0` *(code; verified: oracle, M9.1)*.
  - **`tool_price(k, v)`** (`2142:0c64` → `2142:0d58`) = i16 word `DS:0x0F02[g + v]` with the group offset g = Σ of the
    i16 counts `DS:0x3DC4[0…k−1]` and the variant v = the station type `DS:0x108A` (k = 3), the bus-stop type
    `DS:0x1092` (k = 8), `DS:0x103C[k]` (k = 10…19), the 0x12 special of 3.8.5, else 0. The counts give g = 0 for
    tool 3 and g = 8 for tool 8; German build values: stations 480 (T < 4) / 960 (T ≥ 4), **bus stops 2 / 10**, so a
    bus stop costs 500 / 2,500 units. The words are the game's live copy (news 0x40 raises them by 10 %,
    [`city-and-market.md`](city-and-market.md)), not constants.
  - **Area** (w, h) (`3c1f:0295`): (5, 1) when ((T mod 4) + 1) & 2 = 0 (orientations 0, 3), else (1, 5) – for the
    station and the bus-stop tool alike (`land_price` walks h + 1 cells in w + 1 rows, 3.8.2), and the same (w, h)
    is passed to the catalogue test (`6a1a:7770` / `6a1a:760A`; w·h is always 5).
  Building, removing and the stage changes are specified in 3.8.4a–c.
- **Station window** (`3c1f:0f8a`, from a click on a station): passengers today = AS/SB `+6` × 10, freight = AS `+0xA`
  × 2, rank = 1 + number of records with a larger `+8` (revenue) (`2142:1136`), name (button 1000).
- **Expand / reduce** (train stations; the price hook reads AS records only, so bus stops presumably have no such
  buttons – *hypothesis*): prices from `3c1f:0e26` *(verified: oracle 600/600)* with
  `base = 400,000` units if the size class (AS `+3` bits 4–6) < 4, else 800,000:
  - EXPAND (button 0x3EA): `6a1a:4B3E = base + land_price(anchor, w, h)`, 0 when platform field 6 is already used
    (AS `+0x3B` & 0x30). The window (`3c1f:0f8a`) sets (w, h) with the rule of the tool area above but from
    **`5c31:DE6A`**, the variant of the construction tool opened last (the type buttons of tools 3 / 8 write the type,
    the track tools 0 / the slope variant at opening, `454e:21c2`), not from the station's own type *(quirk; code,
    verified: oracle M9.1)*; base is 400,000 when `6a1a:9F82` = AS `+3` >> 4 is < 4. For a bus stop the window sets
    w = h = 1.
  - The `base` = 400,000 branch (size class < 4) is **never shown in the original**: the station window of a small kind
    is window 85 without the two buttons (ui.md 16.6; *verified: headless DOSBox 2026-12-08*, 11 section item 10), so only
    large stations are expanded or reduced there (base 800,000).
  - REDUCE (button 0x3E9): `6a1a:4B42 = base / 5`, 0 when platform field 1 is empty (AS `+0x3A` & 0x0C = 0).
  - Click (`3c1f:0f8a`): `cash_check_afford(price / 4)` (also for a price of 0), then `3c1f:1232(st, k, 0)` (catalogue
    test, stage check without apply) and, if that gave k, `3c1f:1232(st, k, 1)`; `3c1f:1232 → 3c1f:1a36` applies a
    **stage**: expand = stage 3 (1 →
    4 platform cells) or 4 (→ 7; refused with result −23 when already full), reduce = stage 5 (7 → 4) or 6 (4 → 1;
    refused with −24); a refused stage books nothing. The platform bytes become `AS+0x3A = DS:0x4872[2·stage]`, `AS+0x3B = DS:0x4880[2·stage]`
    (stage 3: 0x75/0x00 = fields 1, 1, 3, 1; stage 4: 0x75/0x1D = 1, 1, 3, 1, 1, 3, 1; stage 1 = initial: 0x01) and
    `3c1f:15ae` rebuilds the map; on success `book_expense(0, price / 4)` (`6a1a:4B3A + 4·k`, k = 1 expand, 2 reduce).
  - `3c1f:1232` refuses (result 0, nothing booked, message (0x23, 0xD1)) when the **cell-type catalogue is nearly
    full** (`2142:135e(w, h)`): number of used `DB` entries 1…511 (`DC` count ≠ 0) + w·h > 511. The same test guards
    the station tool (3.8.4b). The map rebuild of a stage is 3.8.4a.
- Monthly station value and daily upkeep: [`economy.md`](economy.md) sections 4 and 6.

#### 3.8.4a Station geometry, records and the map rebuild of a stage (`3c1f:1a36`, `3c1f:15ae`) *(code; verified: oracle)*

**Types.** The tool's station type T = 0…7 (`DS:0x108A`, bus stops `DS:0x1092`; stored as AS/SB `+3` bits 4–7):
T & 3 = orientation, T ≥ 4 = the large kind that may stand above or below the ground (price 960 instead of 480 in the
tool price table; the manual's "elevated / underground station"). Per orientation o = T & 3 the tables give the
**row direction** a = `DS:0x47C6[o]` (3, 5, 5, 3; the map rebuild reads the word table `DS:0x482A[T]` with the same
values) and the **track direction** c = `DS:0x47C2[o]` (1, 7, 3, 5); c is stored as AS/SB `+3` bits 0–3.

**Table layout** *(code; verified: oracle, M9.1)*: byte arrays `DS:0x47C2[o]`, `0x47C6[o]`, `0x47E2[T]` (bus-stop
sprites), `0x486A[stage]` (removal masks); **word** arrays (16-bit reads at base + 2i): `0x47CA[8]` (straights along
a: rail 0x43 / 0x41 at [o], road 0x8D / 0x8C at [4 + o]; the tool indexes it with `6a1a:5D56`·4 + o, `5D56` = 0 for
tool 3, 1 for tool 8, but only tool 3 reads it), `0x47DA[o]` (monorail straights 0x63 / 0x61), `0x482A[T]`,
`0x483A[T]` (platform template), `0x484A[T]` (track template), `0x485A[T]` (entrance + 1) and the stage values
`0x4872[stage]` / `0x4880[stage]` (low bytes used).

**Footprint.** A train station is 8 rows of 5 cells: row r (0…7) is centred on anchor + r·c and runs along a (cells
anchor + r·c + j·a, j = −2…2). Row 0 is the station building, rows 1, 2, 4, 5, 7 are the track rows of tracks 0…4,
rows 3 and 6 are platforms; the platform word P = AS `+0x3A` | `+0x3B` << 8 holds one 2-bit field per row 1…7 (field
r − 1: 0 = row absent, 1 = track, 3 = platform). Stages (`DS:0x4872/0x4880[2·stage]`): stage 1 (new) P = 0x0001 (rows
0–1), stage 3 P = 0x0075 (rows 0–4), stage 4 P = 0x1D75 (rows 0–7), stage 2 (station removed) P = 0, stage 5 = stage
3's value, stage 6 = stage 1's. So trains run along a; a station's track cells for stops (4.6) are the row centres
anchor + (j+1)·c. *(The 4.6 text "dir = AS+3 & 7" is this c.)*

**Platform lookup** `1f6e:1a4e(x, y, L)` (used by the monorail tool): for every AS record (all 60, unused ones
included) with level L, it walks the rows from anchor − 2·(c + 2) in direction c + 2, row starts stepping by c, rows
present: 2, or 5 if `+0x3A` & 0x30, plus 3 if `+0x3B` & 0x30; result for a cell found in row r: 0 = building row,
1 = platform row (index r / 3), 2 = track row (track index 0…4 = (r / 3)·2 + (r % 3 = 2)); −1 not found.

**Record creation** (`1f6e:16bc` AS, `1f6e:1802` SB): key (anchor x, y, L) must not exist (−2) and the table must
have room (−1; 60 AS / 40 SB records, appended after the last used one). Bytes 0…3 = x, y, L, (T << 4) + c; `+4…+0xF`
= 0; name = the template at far pointer `DS:0x02FE` (AS, German build `BAHNHOF  00`) / `DS:0x0302` (SB, `BUSSTAT.
00`) with (n / 10, n % 10) added to characters 9 and 10, n = 1, 2, … the first number whose name no existing record
uses; TURN and PM bits (`+0x22…+0x29`) = 0; departure nibbles = 0xEE (all slots one hour). `+0x21` and the platform
word are not written (0 in a fresh slot). Delete (`1f6e:194a` / `19cc`): shift the following records down, zero the
last.

**Stage apply** `1a36(x, y, L, station, code, apply)`: code 0 → stage 1, 1 → stage 2 (remove), 2 → expand (stage 3 if
`+0x3A` & 0x30 = 0, else −23 if `+0x3B` & 0x0C ≠ 0 (full), else stage 4), 3 → reduce (stage 5 if `+0x3B` & 0x0C,
else stage 6 if `+0x3A` & 0x30, else −24). With apply: the **removal mask** R = the bits of `DS:0x486A[stage]` (stage
2: 0xFF, 5: 0xE0, 6: 0x1C, others 0) for rows that exist (row 0 always, row r ≥ 1 if its field ≠ 0) (`3c1f:1bd2`);
P := the stage's value; then the map rebuild; if it fails, P is restored and the result is −21 (rows not free) or −22
(level). Without apply the rebuild is called with mask 1 and only reports success (no test – see 3.8.4b).

**What an EXPAND tests** (issue #141) *(code; verified: oracle 2026-12-07, `3c1f:1232` on the Seattle snapshot)*: only
the checks of the map rebuild below – per new row `cell_free` at the station's level L (corners, buildable sprite or
air, no track in building and platform rows, a tower's storeys), straight rail or nothing in the track rows, and for
T < 4 the ground level of row 0. There is **no water test and no map-edge test**: an elevated station (type 4 at
level 5 on the shore, rows 2…7 over the sea) expanded twice, every new row over water, its platform and track rows on
level 5 with no supports (the station's pseudo tool finds the water level not pillar-free, 3.8.2b); stations whose rows
5…7 leave the map at each of the four edges expanded too (the setters skip off-map cells, the readers see the aliased
layers). The window shows no message for a refused stage (ui.md 16.6). **Modern** (`RuleOptions::modern_construction`,
`station_stage`): an EXPAND whose new rows have a cell off the map or over water (sprite 0x34 / 0x35 on level 3, or
terrain class 0 of the ground, super-projects.md 4.3) is refused like rows that are not free (−21, nothing changes),
and the window says so with the original's message for an unsuitable site (0x14, 0x39); the VERGR ghost shows it red.
Classic builds over the water as the original.

**Map rebuild** `3c1f:15ae(x, y, L, station, mask, apply)`: rows as above from the anchor (x, y); the templates are
5-sprite rows `DS:0x47EE + 5·i`: building row i = T (rows 0…7 of the table: 0xD2/0xD3 with 0xC8…0xCF in the middle),
track row i = `DS:0x484A[T]` (0x82 ×5 for orientations 0, 3, 0x80 ×5 for 1, 2), platform row i = `DS:0x483A[T]`
(0xD2 or 0xD3 ×5).

1. Checks, only when mask = 0 (building, expanding): the newly covered rows – rows 5…7 if P has row 6 (P & 0xC00,
   stage 4), else rows 2…4 if it has row 3 (P & 0x30, stage 3), else rows 0…1: `cell_free(row start, L, w, h, r % 3 = 0 ? 1 : 0)`
   over the row ((w, h) = (1, 5) for orientations 0 and 3, (5, 1) for 1 and 2; flag 1 = no track allowed in building
   and platform rows) must be ≠ 0; in track rows every cell's piece must be 0xFF or the straight rail along a (0x43
   for orientations 0, 3, else 0x41) – row 7 also accepts the monorail straight (0x63 / 0x61); and for T < 4 the
   ground level of the row-0 start cell must equal L (−2). All rows are tested and the level test runs last, so −2
   wins over a row's −1 *(verified: oracle, M9.1)*. Failure → −1 / −2, nothing changed.
2. With apply: row 0 with the building template (removed if mask bit 0), row 1 with the track template (removed if
   bit 1), then rows 2…7 in order: mask bit set → the row is removed (platform template for rows 3, 6, else track
   template); else by its field: 0 → stop (no further rows), 1 → track row (row 7: cells holding monorail are left
   alone), 3 → platform row, 2 → skipped.

**S-Bahn track in a station** (issue #203) *(code; verified: oracle 2026-12-07, Unicorn on the Seattle snapshot: a
stage-4 type-4 station at level 5 with an S-Bahn line along row 7 and two cells past its end)*: the original's REDUCE
(stage 4 → 3) and the station's removal stamp the removed track rows with the removal template, so the S-Bahn track of
row 7 becomes plain rail 0x41 / 0x43 like the station track (the line past the end stays S-Bahn): the S-Bahn line is
cut there and a monorail on it is stuck. The station tool refuses a track row of S-Bahn straights with −4 (the S-Bahn
check word `DS:0x47DA[o]` after it is never reached). The remake's Classic does the same. **Modern**
(`RuleOptions::modern_construction`, no switch): the rebuild leaves S-Bahn cells alone in every track row, building and
removing, so a line through a station survives EXPAND, REDUCE and the removal; the EXPAND check accepts the S-Bahn
straight in every new track row (Classic: row 7); and the station tool accepts a track row of five S-Bahn straights
along a (a mix of rail and S-Bahn: −5): the station is built with S-Bahn track as platform 1, where a monorail stops
and earns (4.6). Such a game is saved remake-only like #199's (`"monorail_station_track"`).

**Row stamping** `3c1f:14f4`: for cell j = 0…4 a flag f: f = 1 for the **entrance cell** j = `DS:0x485A[T]`·F − 1
(j = 1 for orientations 0, 3, j = 3 for 1, 2; F = 1 for rows 0…3 if P has row 3 (stage 3 or 4), for rows 4…6 if
it has row 6 (stage 4), never for row 7; F = 0 → no entrance cell); otherwise f = 2 for the end cells j = 0, 4 if
L < 3 or a sprite 0xC0…0xD8 exists on a level L + 1…11 in that cell. Cell stamping `3c1f:12a6` with the tool number
temporarily replaced by a **pseudo tool** chosen from the **template** sprite s (before the f adjustment below; track
sprites 0; sprites 0xCC…0xCF → 1000…1003; other even sprites 0x3ED, odd 0x3EC) that selects the support piece
(3.8.2b: 0x28…0x2B, 0x2D, 0x2C; track rows 0x3F) *(verified: oracle, M9.1)*:

- Track sprite s (< 0xC0), build: piece s + (f & 1) at L (0x80/0x82, entrance 0x81/0x83); remove: piece s − 0x3F
  (0x41/0x43, **plain rail stays**); then `DB` at L = 1 if the ground level ≥ L, else 0xFF.
- Building/platform sprite s, build: s − 2 if f & 1, + 2 if f & 2; if the `DB` sprite at L already is s nothing
  happens (no supports); else `DB` at L = s. Remove: `DB` at L = 1 (ground) or 0xFF (above ground).
- Then supports (build or remove, except the "already there" case and track removal) and always the **shaft**
  (`3c1f:1c3e`, only for L ≤ 2): build, if the sprite at L is a stair sprite 0xCC…0xCF or 0xDC…0xDF: levels
  L … ground − 1 that are 0xFF or soil 0x36 get 0x1F, the ground level g gets 0x1E (entrance) – **also when g ≤ L**,
  so a stair sprite on the ground level itself is replaced by 0x1E *(code; verified: oracle, M9.1)*; remove (no stair
  test): 0x1F levels L … g − 1 become 0x36 (below 3) / 0xFF, a 0x1E on the ground level becomes 1.

#### 3.8.4b Station and bus-stop tool (`3c1f:0000`; tools 3, 8) *(code; verified: oracle)*

Each mouse move over the map revalidates the position (error code in `DS:0x47EA`, 0 = valid; the status line
`3c1f:095a` shows it); a click builds or removes when the code is 0. Cursor screen cell (cx, cys):

- Train station: anchor = cursor + 2a (the cursor marks one end of the building row); bus stop: anchor = cursor.
  Level L: bus stop in remove mode: the top occupied level of the anchor cell (`1f6e:05ec`: track or `DB` sprite of the
  map cell (x, ys + 2l), or l below the ground level of the **screen** cell (x, ys) – quirk, `31c9:0008` gets the
  unshifted cell; from level min(view level, 15) down); otherwise the highest level holding a track piece at the
  cell anchor + c (`1f6e:08f8`, from level **min(view level, 11)** down to 0, rows with y + 2l > 127 skipped; the
  piece found must be of positive kind, else −1). Rows are shifted by 2L as in 3.8.2 *(code; verified: oracle, M9.1)*.
  The type buttons also write the type to `5c31:DE6A` (`3c1f:00cf`). So the view level only chooses among tracks
  that exist; without track the code is −1 for every type and view level *(verified headless 2026-12-07, Berlin,
  types 0 and 4, D = 3 and 12)*. Modern's level keys Q / E (ui.md 16.11, #198) change the view level, not this rule.
- **Build checks** (first failure gives the code): L < 0 → −1; g = ground level of the cursor cell: bus stop with
  L > g, or T < 4 with L > g → −2; T < 4 with L < g → −3; L < g: the anchor cell must be `cell_free(…, l, 1, 1, 1)`
  at every level l = L…g (no track, buildable) → else −30; the n cells (5 for a station, 1 for a stop) from
  cursor + c along a: station: each piece must have positive kind ≠ 2 (else −4) and be the straight rail along a
  (word `DS:0x47CA[o]`: 0x43 for o = 0, 3, 0x41 for 1, 2; the alternative monorail check word `DS:0x47DA[o]` is never
  reached because kind 2 was already refused) (else −5); stop: each piece kind 6 (any road piece) (else −4); the n
  cells from the cursor along a (the building row) must hold no piece of non-zero kind at L (else −6) and be
  `cell_free(…, g, 1, 1, 1)` at the **ground level** g (else −6). Station: the stage-1 test of 3.8.4a always passes
  (−7 unreachable).
- **Remove checks:** L < 0 → −11; the station / stop record (anchor, L) must exist → else −12 / −13.
- **Click** (code 0): `cash_check_afford((D730 + 1AE0) / 4)` – **quirk: a quarter of the price**, like slopes;
  the catalogue test `2142:135e(w, h)` with the tool area of 3.8.4 (w·h = 5; it shows (0x23, 0xD1) itself); then
  `book_expense(0 station / 1 stop, D730 + 1AE0)` (the full
  shown price) **before** anything is built. Build: create the record (failure → message (0x14, 0x26), the money is
  gone – quirk) and, for a station, apply stage 1 (code 0) – its result is **not checked**: if the rebuild refuses
  (possible only when the row-1 check of 3.8.4a is stricter than the tool's, e.g. a track cell that `cell_free`
  rejects) the record stays with P = 0, no map change, money spent (quirk); for a stop: `DB` at (anchor, L) =
  `DS:0x47E2[T]` (0xD8…0xDF) and the shaft (3.8.4a). Remove: station: stage 2 (code 1) then delete the record; stop:
  `DB` = 1, shaft removal, delete the record. The sound hook called here is empty in the CD build ([`ui.md`](ui.md) 18.1).

#### 3.8.4c Verification of 3.8.4a–b *(verified: oracle)*

`local/tmp/m9-re/cmp_station.py`: the original tool handler `3c1f:0000` (one validation + click per call) and the
window's stage call `3c1f:1232` in Unicorn against a Python model of 3.8.4a–b (`smodel.py`), on random sites in
Seattle, Wien and Berlin (straight track rows laid by the drag tool or seeded at levels 2…5, all eight types, bus
stops, repeated build / expand / reduce / remove sequences): **3,803 operations, all bytes of the map layers, DC,
AS, SB, AP, PB, AT and all codes, tests and bookings identical** – 548 stations built, 113 expansions (incl. stage 4)
and 82 reductions applied, bus stops built and removed, and every refusal code above except −7.

M9.1 (remake against the original, 3.8.2c), 12 maps, final build: station tool 15,048 clicks (build 10,735, 3,211
building a station; remove 4,313, 1,099 removing one), bus-stop tool 5,009 (3,527 / 1,446 build, 1,482 / 448 remove),
station window 8,915 clicks (EXPAND 5,410, 1,439 applied; REDUCE 3,505, 682 applied), all identical – including the
window's area taken from `5c31:DE6A` after another tool was opened in between, stations at levels 1…5, cash
refusals and every status code of 3.8.4b except −7 (the catalogue tests never fired: no map is near
full).

#### 3.8.4d Remake extra station rails (issue #116, Modern only) *(remake; owner request 2026-12-07)*

The original refuses a train station whose track row lacks the five straight rails (codes −1, −4, −5 of 3.8.4b); the
player first lays them with the rail tool. The remake extra **station rails** does that step for him (setting
`extras.station_rails` in `openA4.json`, off by default, forced off in a Classic run; row BAHNHOF MIT GLEISEN / STATION WITH
RAILS in the construction group of the SPIELREGELN page, stored under `"rule_extras"` like the other rule extras of
issue #101). The station tool then sends `station_tool.rails = 1` for a train station in
build mode (bus stops and removal never; 0 = the original's click). With it:

1. The original's validation runs first. Code 0 or any refusal other than −1, −4, −5: the original click, unchanged.
2. Otherwise, on copies of the network and the game state: the rail tool's straight drag (3.8.2) from the screen cell
   cursor + c, direction a, 4 steps (the five cells of the track row), window level = the tool's, with the drag's own
   start level, checks, price, affordability test and booking; then the original station click on the result.
3. The copies replace network and state only when the drag was not refused, the station passes every check at the
   drag's level, the money suffices for both (the drag's test first, then the station's quarter test on what is left)
   and the click shows no message (catalogue nearly full, record table full). Then it is **one change**: one command,
   one journal entry, one undo step in the editor, one `construction_built` hook with the total.
4. Otherwise nothing changes: a drag the money refuses or a station the money refuses reports the money (message
   0x0C); any other refusal is a refused position (the tool's dash, the click does nothing). A curve or switch in the
   row stays a switch after the drag (3.8.2a) and the station refuses it (−5); water, slopes and buildings refuse as
   the drag and the station do. The quirk "booked before the record exists" of 3.8.4b cannot occur: a failed record
   discards the copies, the money included.
5. Price: what the drag books (shown price × built / visited, 3.8.2; rails already lying in the row still count as
   visited cells) plus the station's booking; the check returns that total, so the price field shows it and the ghost
   (BAUVORSCHAU) shows rails and station together. Result fields: `rails_built`, `rails_cost` (in `booked`).

**Not remake-only.** The result is the state the original produces from the same start with a rail drag and a station
click, so saves stay valid for DOSBox (tests: `construction_build_test.cpp` "station rails", the station tool and
ghost tests in `tests/app/tools`).

#### 3.8.4e Remake rule larger country station (issue #220) *(remake; owner request 2026-12-07, design decided by Claude)*

**The original** *(code; verified: oracle for the stage code)*: the size class T of a station (AS `+3` >> 4) decides
the window only: window 85 (T < 4, the small "country" station of the manual, manual-rules.md 4.2) has no VERKL / VERGR,
window 86 (T ≥ 4) has both (ui.md 16.6). The stage code itself (3.8.4a) and the price hook `3c1f:0e26` do not look at
T: a small station built by other means would expand to the large station's stage 3 (rows 2…4: track, platform, track)
and stage 4, at the base price 400,000 units of its size class instead of 800,000. All station pieces are shared by
the eight types: the building row is the type's own template (`DS:0x47EE + 5·T`, small building sprite 0xC8…0xCB in
the middle), the platform row template 8 / 9 (0xD2 / 0xD3 ×5) and the track row template 10 / 11 (0x80 / 0x82 ×5) are
the same for small and large stations; the entrance adjustment (s − 2 → 0xD0 / 0xD1 on the platform rows, 0x81 / 0x83
on the track rows) runs for rows 0…3 as soon as the platform word has row 3.

**The rule.** Switch `tweak.larger_country_station` (off by default; SPIELREGELN / Gameplay tweaks, group STRECKEN /
ROUTES next to the station rails (GEBÄUDE is full); Classic plays with vanilla rules, so never there). With it on:

- the station window opens window 86 for a small station too (so it also gets the name button of window 86);
- EXPAND of a small station whose platform word is **0x0001** (stage 1) sets it to **0x0035** = fields 1, 1, 3 for
  rows 1…3: rows 0…3 of the original's stage 3 (building, track 1, track 2, platform), **without its outer track row
  4**. The rebuild tests only the new rows 2 and 3 (the original's stage 3 also tests row 4) – and in a Modern run the
  water / map-edge refusal of 3.8.4a looks at rows 2 and 3 only. The map rebuild, the entrance cells, supports and
  shafts are the original's (`stamp_row` with the platform word 0x0035): the result is exactly the first expansion of
  a station of that type minus row 4, drawn with pieces every station already uses.
- Price: the original's own EXPAND price of a small station, `400,000 + land_price(anchor, w, h)` (the land area with
  the `5c31:DE6A` quirk), a quarter booked (1,000,000 DM plus the land part); the large station pays 800,000 for its
  three rows, so the small one keeps the original's 1 : 2 ratio of the tool prices (480 / 960). REDUCE (the original's
  stage 6, rows 2 and 3 removed with their own templates, the track rows back to plain rail 0x41 / 0x43) costs 80,000.
- **No third track, no second expansion:** EXPAND of a small station from any other platform word is refused with −23
  (the window shows price 0); a small station with the word 0x0035 is refused even with the switch off (the
  original's stage 4 would stamp row 4 without testing it). REDUCE brings it back to stage 1, from where it can be
  expanded again.
- Large stations (T ≥ 4) are unchanged; with the switch off a small station keeps the original's behaviour.
- **Rendering (#312, render-only):** the new platform (row 3) would be bare; the picture shows the near platform's
  building on it, point-mirrored along the station (cell j of row 0 -> cell 4 - j of row 3) in the building sprite of
  the opposite orientation (type T' = (T & 4) | (3 - o): same row direction, opposite track direction), so the light
  direction stays right and no pixel is flipped. `sim::transport::country_station_mirror` lists the cells and
  `app::network_map_data` applies them to the *copy* of the map layers that is drawn; the simulation's layers, saves,
  lock-step and Classic (rule off) are untouched, and the HD art path follows by the sprite id. Checked on screen in all
  four orientations (Como, flat site, headless; #329) and per orientation by `country_station_test.cpp`: each places the
  mirrored building on the far platform with the opposite orientation's sprite.
- **No footbridge (#374, render-only):** the original's entrance column (cell `DS:0x485A[T] - 1` of rows 0..3: track
  pieces 0x81 / 0x83 on both tracks, platform sprite 0xD0 / 0xD1 on rows 0 and 3, building cell s - 2) is the long footbridge across
  all tracks. With the rule on, `country_station_mirror` also lists these cells with the plain pieces a small station
  draws (0x80 / 0x82, 0xD2 / 0xD3, building s), so the station looks like two country stations built opposite each
  other; the same copy-of-the-layers path as #312, so sim, saves, lock-step, Classic and the large stations are
  unchanged, and the HD art and day / night palettes follow by piece id. `MirroredStationCell` has an optional track
  `piece` next to the DB `sprite`.

**What the original makes of 0x0035** *(code)*: every reader handles the word, so saves stay readable by DOSBox and are
**not remake-only**: the stop test (4.6) counts the centres of rows 1 and 2 (both tracks; the timetable's platform mask
offers tracks 0 and 1), the removal (stage 2) removes rows 0…3 with the right templates, the upkeep adds 3 units for
bits 4–5 of `+0x3A` (6 units = 60 DM a day, economy.md 4), the book value stays 120,000 units (bit 6 is the outer
track's, economy.md 6), and window 85 offers no stage button. Two of the original's quirks reach the empty row 4: the
stop test's shift quirk (8.1) reads its field as a track, so a train whose middle car halts on a rail the player laid
through the centre of row 4 also stops at this station, and the platform lookup `1f6e:1a4e` (5 rows when `+0x3A &
0x30`) counts row 4 cells as the station's (a click there opens its window). `fix.transport.station_track_field`
removes the first. Tests: `tests/sim/country_station_test.cpp`, `tests/app/tools/station_tools_test.cpp`.

#### 3.8.5 Building tools (`2282:000a`; tools 10…18, 22, 23) and the land tool (tool 19) *(code; verified: oracle)*

Not transport, kept here because the old text mixed them up. One handler serves all of them; it runs for every event
of the open tool. The **validation** (cursor → level → checks → price) runs whenever the cursor moved
(`5c31:1B14` = 1); the **click** (event 0xA0) then uses its results. Tool 19 is the land tool (3.8.5f); event 0xA0 of
tool 19 goes there before anything below.

**3.8.5a Building id and class.** The tool k, its variant V = `DS:0x103C + 2k` and, for tool 18, the tower group
G = `DS:0x0FDC` (0…2) give a building id and a handling class C (the variant counts are the price-word counts
`DS:0x3DC4[k]`: 2, 4, 9, 6, 5, 8, 3, 9, 15 for tools 10…18):

| k | id | C |
|---|---|---|
| 10 | 0xA8 + V | 7 |
| 11 | 0xAA + V | 4 if V = 3, else 0 |
| 12 | (0xF0, 0xEB, 0xE0)[V / 3] + V mod 3 | 1 |
| 13 | (0xF3, 0xE8)[V / 3] + V mod 3 | 1 |
| 14 | 0xAE + V; 0xB0 / 0xB1 become id 0 / 1 with C = 3; 0xB2 becomes id 2 with C = 5 | 0 |
| 15 | V < 4: 0xB4 + V, C = 7; V = 4, 5: 0xB8, C = 0; V ≥ 6: 0xB8 + V, C = 0 | |
| 16 | V = 2: 0xB2, C = 0; else 0x96 + V, C = 2 | |
| 17 | (0xF8, 0x93, 0xE3)[V / 3] + V mod 3 | 1 |
| 18 | 0x98 + 5G + V | 2 |
| 22 | 0xBA (airport) | 7 |
| 23 | 1 (port) | 6 |

Classes: 0 multi-cell building, every cell the id; 7 multi-cell building from its piece table; 1 single cell;
2 tower (single cell with `MA`); 3 ski slope (4 cells on a slope); 4, 5, 6 water projects (2 × 2, 4 × 4, 3 × 3).

**Subsidiary category** of an id (`2282:1472`; −1 = none): 0xA8/0xA9 → 0, 0xAA/0xAB → 1, 0xAC → 2, 0xAD → 3,
0xF0…0xF2 → 4, 0xEB…0xED → 5, 0xE0…0xE2 → 6, 0xF3…0xF5 → 7, 0xE8…0xEA → 8, 0xAE/0xAF → 9, 0/1 → 10, 2 → 11,
0x96 → 12, 0x97 → 13, 0xB2 → 14, 0xF8…0xFA → 15, 0x93…0x95 → 16, 0xE3…0xE5 → 17, 0x98…0x9C → 18, 0x9D…0xA1 → 19,
0xA2…0xA6 → 20. Tools 15, 22 and 23 never touch the subsidiary table.

**Footprint** of an id (`152e:2aa6(id − 0xA8)`): the byte `DS:0x3714 + (id − 0xA8)` gives r = low nibble rows and
c = high nibble cells per row (15 means 16); the piece list starts at word `DS:0x355C + 2·Σ_{i < id − 0xA8} r_i c_i`.
The cells are visited row by row: a row starts one direction-5 step after the previous row's start, its cells follow
in direction 3; the pieces are read in this order. Ids below 0xA8 (the ski slopes) read the byte before the table
(`DS:0x366C` / `0x366D`, *quirk*; used only for the land price and the catalogue test). The tool's **area** (w, h) =
(`6a1a:4B3C`, `6a1a:5D96`) is (r, c) for classes 0, 3, 7, (1, 1) for classes 1, 2 and (2, 2), (4, 4), (3, 3) for
classes 4, 5, 6. It is set only once the build-mode level test passed (L ≥ 0) and, in remove mode, only by classes
4…6: the remove click of the other classes uses the area left by the last build-mode validation (state, not saved).
`6a1a:5D96` lies right after the 60-byte message buffer: an own message text of 60 bytes or more overwrites it
(*quirk*, [`ui.md`](ui.md) 3; after the first new game's greeting h = 0x5250, "PR").

**Why class 0 snaps, and no free placement** *(code; verified 2026-12-07, headless DOSBox, Berlin)* **[new 2026-12-07,
#195]**: the building tools move a class-0 building to the grid of its footprint; they never refuse a mouse cell for
its alignment. With VERGNÜGUNG (2 × 2) the six mouse cells tried gave two clicked cells, both with even diagonal
coordinates u, v (`6a1a:7B5A` / `7B58`, the x / ys the click `2282:000a` reads, equal the snapped `76D4` / `76CE`); the
1 × 1 HOTEL on the same mouse cells gave six different cells. The reason is the map format: a class-0 building stores
only its id in each of its cells (no anchor, no piece number, in the save as on the live map), and the map view picks
the piece from the map position modulo the footprint (`152e:2b36`, maps.md "Sprite selection"). Placed off the grid,
the same cells would show the pieces cyclically shifted, and the turnover (city-and-market.md 3.2) would find the wrong
piece at the subsidiary cell and pay nothing. Classic keeps the snap. Classes 1, 2 and 7 (single cells, towers,
factories, the airport, the tool-15 objects whose cells hold their pieces) follow the mouse cell anyway.

**3.8.5a′ Free building placement (Modern, `tweak.free_building_placement`)** *(remake extra; owner decision
2026-12-07, design by Claude, issue #195)*. Off by default, Modern only (`RuleOptions::modern_construction`; Classic
never). With it the building tools put a class-0 building on any cell; everything that maps a cell to the piece or the
building it belongs to reads a **remake-only piece layer** (`MapLayers::pieces`, `oa4/core/piece_layer.hpp`):

- **The layer:** one 16-bit entry per map cell, 0 = none. A building whose anchor (screen cell x, ys at level L) lies
  off the original's grid writes into each of its w × h cells the entry `0x8000 | L << 8 | sv << 4 | su` with the
  anchor's shift su = u mod w, sv = v mod h (u, v as above, w / h the footprint nibbles, the piece rule's p / q). An
  aligned building (shift 0, 0) writes none, so a map or save in the original's format has an empty layer and every
  rule below is the original's. The entry is written by the build click (`building_tool` / `building_place`, also on
  the copies of the ghost and the build-over check) only while the switch counts; the cell setter `1f6e:00aa`
  (`MapLayers::set_cell_sprite`) drops a cell's entry whenever the sprite on the entry's level changes, so a removed,
  bought, demolished or overgrown building never leaves one behind.
- **Pieces:** a cell with an entry for its sprite's level takes the piece of its *rule cell*, the cell moved back by
  (su, sv) along u and v: the original's position rule there gives exactly the piece an aligned building shows on the
  same place of its footprint (`core::pieces::rule_cell`). The map view (`world::MapData::piece_rule_cell`, the
  renderer's `level_sprite`; in the 180° view through the map coordinates), the turnover's piece test
  (`city::classify`, city-and-market.md 3.2: only the anchor's first piece earns, as for an aligned building) and the
  minimap / ghost (same `MapData`) use it.
- **Buildings:** `footprint_cells` (the #22 buy-out, the demolish tool and its ghost, the build-over sketch, #191)
  finds the anchor from the cell's entry instead of the grid and requires every cell of the area to hold the id *with
  the same entry*, so two neighbours of one id (any shifts, also an aligned one beside an off-grid one) are told
  apart. The remove click and the demolish tool's own-building search validate at that anchor as before.
- **Tool:** with the switch on, the building tools' cursor (`city::tool_cursor`) keeps the mouse cell for a class-0
  building in build mode; the remove mode (also Ctrl held) moves to the anchor of the whole class-0 building under the
  cursor (else the original's snap). Outline, price and ghost follow that cell. The map editor's building brush keeps
  the original's grid (the editor has no Modern switch).
- **Lock:** while a freely placed building stands (the layer is not empty) the switch cannot be turned off in the
  running game (`MidGame::unless_free_placed`, `cmd::RuleLock::free_placed`; the Spielregeln page greys it with
  "IM LAUFENDEN SPIEL GESPERRT: ES STEHEN FREI PLATZIERTE GEBÄUDE." / "LOCKED IN THE RUNNING GAME: FREELY PLACED
  BUILDINGS STAND ON THE MAP."); `set_rule` refuses it with `rule_locked`, so a replay cannot either. Once the last
  one is gone the switch changes freely again.
- **Saves:** the layer goes into OPENA4.JSON `"piece_layer"` (saves.md 15); such a save lists `free_building_placement`
  in `"remake_extras"` and is remake-only, so the remake in Classic refuses it (#87). The original cannot read the
  layer, so such a save is hidden from it like the catalogue extension: AV.DAT is written with scenario word 0 (the
  original lists the slot as empty), the sidecar keeps the number and the remake restores it.

**3.8.5b Validation.** Cursor screen cell (x, ys), view level as in 3.8.2. The cursor cell is the mouse cell snapped
to the tool's size (ui.md 16.3, `1e54:0818`): the class-0 buildings move in steps of their footprint, so their anchor
always holds the first piece of the map view's position rule (maps.md); every other class keeps the mouse cell. The
level L:

- build mode: water classes 4…6 the ground pick of 3.8.2 (`1f6e:075a`) kept only if its occupancy is 0x81 (water)
  (`1f6e:0852`); all other classes the ground pick kept for the occupancies of the drag start (`1f6e:07e8`), so a
  cell that already holds a building gives L = −1;
- remove mode: class 3 the same `1f6e:07e8`; all others the top occupied level of the bus-stop tool (`1f6e:05ec`,
  3.8.4b, with its screen-cell quirk).

The occupancy reads go through the unchecked cell readers (city-and-market.md 1.12), so cursor cells just above the
map edge answer from the aliased layers.
The map cell is (x, y) with y = ys + 2L (y = ys − 2 when L = −1). Status e = 0, then the first failing check sets e:

Build mode:
- classes 4…6: L < 0 → −1. The water test (`2282:1ca2`): every cell of the w × h area at L has sprite 0x34, else −1.
  Then the shore side s = the first of four lines that holds none of the 14 sprites of `DS:0x3E2C` (water and shore
  pieces): side 0 = w cells in direction 3 from the direction-1 neighbour of (x, y); side 1 = h cells in direction 5
  from its direction-7 neighbour; side 2 = h cells in direction 5 from the cell h direction-3 steps away; side 3 =
  w cells in direction 3 from the cell w direction-5 steps away. No such side → −1. s is kept in `DS:0x3B8C`.
- other classes: L < 0 → −6. Classes 1, 2 and the area classes 0, 7: `cell_free(x, y, L, w, h, 0x101)` (3.8.2b) with
  the extra rule L < 3 → 0 (`2142:077e`): 0 → −4, negative → −80 (no message).
- class 3: an uninitialised local is tested first (−5 if it is 0; *quirk*, the remake treats it as non-zero, see the
  open questions). The slope test (`2282:255c`, d = 5 for id 0, 3 for id 1, e = the other of 3 / 5): for the three
  rows i = 0…2 (row start i steps in direction d) the top corners (`31c9:0008`, corner 0) of the three cells in
  direction e must be equal, else −10; then for the first two row starts corner d / 2 plus 4 must equal corner 0 (one
  level down per step), else −10. Then the cell test (`2282:2742`, build): from (x, y) two steps in direction d,
  that cell's corners 0 and (id 0: 1, id 1: 2) must be ≤ 4L; and the four cells of the slope (start (x, y), then
  directions `DS:0x3E48[4·id + i]` = 3, 5, 7 / 5, 3, 1) at levels L + 1, L + 1, L, L must hold sprite 0, 0x34 or
  0xFF; else −13.
- class 2: n = byte `DS:0x01FE + 9·(id − 0x96)` − 1 (the tower record's height limit). The tower cells
  (`2282:3212`): ids 0xA2…0xA6 have 1 (0xA2…0xA4) or 2 (0xA5, 0xA6) extra cells, reached one after another with the
  directions `DS:0x3E68[j + i]` (j = id − 0xA2, 5 for 0xA6); every other id has one "extra" cell that is the cursor
  cell itself (direction −1 = no step). Each must pass `cell_free(·, L, 1, 1, 0x101)` (else −4) and
  `cell_free(·, l, 1, 1, 1)` for l = L + 1 … L + n − 1 (else −20).

Remove mode (no L < 0 test: class 3 then fails its slope or corner test; for the other classes the remake refuses
L < 0 with −7 where the original reads "level −1" of the cell's list, see the open questions):
- classes 4…6: the water project template (`2282:214e`): class 4 compares the 2 × 2 pieces at `DS:0x359C`, classes 5
  and 6 the four 4 × 4 templates at `DS:0x3C5A` / 3 × 3 at `DS:0x3CDA` (template t at + t·n²·2) with the sprites at L
  (template words 0xFF match anything); t = 1 + the first matching template; none → −7.
- class 0 / 7: every footprint cell's sprite at L must be the id (class 0) or its piece (class 7, 0xFF matches
  anything) (`2282:20ae`), else −7.
- class 1: occupancy of (x, y, L) must be 0x80 + k, else −7.
- class 2: the tower cells of above must hold the id at L and the occupancy of (x, y, L) must be 0xFD, else −7.
- class 3: the slope test (−10), then the cell test in remove form: the corner test as above and the four slope
  cells must hold the sprites `DS:0x3E58[4·id + i]` (0x26, 0x25, 0x24, 0x27 / 0x21, 0x23, 0x22, 0x20), else −12.

**3.8.5c Price** (`2282:17a6`, only when e = 0, else 0): w = tool_price(k, V') (the live price word, 3.8.4) with
V' = V (tool 18: 5G + V; tools 22, 23: 0); for tool 18 first w = w × 4S / (4F) (S = storeys `DS:0x0FE2 + 2(5G + V)`,
F = the tower record byte; signed division, 16-bit result); base = w × 1000; tool 23: base / 10. **build = 2·base** (`5c31:D73C`), **land = 4·land_price(x,
y, h, w)** in build mode, 0 removing (`5c31:DE6C`). The materials need q (`2142:0cd8`) is the word of `DS:0x3D22`
at the same index as the price word, for tool 18 scaled by 4S / (4F); 0 becomes 1.

**3.8.5d Click** (event 0xA0). e ≠ 0 → the message of e and nothing else. Messages (`2282:339a`): −1 (0x14, 0x5C),
−2/−5/−7/−12 (0x14, 0x28), −3 (0x23, 0x0E), −4/−6/−13 (0x14, 0x39), −8/−9 (0x14, 0x2E), −10 (0x14, 0x5F),
−11 (0x23, 0x0F), −14 (0x23, 0x75), −15 (0x23, 0x76), −20 (0x14, 0x77); −16, −17, −80: none. Otherwise, in this
order (the first failure ends the click, earlier steps stay done):

1. `cash_check_afford(build + land)` (message 0x0C); then the catalogue test `2142:135e(h, w)` (3.8.4) with
   (0x23, 0xD1).
2. Build mode only: class 6: port count `DS:0x16A2` ≥ 5 → −15, else `DS:0x16A2` += 1; other classes with a
   subsidiary category: 512 subsidiaries in use → −11. Then the materials: a dry run of `material_ring` (city-and-
   market.md 1.8) for q units, take mode, radius 32 (`1b60:02ae`); missing units → message (0x14, 0x25) (class 6:
   `DS:0x16A2` −= 1 again); else q units are taken (`1b60:02ec`). Remake rule **`tweak.green_without_material`**
   (issue #224, off by default, group WIRTSCHAFT / ECONOMY; never in Classic): the parks (tool 15 variants 0…3, ids
   0xB4…0xB7, q = 2) and the woods (variants 4, 5, id 0xB8, q = 0 → 1) skip the dry run and the take; their price,
   the booking and every other step stay; every other building (church / school 0xBE / 0xBF included) still needs
   its material. The result is a state the original can hold (the same as with a pile nearby), so saves are not
   remake-only (tests: `tests/sim/green_material_test.cpp`).
3. **Booking**: tool 15 building: cash −= build + land and `DS:0x1374` (construction sum) += build + land; tool 15
   removing: cash −= build (plain i32); every other tool: `book_expense(2, build + land)`. Removing costs the same
   build price as building.
4. Build mode:
   - classes 4, 5: new subsidiary (below); failing → −11 (the money is gone, *quirk*). Class 4 writes the 2 × 2
     pieces of id 0xAD (as class 7); classes 5 and 6 write the template s of 3.8.5b (cells with 0xFF skipped)
     (`2282:1ea6`). Class 5, first subsidiary of category 11 → news 0x45; class 6 with `DS:0x16A2` = 1 → news 0x84.
     Class 6 then adds a **port ship** (`41ce:0008`, see below).
   - tool 22: `DS:0x16A0` ≠ 0 → −14 (after the booking, *quirk*); else news 0x39, `DS:0x16A0` = 1 and the airport
     planes are placed (`4fa9:0000(x, y)`, 4.13); no subsidiary.
   - other tools except 15: new subsidiary; failing → −11 (*quirk*: after booking and materials).
   - class 0: every footprint cell gets the id at L; class 7: every cell gets its piece. The cell writer
     (`2282:19f4`) calls the cell setter (city-and-market.md 1.12) only where the sprite differs; for tool 15
     variants 4 and 5 it also sets `MR` bits 14–15 of each cell to 3·(V − 4) (`1f6e:002a`). News: id 0xBF → 0x3D;
     0xB4…0xB7 → 0x62; and for the first subsidiary of a category: 0xB2 (category 14) → 0x66, 0xAC (2) → 0x27,
     0xAD (3) → 0x83, 0xAA/0xAB (1) → 0x53 (the count is tested after the new entry).
   - class 1: the setter writes the id at L.
   - class 2: a = (storeys word `DS:0x0EB2 + 2·id`) − 1. Tool 16: `MA` = 0x88 + 0x11·a (complete at once, protected);
     tool 18: a = min(a, n), `MA` = 0x88 | a << 4 (growing to a, protected). The setter writes the id; ids
     0xA2…0xA6 also give their extra cells `MA` = 0x80 | a << 4 and the id.
   - class 3: the four slope cells get their sprites (levels L + 1, L + 1, L, L).
   - finally: first subsidiary of category 13 (id 0x97) → news 0x67.
5. Remove mode:
   - class 6: `DS:0x16A2` > 0 → −= 1, else −17; classes 4, 5: the subsidiary is removed (below; −9 not found).
     Then the template t of 3.8.5b is written back as water: every template cell that is not 0xFF gets sprite 0x34
     (`2282:2296`). Class 6 removes the port ships at (x, y + 2) (`41ce:009c`).
   - tool 22: `DS:0x16A0` = 1 → 0 and the planes are removed (`4fa9:0348`, 4.13); else −16. Tool 15: nothing. Others: the
     subsidiary is removed (−9 / −3).
   - classes 0, 7: every footprint cell gets sprite 1; class 1: sprite 1; class 2: `MA` = 0, sprite 1, extra cells
     of 0xA2…0xA6 likewise; class 3: the four slope cells get 0xFF.

New subsidiary (`2282:138a`): `subsidiary_alloc(category)` (3.1 of city-and-market.md), then x, y, this year's
counter = 2 and last year's = 100. Removal (`2282:13ea`): the entry of the category with exactly (x, y) is freed
(`subsidiary_free`, which clears `MA` bit 3 for categories 18…20); none → −9, a failing free → −3. An id without a
category gives −9 in remove mode.

**3.8.5e Port ships** (`41ce:0254`, `41ce:0008`; the ship itself: 4.12): with s from
3.8.5b, d = 5, 3, 7, 1 for s = 0…3 (`41ce:0054`), dock = (x, y + 2), u = (d + 2) & 7, w = (u + 4) & 7, n1 =
neighbour(d) of the dock, n2 = neighbour(d) of n1. "Open(dir, cell)" = the sprites at level 3 from that cell in
direction dir stay 0x34 until the map is left (`41ce:0342`; the border rows and columns and cells off the map read as
water, a 0x34 cell with a track piece reads as the piece). The test (`41ce:0254`) answers w + 16 if open(u, n1), else
u + 16 if open(w, n1), else w if open(u, dock), else u if open(w, dock), else w + 32 if open(u, n2), else u + 32 if
open(w, n2), else −1. Only its sign is used: when it is ≥ 0 a ship record (`DS:0x6466`, 5 × 20 bytes, first free
one; none free → no ship) is added with the dock cell and direction **d** (4.12). Removing a port frees the
records of its dock (`41ce:009c`, 4.12).

**3.8.5f Land tool** (tool 19, `2282:2f5e`, `2282:291a`). Start cell (x0, ys0) = the cursor at the button press,
end cell (x1, ys1) = the cursor at the click. L = the ground pick of 3.8.2 at the start (`1f6e:07e8`); L < 0 →
message (0x23, 0x39). Both cells become map cells (y = ys + 2L) and diagonal coordinates u = x + y − y/2,
v = y − u (C division); the rectangle u = min…max (outer), v = min…max (inner) is walked with x = u − (s − s/2),
y = s = u + v. Per cell, with sprite S and track piece P at L and a running count n of counted cells:

- buying: `cell_free(x, y, L, 1, 1, 0)` ≠ 0, S ≠ 0xFF and S ≠ 1 → n += 1, price += 2·land_price(x, y, 1, 1) if
  P = 0xFF; applying: S := 1 (also under a track piece);
- selling: S = 1 and P = 0xFF → n += 1, price += 2·land_price(x, y, 1, 1); applying: S := 0x36 below level 3,
  else 0.

Price = (n > 0 and sum ≤ 0 ? 100 : sum) × 5 / 4. The content of a cell plays no part: soil, a field (0xB3) and a town
house (0xBC / 0xBD) in one district cost the same, a cell under a track piece the minimum *(verified headless,
Berlin, 2026-12-07: 7,500 DM for soil, a field and a town house bought inside a rectangle, 1,250 DM for a road cell;
a press on a house fails the ground pick, so a house is bought only inside a rectangle that starts elsewhere)*.
**Remake, Modern only (#190):** `tweak.land_content_surcharge` adds field / house percent to that cell's
2·land_price before the sum (default 25 / 50 %). Click: buying: `cash_check_afford(price)`, then cash −= price and
land assets `DS:0x1180` += price; selling (no test): cash += price, land assets −= price if price < (assets / 10)·8,
else assets /= 8 (*quirk*). Then the walk again with writing.

**Free flag (editor, remake).** No affordability test, no booking and no materials; the checks, refusals, the counters
`DS:0x16A0` / `DS:0x16A2` and the subsidiaries work as in the game, and no news is fired.

**Remake commands:** `building_place` / `building_remove` (tool, variant, group, storeys, cursor, view level) run
3.8.5b–d; `demolish` (map cell and level) finds the building tool whose id matches the sprite there and runs
`building_remove` with it (remake convenience; the original has only the tools' remove mode); `land_buy` /
`land_sell` (start and end cursor, view level) run 3.8.5f. News ids and port-ship / airport-plane effects are part
of the result; the command layer fires the news. The port-ship records (4.12) and the airport planes (4.13)
are applied by the tool itself.

**Verification** (oracle 2026-12-05, `local/tmp/bld/cmp_building.py`, original `2282:000a` / `2282:2f5e` in the
emulator vs. `openA4-cli construction-step`, all 12 maps; compared: MB, MR, MH, MA, DB, DR, DC, the subsidiary
table, cash, land assets, construction sum, `DS:0x16A0`, `DS:0x16A2`, messages, affordability amounts, bookings,
news ids, ship and plane calls). Final runs: 8,958 random cases (seeds 23 and 5, the second biased to the water
tools): 4,441 build and 3,359 remove clicks over all tools (1,127 passed the validation, among them 25 ski-slope /
water-project, 13 port and airport clicks), 661 land purchases and 497 sales; 3 differences, all with the cursor
three rows above the map (ys = −6), where the level search reads `MR` beyond the EMS page frame (city-and-market.md
1.12; the remake's fixed substitute) — a documented deviation, not a rule difference. Earlier runs (12,909 cases)
found what is now in the text: the build-mode level pick, the subsidiary shifting (city-and-market.md 3.1), the
tower price rounding, the land tool's constant flags, the aliased occupancy, class 3 with L = −1 and the ship
direction.

#### 3.8.5g Ownership: what the construction tools protect *(code; verified: oracle 2026-12-05)*

Reverse engineering for the remake extra P1 (*build over property the player does not own*,
[`../roadmap/post-1.0.md`](../roadmap/post-1.0.md)). Summary: **the original has no ownership test when placing**.
What it protects follows from the buildable-sprite class, from the remove mode's subsidiary lookup and from what the
Filialen market offers.

1. **Ownership is only the subsidiary table.** A map cell stores no owner: a building is just its `DB` sprite at a
   level, and the city builds the same ids as the player (city-and-market.md 1.3). The player owns a building when
   the subsidiary table has an entry of the building's category (3.8.5a) with exactly that (x, y)
   (city-and-market.md 3.1). Towers carry an extra mark: `MA` bit 3, set by tools 16 and 18 (`MA` = 0x88 | …) and by
   buying a category-18…20 subsidiary; town decline removes only towers without it (`tower_remove`,
   city-and-market.md 1.5). Tool 15 objects, airport and port have no table entry.
2. **Placing** (building tools, and through `cell_free` also track and stations) tests only the sprite class of
   `2142:09b2`: sprites 0…6 (ground, cleared and own land), 0xB3 (field), 0xBC / 0xBD (the city's houses), 0xFF
   (empty), 0x36 (soil, levels below 3) are buildable, every other sprite is not. So the player **builds over
   unowned ground, fields and the city's houses 0xBC / 0xBD without asking anyone**, paying only the land price
   (3.8.5c; the city gets nothing). Any other content – the city's businesses, towers and landmarks, public buildings,
   stations, factories and the player's own buildings – is refused: at the cursor cell the build-mode level pick
   gives L = −1 (code −6, message (0x14, 0x39)), on another footprint cell `cell_free` gives −4 (same message).
   *Verified: oracle* (MAP01: tool 12 on a 0xBD house at (67, 6) and a 0xBC building at (93, 6) passes the
   validation and stops only at the material test; on a city hotel 0xF0 at (112, 17), with tools 12 and 18, and on a
   station sprite 0xC8 at (104, 30): −6).
3. **Removing** (remove mode of the tool that builds the id) first checks the sprites (3.8.5b; single cells by the
   occupancy class 0x80 + tool of the table `DS:0x1C32`, so tool 12 accepts all nine hotel / pension / motel sprites
   0xE0…0xE2, 0xEB…0xED, 0xF0…0xF2), then the cash, then **books the removal price** (the build price), and only
   then looks for the subsidiary of the request's category at the cell: none → −9, message (0x14, 0x2E), the money
   stays spent (*quirk*, 3.8.5d). So the player cannot demolish what the city or the map owns, and pays for every
   try. *Verified: oracle* (MAP01: city hotel 0xF0, a 0xE0 removed with tool 12 variant 0, tower 0x98, house 0x93,
   stadium piece 0xAC; MAP05: landmark 0x96 – each books the price and ends with −9).
   **Exceptions without an ownership test:** tool 15 (park, forest, church / school and the other public objects
   0xB4…0xB8, 0xBE…0xC6) removes any matching object, also the map's own (*verified: oracle*, MAP01 0xBE at (92, 10),
   MAP06 0xBF at (56, 18): sprite 1, cost taken from cash directly); the airport (tool 22) and the port (tool 23) test
   only the counters `DS:0x16A0` / `DS:0x16A2`, not which airport or port the cursor is on *(code)*.
4. **What can never be bought.** The Filialen market (city-and-market.md 3.5) lists only cells whose sprite gives a
   category through 1bba:0a3a (city-and-market.md 3.2). Never offered: categories 0 (factories), 11 (the 4 × 4 water
   project) and 20 (the big towers 0xA2…0xA6) – the turnover never returns them and the window refuses their rows –
   and everything without a category: stations, bus stops, shafts, track and roads, tool-15 objects, airport, port,
   houses 0xBC / 0xBD, ground. Multi-cell buildings of categories 1, 2, 9 and 14 count only on the piece
   `152e:2b36` names.
5. **Not ownership but still blocking:** a track piece on the level (flag 1 of `cell_free`), the levels a tower's
   storeys fill above it (class 5 rule of `cell_free`), the Super Project line (piece writer only, 3.8.2b), water
   and slopes (corner test).

**Occupancy classes `DS:0x1C32`** (byte per `DB` sprite; 0 = none) *(code: EXE table)*: 0x80 sprites 0…3; 0x81
0x34, 0x35; 0x82 0x36; 0x83 0xB3; 0x84 0xBC; 0x85 0xBD; 0x8A 0xA8, 0xA9 (tool 10); 0x8B 0xAA…0xAD (tool 11); 0x8C
0xE0…0xE2, 0xEB…0xED, 0xF0…0xF2 (tool 12); 0x8D 0xAE…0xB2, 0xE8…0xEA, 0xF3…0xF5 (tool 13); 0x91 0x93…0x95,
0xE3…0xE5, 0xF8…0xFA (tool 17); 0xF0 0x1E, 0x1F, 0xC8…0xD5; 0xF1 0xD8…0xDF; 0xF2 0x0B, 0x38; 0xFD 0x96…0xA7.

**Remake extra P1** (Optionen *Überbauen (Shift)*, `openA4.json` `extras.build_over`, off by default; command
`building_replace`, `city::building_replace`). With the extra on and Shift held, a building tool may
replace **single-cell buildings with a market category that the player does not own** – sprites 0x93…0x95, 0x96,
0x97, 0x98…0xA1, 0xE0…0xE5, 0xE8…0xED, 0xF0…0xF5, 0xF8…0xFA at the building's level, with no subsidiary of its
category at the cell, `MA` bit 3 clear and no track piece on that level. The price is what the original's own steps
would cost if the market offered the building: **purchase** = (value + commission) × 100 of a market offer for the
cell (city-and-market.md 3.5: counter = low word of T × fiscal month / 12 from the cell's turnover T, 0 → 1, last
year 1, phase-adjusted value; the original's buy checks value + commission but charges only the value, the extra
charges what the window shows), **removal** = the remove click's price (the build price of the tool and variant of
that id; towers of tool 18 scaled to their built storeys), then the new building's price and land price with the
replaced cells counted as own land (sprite 1, as after a removal). Booked like those steps: commission to fees,
the rest of the purchase and the removal as subsidiary expense, then the building as usual. Refused (message
(0x14, 0x39)): the player's own buildings (remove them with the tool), stations, track, water – everything else
stays as in 3.8.5b.

**P1b, multi-cell town buildings** (issue #22, 2026-12-07; same extra and gesture). The class-0 buildings with a
market category – Vergnügung 0xAA / 0xAB (category 1), Stadion 0xAC (2), the leisure buildings 0xAE / 0xAF (9),
Messehalle 0xB2 (14) – are bought **whole**. Their cells all hold the id and the map view draws the piece by map
position (maps.md), so the building tools put them only on the cursor grid (ui.md 16.3, `1e54:0818`); that grid is
what tells the cells of one building apart: `city::footprint_cells` takes the anchor that lies on the grid of the id's
tool and variant (`cursor_snap`), whose footprint area (3.8.5a) covers the cell and holds the id on every cell. When no
anchor makes a whole building (a broken or shifted one) the extra leaves the cell to the vanilla validation (refused).
*Checked on the maps' own data* (local test `[p1b][real]`, MAP01 and MAP02 new games): every such building of the
maps lies on the grid (165 cells found whole) but one leisure building 0xAE of MAP02 at (75…76, 78…81), which has
lost two of its eight cells and stays protected.
A new building that touches any cell of such a building buys all of its cells, also those outside the new building's
area (they become own land). **Price**: P1's rules over the whole building – the purchase is the market offer
(value + commission) × 100 of **every cell** summed (only the piece the turnover counts, 3.2 `152e:2b36`, has a
turnover; the other cells value at none, which the base term of 3.4 dominates, so the price grows with the size),
the commission summed the same way, and the **removal once**: the remove click's price of its tool and variant (one
remove click takes the whole footprint for one build price, 3.8.5c). Refused with −30 when a subsidiary of its
category stands on **any** of its cells (built: the anchor; bought on the market: the piece the market lists), with
−32 when any of its cells has a track piece on its level. Booked and marked as P1 (`book_bought`, `clear_bought` over
`ReplacedBuilding::cells`). Still refused (the market never sells them or the map does not say which cells belong
together): factories (category 0, piece-built), the big towers 0xA2…0xA6 (category 20, never offered; their extra
cells hold the id like the anchor), tool-15 objects (no category; tool 15 removes the map's own anyway, 3.8.5g item 3),
ski slopes, the water projects, the airport and the port (no category). The Super Projects' line buy-out keeps
P1's single-cell rule (super-projects.md 12). Nothing changes
unless the whole replacement succeeds (the command runs on a copy first). A game in which it was used is marked
remake-only in `OPENA4.JSON` (`"remake_extras": ["build_over"]`). The tool's price box shows the total, also for a
cash refusal (the command's amount; #78, ui.md 16.3). The Super Projects' extra *Projekt überbauen*
buys out the buildings on a project line with the same rules and prices ([`super-projects.md`](super-projects.md) 12).
*Design choices decided by Claude, pending owner review (2026-12-05):* only buildings with a market category are
replaceable (single-cell ones; P1b 2026-12-07 adds the whole class-0 multi-cell ones, priced per cell with one removal);
the purchase charges value + commission (the window's figure, not the original buy's value only); the save is marked
remake-only when the extra was used, not merely switched on. Its
Optionen section is the last row of the remake's scrolling list (ui.md 17).

#### 3.8.5h Remake tool ABREISSEN / DEMOLISH (issue #81, Modern only) *(remake; decided by Claude for the owner's request 2026-12-06)*

Command `building_demolish {x, ys, view_level}` (`city::building_demolish`; the tool, entries and window: ui.md
16.7). Not in the original; the Classic canvas has no entry for it. At the cursor screen cell the level is the remove
mode's pick (`top_level`, 3.8.5b) and the cell c = (x, ys + 2 L):

1. **The player's own building** – one the original's remove click of its own tool would remove (3.8.5g item 3): a
   subsidiary of the building's category at its anchor cell, a tool-15 object, the airport (`DS:0x16A0` = 1), a port
   (`DS:0x16A2` > 0). The candidates are the tool / variant whose id the sprite is (`building_at`), the piece-built
   kinds (tools 10, 15, 22) whose pieces include the sprite, and the water projects, the port and the ski slopes; for
   each, every anchor whose area (3.8.5a) covers c, i.e. the mouse may be on any cell of a multi-cell building (a ski
   slope only from its own cell). The first anchor whose remove validation (3.8.5b) passes and that the player owns
   is removed by the original's remove click (3.8.5b–d) of that tool and variant: the same price (3.8.5c; a tool-18
   tower at its built storeys `(MA & 7) + 1`, as the build-over removal), cash test, booking, map, subsidiary and
   counters. The result equals the building's own tool in ENTFERNEN mode on its anchor cell. Nothing is marked.
2. **A town building**: a single-cell building with a market category (`replaceable_sprite`, 3.8.5g P1) or a whole
   multi-cell one (`replaceable_multi_sprite`, P1b, issue #22: from any of its cells, outline and ghost on all of
   them) that the player does not own (`city::town_building`). Bought and removed at the build-over price: **purchase** (value + commission) × 100 of a
   market offer for the cell (a multi-cell one: summed over its cells) plus **removal** (the remove click's price of
   its tool and variant, once), the same helpers as `building_replace` (`town_building`, `book_bought`: commission to
   fees, the rest and the removal as subsidiary expense; `clear_bought`: its cells become own land, sprite 1, a tower's
   `MA` cleared). Refused, before anything changes: a track piece on its level (on any of its cells; −32, message
   (0x14, 0x39)); the cash below the total (message 0x0C, the total
   is the command's amount so the price box shows it). A game that bought one is marked remake-only like build over
   (`CityState::demolish_used`, `"remake_extras": ["demolish"]` in `OPENA4.JSON`).
2a. **The town's own cells** (issue #191; rule switch `tweak.demolish_town`, construction group of the Spielregeln
   tweaks page, off by default, counts only in a Modern run: `city::demolish_town_on`). Without it they refuse as in
   item 3. With it, when item 2 finds nothing, the tool also takes away:
   - the town's houses and fields (`city::town_land_sprite`): the small houses 0xBD, the bigger building 0xBC and the
     field 0xB3 that town growth builds and declines through (city-and-market.md 1.3); no tool builds or removes them;
   - a building of the tools' land classes (footprint, single, tower, pieces; not the tool-15 objects, the airport,
     the port, the water projects or the ski slopes) that nobody owns and the market never sells: found from any of
     its cells like item 1 (its remove validation 3.8.5b passes), with no subsidiary of its category on any of its
     cells and no protected tower (`MA` bit 3) – in practice the map's factories (tool 10) and the big towers
     0xA2…0xA6 (category 20) with their extra cells.

   **Price** (`DemolishResult::land` + `bought.removal`, the command's amount, shown in the price box): the **land**
   of its cells at the land tool's rule (3.8.5f) as one drag – Σ 2 · `land_price(x, y, 1, 1)`, or 100 when that is
   ≤ 0, × 5 / 4, through the `construction.price` filter of tool 19 – the rule the Super Project land buy-out uses
   (super-projects.md 12, issue #42; one helper, `land_drag_price`), plus the **removal**: for a building its own
   remove click's price (3.8.5c, a tool-18 tower at its built storeys), for a house the remove click's price of the
   player's Häuser kind of its size (0xBD as Häuser 1 = 0x93, tool 17 variant 3; 0xBC as Häuser 3 = 0x95, variant 5),
   for a field none. A market valuation does not exist for these cells (city-and-market.md 3.2: no category, or one
   the market never lists). Refused before anything changes: a track piece on its level on any of its cells (−32,
   message (0x14, 0x39)); the cash below the total (message 0x0C). **Booked** like the land tool's purchase
   (cash −= land, land assets `DS:0x1180` += land) and the remove click (`book_expense(2, removal)`). **Map**: every
   cell becomes own land (sprite 0x01) on its level, a tower's `MA` is cleared on all its cells (the remove click's
   class-2 write, 3.8.5d). **The town's figures**: nothing else is written. Population, jobs, the city size, the city
   type, passenger demand, land class and turnover are all derived from the map by the hourly block and land-class
   updates (city-and-market.md 1.9), the same path that follows town growth's own removals (decline: houses → 0,
   `tower_remove`, 1.3 / 1.5), so they drop as each block is next updated (or at once when the Wachstum window opens
   or a game is loaded). Unlike the decline's bare lot 0x00 the cells are own land, which town growth does not build
   on (as after the land buy-out of #42). **Saves**: a game that did it lists `"demolish_town"` in `"remake_extras"`
   (`CityState::demolish_town_used`). **Running game** (#148): allowed – read at each click, nothing derived is kept;
   switching it off leaves demolished cells as they are. *Design choices decided by Claude, pending owner review
   (2026-12-07):* the land price rather than a market price, the Häuser removal price for houses, own land rather
   than a bare lot. (The original's land tool KAUF already turns houses and fields into own land at the land price,
   3.8.5f; the switch lets the demolish tool do it and adds the removal.)
3. **Anything else** refuses without changing anything: a building of the tools' kinds the player does not own and the
   extra cannot buy (factories, the big towers, tool-15 objects, a multi-cell building with a subsidiary of the
   player on a cell other than its anchor or one the map does not show whole, landmarks of the map) with the remove
   click's own message −9 (0x14, 0x2E) (without the original's quirk of booking first: the tool never runs the click
   on them); ground and water with (0x14, 0x28).

**Every other object (issue #119).** The tool picks its command with `sim::cmd::plan_demolish` (`demolish.hpp`):
a building found by `city::demolish_target` (own, town, or refused with −9) wins when its level is at least the level
of the highest transport object at the cursor; otherwise, from min(view, 11) down (with the above-ground view only
down to the cell's ground level, so tunnels are reached from the underground view), the first level of the cell
(x, ys + 2L) with a station cell (`platform_lookup`), a bus stop record, or a track piece decides:

- station: `station_tool` remove (bus 0) of that station, type = its size class, cursor = its anchor two steps back
  along the row direction, view = its level (the station tool's price, booking and stage 1);
- bus stop: `station_tool` remove (bus 1) on the stop's cell;
- slope piece (kind 4 / 8): `track_slope` remove (road for kind 8) on the cell;
- any other piece: `track_drag` remove with `steps` 0 of the tools that remove its kind (as the editor's demolish:
  rail and rail bridge for kinds 1 / 9, rail and road for crossings, road and road bridge, monorail, the tunnel tools),
  directions 0…7 (axis tools 1, 3, 5, 7); the first drag whose free run changes the cell's piece is taken (the start
  rule a = d, b = none of 3.8.2: one connection goes, a straight piece as a whole without touching its neighbours, a
  tunnel along its axis).

The chosen command is validated like any click (price, cash, the tool's refusals and messages) and issued as it is;
nothing is marked remake-only. A track piece no drag can change (a vehicle on it, a Super Project line) refuses with
the first candidate's message, or (0x14, 0x28). The Super Projects keep their own tools.

`city::demolish_target` is the same search without the click (the tool's outline, ghost footprint and price);
`free` (the ghost's free run) skips the cash test and the booking. *Design choices decided by Claude, pending owner
review (2026-12-06):* the own path keeps the original's rules exactly (it is the remove click), the town path is the
build-over price for one building; multi-cell town buildings with a market category go whole since P1b (issue #22,
2026-12-07), the others stay refused (as for build over) unless `tweak.demolish_town` is on (item 2a, #191).

#### 3.8.5i Remake extra: reserve buildings (issue #230, Modern only) *(remake; design decided by Claude for the owner's request 2026-12-07, pending owner review)*

Optionen / Spielregeln, group GEBÄUDE / BUILDINGS (its seventh row): **GEBÄUDE RESERVIEREN / RESERVE BUILDINGS**
(`openA4.json` `rule_extras.reserve_buildings`, off by default; a Classic run ignores it). With it on, a building tool in
build mode clicked with **Alt** held puts a *reservation* (a ghost) on the site instead of building. The key table (#211)
lists it as ALT + CLICK in the tools' group (`KeyAction::reserve_click`).

**The command** `building_reserve {tool, variant, group, storeys, x, ys, view_level}` (the fields of `building_place`;
a journal command, replayed like every other; refused in the map editor's free mode). It is validated as the free click
of the same request (`building_tool(free, apply = false)` on copies: level pick, area, every refusal of 3.8.5b incl.
tower height), and then:

- **Own land only:** every cell of the area (3.8.5a; a tower with its extra cells) must hold sprite 1 on the building's
  level, else -34 (message (0x14, 0x39)). Open land, houses, other buildings and track refuse by the free click's own
  codes first.
- **No overlap:** an area that meets another reservation (the same level) refuses with -33 (message (0x14, 0x39));
  so does reserving the same site twice.
- **Tools:** the land classes 0, 1, 2 and 7 (single and multi-cell buildings, towers, piece-built factories, the airport)
  only; ski slopes, water projects and ports refuse with -35.
- **Cost:** nothing. No booking, no material, no subsidiary, not one map byte changes: the reservation exists only in
  `CityState::reservations` (the request, the level, the footprint cells).

**What a reservation does.**

- *Material piles:* no unit is deposited on a reserved cell (`material_cell` in deposit mode returns 0; taking from piles
  is unchanged). Ships, factories and every other deposit use that one routine.
- *Other building:* every building tool click whose area meets a reservation refuses with -33 (message (0x14, 0x39)),
  unless it is the very site: same tool, variant and group, same anchor cell and level. That click builds the building
  as usual (price, materials, booking, subsidiary), and on success the reservation is dropped. If it is refused (cash,
  materials) the reservation stays. `building_replace` (build over) goes through the same routine.
- *Town growth:* the town never builds on own land (growth acts on sprites 0, 0xB3, 0xBC, 0xBD and the big-building
  stages, never on 1), and a reserved cell is own land, so growth already leaves it alone. As a guard, a growth
  candidate cell that is reserved is skipped (after its random draws, so the draw sequence does not change).
- *Track and stations:* the track tools are not blocked (a reservation is a promise for a building, not a map object); a
  later building click then refuses by the free click's usual codes (track on the cell).

**Removal.** Free, nothing booked: the building tool in ENTFERNEN mode or with Ctrl held (`building_remove`), and the
demolish tool (`building_demolish`; `plan_demolish` offers it first at the reserved cell, outline = the footprint) take
the reservation under the cursor away instead of acting on the map. The map editor has no reservations.

**Look.** The reserved sites are drawn as the free click's picture of the building at a quarter strength
(`GhostStyle::place_faint`, like the faint hover of #80), under the tool outline, while any map tool window is open
(`reservation_preview`: the map as it would be with all reservations built, `sketch_reservations` on copies, then the
ghost diff). The click's own ghost with Alt held is the same picture, red when refused.

**Saving.** `OPENA4.JSON` key `"reservations"`: a list of `{tool, variant, group, storeys, x, ys, view_level, level,
cells: [[x, y], ...]}`, one per site (an entry that is not valid on load is dropped with a warning); the key is written
when a reservation exists or the file had it. The original knows nothing of them (nothing in AV.DAT or the map layers
changes), so a loaded vanilla game never misreads a save, but the reservations are lost there and the game differs from
the original's course: a game in which one was made is **remake-only** (`"remake_extras": ["reservations"]`,
`CityState::reservations_used`, which stays set after the last reservation went). Tests: `tests/sim/city_buildings_test.cpp`
`[reserve]` (place, refusals, material and building block, multi-cell, removal, replay), `tests/app/app_test.cpp`
(sidecar), `tests/app/tools/building_tools_test.cpp` (Alt click).

#### 3.8.5j Count limits and the remake rules that lift them (issue #363) *(code; remake rules decided by Claude for the owner's request 2026-12-08)*

Every count the original caps, where the cap comes from and what the remake does with it. Sources: R = an explicit
rule check in the code, T = the size of a record table (in AV/AT/AS/SB/AP/PB, saved as is), U = a menu or list of the
user interface, S = a fixed structure of the simulation.

| What | Limit | Kind and source | Remake |
|---|---|---|---|
| Ports (tool 23) | 5 | R: build mode refuses with −15 (0x23, 0x76) when `DS:0x16A2` ≥ 5 (3.8.5d step 2); T: the 5 ship records `DS:0x6466` (AV `0x19B4`, 4.12) | **lifted**: `tweak.more_ports` (below) |
| Airports (tool 22) | 1 | R: −14 (0x23, 0x75) when `DS:0x16A0` ≠ 0, after the booking (3.8.5d step 4, quirk); T: the 2 plane records `5c31:1AAC` / `1A7C` (AV `0x192C`, 4.13), set up for the one airport | **lifted**: `tweak.more_airports` (below) |
| Monorails (S-Bahn, models 31, 32) | none of their own | the train dialog offers two monorail **models**; each of the 30 train slots 0…29 may hold one (6.1: buy needs only an empty slot, no model test; `33d2:0006`) | nothing to lift: as many monorails as free train slots; the start rule (platform 5) is `tweak.monorail_any_platform` |
| Trains (passenger, monorail, freight) | 30 | T + S: AT slots 0…29 (2.1); one slot per tick of the 52-slot round robin (main-loop step 11, `4390:00e4`); per-slot bits in AS (`0x22…0x39`: TURN, PM, departure nibbles for slots 0…31) and AP (`3 + slot/8`) | not lifted: follow-up #368 |
| Buses | 20 | T + S: AT slots 30…49; SB per-slot fields (`0x22…0x33`, room for 20 slots), PB one field byte per bus slot (3.5); bus dialog buttons 0x132…0x145 (U) | **lifted to 30**: `tweak.more_buses` (#377, below) |
| Super Project trains | 2 | T + S: slots 50 / 51 hard-wired to HGV / Schwebebahn (models 53 / 54, `5051:1250`) | not lifted: follow-up #370 |
| Train stations | 60 | T: AS records (`1f6e:16bc` returns −1 when all are used, 3.8.4b); the station index lives in bytes of schedules and statistics; the stop-length quirk of slots 50 / 51 reads the **next** record (6.3) | not lifted: follow-up #369 |
| Bus stops | 40 | T: SB records (`1f6e:1802`) | not lifted: follow-up #369 |
| Junction choices | 100 rail / 150 road | T: AP / PB records (`track_build` `junction_insert`, message (0x17, 0x33 + class) when full) | not lifted: follow-up #369 (same record-table design) |
| Super Projects | 2, each once | T + R: two project records (AV `0x12CA` / `0x12E0`, state 0 → 1 → 2, no cancel or second line; super-projects.md 2) | not lifted: follow-up #370 |
| Subsidiaries (buildings of tools 10…14, 16…18: hotels, offices, factories, leisure, towers, ski slopes, water projects) | 512 in all | T: the subsidiary table (AV `0x0194` …, sorted by category, city-and-market.md 3.1); −11 (0x23, 0x0F) after the booking (quirk); the market window's 512 rating bytes `AE70` (U) | not lifted: follow-up #371 |
| Tool-15 objects (parks, woods, church, school, …) | none | no counter, no table | – |
| Cell catalogue (DB.DAT stacks) | 511 | T (saves.md 8) | lifted before: `tweak.unlimited_catalogue` (M9.16) |
| Cars per train | 2…5 | R + U: dialog buttons 0x3F2…0x3F5; a train is laid on n cells | not a count of buildings; not part of #363 |

Why the other follow-ups are not lifted here (buses: see `tweak.more_buses` below): each limit is a record table whose index the simulation stores in fixed
fields (station bytes of schedules, per-slot bit fields of AS / SB / AP / PB, the 52-slot tick order) or reads past
(the 6.3 stop-length quirk), and the original's files have no place for the extra records. A remake-only table would
change the timing of every vehicle (the round robin) or need new, wider record layouts throughout the transport model
(movement, schedules, statistics, the windows), a redesign of its own; and a save would put stations, vehicles or
projects on the map that the original then meets without records. Each issue (milestone 1.0, label `deferred`) holds
the design questions.

**`tweak.more_ports`** (off by default; never in Classic, which has no rule options; group SPIELABLAUF / GAME):

- The build click skips the cap test (−15); the count `DS:0x16A2` grows past 5 (the AV word is a u16: the original
  reads it and refuses new ports while it is ≥ 5, its removal decrements it).
- A port's ship: `ship_add` takes the first free record as before; when all are in use it appends a record (at most
  1,000). The hourly ship step starts the trips round all records (after the last one record 0), still one ship at a
  time, so five or fewer ports behave exactly as in the original. Removing a port frees its record; free records
  beyond the fifth are dropped from the end (not the one of the ship under way).
- Save (saves.md 14d): AV.DAT keeps records 0…4; a ship of a later record under way is written as record 4 there (the
  original continues that trip with record 4's dock), the sidecar keeps the rest.

**`tweak.more_airports`** (same rules):

- The build click skips −14; `DS:0x16A0` becomes a count in the remake (news 0x39 only for the first airport). A
  further airport gets a pair of plane records of its own (`planes_place`; records 2k, 2k + 1, at most 512 records),
  set up like the original's; the plane step runs the even records at countdown 0 and the odd ones at 6, so each
  plane still steps every 11 ticks and lands for +700.
- Removing one of several airports (cursor on its anchor, as the remove validation requires) erases only its pair
  (matched by the first parking cell) and moves the later pairs up, so records 0 / 1 always belong to a standing
  airport; the last airport is removed as in the original (both records off, every plane erased).
- Save: AV.DAT keeps the flag 1 and records 0 / 1 (an airport that stands), the sidecar the further pairs; the load
  counts 1 + the further pairs.

**`tweak.more_buses`** (#377; same rules; decided by Claude for the owner's request 2026-12-08): up to 30 buses.

- **Slots.** Buses 21…30 use remake-only slots 52…61 after the AT table (`Network::vehicles` has 62 entries; AT.DAT and
  `at_bytes()` stay 52). Bus k is slot 29 + k for k ≤ 20, else 31 + k (`bus_slot`, `bus_index`). Every test of "train,
  bus or Super Project train" goes through `is_train_slot` / `is_bus_slot` / `is_project_slot` (never a plain range):
  the AP / PB junction choice, `vehicle_at` (the extra slots after 0…51, so the first hit among the original's slots is
  unchanged), the stop test and schedule trace, revenue and cost categories (also the placement fee, formerly
  `slot / 30`), the slope sprite base, the commands, the valuation (`vehicle_records` 50 + 10), the city's bus count,
  the editor's validator, the Lua `oa4.vehicles()` list and the game-script vehicle queries (0…61).
- **Tick order.** The round robin of main-loop step 11 stays over the 52 AT slots; at the tick of slot 30 + k
  (k = 0…9) `TransportWorld::on_vehicle_step` steps slot 52 + k right after it when it holds a bus. Every bus keeps its
  52-tick cadence; buses 1…20 move exactly as before, and an empty extra slot does nothing, so a game without buses
  21…30 is bit-identical with the switch on or off (and Classic, which has no rule options, never has them).
- **Per-bus fields.** SB holds the TURN / PM bits (`0x22…`, `0x26…`) and departure nibbles (`0x2A…0x33`) of 20 buses,
  PB one field byte per bus (`3 + bus`). Buses 21…30 keep theirs in `Network::extra_buses` (`ExtraBuses`: per SB record
  turn / pm / nibble, per PB record the field byte), read and written through `stop_fields` / `set_stop_fields` /
  `pb_field_byte` / `set_pb_field_byte` (the stop test, the schedule trace and router, `schedule_set`, the window
  edits). The tables follow their records: a new stop starts at TURN 0, PM 0, nibble 14 (the `0xEE` of `1f6e:1802`), a
  deleted stop or junction record moves the later ones down like the SB / PB bytes, a new junction record starts at
  0 (also the editor's junction repair).
- **Purchase.** `buy_bus` refuses slots 52…61 while the switch is off (`invalid_argument`; the original's dialog has 20
  buttons); with it the bus windows (purchase, placement, schedule, the right panel's number grid, the Spielinfo
  timetable) show numbers 21…30 where the original draws a dash. A bus is named "BUS 21"…"BUS 30". The right panel's
  cells 21…30 use their own event kind (2800 + panel offset) so that they do not collide with window 1's train grid;
  a bus 21…30 chosen in the Spielinfo timetable is kept in the transport model (`ExtraBuses::diagram_vehicle`) and in
  the sidecar (`"extra_buses"."diagram_vehicle"`, #383); AV `0x131E` keeps the last original vehicle. The map editor
  edits slots 52…61 like 30…49 (buy, name, place, reverse, remove, schedule, junction choices; #382): its document
  always has the switch on, and a map that uses them needs it in the game. The map view draws them from `MapFiles::at_extra`.
- **Save** (saves.md 14d): the sidecar's `"extra_buses"` holds the records and the fields that differ from a fresh
  record; the original sees 20 buses.

All three: a game with more than the original's count lists `more_ports` / `more_airports` / `more_buses` in
`"remake_extras"` (remake-only: the remake in Classic refuses it); the switch can be turned off in a running game only
while the count is back within the original's (`MidGame::unless_over_limit`, `cmd::RuleLock::over_limit`, text "DAS
SPIEL HAT MEHR HÄFEN, FLUGHÄFEN ODER BUSSE ALS DAS ORIGINAL." / "THE GAME HAS MORE PORTS, AIRPORTS OR BUSES THAN THE
ORIGINAL."); every change goes through `set_rule` and the journal (#148). The replay state hash covers the sidecar's
`"count_limits"` and `"extra_buses"`. Tests: `tests/sim/more_buses_test.cpp` `[limits]` (slot classes, bus 21 refused
off, 30 buses bought / placed / run, the same-tick order, identical runs with the switch on and no extra bus, two
identical runs with 30 buses, the fields' tables, schedule fields, the lock), `tests/save/extra_buses_test.cpp` (AT.DAT
/ sidecar split, round trip, stale and malformed entries),
`tests/sim/city_buildings_test.cpp` `[limits]` (airports: refused off, three on, removal order, lock, two identical
runs), `tests/sim/ships_test.cpp` and `planes_test.cpp` `[limits]` (records beyond the tables, trip order, step order,
removal), `tests/save/count_limits_test.cpp` (AV.DAT / sidecar split, round trip, stale parts, malformed records).
*Hypothesis, not checked in DOSBox:* the original loading such a save refuses further ports / airports and runs the
first five ships / the first airport's planes; it runs buses 1…20 and knows nothing of 21…30.

#### 3.8.5k Remake: the demolish tool on material piles (issue #365, Modern only) *(remake; design decided by Claude for the owner's request 2026-12-08)*

A material pile is the DR piece 0xFB..0xFE (1..4 units) on a cell whose DB sprite at that level is 0x01 (own land) or
0x0B (factory yard); city-and-market.md 1.8, transport.md 5.3. The demolish tool (3.8.5h) used to see such a cell as
an unremovable track piece; it now finds the pile (`city::find_goods`: the topmost non-empty track entry of the view,
when it is a pile) and offers two actions, no extra button:

- **Click: move.** The whole pile goes to the **nearest free cell** (`city::goods_target`): the material walk's square
  spiral (1b60:02ec; ring r = 1..6, two legs of r steps, direction 1 first, +2 per leg, the centre skipped;
  `kGoodsMoveRadius` = 6 rings), the first cell with **the same level and the same ground sprite** (so land stays land
  and a yard stays a yard: the owner and type of the ground are kept, no pile on open land or water), **no track piece,
  station or pile** on that level and **not a reserved site** (3.8.5i). The units stay (1..4); the pile is not split
  or merged. When no cell qualifies the click is refused with `Reason::no_goods_room` and the remake's hint
  (`Text::goods_no_room`); nothing changes.
- **Ctrl + click: delete.** The pile is gone, its units are lost.
- **Cost:** none for both. Moving material is not a build, and the units never had a price; nothing is booked, no refund.
  The price box shows 0 (a move or delete) or `-` (no free cell).
- **Command** `demolish_goods {x, ys, view_level, remove}` (remove 0 = move, 1 = delete): a journal command (replayed
  like every other, saved with the journal), refused in Classic (`Reason::rules_classic`), in the map editor and for a
  cell without a pile (the tool's (0x14, 0x28)). It changes only DR bytes the original's own material walk writes, so
  a game that used it is **not** remake-only (a moved pile is a pile the walk could have left there).
- **Plan:** `plan_demolish` returns `kind == goods` with `command` (the move; empty when nothing is free, `result.reason`
  = `no_goods_room`), `goods_target` (the cell) and `goods_delete` (the Ctrl command).

Tests: `tests/sim/demolish_goods_test.cpp` (nearest cell, skipped cells, no room, delete, Classic, journal replay),
`tests/app/tools/building_tools_test.cpp` `[goods]` (hover ghost, Ctrl delete without ghost, hint).

## 4. Vehicle update `vehicle_step(slot)` (`4390:00e4`)

### 4.1 AT record (64 bytes) *(code; corrects saves.md 5)*

| Off | Meaning |
|---|---|
| `0x00` | flags: bit 0 on the map (otherwise skipped); bit 3 waiting outside the map (4.5); bit 4 toggled by every reversal; bit 5 = **freight model** (set at purchase for models 33…42, 6.1; selects the freight portal rule 4.5); bit 2 = byte `DS:0x00B2[slot]` at purchase (0 for slot 0, 1 for slots 1…29) – **no reader found** (scan of all flag-byte tests), so no effect; bits 2 and 5 survive removal from the map |
| `0x01` | model id |
| `0x02 + 3j` | car j = 0…4: x, y, level byte (bits 0–3 level, bits 4–7 slope sub-step); car 0 = head |
| `0x11…0x16` | direction history d[0…5]: d[0] = head's travel direction, shifted down one entry per move; the links between cars |
| `0x17` | number of cars n (1…5; the bus dialog sets 1); also the `vehicle_book_value` parameter. A stray MA write of the town growth (city-and-market.md 1.12) can set it to **0**: the running cost and the passenger caps then use 0, and the portal test reads car −1 (the record bytes −1…1: the previous slot's last byte, flags, model) so the train drains into a portal forever *(verified: Vancouver lock-step, slot 50)* |
| `0x18` | load: passengers / 10 for passenger vehicles, material units for freight |
| `0x19` | stop countdown in turns |
| `0x1A`, `0x1B` | x, y of the last stopping place (station anchor cell or map-edge cell) – the distance base for fares |
| `0x1C` | state: 1 = bought or removed from the map, 2 = placed/running, 3 = stopping (< 7 turns), 4 = stopping (≥ 7 turns), 6 = blocked; 0 for the Super Project trains until their first stop |
| `0x1D` | speed delay (from `DS:0x007A[model]`) |
| `0x1E` | speed countdown |
| `0x1F…0x22` | today's income (`0x1F/0x20`) and cost (`0x21/0x22`) counters, u16 **big-endian** (high byte first, `408a:0abc` / `408a:0b10`), wrapping at 16 bits, cleared at 0:00 ([`economy.md`](economy.md) 4) *(verified: lock-step)* |
| `0x23`, `0x24` | month mask: no update in month m if bit m−1 of the u16 is set (SPECIAL schedule) |
| `0x25`, `0x26` | AB mark of the schedule window (4.10): `0x26` = the station the stop list starts at (0xFF = none; set to 0xFF at placement), `0x25` = the head direction there; written by the schedule windows (`36bd:301a`, `36bd:3666`, `3a59:0748`), read by the route trace and the router (`3a59:0402`, `34c3:1744`); `vehicle_step` never reads them *(code; verified: oracle)* |
| `0x27…0x2B` | car sprite codes (drawn as sprite 0x140 + code, maps.md); only the first n are defined (4.4 step 4) |
| `0x2C` | current station index (AS or SB) |
| `0x2D` | running-cost turn counter 0…9 |
| `0x2E…0x3F` | name: at purchase the template at far pointer `DS:0x0306` (German build: `ZUG   00`) with (slot+1)/10 and (slot+1)%10 added to characters 6 and 7; buses `BUS nn`; map files may hold other names (Berlin: `TRAIN 1`) |

### 4.2 Turn structure *(code; verified: oracle, see 4.9)*

```
if model == 0 or not (flags & 1): return
if month_mask has bit (month-1): return
if countdown (0x19) > 0:                      # standing
    countdown -= 1
    if model is freight (33..42) or flags & 8: return
    if countdown == 3: board_passengers()      # 4.6
    return
if speed_countdown (0x1E) > 0: speed_countdown -= 1; return
speed_countdown = speed_delay (0x1D)          # move every (delay+1) turns
if model in 1..30 or 33..42: close_crossings_ahead()      # 3.7
r = follow(slot, head, d[0], mode 0)                       # 4.3
if r == -1: reverse(slot); return                         # dead end
if r not in (0, -2): blocked(r); return                   # 4.7
move_one_cell(r)                                           # 4.4
```

So a vehicle with delay 0 advances one cell per turn (6 cells per game hour); delay 1 / 2 every second / third turn.

### 4.3 Path follower `follow(slot, &x, &y, &level, &d, mode)` (`4390:1630`) *(code)*

Inputs: the head cell, its level byte (level L, sub-step a) and direction d. Mode 0 = real move (collision checks),
mode 1 = look-ahead. Returns 0 (moved; outputs updated), −1 dead end, −2 drained into a portal, −3 blocked,
−4 blocked by a blocked vehicle, −5 open crossing ahead (mode 1; outputs updated).

1. `t0` = piece at (x, y, L), `k0` = its kind; slope step `s0` (3.4) if k0 is 4 or 8.
2. **Portal:** if k0 = −1 and flag bit 3 is clear: do not move; return −2 if the last car stands on the head's cell
   (x, y and level byte equal), else 0 (the train shrinks into the portal one car per move). The comparison uses car 0
   of the AT record, not the input cell; in look-ahead mode the two can differ, the outputs are not written then.
3. (x', y') = neighbour(d). Slope handling: if k0 is a slope, s0 > 0 and a = 4 → a = 0, L += 1 (top reached).
   Otherwise: if the piece at (x', y', L) has kind 0, L > 0, `MH(x', y')` bits 6–7 = 3 and the piece at
   (x', y', L−1) is a slope → a = 4, L −= 1 and skip step 4's adjustment; else if k0 and the next kind are both
   slopes with different step signs → return −1.
4. `t1` = piece at (x', y', L), `k1` its kind, read with the level **after** step 3 and **before** the adjustment
   below; t1/k1 are not re-read afterwards (steps 5–7 use them). Unless skipped: if k1 is a slope: a += its step;
   a < 1 → a = 4, L −= 1; a > 4 → a = 1, L += 1; otherwise (flat): if a > 1 then L += 1; a = 0. Clamp L to 0…11.
   The collision test (step 6) and the outputs use this **final** L *(code; verified: lock-step, slopes on Paris)*.
5. k1 = −1 → move there unchecked (return 0). k1 < 1 → return −1.
6. Mode 0: a bus (slot 30…49) facing t1 in 0x88…0x8B → −3. Collision: v = first slot 0…51 (active, any car
   j < n with that x, y and level nibble) at (x', y', L) (`1f6e:0b88`); if v exists: −3 if this vehicle's state is 6
   or v's state is not 6, else −4. (A vehicle can find itself, e.g. on a loop.)
   Mode 1: t1 in 0x84…0x87 → write outputs, return −5.
7. r = `route_next(class(model), t1, d)` (3.3). If r / 16 = 2 (junction): trains → AP choice, buses → PB choice
   with the road check (3.5). Unless r = −1: outputs = (x', y', a·16 + L, new d), return 0; r = −1 → return −1.

### 4.4 Moving one cell *(code)*

On r = 0 or −2:

1. **Running cost:** `0x2D` += 1; when it exceeds 9 it becomes 0 and `vehicle_book_expense` is booked: trains,
   monorails and freight category 0 with **n** units; buses category 1 with **4·n** units *(verified: oracle)*.
   (Reversals and blocked turns do not count.)
2. Shift: cars 4←3←2←1←0, directions d[5]←…←d[1]←d[0], sprite codes `0x2B`←…←`0x27`; car 0 = new cell, d[0] =
   new direction; state = 2. The cell of the old last car (index n−1 before the shift) is remembered as "vacated".
3. r = −2 → portal arrival (4.5). Otherwise clear flag bit 3 and check for a station stop (4.6).
4. Sprite codes for every car j (`vehicle_car_sprite` `1e54:000a` → `1e54:00a6`, arguments slot, model, the car's
   x, y, level and its link direction d = d[j+1]) *(code)*. With t = piece at the car, c = class, r =
   `route_next(c, t, d)` (−1 → code 0) and the byte tables `T40` = `DS:0x3B40` (16), `T58`/`T5C` = `DS:0x3B58`/`0x3B5C`
   (4 each), `T60` = `DS:0x3B60` (4 per car), `T74`/`T7C` = `DS:0x3B74`/`0x3B7C` (8 each), `TC4` = `DS:0x3AC4`
   (indexed by t):
   - t = 0x8E: `T40[(d[0] + d) / 2] + 0x10` (uses the head direction d[0] for every car);
   - switch pieces 0x50…0x5F: by j' = r / 16: j' = 0: class 0 → `T40[t & 7]`, else `T40[r % 16] + 16`; j' = 1:
     `(t ≥ 0x58 ? T7C : T74)[t & 7] + 16c`; j' = 2 (junction): s = AP choice bit of the slot at the cell (3.5), for
     j > 0 inverted when (s = 1 and d[j] = d) or (s = 0 and d[j] ≠ d); s = 1 → `(t ≥ 0x58 ? T7C : T74)[t & 7] + 16c`,
     else `T40[t & 7] + 16c`;
   - other pieces: class 0 → `T40[t & 15]` (t < 0x78) or `T40[(t & 6) | 1]`; class 1 → `TC4[t]` (t ≥ 0x8C),
     `T5C[t & 3]` (crossings 0x84…0x8B) or `T58[t & 3]`, each + 0x10; class 2 → `T40[t & 15] + 0x40`; class 3 →
     `T60[4j + r/2] + 0x50`.
   - Freight models 33…42: j' = j (after a reversal, flag bit 4: n − 1 − j); for j' ≠ 0 the high nibble becomes 3 if
     j' ≤ load else 2 (loaded / empty wagon). 0xFF → 0.
   When a car's level byte has a sub-step, code = (code & 0xF0) + (piece − base) + 12 with base 0x70 for slots < 30,
   else 0x74 (quirk for slots 50/51, but their class-3 tables never enter slopes); this fix-up is applied after the
   0xFF → 0 step, so also when `route_next` gave −1 (code 0). These codes are stored in AT and drawn (maps.md).
   Only cars j < n are computed: the move stores all five bytes `0x27…0x2B`, those of cars j ≥ n from uninitialised
   stack words (undefined, never drawn; a remake may store anything there, comparisons must skip them)
   *(code; verified: lock-step)*.
5. Crossing reopening on the vacated cell (3.7); redraw (`152e:2c94`, UI only).

**Reversal** `reverse(slot)` (`1177:30e4`): the n car positions and the n+1 directions d[0…n] are reversed in order,
then all six d[0…5] += 4 (mod 8), flag bit 4 toggles, and the sprite codes of cars j < n are recomputed with the
rule of step 4 **but** with the car's whole level byte as the level (sub-step bits not masked) and **without** the
slope fix-up: a car standing on a slope cell (sub-step ≠ 0) asks for a level ≥ 16, gets no piece (0xFF) and code 0
*(code; verified: lock-step – Paris, a train reversing on a slope, codes 0 0 0 0)*. The next move recomputes them
normally.

### 4.5 Map-edge portals (sprite 0x08) *(code)*

A train heading into a portal drains into it (4.3 step 2). When the last car is in, r = −2:

- reverse; if flag bit 5 is clear: passengers P = demand(head cell) × `DS:0x1674` × 2 + capacity[model], kept in
  16 bits and treated as **unsigned** in both caps (capacity × n × 2, then 2,500) and in the division
  *(code: JNC/JBE/DIV)*; load = P / 10. A negative sum therefore wraps to ≥ 32,768 and gives a full train. If bit 5 is set: load = 0 if it was non-zero, else n − 1
  (material bought outside the map: freight trains leave loaded and come back empty or the other way round).
- `0x1A/0x1B` = head cell; countdown = 128 / (`DS:0x1674` + 1) + 127 (byte; Berlin: `0x1674` = 4 → 152 turns
  ≈ 25 h 20 min); set flag bit 3 (no boarding while waiting; the next move clears it).

**Passengers carried into a portal are lost unpaid** *(static-read `4390:07f7…0931`, consistent with the Super Project
run, 6.3)*: on the arrival the load is **overwritten** by the new outside passengers without any booking, for every
passenger train at any map edge. The new passengers pay at the next station by the distance from the portal cell
(5.2). Freight trains instead swap empty/loaded (n − 1 units).

`DS:0x1674` is the **city size class** 0…4 = min(Σ c5 / 300, 4) over the 256 city blocks, recomputed after every
full round of the hourly block update and at load ([`city-and-market.md`](city-and-market.md) 1.9) *(code)*. A
bigger city sends more passengers through the portals and shortens the wait (0: 255 turns, 4: 152 turns).

**While a train waits outside** its record keeps flag bit 0 (on the map) and all its cars stand on the portal cell.
The original's ZUG-FAHRPLAN takes only trains whose head is at x and y 1…124, so it skips such a train without a
message; the right panel's number click moves the view to the portal ([`ui.md`](ui.md) 16.4, 10; *verified: headless
DOSBox 2026-12-07, COMO*). Its route trace would fail anyway (error 3: stopped at no station, 4.10). **Modern
(#192)** opens the schedule of a train outside the map as usual, with the note ZUG AUSSERHALB DER KARTE; the trace
steps it out of its wait (4.10), and the edits are the stations' schedule bits, so the train follows them from its
first stop after the return. The number click leaves the view alone for it. Classic: as the original.

### 4.5a Remake: player-built portals (issue #133, Modern only) *(remake; owner request 2026-12-07, numbers decided by Claude)*

The original has no tool for portals: only the shipped maps (and the Super Projects, super-projects.md) put piece
0x08 on the map. The shipped maps have them in the **edge band**, the two outermost columns and rows (x or y 0, 1,
126, 127), next to a straight piece of their line, some as a chain across the band (Como: four portals at
(127, 51) … (126, 54), the line 0x43 at (126, 55); every shipped portal touches its track along an axis, direction
1, 3, 5 or 7). Many maps have a single one-track portal, so a train leaving and one arriving at the same time block
each other. The remake lets the player build more (owner 2026-12-07), behind the rule switch
`tweak.player_portals` (off by default) that counts only in a **Modern** run (`RuleOptions::modern_construction`;
Classic never). Code: `sim/transport/portal.hpp`, command `portal_build`.

- **Where.** A flat straight rail piece (0x41: directions 1 / 5, 0x43: 3 / 7, and since #218 the diagonals 0x40:
  0 / 4, 0x42: 2 / 6; no curve, switch, slope, bridge, tunnel or road piece) on a cell of the **portal band**
  (`in_portal_band`), levels 0…11, whose line leaves the part of the map the view can show (or the map) within two
  cells in one of its two directions, not a station cell, and no car of any vehicle on that cell and level. So a line
  along an axis offers its last two cells the view shows, a diagonal line (two screen rows or columns per step) its
  last one, and a line running along the edge (a diagonal 2 / 6 across the top or bottom, 0 / 4 along a side) none.
- **Portal band (owner decision 2026-12-07, #218).** What the camera limits can ever show (maps.md "Camera limits":
  map pixels x 32 … 3999, y 0 … 911 at every view size) decides it, not the map's edge rows: a piece at level L of
  cell (x, y) is drawn on screen column 2x + (y & 1) and screen row y − 2L, and some of its diamond shows on columns
  2 … 250 and rows 0 … 114 (`screen_visible`; column 2 and 250, row 0 and 114 only half). The band is the two
  outermost of them on every side and everything beyond: rows 0, 1 (y ≤ 2L + 1) and 113, 114 (y ≥ 113 + 2L),
  columns 2, 3 (x ≤ 1) and 249, 250 (x ≥ 125, or x = 124 on an odd row), plus the edge band (x or y 0, 1, 126, 127).
  At the ground level 3 of most maps that is y ≤ 7 and y ≥ 119. Before #218 the right side used the edge band
  (x ≥ 126), which the view never shows, so a line had to be dragged a cell past the visible edge there, and the
  diagonals were refused. The portal stands on the cell where the line ends; the hidden cells behind it are never
  seen (and hold cut water and walls in the shipped maps). The editor's B-PORTAL-EDGE warning keeps the plain edge
  band (editor maps, not saves).
- **When.** After a rail drag (tool 0, straight variant) that passed its checks, the end cell of the drag and then its
  start cell are tested; the first that passes is offered: the question "VERBINDUNG NACH AUSSEN BAUEN? / KOSTEN: …"
  (ui.md 16.10). **Yes** issues `portal_build` (x, y, L, remove 0): the piece becomes 0x08. A drag over existing
  track that ends at the edge offers it too.
- **Fee.** One-time, booked as a rail construction expense (category 0, like the drag) after
  `cash_check_afford(fee)` (message 0x0C when short): **fee = base + size class × class fee**, with the city size
  class `DS:0x1674` (0…4, 4.5) and the switch's two rule values (parameters on the same page, saved with the game's
  options, 0…100,000,000 units each): `tweak.player_portals.amount` = base, default **500,000** units (5 million DM),
  and `tweak.player_portals.class.amount` = class fee, default **250,000** units (2.5 million DM per class); so
  5 million DM for a village, 15 million DM for Berlin (class 4). Rationale: a connection is worth more where the
  city sends more passengers through it (4.5: more passengers, shorter wait); 5 to 15 million DM is 4 to 12 % of the
  new-game cash (125 million DM), a few large stations' worth (station value 1.2 / 2.4 million DM), so a second
  portal is a real investment but pays back with one busy line. Parameters rather than RuleSet keys, so the vanilla
  rules hash stays as it was. The sum saturates at 2^31 − 1.
- **Removal.** The rail tool's remove mode (ENTFERNEN, or Ctrl, 16.8): a click on a cell whose topmost track piece at
  or below the view level is a portal issues `portal_build` with remove 1 — for player portals and the map's own
  alike. Refused while a vehicle stands on it ((0x14, 0x63), e.g. a train waiting outside). Price: the fee /
  `construction.remove_divisor` (5), like every removal; **no refund**. The cell gets the straight piece of the
  portal's line back (`portal_axis`: the first neighbour in direction 0…7 that holds the flat straight of its own
  direction, 0x40 + (d & 3); else the axis of the first neighbour in direction 1, 3, 5, 7 with a track piece, else of
  one with another portal; nothing when none exists), so the line stays and the ordinary drag removes it.
- **Refusals** of the command: switch off or Classic → `unavailable` (no message; the game never asks then); a cell
  that does not qualify → (0x14, 0x4F), removal of no portal → (0x14, 0x28), a vehicle → (0x14, 0x63), the track
  catalogue full → (0x23, 0xD1). The editor (`free`) books nothing.
- **Trains** use a player portal exactly like a map portal (4.3 step 2, 4.4, 4.5): drain, wait outside by city size,
  return with passengers or the freight swap. The piece is the original's 0x08, which the follower handles on any cell
  and from any direction by its kind alone (4.3 step 5: a portal ahead is entered unchecked, so also at the end of a
  diagonal line), so the original should run a player portal as well (*hypothesis*: read from the code, not run in
  DOSBox); the save is marked remake-only all the same.
- **Saves.** A game that built or removed a portal (booked, not free) lists `"remake_extras": ["player_portals"]` in
  `OPENA4.JSON` and is remake-only (`Network::player_portals_used`; a loaded game keeps its sidecar's list).
- **Drawing (Modern, owner decision 2026-12-07, variant A of the mockups; #218):** in Modern **every** portal, the
  shipped maps' too, is drawn as the game's tunnel mouth of its line: 0x45 (back half 0x44) for the axis 1 / 5, 0x47
  (back half 0x46) for 3 / 7, drawn like kind 5 (back half, vehicles, mouth) at the portal cell's own place; the line
  is found as for the removal. A diagonal line has no tunnel piece in the game: its own straight (0x40, 0x42) is drawn
  under the mouth whose arch faces the line (0x47 for a line leaving to the right, else 0x45). When the line leaves
  the visible map within two cells (as for the build), the cells from the portal in the line's outward direction to
  the map edge (up to the first cell with a track piece on that level) are drawn as the same tunnel, so the tunnel
  runs off the map instead of ending in a single block with ground in front of the edge (owner report #218: the
  mouth looked one cell too high, the tunnel too short). Picture only (`render::portal_tunnel`,
  `portal_tunnel_cells`): the map keeps 0x08 on the portal and nothing on the cells beyond, so the trains (which
  drain at the portal cell) and the saves are unchanged. A portal without a line neighbour keeps its piece. Classic
  draws the original piece 0x08 (`MapViewport::portal_tunnels`, ui.md 16.10).

### 4.6 Stations: stop, schedule, revenue *(code; money verified: oracle)*

**Stop test** after a normal move (r = 0):

- Trains/monorails (`1f6e:1118`): with m = (n − 1) / 2, all d[0…n−1] must equal d[m] and d[m] must be odd (train
  straight along the station axis); station = `station_at(car m)` (`1f6e:1444`): the first AS record s (in table
  order, ending at the first record with byte 0 = 0) such that the car's (x, y, level byte) equals one of the
  station's track cells `anchor + (j+1)·dir` (j = 0…6, dir = `AS+3 & 7`, level = `AS+2`) whose track byte
  test passes: v = the **whole byte** `AS[0x3A + j/4]` shifted right by j % 4 (quirk: j % 4 instead of 2·(j % 4)),
  as an 8-bit value **without masking to 2 bits** (quirk), must be ≠ 0 (else stop scanning this station) and ≠ 3.
  So the higher bits of the byte take part: with byte 0x1D at j = 6 the 2-bit field would read 3 ("skip"), but
  v = 7 and the cell counts as a platform *(code: `1f6e:14cd…14ff`, the shifted byte is tested for 0 and compared
  with 3 directly; verified: lock-step, Vancouver station 7 with `AS+0x3A/0x3B` = 0x75/0x1D, monorail slot 20 on
  day 1 at 19:00)*. The platform index returned is j minus 1 for j > 2 and minus 1 again for j > 5.
- Buses (`1f6e:12da`): d[0] must be odd; stop = the first SB record whose cell `anchor + 1·dir(SB+3 & 7)` with
  `SB+2` equals the head (x, y, level byte).
- **Schedule nibble** h of this vehicle: AS byte `0x2A + slot/2` (buses: SB byte `0x2A + (slot−30)/2`), low nibble
  for even, high for odd index. h = 15 → **pass** (no stop). Otherwise the stop length w (turns):
  - h < 12: departure D = (pm·12 + h)·6 with pm = bit (index % 8) of byte `0x26 + index/8`; now N = hour·6 +
    sub-tick / 52; w = D − N if N < D, else D − N + 144 (wait until that time, next day if passed) *(manual agrees)*;
  - h = 14 (default `0xEE` in all maps): w = 6 = **one hour** *(manual: default one-hour stop)*;
  - h = 12 or 13: w is never assigned (the local of `1f6e:1118` / `1f6e:12da` is set only for h < 12, 14 and 15),
    so the stop length is the word an earlier call left in that stack slot. For trains this is deterministic
    *(verified: oracle, Berlin slot 0, both nibbles, all 10 values of the running-cost counter)*: the slot holds the
    follower's final sub-step a of the new head (step 4 of 4.3), i.e. **w = 0 on flat track** – the train arrives
    (unloading, revenue, TURN, look-ahead as usual), state 3, countdown 0, leaves on its next turn and **boards
    nobody**; but if the same arrival move booked the 10-move running cost (4.4 step 1), the slot holds a leftover
    of that booking call and the emulator gave **w = 231** (state 4, countdown 231 turns ≈ 38.5 h). Buses
    (`1f6e:12da`, other frame) were not tested. No UI path that writes 12/13 is known; vanilla mode should reproduce
    w = 0 (and 231 in the booking case); anything else is a listed deviation.
- On a stop: d = min(24, (|x_last − x_s| + |y_last − y_s|) / 4) with (x_s, y_s) = station anchor (AS/SB bytes 0, 1)
  and (x_last, y_last) = AT `0x1A/0x1B`; **distance factor** f = `DS:0x4B04[d]` / 5 (table 1, 20, 30, …, 255;
  f = 0, 4, 6, …, 51); AT `0x1A/0x1B` = anchor; state = 3 if w < 7 else 4; countdown = w; `0x2C` = station index.
- **TURN bit**: bit (index % 8) of byte `0x22 + index/8` (AS for slots < 30; **SB for slots ≥ 30**, also for the
  Super Project slots 50/51 with the AS index – quirk) → reverse now.

**Unloading and revenue** (passenger models, i.e. not 33…42):

```
stat(station, 4) += 2·load ; stat(station, 6) += load
q   = max(1, f / 4)
R   = fare[model] × q × load / 100            (i32)
train/monorail: vehicle_book_income(0, R / 4)   bus: vehicle_book_income(1, R)
stat(station, 8) += R (low 16 bits; for trains the undivided R – quirk)
load = 0
```

*(verified: oracle, 152 arrivals in 6 game days of Berlin, all bookings exact)*. Example: Berlin model 18
(fare 990), 37 tens of passengers, stations 9 cells apart (d = 2, f = 6, q = 1): R = 366, income 91 units (910 DM).

**Freight models (33…42) instead:** cell c = neighbour(station anchor, `AS+3 & 7`). If load = 0: take up to n − 1
units from the stock around c (5.3): load = (n − 1) − not_taken. Else: deliver load units around c:
load = not_delivered. If load rose by Δ: `vehicle_book_expense(0, (2Δ)/4)`. If it fell by Δ: income category 0 =
`((u16(fare × Δ) × f) mod 65536) / 150 >> 2` (two u16 MULs – quirk). Then, only if the load changed,
`stat(10) += Δ`, `stat(4) += Δ`; and on **every** freight stop `stat(8) += 0` – not a no-op once the value is
≥ 32,768 (see *Station statistics*) *(verified: lock-step, London)*. The stock call passes the cell next to the
anchor and, as level, the head's level byte after the move (normally the station level) *(code: `4390:0b9b…0c01`)*.
The player has no say in this; the remake's Modern switch `tweak.freight_stop_control` adds per-stop settings (4.6a).

**Departure look-ahead** (trains/monorails only, when no TURN): from the head, step 2 cells ahead for n = 2, 1 cell
for n = 3 or 4, none for n = 1 or 5, then `follow(…, mode 1)`; −1 → reverse at the station (terminus). The steps
are plain geometric `neighbour` steps (3.2) along the head direction d[0], **not** follower steps: no track, slope,
junction or level handling, the level byte stays the head's *(code: `1e54:0466` at `4390:0ea2/0ec9`; verified:
lock-step)*.

**Boarding** happens later, on the turn the countdown reaches 3 (so stops shorter than 4 turns load nobody, and the
map-edge wait loads nothing), for non-freight vehicles without flag bit 3:

```
D = u16(demand(head x, head y))               (5.1; buses: D = D >> 1, a logical shift of the u16)
f = 12 if station.last_hour == 0 else clamp(u16(hour − station.last_hour), 2, 12)    (unsigned compares)
P = u16(f × D) / 12 (unsigned) ; station.last_hour = hour
P = min(P, capacity[model] × n × 2, 2500)
load = P / 10
vehicle_book_expense(0, (2·(load / 10)) / 4)   # also for buses: category 0 (quirk)
stat(station, 6) += load
```

*(verified: oracle, 154 boardings)*. The bus halving is `SHR` on the unsigned word *(code: `4390:022f`)*: for a
negative demand it gives 0x4000…0x7FFF, not a small negative number (an arithmetic shift would differ).
`station.last_hour` = AS/SB byte `0x21` (cleared for all stations every day at
0:00, so the first train of the day sees f = 12; also stays "0" when a train boards at hour 0 – quirk). A sound is
played when the station is visible (`4390:13b4`, `4820:02fa`; UI only).

**Station statistics** `stat(s, k) += v` (`4390:000c`): big-endian u16 at AS/SB offset k (4, 6, 8, 10); the table is
chosen by the **model** (bus models 43…52 → SB, all others → AS). The update is 16-bit with a **signed** cap
*(code; verified: lock-step, London day 14)*:

```
s = u16(stored + v)
if 30,000 < s < 32,768: s = 30,000          (the cap only works while s stays a positive i16)
if s >= 32,768:  high byte = high byte of u16(s + 255), low byte = low byte of s     (signed /256 and %256)
else:            high byte = s >> 8,                    low byte = s & 0xFF
```

So a sum that jumps past 32,767 (e.g. revenue 29,000 + 4,096) is **not** capped, and while the value is ≥ 32,768
every update – even `+= 0` – adds 1 to the high byte when the low byte is not 0 (0x8148 is stored as 0x8248); the
value keeps growing until it wraps past 65,535. Day 1 at 0:00 clears offsets 6…0xB of every record (`sim_daily`
`408a:0120`); offset 4/5 is not cleared there. Meaning *(code: readers)*:

| k | Added by | Read by |
|---|---|---|
| 4 | 2·load per passenger arrival, Δ per freight transfer | **growth potential G** of `town_growth_site` (`1bba:14de`, [`city-and-market.md`](city-and-market.md) 1.3): −1 per visit, clamped 0…500, −50 per built passage; not reset monthly |
| 6 | load (tens of passengers) at boarding and at arrival | station window: passengers = value × 10 |
| 8 | revenue R (low 16 bits) | station window: rank = 1 + number of stations with a larger value (`2142:1136`) |
| 10 | Δ material units (freight) | station window (train stations): value × 2 |

The window's "this month" figures therefore count since the 1st of the month (cleared on day 1 only).

### 4.6a Remake: freight per stop (issue #200, Modern) *(remake; owner decision 2026-12-07, rules decided by Claude)*

Rule switch **`tweak.freight_stop_control`** (group *Spielablauf / Game*, off by default; Classic never, it keeps the
original rules). Off, nothing of this section acts: the freight rule of 4.6 runs bit for bit, stored settings are kept
but ignored. Code: `transport::FreightStops` (`network.hpp`), `freight_exchange` (`movement.cpp`), command
`freight_stop`.

- **Setting per train and station** (`FreightStops::blocked[slot][AS record]`, 2 bits): *load* (L) and *unload*
  (DE A, EN U) allowed or not. Both allowed (bits 0) is the default and is exactly the original's rule. The schedule
  window shows two toggles per stop row (ui.md 16.4.2). A station the train visits in several rows has one setting (the
  original's schedule nibbles are per station, too). Only freight trains (models 33…42) read it; passenger trains,
  monorails and buses ignore it, and the command refuses them.
- **Rule at a stop** (the train stops: not a DURCH row). Never load and unload at the same stop:

  | load | setting | what happens |
  |---|---|---|
  | 0 | L allowed | pick up n − 1 units (4.6) |
  | 0 | L not allowed | nothing |
  | > 0 | A / U allowed | deliver (4.6); what finds no room stays on board |
  | > 0 | A / U not allowed, L allowed | **top up** to n − 1 units from the stock (`material_exchange` with the free room); charge `(2Δ)/4` as for a pick-up |
  | > 0 | neither | nothing |

  So with both allowed (default) an empty train loads and a loaded one delivers, as in the original: unloading has
  precedence over the top-up, the top-up exists only at a load-only stop. Statistics (`stat(10)`, `stat(4)`, the
  `stat(8) += 0`) are updated as in 4.6, also at a stop that does nothing.
- **Revenue from the pick-up place.** Each train keeps the map cell where its present load was first picked up
  (`FreightStops::origin`): the station's anchor (x, y) at the first pick-up of an empty train (a top-up keeps it), the
  portal cell when a portal returns it loaded (4.5). A delivery computes d and f (4.6) from that cell instead of the
  last stop; without a pick-up place (loaded while the switch was off, or from an older save) the last stop counts as
  in the original. The place is cleared when the train is empty again, when a portal empties it, and at every freight
  stop while the switch is off. The last stop (AT 0x1E/0x1F) is still written as in 4.6.
- **Edge cases.** A full train whose stops may not unload runs full: no delivery, no revenue, only its running cost
  (no message). A load stop without material in range leaves the train empty (no charge, no pick-up place). An unload
  stop without free own land keeps the rest on board until the next allowed unload stop. Portals are not timetable
  rows: their swap (leave loaded → come back empty, leave empty → come back with n − 1 units) is unchanged.
- **Records.** Buying or selling a train resets its settings; a new station record starts with no settings; deleting
  a station record moves the settings of the later records down with them (`station_build.cpp`).
- **Command** `freight_stop {slot, stop, load, unload}` (load / unload 0 or 1): sets the two permissions of train slot
  0…29 at AS record `stop`. Refusals: `invalid_argument` (slot not a train slot, record outside 0…59 or not active,
  values not 0 / 1, a passenger train), `unavailable` (switch off), `slot_empty`, `no_effect` (already set). Journaled
  and replayed like every player command; mods may issue it.
- **Save.** The settings and pick-up places are stored in the sidecar object `"freight_stops"`
  ([`formats/saves.md`](formats/saves.md) 14a), written with the transport records. A game that switches the rule
  off keeps them (and the original, which never reads the sidecar, runs its automatic rule).
- **Mid-game.** The switch may change in a running game (`set_rule`, docs/modding/rules.md): from the next stop on.

### 4.7 Blocked vehicles *(code)*

r ∉ {0, −1, −2} (−3, −4): if the hour is 8, news event 3 is raised (`4d31:0852(3)`, a modal message; event 3 draws
no random number in `4d31:06ac`); state = 6. The call is made on **every** blocked turn during hour 8, but the news
routine shows event 3 only while its "shown" mark (bit 7 of `DS:0x5605 + 3`) is clear: showing it sets the mark and
its countdown `DS:0x5731 + 3` = `DS:0x556F[3]` (= 1 in the German build); the weekly countdown `4d31:1318` (Monday
0:00, [`city-and-market.md`](city-and-market.md) 6.4) runs it down and `4d31:04c8` clears the mark (unless the byte 3 occurs in `DS:0x5420..0x545E`, city-and-market.md
6.4). So the message
appears **at most once per week** (the first blocked turn in an 8 o'clock hour, then not again before the next
Monday 0:00) *(code)*. The remake should raise the event once and suppress repeats the same way. For −4 (and not −3): if the head cell is visible on screen and the
countdown is 0, `DS:0x0E02` = 3 (*hypothesis*: crash/jam sound or animation flag, UI). The vehicle retries on its
next turn. The vehicle step itself books no money, **but showing news 3 does**: its effect in `4d31:0852` is
sched 0x50 and **cash −500,000 units** (5 million DM, plain subtract), plus the A-IV share-price drop of its CJ bits
([`city-and-market.md`](city-and-market.md) 6.3) **(verified 2026-12-05: original news routine in the oracle; a second
call in the same week costs nothing, after the Monday countdown it costs 500,000 again)**. So a vehicle that is
blocked during some 8 o'clock hour every week costs 500,000 units per week.

### 4.8 Station records (complements saves.md 6) *(code)*

| Off | AS (60 B) | SB (52 B) |
|---|---|---|
| `0x00/0x01/0x02` | anchor x, y, **level** | same |
| `0x03` | bits 0–2 orientation (direction of the track cells), bits 4–6 size class | same |
| `0x04…0x0B` | 4 statistics (u16 big-endian): growth potential, passengers, revenue, freight (4.6) | same |
| `0x21` | hour of the last boarding (0 = none today) | same |
| `0x22…0x25` | TURN bit per slot 0…31 | `0x22…0x24` slots 30…49 |
| `0x26…0x29` | PM bit per slot | `0x26…0x28` |
| `0x2A…0x39` | departure nibble per slot | `0x2A…0x33` |
| `0x3A…0x3B` | track bytes for the 7 track cells (2-bit fields; 3 = non-platform, read with the shift quirk); set by the station stages of 3.8.4 | — |

### 4.9 Verification *(verified: oracle)*

`local/tmp/m6-transport/oracle_veh.py`: (1) `demand` (5.1) against `1bba:0926` on 3,000 random block values,
hours, day types and economy indices – 3,000/3,000; (2) the original `vehicle_step` run round robin for 44,928 ticks
(6 game days) on the Berlin snapshot with UI/sound/news routines stubbed: every income/expense booking per call
predicted by sections 4.4 and 4.6 (running cost, boarding cost, arrival revenue) and every boarded load matched
(152 arrivals, 154 boardings, 2,378 moves). The clock was advanced by the script without the hourly jobs, so
city-driven inputs stayed constant.

**Lock-step (2026-12-05)**, harness `local/tmp/m6-lockstep/`: the original `vehicle_step` in Unicorn is clocked
exactly like the remake's `sim run --map` (start 1 April year 1, 0:00, first slot = AV `0x0002`, one slot per tick,
day types, the 0:00 clearing of `0x21`/`0x1F…0x22`, economy index from the remake's own drift log; city blocks
rebuilt with the original `1bba:0182` – identical to the remake's rebuild on all tested maps, which also confirms
that blocks at the map's top/left edge simply skip negative coordinates and stop at 127) on the map files written
into the snapshot memory. Two comparisons: (1) the remake binary's trace events (arrivals with distance factor and
revenue, boardings with demand and f, stop lengths, portals, blocked turns, track-piece changes, all bookings per
hour) against the original: **identical** for 30 game days on all seven shipped maps with vehicles (Berlin, Göteborg,
Seattle, Wien, Paris, London, Washington – incl. freight, portals, slopes, a bus,
blocked trains; about 19,400 events and 66,700 moves) and for 6 days from the Berlin 10:00 snapshot; (2) a byte model of this text (`remake_model.py`)
against the original after **every tick**: AT, AS, SB, MR, DR, DC and the four booking sums identical for the same
30 days × 7 maps once the rules marked *(verified: lock-step)* in 3.6a, 4.1, 4.4 and 4.6 were applied (big-endian
day counters, 0xFE catalogue fill, reversal sprite codes, signed statistics cap, freight `stat(8) += 0`). The two
floppy maps installed as `C:MAP01` (Como) and `C:MAP02` (Vancouver, incl. a monorail) were added later: the byte model
is identical after every tick for 30 days on both (Como 20,129 moves / 704 arrivals, Vancouver 51,228 / 374) once
the unmasked station track test of 4.6 was applied; before, Vancouver diverged on day 1 at 19:00 (monorail slot 20
passed station 7 instead of stopping). Not covered by these maps: PB choices at road junctions, bus stops, news at
8:00, Super Project trains, stock on two levels.

Follow-up (same day): `local/tmp/m6-transport/oracle_build.py` – `land_class_price` 2,000/2,000, track step/land
cost `454e:25ec` 1,494/1,494 (cell helper replaced by a data-driven stub), drag price `454e:22f8` 1,500/1,500 (all
track tools, both modes, slope branch), `land_price` 800/800, station expansion prices `3c1f:0e26` 600/600;
`oracle_buy.py` – train buy + sell `33d2:0006` 300/300 (record fields, name, cash). Note for oracle work: Unicorn
caches translated code, so a routine patched after it has run once keeps the old code – stubs must read their return
value from memory or the emulator must be reloaded.

### 4.10 Stop list, route trace and router of the schedule windows *(code; verified: oracle)*

The original stores **no stop list per vehicle**: a vehicle's route is its junction choices (AP / PB bits, 3.5) and
its schedule is the per-station nibble / PM / TURN bits (4.6, 4.8). The schedule windows 34 / 39 (ui.md 16.4) build the
list they show by a dry run of the vehicle, and every edit that changes the route runs a router that rewrites the
junction choices. Remake: `src/sim/src/transport/schedule.cpp` (`stop_list`, `stop_list_extend`, `stop_edit`),
commands `schedule_stop`, `vehicle_rename`, `station_rename`.

**Rows** (`5c31:DDBE`, 28 rows of 6 bytes, count `6a1a:4B36`; 0xFF in byte 0 = empty row):

| Byte | Meaning |
|---|---|
| +0 | AS / SB record |
| +1 | flags: bit 0 timed departure (nibble 0..11 + PM), bit 1 one-hour stop (nibble 14), bit 2 TURN, bit 3 AB mark; 0 = DURCH (nibble 15) |
| +2 | arrival hour of the dry run |
| +3 | departure: hour + 1 (one-hour stop), PM·12 + nibble (timed), 15 (DURCH) |
| +4 | platform 0..4 (trains; 1f6e:1444 returns the track-cell index j, minus 1 for j > 2 and again for j > 5) |
| +5 | head direction at the stop |

The window keeps the last index `DS:0x46F2` = the last non-empty row, at least 8 (`36bd:2fc4`).

**Route trace** `3a59:02ea(slot)` (also used by the Spielinfo diagram): refused with error 6 for an empty slot and 7
for a vehicle not on the map (`DS:0x1E78`; the window shows message (0x17 trains / 0x1A buses, 0x7F + error)). It
copies the AT record, runs on the record itself and restores it, so the vehicle does not change, with one exception
below. Time base `6a1a:A22E` = hour·6 + sub-tick / 52; the trace's own counter `5c31:D77C` counts its turns.

1. `3a59:0528`: if the vehicle is stopped (countdown ≠ 0) its stop is the station of the stop test (trains: reversed
   once if the first test fails, error 3 when neither direction stands at a station; so a train waiting outside the
   map behind a portal gives error 3. **Modern run (#192, `RuleOptions::modern_construction`)**: such a train (flag
   bit 3) is stepped like a moving one instead, the step counting its wait down, so its list starts at its first stop
   after the return). Otherwise it is stepped with
   `3a59:1188` until the stop test hits a station (TURN bit set: reversed) – more than 5,000 steps: error 1; back at
   the start position and direction after having moved: −1 (no stop, empty list). Junction pieces met on the way are
   recorded (below).
2. The stop is recorded in route 63 of the trace tables (64 routes × 64 entries of 4 bytes `5c31:D72C`: station or
   60 + AP index (buses: 40 + PB index), byte +1 platform·16 + direction or the junction's choice, u16 time; counts
   `5c31:D748`) and becomes the target. `3a59:0b46` then steps on, with the game clock set to the trace time
   (`A22E` + counter) for every step, until it stops at the target again with the same platform and direction after
   having been elsewhere, or a stop or junction repeats (`3a59:0d4e`: same station and platform, and same direction
   when the look-ahead `6a1a:7772` = −1; junctions repeat only after 256 passes, `3a59:104e`); more than 20,000 steps:
   error 1, 64 entries: error 2.
3. The trace step `3a59:1188` is vehicle_step without money, passengers, other vehicles and TURN: countdown, speed
   delay, its own follower `3a59:1650` (4.3 without the blocking tests; a slope is left downwards when the next cell
   has no piece at this level; junction pieces 0x50..0x5F (trains) / 0x8E (buses) set `6a1a:7768` and the candidate
   directions `6a1a:A122..A126`: trains r & 7 and r ± 1 (+ for t < 0x58), buses r, r + 2, r − 2 when road_can_enter),
   dead end → reverse, map-edge portal → reverse with countdown 12 and AT flag 8, then the stop test (stop length into
   the countdown) and the departure look-ahead of 4.6 (−1 → reverse, `7772` = 0). At a junction `3a59:0e88` takes the
   vehicle's own choice: AP bit → A122 / A124 (a junction piece without AP record reads the word before A122 – the
   remake keeps the direction), buses the PB field rotated to the next existing candidate (none: error 3).
4. `3a59:0748` turns the entries into rows: from the AB station (AT 0x26 with direction AT 0x25) when it is in the
   trace, else from the first entry; **if the AB station is not in the trace, AT 0x26 is set to 0xFF and the trace runs
   again** (the one lasting change; the remake applies it when a schedule command runs). For every station entry:
   arrival hour = ((A22E + time + offset) / 6) mod 24; nibble 14 → flags 2, departure hour + 1; 15 → flags 0,
   departure 15; else flags 1, departure (PM·12 + nibble) mod 24 and the offset is reset; TURN → flags | 4 (flags 0
   becomes 2 first); the first row of an AB list | 8. When an AB list reaches the end of the entries it wraps to the
   entry equal to its last row (offset = time difference) and ends there. 28 rows: error 2.

**Window edits** (`36bd:0178`, ids ui.md 16.4; `row` = scroll top + selected row):

- **Actions** DURCH / NACH / UMKEHR / AB / 1 STUNDE = 0..4 (`36bd:301a` on a non-empty row): any action but 0 turns
  flags 0 into 2; 0 → flags 0 (and AT 0x26 = 0xFF if it was this station); 1 → flags (f & 2) | 1 (AT 0x26 as for 0);
  2 → f | 4; 3 → AB: bit 3 cleared in all rows, set in this one, AT 0x26 / 0x25 = station / direction; 4 → (f & 0xC)
  | 2. Then `36bd:318a(slot, row, 0)` writes the station bits by flags: 0 → TURN 0, nibble 15; 1, 3 → TURN 0, **time
  0:00** (nibble 0, PM 0, quirk); 2, 7, 10, 11 → nibble 14; 5 → TURN 1, time = row byte +3; 6 → TURN 1, nibble 14;
  4, 8, 9 → time = byte +3 (PM = t / 12, nibble = t mod 12).
- **SETZEN** (chooser 23, non-empty row): byte +3 = hour, flags (f & ~2) | 1, `318a(slot, row, 1)` → time written,
  TURN unchanged. **ALLE SET**: the same for every row from the first visible row up to the first empty row.
- **VERLÄNGERN** (last index < 27, row not empty): rows from the row on move down one; only byte 0 of the row becomes
  0xFF, bytes 1..5 stay (quirk). Nothing else: the empty row lives in the window until the next rebuild of the list.
- **LÖSCHEN** (no check of the row): rows below move up, the last index decreases, then the router runs for the row
  (mode 0).
- **Platform ▲ / ▼** (non-empty row, platform < 4 / > 0): the next platform with track in that direction from the
  station's mask AS 0x3A/0x3B & {1, 4, 0x40, 0x100, 0x1000} (`34c3:1ab0`); none: nothing; else row +4 = platform and
  the router runs with mode 1 / 2.
- **Station on the route map** (`36bd:28de`, the 255 × 121 map at (0x148, 0xEB), two pixels per column): the active
  station nearest to (x / 2, y + 6) by |dx| + |dy| replaces the row's station when it differs, router mode 0; on
  success the AB mark moves with it if AT 0x26 was the row's old station – also for an empty row when there is no AB
  mark (0xFF = 0xFF, quirk).
- After every edit the list is rebuilt (`36bd:3272`): a refused trace shows (0x17 / 0x1A, 0x7F + error), an empty list
  (.., 0x84).

**Router** `34c3:02fc(slot, row, mode)` (saves and restores the AT record; −2 shows message (.., 0x7F + error)):

1. `34c3:0434`: the previous row with another station (or the same station on another platform; then the platform is
   kept for the target) is the start: the vehicle is driven there by the trace loop in route 0 (`34c3:0230`, its last
   entry moved to route 63; failure: error 4); without one, route 63 gets a start entry 0xFF at the current position.
   Then the vehicle is routed to the row's station (`34c3:1b3a`) and from there to the next row with another station
   (mode 0). Target platform / direction: mode 0 any (0xFF), modes 1 / 2 the row's.
2. `34c3:1b3a` (up to 12 tries, else error 4): route 63 is copied to route 0, all marks cleared, its last entry
   re-entered with `34c3:0ab2` (TURN at that station: reverse); then `34c3:0660` sweeps: every live route (count ≠ 0,
   `5c31:D744` ≠ −1) loads its vehicle snapshot (`5c31:D772`, 0x30 bytes), takes one trace step and stores it; at a
   junction `34c3:07f6` records it and **branches**: trains keep the current AP choice and open a route with the other
   direction (`34c3:0f20`, choice ^ 1, countdown + 2), buses open routes for the other enterable directions
   (`34c3:1228`; `34c3:1554` prunes when fewer than 49 routes are free and the head is farther from the target than the
   best route end + 2); at a stop `34c3:0ab2` records it and branches TURN / no TURN. A route ends when it reaches an
   entry another route already marked; the first that reaches the target (station, platform or 0xFF, direction or
   0xFF or no look-ahead) wins; more than 999 sweeps: error 1; no live route: −1. Nothing found: mode 0 tries the next
   platform with track (`1ab0`, up to 4), then any platform and direction; mode 1 / 2 step the platform up / down
   (**a platform 0 decremented to 0xFF reads past the mask table and is accepted as "any platform"**, oracle; the word
   after the table, platform 5, reads 0); a −1 result is not an error for the caller.
3. `34c3:1744` writes the winner: for every entry before the last, junctions set the slot's AP bit / PB field to the
   route's choice (`34c3:00d8`; not for choices marked 0x80), stations get TURN = the route's choice, and stations
   the route passes without stopping (choice 0, not the AB station, not one of the part ends `AD2E..AD30`) become
   DURCH (TURN 0, nibble 15). `34c3:1f40` notes the first and last station of each routed part; only the first write
   advances the counter `AD31`, so the second part's first station overwrites the first part's last (quirk).

**Names**: the name buttons call `text_input(x, y, field, 17)` (`5560:000c`): on OK it writes 17 bytes (the text,
zero-padded) and a zero after them. Vehicles: AT 0x2E..0x3F. Stations and bus stops: record 0x10..0x20 **and 0x21 =
0, the last-boarding hour** (quirk: renaming a station clears its hour of the last boarding, AS/SB `+0x21`, so the next
train that day sees f = 12 again; verified: oracle, `5560:000c` writes max bytes + a zero). Typed letters overwrite at the cursor, BS deletes at the cursor *(oracle;
the remake's window 19 edits like a text field – only the result matters for the command)*.

**Verification** *(oracle, 2026-12-05)*: `local/tmp/sched/cmp_sched.py` runs `3a59:02ea`, the window handlers
`36bd:301a` / `318a` and `34c3:02fc` in Unicorn on the German maps 1, 2, 3, 5, 7, 8, 10 and the floppy maps 1–4 and
compares the AP / PB / AS / SB / AT bytes, the rebuilt rows and the messages with `openA4-cli construction-step` op
8: **1,160 cases, 0 differences** (traces of all placed vehicles; LÖSCHEN, platform ▲ / ▼, DURCH..1 STUNDE, SETZEN,
ALLE SET, station picks on rows 0–3); plus 132 cases on six mid-game snapshots. `o_rename.py`: text_input writes as
above. Not covered: buses at road junctions with more than one choice in a router run (no such map state), stack
contents read by the 0xFF platform (hypothesis), nibbles 12 / 13 (stop length 0 in the remake).

### 4.11 Schedule diagram (KURSBUCH) `diagram(slot)` (`3a59:02ea`) **[new 2026-12-05]** *(code; rows verified: oracle)*

The Spielinfo timetable (ui.md 17.3) does not read a stored timetable: it runs the vehicle along its line with a
simplified copy of the movement rules and lists the stops it reaches. The original runs the real AT record and puts
the saved copy back afterwards (`5c31:61C0`); nothing else of the game changes. A remake runs a copy.

**Clock.** start = hour × 6 + tick / 52 (`DS:0xA22E`); the step counter s (`5c31:D77C`, u16) counts turns.

**One turn of the copy** (`3a59:1188`): station hit := none; junction flag := 0. A running stop countdown (AT `0x19`)
or speed countdown (`0x1E`) is decremented and the turn ends; else the speed countdown is reloaded from `0x1D` and the
follower below runs from the head. On −1 the copy reverses (`1177:30e4`, sprite codes do not matter). On 0 or −2 the
cars and directions shift as in 4.4 step 2 (no money, no state byte); on −2 the copy reverses, waits **12** turns and
sets flag bit 3. Otherwise bit 3 is cleared and the stop test runs: trains (slots < 30 and > 49) `1f6e:1118`, buses
`1f6e:12da` (4.6; the stop length uses the copy's clock; nibble 15 gives 0 but **still counts as a stop**; for 12 and
13 the original's stop length is an unset word – the remake uses 0, *hypothesis*). The station and, for trains, the
platform index of `station_at` (track cell j, minus 1 for j > 2 and again for j > 5) are remembered. With a stop: the
terminus look-ahead of 4.6 – **for every vehicle, also buses and also with TURN** – from the head (2 cells for 2 cars,
1 for 3 or 4) with the follower below; −1 reverses the copy and marks "turned at a terminus"; the junction flag is
cleared and the countdown := stop length.

**Follower** (`3a59:1650`): like 4.3 but without vehicles, crossings, the bus crossing block and the slope pair check;
the descent at the next cell needs only "no piece at this level and level > 0" (no height or slope test). It sets the
junction flag when the entered piece is a switch 0x50…0x5F (train diagrams) or 0x8E (bus diagrams), and at a junction
(r / 16 = 2) notes the offered directions instead of choosing: trains a0 = r, a1 = r ± 1 (+ for t < 0x58); buses a0 =
r, a1 = r + 2, a2 = r − 2, each only if `road_can_enter` passes. The new direction is r.

**Junction choice** after a move with the junction flag (`3a59:0e88`): trains – if a0 exists, d[0] := a[AP choice bit]
(no AP record: the original reads the word before its list; the remake keeps a0); buses – the PB field f of the head
cell for the direction r (no record: nothing happens), then the first of a[f], a[f+1], a[f+2] (mod 3) that exists
(none: error 3). Then the pass is noted in the route list (below).

**Route list** (64 entries of 4 bytes, list 0x3F of `5c31:D72C`): stops (station, platform·16 + direction, s) and
junction passes (base + AP/PB record index, direction, pass count; base 60 for trains, 40 for buses). A stop entry is
always appended; it "repeats" when an earlier entry has the same station and platform and – unless the copy just
turned at a terminus – the same direction. A junction pass increments the count of every equal earlier pass and is
appended too; a count wrapping to 0 ends the run. The 64th entry is an error (2).

**Run** (`3a59:0402`, `0528`, `0b46`):

1. Empty slot: error 6, no rows. Not on the map: error 7, no rows.
2. To the first stop (clock standing at start): a moving vehicle takes turns (s + 1 each, more than 5,000: error 1)
   until a stop is hit – then a TURN bit reverses the copy – or until it is back on its head cell and direction after
   having left it (−1: no rows); a junction pass may end it as above. A stopped vehicle (countdown > 0) runs the stop
   test where it stands (trains: if nothing, reversed, tested and reversed back; nothing again: error 3).
3. The first stop is appended (platform 0 for buses) and remembered with its direction.
4. The round: before each turn the clock is set to (start + s); s + 1; more than 20,000: error 1. Each stop: a TURN
   bit reverses the copy unless it just turned at a terminus; the stop is appended; it ends the round when it is the
   first stop (station, platform for trains, direction) after another stop came in between, or when it repeats.
5. The rows (`3a59:0748`, at most 28 of 6 bytes at `5c31:DDBE`): from the entry the vehicle's link names (AT `0x26`
   station, `0x25` direction; 0xFF = from the first entry; a link that names no entry is set to 0xFF – in the original
   also in the game state – and the whole run is repeated from where the copy stands), junction entries skipped. Per
   stop: arrival = ((start + s + o) / 6) mod 24 (u16 division); nibble 14 → departure = arrival + 1, flags 2; 15 →
   departure 15, flags 0; else (also 12 and 13) departure = (PM·12 + nibble) mod 24, flags 1 and o := 0; TURN → flags
   | 4 (0 becomes 2 first); the first row of a linked list | 8. Row = (station, flags, arrival, departure, platform,
   direction). With a link the list wraps: after its end it continues behind the first entry equal to the last row's
   entry, o = s(last) − s(that entry).

Verified: the rows of 18 vehicle slots of four snapshots (Berlin twice, Seattle, Vienna) equal the original's (oracle
`3a59:02ea`, including platforms, wrap-free lists, the "not on the map" and "no stop" cases); bus diagrams and junction
passes are *code* only. Remake: `oa4::sim::transport::schedule_diagram` (`sim/transport/diagram.hpp`), the rows of
`stop_list` (4.10) – one trace for both windows, as in the original.

### 4.12 Port ships (`41ce`) **[new 2026-12-06]** *(code; verified: oracle lock-step, see the end)*

Every port with a way to the open sea (3.8.5e) owns a **ship record**; **one ship at a time** is under way. It sails in
from the map edge, slides sideways into its dock, trades material units there, stays a day, slides out and leaves the
map; then the next record's ship starts. A ship is **three track pieces at level 3** (DR sprites), written with the
track setter `set_piece` (3.6a), so it changes MR, DR and DC like any track, and the ship walk reads other ships'
pieces as obstacles. No random numbers, no news; the only money is the trade.

**State** (segment `6a1a`, saved in AV.DAT, saves.md 4.2; loaded verbatim at a new game, *verified*: the shipped maps
start with their ship where the AV puts it):

| Address | AV | Meaning |
|---|---|---|
| `0x6420` | `0x198C` | phase: −1 / 0 idle, 1 approach, 2 docking, 3 at the dock, 4 undocking, 5 leaving |
| `0x6422`, `0x6424` | `0x198E` | middle cell M of the ship |
| `0x6426` | `0x1992` | heading h (the bow points this way): 1, 3, 5 or 7 |
| `0x6428` | `0x1994` | cargo: material units on board, 0…2 |
| `0x642A` | `0x1996` | hour counter at the dock |
| `0x642C`, `0x6430` | `0x1998`, `0x199C` | bow cell B, stern cell S |
| `0x6434`…`0x643E` | `0x19A0`… | M, B, S before the last move (`41ce:0a96` copies them) |
| `0x6440` | `0x19AC` | index i of the record under way, 0…4 |
| `0x6442`…`0x6447` | `0x19AE` | never used |
| `0x6466 + 20 i` | `0x19B4 + 20 i` | record i: +0 in use (1), +2/+4 dock D, +6 shore direction d, +8/+A entry E, +C course c, +E/+10 edge cell G, +12 cargo flag f |

**Record** (`41ce:0008`, from the port tool, 3.8.5d): the first record with +0 = 0 gets in use = 1, D, d, f = 1, then
the plan `41ce:012a`. **Plan** (`41ce:012a`, also at every start): r = route(D, d) (`41ce:0254`, 3.8.5e); r < 0 →
nothing changes, answer −1. Else c = r & 7, n = r / 16, E = n + 1 steps from D in direction d, G = the first cell
outside 0…127 when walking from E in direction (c + 4) & 7 (at most 128 steps). The answer is **G's row** (the
original's return register), and only a negative answer counts as "no route" (*quirk*: a way out across the top edge,
row −1, never starts). **Removal** (`41ce:009c`, port removed at dock D): every record with dock D gets in use = 0;
if it is record i, the ship leaves (below), also when no trip is under way.

**Hourly step** `41ce:04ba` (main-loop step 13, after `vehicle_step`; acts only at sub-tick 7). Helpers: N(cell, dir) =
`cell_neighbour` (3.2); water(cell) = the level-3 test of 3.8.5e (`41ce:0e0a`: border rows/columns and off-map cells
are water, a water cell with a track piece reads as the piece); lane(cell, dir) = the cell and its next two cells in
dir are water (`41ce:0b48`); place(h, cell) = B = cell, M = N(B, h + 4), S = N(M, h + 4) (`41ce:0acc`); shift(dir) =
X = N(B, dir); lane(X, h + 4) ? place(h, X) : fail (`41ce:0a36`); turn = h += 4, swap B and S (`41ce:0834`); leave =
phase 5, and if h ≠ (c + 4) & 7: h = c, turn (`41ce:00ec`). Directions are taken & 7.

- **phase ≤ 0**: only at hour 14: the records after i (i + 1, …, wrapping after 4, i itself last) are searched for one
  in use; none → phase −1. Found: i = that record; plan; answer < 0 → stop (i stays changed). Else phase 1, M = B = S =
  G, h = c, cargo = 2f, counter 0, old cells = M (`41ce:03bc`).
- **1 approach**: cruise, draw; M on D + k·d for some k = 0…3 → phase 2, counter 0.
- **2 docking** (`41ce:08d8`): copy the old cells; M = D → phase 3 (counter 0), no draw. Else shift((d + 4) & 7) or
  leave; draw.
- **3 at the dock**: counter 0 → turn, trade, draw, counter 1. Else counter += 1; > 24 → phase 4, counter 0.
- **4 undocking** (`41ce:0878`): copy the old cells; M = E → phase 5. Else shift(d) or leave; draw.
- **5 leaving**: cruise, draw; M off the map (below) → phase 0, counter 0.
- any other phase: nothing. After phases 1…5: M.x or M.y < −1 or > 128 (`41ce:093e`) → phase 0, counter 0.

**Cruise** (`41ce:0968`): copy the old cells; X = N(B, h); X not water → X = N(B, h + 1), if not lane(X, h + 4) →
X = N(B, h − 1), if not lane(X, h + 4) → no move. Then place(h, X). Only a sidestep tests the whole lane; straight on
only the bow cell.

**Draw** (`41ce:0bb8`, phases 1…5 only): pieces (B, M, S) = h 1: 0x12, 0x13, 0x14; 3: 0x1A, 0x19, 0x18; 5: 0x14, 0x13,
0x12; 7: 0x18, 0x19, 0x1A (+3 = the empty variant: cargo 0 → B and S, cargo 1 → B). First every old cell (old B, M,
S, in this order) that is none of the new three gets `set_piece(·, 3, 0xFF)`, then B, M, S get their pieces;
`set_piece` refuses cells outside the map. Each change also redraws the cell (`152e:1444`, UI).

**Trade** (`41ce:06ee`, record i, radius 12 = `6a1a:9F86`, material sound on `6a1a:9B6A`; material_ring of 1.8 in
city-and-market.md at D, level 3):
- cargo 0: take mode (`6a1a:4B22` = 1), up to 2 units from the piles around the dock; left = units not found;
  `book_income(0, 90·(2 − left))`; cargo = 2 − left; f = 1 if left = 2 else 0.
- cargo > 0: deposit mode (`4B22` = 0, `5c31:DE8C` = 0: onto sprite-0x01 cells), cargo units; left = units not
  placed; `book_expense(2, 30·(2 − left))` (*quirk*: 2 − left also when 1 unit was on board); cargo = left; f = 0 if
  left = 2 else 1.

So a full ship (f = 1 → 2 units) unloads at 30 per unit; an empty one buys up to 2 units at 90 each. The arrival
(phase 2) and departure (phase 4) sounds `4820:0386` / `0388` (only when M is in view, `4390:13b4`) are empty routines
in this build.

**Verified** (2026-12-06): the long-parity session lock-step (the game session against the original's first new game
in the Unicorn oracle, compared every day at 0:00, ship words included) keeps the ship words, MR, DR, DC, the money
and `rand()` identical on **Wien for 400 days** and **Barcelona for 400 days**, on **Washington for 400 days** and on
**Vancouver until its bankruptcy (day 302)**; what still differs there are other known gaps (new-game counters,
category-0 subsidiaries, the second milestone machine), none caused by the ship. **Paris**: the ship words stay
identical until the takeover (day 223), but a train and the growth potential of stations 24/25 differ from 1 May
(the same with and without the ship model, so not caused by it; open). Headless DOSBox: the docked Paris ship
(heading 1, loaded) of an original save drawn by the remake is pixel-identical to the original's screen.

**Remake:** `oa4::sim::city::ships_tick` / `ship_add` / `ships_remove` (`sim/city/ships.hpp`), state in
`GameState::ships`, AV words in the codec; the port tool applies the record changes itself.

### 4.13 Airport planes (`4fa9`) **[new 2026-12-06]** *(code; verified: oracle lock-step, see the end)*

The airport owns **two planes**. Each one parks at its own cell, rolls ahead, climbs out of the map, stays away for a
while, comes back on a fixed line, descends and lands; every landing books **+700** (`book_income(2, 700)`, 7,000 DM).
A plane is **one map piece, sprite 0xC6**, written with the cell setter `1f6e:00aa` (DB, city-and-market.md 1.12)
when its level is above the parking cell's ground level, else with the track setter `1f6e:037e` (DR, 3.6a). So it
changes MB, MR, DB, DR and DC, is drawn by the map view in the usual cell and level order (no own draw order; a plane
in the air is a DB sprite of its level, on the ground a track piece), and the cell is redrawn (`152e:1444`, UI).
No random numbers, no news; the only money is the landing income.

**State** (saved in AV.DAT, saves.md 4.2; loaded verbatim at a new game: **Wien** and the floppy map **Vancouver**
start with planes): two records of 24 words in segment 5c31, P0 = `5c31:1AAC` (AV `0x192C`), P1 = `5c31:1A7C` (AV
`0x195C`), and the countdown `DS:0xAE40` (not saved; BSS, 0 at program start). All words are 16-bit and wrap.

| Offset | Meaning |
|---|---|
| `+0x00` | in use (1) |
| `+0x02` | heading, always 7 |
| `+0x04` | phase: −1 off, 1 parked, 2 take-off run, 3 climb-out, 4 away, 5 cruise, 6 descent |
| `+0x06` | counter (steps parked / away) |
| `+0x08`…`+0x0C` | cell x, y and level now (P) |
| `+0x0E`…`+0x12` | cell and level before the last step (Q) |
| `+0x14`, `+0x16` | parking cell H |
| `+0x18` | ground level g of H (`31c9:0008`, the lowest corner level) |
| `+0x1A`…`+0x1E` | entry cell E and its level |
| `+0x20` | phase after "away": 6 if the descent row is below the entry row, else 5 |
| `+0x22`, `+0x24` | lift-off cell T = 4 steps of direction 7 from H |
| `+0x26`, `+0x28` | descent cell D = 35 − 2g steps of direction 3 from H (none when ≤ 0) |
| `+0x2A` | steps since the approach began |
| `+0x2C`, `+0x2E` | never used |

**Placement** (`4fa9:0000(x, y)`, building tool 22 with the cursor cell, 3.8.5d, before the footprint is written):
c = (x, y) + 2 steps of direction 5 + 7 steps of direction 3 (`cell_neighbour`, 3.2); P0 is set up for H = c, then
P1 for H = c + 1 step of direction 5. Setup (`4fa9:00b0`): in use 1, heading 7, phase 4, counter 0, H, g, T, D;
then the entry search from H: up to 200 times { one step of direction 3; after the sixth pass the level rises by 1
(start g, at most 15) and, while below 15, one more step of direction 3; stop when x ≤ 0 or y > 142 }. Found: E =
that cell and level, `+0x20` as in the table, P = Q = E. Not found: phase −1. Building again overwrites both records;
`+0x2A` keeps its value.

**Tick** (`4fa9:0360`, main-loop step 12, every tick after `vehicle_step`): no airport (`DS:0x16A0` = 0) → **removal**
(below), every tick. Else countdown −= 1; at 0 P0 takes a step, at 6 P1; then a countdown below 1 becomes 11. So each
plane steps every 11 ticks (P1 six ticks before P0).

**Step** (`4fa9:03ba`, nothing when not in use or phase < 0):

- **1 parked**: counter −= 1 (at 50 a sound if the plane is in view, `4820:0382`, an empty routine); below 0 →
  phase 2.
- **4 away**: counter −= 1; below 0: the approach test (below); blocked → counter 100; free → counter 0, phase =
  `+0x20`, P = E, `+0x2A` = 0 (Q stays, nothing drawn).
- **2, 3, 5, 6**: the move (`4fa9:0696`): Q = P; `+0x2A` += 1; phase 6 with an odd `+0x2A` → nothing more (the
  descent moves every other step). Else P = one step of direction 7, then:
  - 2: P = T → phase 3;
  - 3: level += 1 (at most 15); x > 128 or y < 0 → phase 4, counter = A(`DS:0x1674`) + 10 · countdown with A = 700,
    600, 500, 400, 300 for city size 0…4 (else 200): P0 adds 0, P1 60;
  - 5: P = D → phase 6;
  - 6: level −= 1; if g > level: level = g, else one more step of direction 7; P = H → phase 1, counter 300 and
    **book_income(2, 700)**.

  Then the drawing.

**Drawing** (`4fa9:096a`, phases 1…6 except 4): the piece at Q is cleared (0xFF), then 0xC6 is written at P, each by
`4fa9:0a02(x, y, level, sprite)`: rows y ≥ 127 are folded up, d = (y − 126) / 2, y −= 2d, level −= d (the same screen
place one level lower); then nothing unless level ≥ 1 and the cell is on the map; then g < level → cell setter, else
track setter (g of the record the original's pointer `DS:0x76E2` names: the one stepping). Consequences (*quirks*):
the step that ends the climb-out (phase 3 → 4) draws nothing, so **the last piece of the climb-out stays on the map**
(Vancouver's map file has two, at (101, 0) and (102, 0), level 15: above the top of any view); a plane in the air
overwrites whatever DB sprite its cell has at that level and leaves 0xFF behind. The folding sends planes beyond the
bottom edge to rows 126 and 127; a full redraw never draws row 127 (maps.md, `152e:0330`), but the original's
single-cell repaint (`152e:1444`) does, so the original shows a plane on row 127 (and the cells it left there) until
the next full redraw. The remake redraws whole frames and follows the full-redraw rule: a plane on row 127 is not
shown (*verified*: headless DOSBox, a Wien plane at (101, 127), level 6: its top 2 pixel rows at the bottom of the
view are the only difference). **Decision (#68, 2026-12-07): not emulated, in Classic and Modern alike.** The
artefact is at most those 2 pixel rows, only while the view is scrolled to the map's bottom edge, only with a plane
at row 127, and only until the next full redraw; no plane or other sprite is ever recognisable there, so it is not
visible in practice (closed as not reproducible).

**Approach test** (`4fa9:051a`): blocked if the lane behind H (direction 3) or ahead of it (direction 7) is blocked.
Lane (`4fa9:056e`): from H at level g, 6 steps skipped, then up to 13 cells, each one step further and one level
higher: a cell with x ≤ 0, y ≤ 0, x > 126 or y > 125, or a level above 15 ends the test (free); a cell blocked as in
the Super Project test `4fa9:0600` (a DB sprite or, below level 12, a track piece at that level, or MA ≠ 0 with
ground + (MA & 8) > level; super-projects.md) makes it blocked.

**Removal** (`4fa9:0348`, from building tool 22's remove mode and every tick without an airport): both in-use words 0,
then both planes' P cells (P0 first) cleared through `4fa9:0a02` with g of the record the pointer last named (none
yet after a program start: undefined memory; the remake takes the record's own). The other words stay; the last
climb-out piece stays too.

**Quirk: a plane that never lands.** When the entry lies on the descent row (`+0x20` = 5 with E = D), the cruise moves
away from D at once. Wien's P0 does this from the start (H (107, 114), g 3, E = D = (92, 143)): it cruises along
direction 7 with wrapping 16-bit coordinates (the map file has it at (5512, −10696)) until it comes round to D after
2¹⁷ steps from E (≈ 192.5 game days; in a new game of Wien it lands on day 177, 25 September of year 1), lands like
the other, takes off and gets lost the same way again.

**Verified** (2026-12-06): oracle lock-step, the original's new game in Unicorn (`local/tmp/i54`, not published;
main-loop steps as the ship lock-step plus `4fa9:0360` every tick, `DS:0xAE40` = 0 at the start) against
`openA4-cli sim run` on the same map, compared every day at 0:00: both plane records (48 words) and the countdown
identical on **Wien for 251 days** (P1 lands about daily, P0 comes round on day 177) and on **Vancouver for 121
days** (30 days with landings); on Vancouver MB, MR, MH, MA, DB, DR, DC and the cash are identical too (on Wien the
maps and cash part for reasons outside the planes: the CLI's new-game set-up and town growth). Headless DOSBox
(vanilla EXE, Wien): a plane parked on the runway and one in the descent, the original's screen against
`openA4-cli map render --from-snapshot` of the same moment: the plane pixels are identical (the other differences
are animated lights of the airport and houses, and the row-127 repaint above).

**Remake:** `oa4::sim::city::planes_tick` / `planes_place` / `planes_remove` (`sim/city/planes.hpp`), state in
`GameState::planes`, AV words in the codec; building tool 22 applies placement and removal itself. The renderer needs
nothing extra: the planes are map pieces, drawn in Classic and Modern, widescreen and with HD art like every other
DB / DR sprite.

## 5. Passengers, freight and the city interface

### 5.1 Passenger demand `demand(x, y)` (`1bba:0926`) *(verified: oracle 3000/3000)*

Block b = (y / 8)·16 + x / 8 (16 × 16 blocks of 8 × 8 cells). From the block tables `6a1a:4818[b]` (low nibble A,
high nibble B) and `6a1a:4A18[b]` (C = sum of its two nibbles) (M7 fills them), the hourly profiles
H1 = `DS:0x395E[hour]`, H2 = `DS:0x3976[hour]` (signed bytes; H1 peaks 07–08 h, H2 peaks 18–19 h), the day type
`5c31:DDB4` and the economy index `DS:0x1C00`:

```
working day (0): s = (H1·B)/5 + (H2·B)/5 + H1·C + H2·A
other days:      s = (H1·C)/5 + (H1 + H2)·B + (H2·A)/5
demand = i16( (econ/10 + 13) × i16(s / 4) ) / 20          (16-bit, signed)
```

With the district nibbles of [`city-and-market.md`](city-and-market.md) 1.9: A = c0 (housing), B = c1 (tourism/shops),
C = c2 + c3 (offices + industry) *(static-read)*. Hourly profiles *(static-read, values)*:

| hour | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 | 20 | 21 | 22 | 23 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| H1 `395E` | 12 | 4 | 1 | 2 | 8 | 27 | 44 | **114** | 88 | 48 | 27 | 25 | 22 | 26 | 21 | 17 | 19 | 22 | 27 | 32 | 26 | 21 | 17 | 14 |
| H2 `3976` | 14 | 4 | 2 | 1 | 5 | 9 | 15 | 40 | 23 | 22 | 18 | 27 | 23 | 35 | 29 | 24 | 41 | 49 | 99 | **102** | 74 | 55 | 36 | 23 |

- **Night (01:00-04:59):** both profiles are 1...8 (never zero or negative; read from the EXE and from the running game's
  memory, identical), so the formula gives 2-8 % of the day's peak there: very little boarding, and in small blocks it rounds down to
  none (see the rounding note below). 23:00 and
  00:00 are 11-24 %. Check (integer formula, economy 100, typical blocks): a block with A = 2, B = 1, C = 2 still gives
  demand 6 at 01:00, 2 at 03:00 and 16 at 00:00 on a working day; only blocks with s < 4 (about A + C <= 1) round to 0 at
  02:00-03:00. **The boarded number rounds further** (`demand()` is integer; `load = p / 10`, so a train takes on passengers in
  tens): measured headless on the start maps (#335, `sim run` with the boarding trace, working day, 3 days each): in
  Berlin and London `demand()` is > 0 in 248-256 of the 256 blocks at every hour (busiest block 15-18 at
  02:00-03:00, 75-80 at 04:00, 131-156 at 00:00, 942-995 at 07:00); the stations' blocks give demand 2-14 at
  02:00-03:00, so a train takes 0 to 10 passengers there, but 30-100 at 23:00-01:00 and 04:00-06:00 (demand
  30-290). In Goeteborg's start map (city size 0, 12 populated blocks) only 2-3 blocks are > 0 at 02:00-03:00
  (peak 2-3): in a small city those hours really board nobody. The overlay is scaled to the busiest block (ui.md 20)
  and uses `demand_fine` (before the divisions), so it is never blank; it shows relative potential, which in small
  blocks is below one passenger.

Relative demand per hour in % of the block's own daily peak (linear, without the integer rounding; working day for
office/housing, a mixed block A = B = C is identical on every day type):

| hour | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 | 20 | 21 | 22 | 23 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| office (C only, working day) | 11 | 4 | 1 | 2 | 7 | 24 | 39 | **100** | 77 | 42 | 24 | 22 | 19 | 23 | 18 | 15 | 17 | 19 | 24 | 28 | 23 | 18 | 15 | 12 |
| housing (A only, working day) | 14 | 4 | 2 | 1 | 5 | 9 | 15 | 39 | 23 | 22 | 18 | 26 | 23 | 34 | 28 | 24 | 40 | 48 | 97 | **100** | 73 | 54 | 35 | 23 |
| mixed (A = B = C) | 17 | 5 | 2 | 2 | 8 | 23 | 38 | **100** | 72 | 45 | 29 | 34 | 29 | 40 | 32 | 27 | 39 | 46 | 82 | 87 | 65 | 49 | 34 | 24 |

- The morning peak 07–08 h is driven by H1 x workplaces (C); the evening peak 18–20 h by H2 x housing (A); shops and
  tourism (B) count 1/5 on working days but fully on Saturdays, Sundays, holidays and New Year.
- Boarding multiplies by f/12 (f = hours since the station's last boarding, 2…12, 12 for the first train of the day)
  and caps at capacity x cars x 2 and 2,500 (4.6).

### 5.2 Fares and travel time

There is **no time component** in the fare: revenue depends only on fare[model], the load and the cell distance
between consecutive stopping places (capped at 96 cells → d = 24). Waiting time enters only through the boarding
factor f (hours since the last boarding at that station, 2…12) *(code)*.

**Distance table `DS:0x4B04`** *(static-read; the formula of 4.6 is verified: oracle)*: d = min(24, (|x_last − x_s| +
|y_last − y_s|) / 4), T = `4B04[d]`, f = T / 5, q = max(1, f / 4) (the bytes after index 24 are unreachable):

| d | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 | 20 | 21 | 22 | 23 | 24 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| T | 1 | 20 | 30 | 40 | 50 | 60 | 70 | 80 | 90 | 100 | 110 | 120 | 130 | 150 | 170 | 190 | 200 | 210 | 215 | 220 | 225 | 230 | 240 | 245 | 255 |
| f | 0 | 4 | 6 | 8 | 10 | 12 | 14 | 16 | 18 | 20 | 22 | 24 | 26 | 30 | 34 | 38 | 40 | 42 | 43 | 44 | 45 | 46 | 48 | 49 | 51 |
| q | 1 | 1 | 1 | 2 | 2 | 3 | 3 | 4 | 4 | 5 | 5 | 6 | 6 | 7 | 8 | 9 | 10 | 10 | 10 | 11 | 11 | 11 | 12 | 12 | 12 |

- **Passengers** pay in steps of the cell distance |Δx| + |Δy|: x1 up to 11, x2 from 12, x3 from 20, then x4 28, x5 36,
  x6 44, x7 52, x8 56, x9 60, x10 64, x11 76, x12 (maximum) from 88; nothing changes beyond 96. The steepest gain is
  between d 12 and 16 (distance 48…64: q 6 to 10).
- **Freight** uses **f**, not q (4.6): income is roughly proportional to the table value; d = 0 (f = 0), i.e. a delivery
  less than 4 cells from the pick-up place, earns nothing.
- The base (x_last, y_last) is the last stopping place, and a **map-edge portal counts as a stop** (4.5): passengers
  who entered at a portal pay by the distance between the portal cell and the first station; a station far from the
  portal earns most (cap 96 cells).

### 5.3 Freight: material stock around stations (`1b60:02ae` → `02ec` → `03aa` → `0438`) *(code)*

- Parameters: mode 1 = take (load), 0 = deliver; search radius 18; a square spiral around the start cell: ring length
  1, 2, …, 18, two legs per ring in directions 1, 3, 5, 7 (starting with 1), stepping before each test (the start
  cell itself is not tested); at each cell up to min(remaining, 4) units are moved; stops when nothing remains.
- Per spiral cell the quota is q = min(remaining, 4); `1b60:03aa` offers q to **two levels in turn**: L then L + 1
  when L < 3, else the cell's ground level g (`31c9:0008`, min corner / 4 as maps.md) then level 2. The second level
  gets whatever the first left of q (if anything); a level that does not qualify leaves q untouched, it does **not**
  stop the cell. remaining −= what both levels moved *(code: `1b60:02ec`, `03aa`, `0438`)*.
- Per level (`1b60:0438`): nothing happens (q returned) outside the map, for q outside 1…4, or when the DB sprite at
  that level is not 1 (deliver) / not 1 or 0xB (take). The stock is the DR piece: 0xFF = 0, 0xFB…0xFE = 1…4 units.
  Deliver: if the piece is 0xFF or a stock piece, new = (0xFA if 0xFF else piece) + q, overflow above 0xFE stays in
  q; another piece (track) leaves q. Take: only on a stock piece, new = piece − q, below 0xFB → 0xFF with the shortfall
  left in q. A change rewrites the track entry (`1f6e:037e`), redraws and (sound flag) plays a sound when visible. A
  negative q is a dry run (same result, nothing written; not used by vehicles).
- The lock-step runs (4.9) cover 518 freight stops on five maps but no cell where both levels matter; that part is
  *(code)* only.
- Producers: subsidiaries (`1b60:0046`, M7) put stock next to factories (sprites 0x38 / 0x3B: up to 4 units,
  costs `book_expense(2, 2)` / `(2, 25)`, income `book_income(2, 25 × placed)`); construction consumes it (M7).

### 5.4 Interface to the city (M7) *(code; effect hypothesis)*

Transport reads: block tables `6a1a:4818/4A18`, `DS:0x1674`, economy index, day type. Transport writes for the city:
the station records (positions, size class, statistics) used by town growth (`town_growth_site` grows around
stations/sites), material stock, and the level-crossing pieces. Growth triggers themselves are M7.

## 6. Purchase, sale, placement

### 6.1 Buying and selling

- **Trains, monorails, freight trains** (tool 2, handler `33d2:0006`, display `33d2:03f2`) *(verified: oracle, 300
  random buy + sell pairs on the Berlin snapshot: record, price and cash exact)*. Buttons: 0x3EF/0x3F0 → mode
  `DS:0x1084` = 0 buy / 1 sell; 0x132…0x14F → slot `DS:0x1082` = 0…29; 0x1C8…0x1F1 → model `DS:0x1088` = 1…42
  (grid: 30 passenger trains, then the 2 monorails 31/32, then 10 freight trains); 0x3F2…0x3F5 → cars `DS:0x1086` =
  2…5 (the display sets 5 when the value is < 2); 0x3F6 = OK.
  - Price = `vehicle_book_value(model, n)` (`1177:386e`) = ((p·(n − 2) / g + p) × 333) / 4 with p =
    `DS:0x00EA[model]`, g = 3 for model < 33 else 6; **× 6/10 while the dialog is in sell mode** (`DS:0x1084` ≠ 0;
    the same flag makes the monthly vehicle valuation 60 %, economy.md 6: quirk). The flag is written only by the mode buttons and **stays after the window closes**; the remake sets it on `vehicle_sell` and clears it on `vehicle_buy` of a train slot (#248).
  - **Buy:** the slot must be empty (else message (0x19, 0x3C)); `cash_check_afford(price)`; the 64-byte record is
    zeroed; flags = 0x20 for freight models 33…42, plus `DS:0x00B2[slot] << 2`; model; n; state 1; speed delay
    `DS:0x007A[model]`; name (4.1); `book_expense(0, price)`. The train is not on the map yet.
  - **Sell:** the slot must hold a model (else 0x3D) and must not be on the map (else (0x16, 0x3E)); value = the sell
    mode price (60 % of the book value); record zeroed; `book_income(0, value)`.
- **Buses** (tool 7, `3465:000e`, slots 30…49): price = p × 25 / 4; sale value = p × 25 × 3 / 5 / 4. Buy: slot must be
  empty, `cash_check_afford`, record zeroed, model, n = 1, state 1, speed delay = `DS:0x007A[model]`, name
  `BUS nn`; `book_expense(1, price)`. Sell: the bus must not be on the map; quirk: `cash_check_afford(sale value)`
  is applied, so a bus cannot be sold while cash < its sale value; record zeroed; `book_income(1, value)`.

### 6.2 Placing and removing (tools 1 and 6, `42b4:0000`) *(code)*

Buttons: 0x132…0x14F → selected train slot 0…29 (`DS:0x1094`; tool 6: 0x132…0x145 → bus slot 30…49, `DS:0x1096`),
both also in `6a1a:A290`; 0x3E9/0x3EA → mode `6a1a:A28C` = 0 **place** / 1 **remove** (`DS:0x1098` / `0x109A`). Each
change recomputes the fee (`vehicle_place_fee` `42b4:0890`): `c = (DS:0x00EA[model] / 50) × n` (u16, model and n of
the **selected** slot), **doubled in remove mode**; shown as c / 4, kept in `DS:0xAD3A`.

**Place** (click on the map, selected slot not on the map):

1. Model 0 → message 0x3D. Allowed piece kinds by model: 1…30 and 33…42 → 1, 10, 11; 31/32 → 2; 43…52 → 6 and 2
   (quirk: a bus can be put on monorail track); refused (message `0x37 + (tool 6)`) on slopes (kind 4/8), sprite
   0x8E and switches 0x50…0x5F; other kinds → 0x39; an occupied cell → 0x3C.
2. Flags |= 0x11, state 2; the first direction d = 0…7 with `route_next(class, piece, d)` ≠ −1 is stored as d[n];
   then for j = n − 1 down to 0 the path follower (mode 0) steps one cell and car j / d[j] take the result, so the
   train is laid out on the n cells **ahead** of the clicked cell. If a step fails: message (0x16, 0x39), flags &=
   0x24, state 1 – nothing is booked.
3. On success: AT `0x26` = 0xFF, sound, `vehicle_reverse` (the train now faces the clicked cell; flag bit 4 back to
   0), reversal mark cleared, one `vehicle_step` with delay/countdown 0 (it enters the clicked cell), redraw,
   `book_expense(slot / 30, c / 4)`.

If the selected vehicle is already on the map, a click on one of its cars toggles its **reversal mark** (`DS:0xAD3E +
slot`, `42b4:080a`); closing tool 1 or 6 reverses every marked vehicle of slots 0…49 (`42b4:07e2`); opening clears
the marks (`42b4:07c6`).

**Slopes, issue #231** *(code; **verified in DOSBox 2026-12-08**, headless, Berlin, vanilla EXE)*: both tools refuse
slope pieces, so the owner's message is the original's behaviour. Placing a train (KIHA-40, 2 cars, unplaced slot, tool 1)
on the rail-slope cells (81,46) and (80,47) of Berlin (DR sprite 0x73 at level 0, nothing above) gave the secretary's
"WÄHLEN SIE BITTE EINEN ANDEREN STANDORT" (`DIALH.TXT` records 0x37 and 0x38 carry this text), no cash booked, the train
stays parked. A control click on the flat rail (82,42) (sprite 0x40) placed it at once (head on the clicked cell, second
car two cells away, fee booked). Removal: with a train record written onto the slope cell (81,46) by a memory poke (it
never ran there), the remove mode refused with "ACHTUNG, DER GEWÄHLTE STANDORT IST UNGEEIGNET" (0x39), no fee. Both
refusals match the remake. Placing next to a ramp works; the layout may run onto the ramp. Removal on a slope is
harmless for the sim (it only clears the record), so Modern allows it (`fix.transport.remove_on_slope`). **Placing on
a slope stays refused, also in Modern:** the car level byte holds a slope sub-step a = 1…4 (bits 4…7) that `follow`
advances per cell; the placement starts the layout at a = 0, which is no valid state on a slope cell, and the
sub-step of a clicked cell cannot be read from the cell alone (it depends on the chain of ramp cells from the flat
end). A guessed value would shift the level/height of the cars and, after `vehicle_reverse`, hit the 4.4 sprite quirk.

**A cell without any track piece** (open water, **verified in DOSBox 2026-12-08**) shows "ACHTUNG, HIER GIBT ES KEINE
EISENBAHNLINIE" (`DIALH.TXT` record 0x3F), not 0x39; the remake refuses every non-allowed piece with 0x39 (issue
#275). A click on a cell holding another train shows 0x3C "DIESE NUMMER WURDE BEREITS ZUGETEILT" (occupied cell). Refusal
messages only appear when the Message option (`DS:0x0EE0`) is on; with it off the click is silently ignored (the headless
instance's `DIP.DAT` had it off).

**Remove** (click on a vehicle): the piece must be of kind 1, 2, 6, 10 or 11 (else 0x39) and a vehicle must be there
(else (0x23, 0x46 / 0x47)); the train tool refuses buses (0x43), the bus tool trains (0x42), and slots 50/51 are
refused (0x54). Then flags &= 0x24 (bits 2, 5 kept), state 1, bytes 0x02…0x16, 0x18…0x1B and 0x1E…0x2D zeroed (model,
n, speed delay and name stay), redraw, `book_expense(v / 30, c / 4)` with v = the clicked vehicle. **Quirk:** c is
the fee of the vehicle **selected in the list**, not of the one removed.

### 6.3 Super Projects HGV and Schwebebahn (tools 25, 26; `5051`)

The whole Super Project behaviour (dialog, reduced-map pick, level choice, survey and cost lines, ACCEPT, the build
step `5051:0ede`, halts, completion `5051:1250`, the line guard, news, save words, quirks, editor contract) is in
[`super-projects.md`](super-projects.md) (SP.0, *verified: oracle and DOSBox*). Short form: project p = 0 is the HGV
(manual: Starlight; state `DS:0x1C02`), p = 1 the Schwebebahn (Mag-Lev; `DS:0x1C1A`); the line runs straight from an
edge of the reduced map to the opposite map edge, one cell per working day; on completion slot 50 / 51 gets the
project train (model 53 / 54, five cars at the last cell, map-edge portals 0x08 at both ends). Train-related details:

- **Stations on a finished line** *(verified: oracle `test_sp_station.py`, Seattle)*: the project track at level L + 1
  is ordinary straight rail 0x41/0x43 (tunnel mouths 0x45/0x47 do not qualify). The station tool accepts it, and the
  station stamping writes through `set_piece` (`1f6e:037e`), not the piece writer, so the Super Project guard of
  `454e:175a` (blocks the rail tools there) does not apply. It must be an **elevated type (T >= 4)** when L + 1 is above the
  ground, and the building row beside the line must be free. Run: line at level 4, type 5 station at (95, 64): built,
  240,075 units booked, five line cells became 0x80 station track. The Super Project train then **stops there and
  earns fares** like any train (30,000 turns: a stop and a booking at every pass in both directions; 960 units per
  arrival after the long run from the far portal, 80 after the 3-cell run from the near portal). Without a station
  on the line it never earns anything (both ends are portals, 4.5).
- **Stop length quirk** *(code `1f6e:11fb…1238`; **verified in DOSBox 2026-12-06**)*: the departure nibble of slots
  50/51 is read at `5c31:7C32 + 0x3C·st + slot/2` = `AS[st] + 0x43`, beyond the 60-byte record: **byte 7 of the next
  record** `AS[st + 1]`, i.e. the **high byte** of its u16 "passengers this month" counter (`+0x06`; low nibble for
  slot 50, high nibble for slot 51); for st = 59 it is byte 7 of AT slot 0 (car 1's level byte, AT follows AS at
  `5c31:8A18`). All of it is ordinary conventional memory with defined contents: the value is **deterministic** (no
  RNG, no uninitialised memory) but changes with the next station's traffic; the counters of all 60 records are cleared
  on the 1st of each month. The PM bit comes from the station's own byte `+0x2C` (bit 2 / 3; the default 0xEE gives
  PM). A station built on the line is appended as the last record, so the next record is empty, the nibble 0 and the
  train **waits until 12:00 at every stop** (up to 24 h); the same holds while the next station's counter stays below
  256. 12/13 give the undefined stop length of 4.6, 14 one hour, 15 no stop.
  DOSBox (headless, vanilla code + tick gate, Berlin save 15 June y1 with the finished Schwebebahn line, elevated
  station 33 built on it with the remake's editor at anchor (125, 39), slot 51 stepped 52 ticks at a time): arrivals
  at N = 0 and N = 9 gave countdowns **72 and 63** (departure 12:00); with `AS[34] + 7` poked to 0x5A the next arrival
  at N = 95 gave **7** = (12 + 5)·6 − 95 (the high nibble 5; the low nibble 10 would give 37, nibble 0 121). The remake
  (`station_stop` through `Network::far_byte`) gives the same values (`tests/sim/transport_movement_test.cpp`, and a
  `sim run` on the same save: every stop of slot 51 ends at 12:00).

## 7. Feeding the economy *(code)*

| Event | Booking | Category |
|---|---|---|
| arrival revenue (passengers) | `vehicle_book_income` | trains/monorails 0, buses 1 |
| freight delivery | `vehicle_book_income` | 0 |
| running cost every 10 moves | `vehicle_book_expense` n / 4n | 0 / 1 |
| boarding cost | `vehicle_book_expense` load/10/2 | 0 (also buses) |
| freight pick-up | `vehicle_book_expense` Δ/2 | 0 |
| train/monorail/freight train purchase / sale (60 %) | `book_expense` / `book_income` | 0 |
| bus purchase / sale | `book_expense` / `book_income` | 1 |
| placement / removal fee | `book_expense` | slot / 30 (trains 0, buses 1) |
| station expansion / reduction | `book_expense` | 0 |
| rail, rail tunnel/bridge, monorail track, rail slopes (build or remove) | `book_expense` | 0 |
| road, road tunnel/bridge, road slopes (build or remove) | `book_expense` | 1 |
| Super Project contract | `book_expense` | 0 |
| buildings, airport, port (tools 10…23, 3.8.5) | cash − cost, `DS:0x1374` += cost | construction line |
| station/stop upkeep, station value | daily / monthly ([economy.md](economy.md)) | 0 / 1 |

All `vehicle_book_*` calls also add to the vehicle's u16 daily counters and saturate cash like `book_income/expense`.

## 8. Quirks to reproduce in vanilla mode

1. Station track test shifts by j % 4 instead of 2·(j % 4) and tests the whole shifted byte, not a 2-bit field
   (4.6).
2. Schedule nibbles 12/13 leave the stop length to a stale stack word: 0 on flat track, 231 when the arrival move
   also booked running cost (trains, 4.6).
3. Super Project slots 50/51: TURN bit from the SB table, schedule nibbles/PM bits outside their AS record (index
   ≥ 32), slope sprite base 0x74.
4. Train station revenue statistic counts 4 × the booked income.
5. Boarding cost always category 0; freight income formula with two 16-bit multiplications.
6. `last_hour` = 0 at hour 0 is read as "no boarding today".
7. A vehicle can block itself (collision test includes its own cars).
8. Bus sale needs cash ≥ sale value; vehicle valuation ×0.6 while the train dialog is in sell mode.
9. Running cost: trains n units, buses 4n units per 10 moves.
10. Removal fee uses the vehicle selected in the list, not the removed one; remove mode doubles the fee (6.2).
11. Buses can be placed on monorail track (kind 2) (6.2).
12. Slope construction tests affordability with a quarter of the price (3.8.3); monorail track costs a flat
    125,000 units per drag plus land, whatever the length (3.8.2).
13. Track drag price: the step count is an i16 product before the level factor (overflow possible on very long
    tunnels); land is scaled by the same level factor (3.8.2).
14. Vehicle day counters `0x1F…0x22` are big-endian (4.1).
15. Reversal recomputes sprite codes with the unmasked level byte: cars on slope cells get code 0 (4.4).
16. Station statistics: signed 16-bit cap, so sums past 32,767 escape the 30,000 cap and then creep (+1 in the high
    byte per update, also for the freight `+= 0`) (4.6).
17. The catalogue setter fills a freed DR row with 0xFE and may free entry 0; it releases the old row before it
    copies the new one, also for a damaged count 0 (3.6a).
18. Bus boarding halves the demand with a logical shift of the u16 (negative demand → large value); portal loads
    compare unsigned (negative demand → full train) (4.5, 4.6).
19. News 3 (blocked at 8:00) at most once per week (4.7).
20. Track drag (3.8.2): `AP`/`PB` records are inserted/deleted before the piece writer runs and stay when it refuses;
    a cell whose old switch had no record loses the record inserted for its new switch at once; a cell that already
    has a record is not changed by a drag that would make it a switch again; new records are appended, not sorted.
21. The rail tool combines bridge pieces 0x7C…0x7F (third kind) with an index past the direction-set table (3.8.2a);
    a bridge drag over its own bridge pieces turns them into ordinary rail pieces 0x40…0x43.
22. Bridge pillars are left out under every third bridge cell (`5c31:DE86` ≡ 2 mod 3, counting skipped cells too)
    (3.8.2b).
23. Station / stop tool: affordability tests a quarter of the price, the full price is booked before the record is
    created; a failed record creation or map rebuild keeps the money (and leaves a station record without platforms)
    (3.8.4b).
24. Removing a station leaves plain rail (0x41/0x43) in its track rows (3.8.4a).
25. Slopes: the tools refuse to place **and** to remove a vehicle on a slope piece (kind 4/8; placing: message 0x37 / 0x38,
    removing: 0x39) (6.2). Modern `fix.transport.remove_on_slope` allows removal only; see the note in 6.2.

## 9. RNG and determinism (for bit-exact runs)

- No `random_range` call in `vehicle_step`, the follower, stations, demand, freight, purchase or placement *(code:
  call graph)*. The only reachable RNG user is the news handler: `4d31:0852` → `4d31:06ac` draws for some event ids,
  **not** for event 3 (blocked vehicle) *(code)*. Note: `4d31:06ac` is missing from the call-site table of
  [`rng.md`](rng.md).
- Every call of the building-tool handler `2282:000a` (tools 10…19, 22, 23) increments the RNG mix counter as its
  first statement, before any check, so refused clicks count *(code, verified: disassembly; remake: one step per click command, rng.md, #247)*; the track, slope, station-expansion, vehicle and Super Project handlers do not. Note: the counter
  lies at **`6a1a:762C`** (ES from `DS:0x6454` / `DS:0x6160`, both 6a1a in the snapshot), not in DGROUP as rng.md
  and labels.csv say.
- Undefined values the original stores: sprite codes of cars j ≥ n (4.4) and the stop length of nibbles 12/13 in
  untested frames (buses). The piece lookup `1f6e:0536` checks only level > 11 (→ 0xFF), not x/y or a negative level:
  an off-map cell reads another cell's MR entry (x = 128 is the next row's x = 0) or memory outside MR. Vehicles reach
  off-map cells only in look-aheads near portals; none of the lock-step runs did. A remake returning "no piece" there
  is a (documented) deviation.
- Start state: comparisons must start both sides from the same state. The first Berlin figures (remake 151 arrivals /
  151 boardings / 2,523 moves from the map file at 0:00, emulator 152 / 154 / 2,378 from the 10:00 snapshot) differed
  only for that reason; from the map file both give 151 / 151 / 2,523, from the snapshot both 152 / 154 / 2,505 (4.9).
- Determinism risks: the order of slots (one per tick, fixed), the 0:00 resets before the vehicle step, modal news
  windows (event 3 at 8:00) that stop the tick until dismissed, and UI-only branches (visibility tests) which must
  not change state (they only play sounds or set `DS:0x0E02`).

## 10. Open questions

- Closed 2026-12-05 (M9.0): track drag per cell, combination, junction records, piece writer and supports (3.8.2–
  3.8.2c), station / stop tool, records and stage map rebuild, `2142:135e` (3.8.4a–c), Super Project build step
  (6.3), `1f6e:0b48` = clearance (3.8.2), `1f6e:1a4e` = platform lookup (3.8.4a), tool 21 = bridge (3.8.2b).
- Closed 2026-12-05 (M9.1): the slope tool `454e:0b3c` (3.8.3, end search, checks, MH sub-steps, removal walk,
  booking).
- Closed 2026-12-05 (M9.1): the building tools and demolition (their remove mode) and the land tool (3.8.5;
  `DS:0x16A0` is the airport flag set by building tool 22, cleared by its removal; `DS:0x16A2` the port count).
- Closed 2026-12-05 (SP.0): `DS:0x5830/0x5832` (reduced-map start point of the Super Project pick) and the
  project-line protection ([`super-projects.md`](super-projects.md) 4.2, 7).
- Still open (#243): the monorail start on a
  station's fifth track and full `AP` / `PB` tables were not exercised by the oracle runs
  (3.8.2c); the UI parts of the drag (`454e:184a` preview, cursor picking) are described only as far as they choose
  the cells; off-map reads (cursor rows above the map, walks leaving the map) are left out of the oracle cases.
- Building tools (3.8.5), open: the ski-slope check reads an uninitialised local (−5 when it is 0; the remake and the
  oracle treat it as non-zero, which stack contents make it in the game is unknown); remove mode with L = −1 reads
  "level −1" (the previous byte of the cell's list) in the original, the remake refuses with −7; land rectangles
  with cells off the map read memory beyond the EMS frame (left out of the oracle); the port ships and the
  airport planes are modelled since 2026-12-06 (4.12, 4.13); `subsidiary_free` also
  sets `6a1a:A280` = 1 for towers (reader unknown).
- Closed 2026-12-05 (M9.1), the six questions found while implementing 3.8.2–3.8.4b (M8.0), all *code* and
  *verified: oracle* (3.8.2c, 3.8.4c): `tool_price(3/8)` is the live price word `DS:0x0F02[Σ DS:0x3DC4[0…k−1] + T]`
  (`2142:0c64` → `0d58`): stations 480 / 960, bus stops 2 / 10 (3.8.4); `DS:0x47CA`, `0x47DA`, `0x482A…0x485A` and
  the stage values are word arrays, `0x47C2`, `0x47C6`, `0x47E2`, `0x486A` byte arrays (3.8.4a); `5c31:DE86` is reset
  to 0 by every track drag that passes its start checks and counts every build-mode cell of every track tool, only the
  bridge supports read it (3.8.2b); the station tool's `land_price` area is (5, 1) / (1, 5) by ((T mod 4) + 1) & 2
  for stations and bus stops alike, the window's EXPAND area comes from `5c31:DE6A` (the last tool variant, quirk),
  and every catalogue test of these tools uses w·h = 5 (3.8.4); `1f6e:08f8` searches from min(view level, 11) down to
  0, `1f6e:05ec` from min(view level, 15) (3.8.4b); there is no 151st `PB` slot (3.8.2a), nothing to model.
- Also found by the M9.1 oracle and fixed in the remake: the cell-type setter's own rules (3.8.2b step 6), clearance
  of the same cell (3.8.2), the start kind of a slope top (3.8.2), the tunnel extent's first test and d = −1 (3.8.2),
  monorail combining under a sprite (3.8.2), crossings of the bridge tools (3.8.2), soil 0x0F under pillar-less
  bridge cells (3.8.2b), the shaft entrance on the ground level, −2 winning in the stage checks and the pseudo tool
  from the template sprite (3.8.4a).
- Slope edge cases (levels < 3 / tunnels) in the follower: decoded (4.3) but not exercised by the lock-step maps.
- Lock-step gaps (4.9, #221): PB choices at road junctions, bus stops (incl. nibbles 12/13 in `1f6e:12da`), news 3,
  Super Project trains, stock on two levels, a damaged DC count (3.6a) – need a save that contains them.

## 11. Requested in-game checks (DOSBox)

Done: items 1, 2, 3, 4 (closing and reopening), 5, 6, 7, 8 (fee, position), 10 (partly) and 11. Done in #243e: 9; in #243f: 10 (real EXPAND / REDUCE) and most of 12; in #243h: the slope click, the elevated drag at level 5, the bridge price and the road junction removal (item 12). Known limits (#243h, see the end of item 12): the bus
part of 4, station removal, the monorail start on a fifth track and a rail bridge that crosses water. Results of 2026-12-08 (headless DOSBox, German CD, Berlin save, vanilla EXE plus the
`tick-gate` test patch):

- **Item 7 verified.** Buying a KIHA-40 with 2 cars: dialog price 1,398,600 DM, cash fell by exactly 139,860 units; the same
  train unplaced, sell mode: dialog 839,160 DM (= 60 %), cash rose by 83,916 units. Slot choice in the dialog is by clicking
  the free slot first (without it KAUF does nothing); the price is shown in DM, cash is in units of 10 DM.
- **Item 8 verified (fee, position).** Place fee shown 160 DM, cash fell by 16 units (`DS:0xAD3A` = 66 = c, c / 4 = 16);
  remove mode shows 330 DM (c = 132, c / 4 = 33 units) and 33 units were booked: the remove fee is c doubled, then divided
  by 4, so it is not exactly twice the place fee. The head stood on the clicked cell, the second car two cells further
  (record cars (82,42), (82,40), directions 4). Not checked: that the train "moves at once", and quirk 10 (removed vehicle
  vs selected slot: both had the same model and cars, so the test cannot tell) *(hypothesis)*.
- **Item 1 verified (13 arrivals).** One Berlin day of three model-18 trains (fare `DS:0x0158[18]` = 990; distance table
  `DS:0x4B04` = 1, 20, 30, …, 255 as bytes), stepped 8 ticks at a time; per arrival the AS statistics and the cash change were
  compared: `stat(6)` rose by the load, `stat(4)` by 2 × load, `stat(8)` by R, and the cash by exactly R / 4 (truncated) in
  every case. R = fare × max(1, f / 4) × load / 100 held in all 13 (for example load 6, d = 6, q = 3: R = 178, income 44; load
  24, d = 3, q = 2: R = 475, income 118; load 1, d = 8, q = 4: R = 39, income 9). An arrival with load 0 changes no
  statistic and no cash (only the running cost, −3).
- **Item 2 verified.** Schedule bytes poked into the AS records (nibble `0x2A + slot/2`, AM/PM bit `0x26 + slot/8`, TURN bit
  `0x22 + slot/8`) for train slot 1: with 9 and PM at a station the train arrived at 18:40 (sub-tick 210) in state 4 with
  countdown **14** = D − N = 126 − 112 and left at 21:10; on the next day it arrived at 7:40 with countdown **80** =
  126 − 46. With nibble 15 at the next station on the line the train did not stop there at all (no state 3 / 4 between
  two stations, twice). With the TURN bit at the end station the train stopped one hour (countdown 6), its direction
  bytes went from 1 to 3 and it ran straight back to the station before the passed one instead of going on. Without any
  setting the stop is one hour (countdown 6, the default nibble 14).
- **Item 3 verified.** The bus purchase window opens from the KAUF button of the bus group (second group of the left
  panel, "Straßenbau" heading); the earlier note that it did not open was wrong (it needs a live click; Berlin has no bus
  stop and that does not matter). Price shown = p × 25 / 4 in DM × 10: model 43 (p = 500) 31,250 DM, model 47 (p = 2,150)
  134,370 DM; cash fell by exactly 13,437 units (13,437.5 truncated). Sell mode shows 80,620 DM = 8,062 units (p × 25 × 3 /
  5 / 4 truncated). With cash 8,000 (< 8,062) the sale was refused: the accountant's "BEDAURE, UNSERE MITTEL REICHEN FÜR
  DIESE OPERATION NICHT AUS", bus kept, cash unchanged; with cash 8,100 the sale paid +8,062 (cash 16,162) and the slot
  was empty. The `cash_check_afford(sale value)` quirk of 6.1 is real.
- **Item 6 verified (news 3).** Two trains stood blocked (state 6) head-on after the item 8 placements. Every Monday at 8:00
  (21 and 28 April, 5 and 12 May in the test, weekly afterwards) the n-tv accident report appeared ("ZUM GLÜCK KEINE OPFER BEI
  UNFALL"), then a secretary line ("DIESER UNFALL KANN UNSERE EINNAHMEN VERRINGERN"; the earlier run saw "MÖGE DIE
  UNTERSUCHUNG UNSERE UNSCHULD FESTSTELLEN"), and cash fell by exactly 500,000 units (9,449,508 to 8,949,508; the drop
  was visible only after the message was dismissed). A few days later a Focus cover ("A IV-GRUPPE NACH UNFALL ZU HOHER GELDSTRAFE
  VERURTEILT") and a secretary line about the stock exchange followed (the price drop of the CJ bits). Removing the two
  trains from the map stopped it. So once a week and 500,000 units as specified (city-and-market.md 6.3).
- **Item 10 partly verified (station window).** Clicking a station without a tool opens window 85 (no buttons: passengers,
  freight, revenue rank per month) for the small kinds (AS `+3` >> 4 < 4: Berlin's stations with kind 0x01…0x35, e.g.
  Lehrter Bahnhof, Putlitzstrasse) and the large window 86 only for the large kinds. So the small-station branch of the
  price (`base` = 400,000 for size class < 4, 3.8.4) is unreachable in the original: a small station cannot be expanded
  or reduced; the `tweak.larger_country_station` rule of #220 is an addition. Window 86 (shown after changing a small
  station's kind nibble to 5 and its platform field to 0x75/0x00 in memory): REDUCE 400,000 DM (= 800,000 / 5 / 4 units x 10)
  and EXPAND 2,000,750 DM (= (800,000 + land 300) / 4 units x 10), as specified. Clicking the buttons changed nothing (no
  cash, no platform bytes): the stage check refused silently on that artificial record, so the platform counts after each
  step and the real booking were not observed *(hypothesis: a real expanded station books price / 4)*.
- **Item 5 verified (2026-12-08, #243d).** A train record poked onto the rail next to Berlin's rail portal (head (3,87), level 3,
  directions 1; the three start trains never reach it) ran to the portal cell (0,80): at tick 221,364 (day 17 May, 11:xx) the
  record showed flags 0x0D (bit 3 set = away; state 2, countdown byte 147, directions already reversed to 5, head on (0,80)),
  and it came back at tick 229,320 (18 May, 12:xx), i.e. after **7,956 ticks = 25 hours**, flags 0x05, head (1,82), then ran
  the line back eastwards. The "returns loaded" part was not read out. The portal rail (0,80) is the only rail portal of
  Berlin; the others (0,74), (0,88), (0,90), (127,85), (127,109) have a road in front of them.
- **Item 4 verified for the train (2026-12-08, #243d).** The open crossing (27,86) (piece 0x87, MR word 0x0435) became the
  closed piece (MR word 0x0481) while the head of the train was still two to three cells before it (head at (25,87), model 1
  with 2 cars) and read open again once the train had passed (next sample, head at (30,80)). The bus wait (buses refuse
  0x88..0x8B) was not tried *(hypothesis)*. Test pitfall: live MR (`E400:0`) shows other EMS pages at times (words 0x0000 /
  0xD3D3), so read the cell several times.
- **Correction to item 10 (#243d).** Berlin's AS records 0..20 are **large** kinds (`+3` >> 4 = 4..7); only records 21..59 are
  small (0..3). The windows seen in #243c were those of the small ones. A click at the ground-cell mapping on the large
  stations (record 2 at (23,84), record 5 at (72,79), on the elevated line) opened nothing, so a real EXPAND / REDUCE with its
  booking and the platform counts (quirk 10) was done on a station built by hand in #243f (item 10 below); the screen cell has to follow the station's level (centre
  y = Y + 8 - 16 L).


1. Done (13 arrivals): arrival income at each station = fare × max(1, f/4) × load / 100 / 4.
2. Done: SCHEDULE departure time (stop lasts until that time), TURN reverses, PASS (nibble 15) runs through.
3. Done: bus price p × 25/4, sale 60 %, sale refused below the sale value.
4. Done for the train (a waiting bus is open): the closed piece appears 2 to 3 cells ahead and is reopened behind the train.
5. Done: the train vanishes at the portal cell for 25 h (7,956 ticks) and reappears at the cell before it, reversed.
6. Done: news 3 weekly, 500,000 units.
7. Done: train buy / unplaced sale.
8. Done (fee, position); open: quirk 10 (remove with another vehicle selected in the list).
9. Done (2026-12-08, #243e; flat ground and remove, headless Berlin, German CD): the price box shows only the total in DM
   (cost + land) x 10; the **cell count and the land share are not shown** while dragging (no other text or marker on screen).
   Read from the far data segment `6a1a` during the held drag: cost `6a1a:9B66` = 250 x s and land `6a1a:641C` as the
   formula says. Drag of 5 steps (6 cells): cost 1,250 + land 12 = 1,262 units, field "12,620"; 6 steps: 1,500 + 12 = 1,512,
   field "15,120". Remove mode over the same 5 steps: cost 250 (= 1,250 / 5) + land 12 (full) = 262, field "2,620". Booking:
   after confirming (two clicks: the first click after the drag only ends it) cash fell by 420 units where 4 of the 6 cells
   got a piece ((84,80), (85,80), (84,82), (84,86) in the saved MR/DR): 1,262 x built / visited with built = 2 fits 420
   (1,262 x 2 / 6 = 420.67), so part of the cells was skipped as the code says *(built count hypothesis: 4 pieces were
   written but some pieces may count once)*. Elevated (level 5) and bridge drag prices: read in #243h (item 12 below); the tunnel price in the Goeteborg check of 3.8.2 (263,250,080 DM at level 5).
10. Done (#243f, 2026-12-08, Goeteborg new game, headless DOSBox, vanilla EXE + `tick-gate`): a **large station built by the player**
    (BAHNHOF tool, type 5 = icon row 3 right; the tool numbers T = 2 * row + column; `DS:0x108A`) on five straight rails along
    a diagonal on flat ground (level 3). Price field 2,400,750 DM (= (960 x 1,000 / 4 + land 75) x 10 DM); one click booked
    exactly 240,075 units (the full shown price, as 3.8.4b says). Rails along the horizontal axis (piece 0x42) are never station
    rows (code -1 / -4 for every type there); the ghost is drawn to the right of the cursor and the status code `DS:0x47EA` is 0
    over a valid anchor. Window 86 (click on the station, no tool): stage 1 shows VERKL "-" and VERGR 2,000,750; **EXPAND booked
    200,075 units** (= (800,000 + land 300) / 4), platform word P (AS `+0x3A/+0x3B`) 0x0001 -> **0x0075** (rows 0..4: 3 track rows,
    1 platform row); stage 3 shows VERKL 400,000 and VERGR 2,000,750; the second EXPAND -> **0x1D75** (5 track rows, 2 platform
    rows), booked 200,075 again; stage 4 shows VERGR "-" and a click books nothing and changes nothing; **REDUCE** 400,000 DM
    booked 40,000 units each: 0x1D75 -> 0x0075 -> 0x0001; at stage 1 VERKL "-", a click does nothing. Cash differences read in the
    run were 10..20 units larger than the prices (the daily income and upkeep of the running game). The window closes at the click
    and the stage is applied at once (platform word changed when read one second later). Pitfall: after the clock tick
    a news cover may eat the click, and when other rails / roads lie in the rows the next stage is refused silently (cash and P
    unchanged), as 3.8.4a says. Removal of the station and a station next to five rails were not repeated.
11. Done 2026-12-05 (SP.0, [`super-projects.md`](super-projects.md) 10): Super Project cost lines, ACCEPT, one cell per
    working day, completion and the train in slot 50/51.
12. Done in #243f (Goeteborg, flat land, headless; rails and roads built with the real tools, cells read from the live MR / DR
    at the tick gate): **rail across a straight rail** (6-step drag, price 15,140 = 6 x 2,500 + land 140, as without a crossing):
    the crossing cell keeps its piece (0x42) and still counts as built, the whole price was booked (about 1,514 units); the 6
    other cells became 0x41. **Road across a rail** (a 6-step road drag over 0x41 in direction 3/7): 0x41 -> **0x85** (open
    level crossing); the cell where the road met a rail of the other axis (0x42) was left alone and not counted: booked
    1,297 units = 1,514 x 6 / 7 (7 cells visited, 6 built). **Road across road** (5 steps, 12,620): 0x8D -> **0x8E** (junction),
    the road's end cell 0x8D -> 0x90, the same drag over a rail 0x43 gave **0x87**; booked 1,051 units = 1,262 x 5 / 6. **Switch**:
    a 3-step horizontal rail whose two end cells lay on a straight 0x41 made both of them **switches** (0x5A and 0x55), price 7,580,
    booked 758; removing the same drag (price 1,580 = 150 + land 8 units, booked 158) turned 0x55 back into 0x41 and removed 0x5A
    with the branch (no straight left). All as 3.8.2 / 3.8.2a say. Not repeated in #243f: elevated / bridge / tunnel prices, slopes, the monorail start, the junction removal (see #243h).
    **#243h (Berlin new game, headless, vanilla + `tick-gate`; the pointer tool now has `--freeze`, so presses hit their cell):**
    - **Slope click verified (rail, variant 2 = piece 0x73, rising in direction 3).** Berlin's own ramp (cells (111,98), (110,99),
      (110,100), (109,101), level 3): a REMOVE click on any of its cells turned all four back to plain ground and cost **2,000 units**
      (= 40 x 1000 / 4 / 5, as 3.8.3); a BUILD click on the **first slope cell (111,98), the low end** rebuilt the four cells 0x73 and
      cost **10,000 units** (= 40 x 1000 / 4, no land part). On open land: a 2-cell rail (17,12) / (16,13) along 0x43, click on the cell
      beyond its SW end (16,14): cells (16,14), (15,15), (15,16), (14,17) = 0x73 at level 3, 10,000 units. A **second ramp straight on
      the top of the first** (click at the cell beyond the top, (14,18), pointer at the level-4 position): (14,18) ... (12,21) = 0x73 at
      level 4, again 10,000 units (c = 40 (L - 3) with L = 4 is 40 too), the ground cells under it got 0x3f support pieces. So a ramp needs
      no flat rail between two ramps. Not understood: on the Seattle map no slope click built anything at about 100 cursor cells around the SE
      end of a fresh 0x41 rail and around other ends (no message, no cash), and in Berlin a cursor over houses built nothing either; the
      four target cells must be free land (the refusals are silent in the preview) *(hypothesis)*.
    - **Elevated drag at level 5 verified.** Start press on the slope-top cell (12,21) drawn at level 5 (centre y = (y - vy - 1) x 8 + 24 - 16 L),
      drag of 2 steps along 0x43: price box **10,300 DM** = (2 x 250 x **2** + land 30) x 10, i.e. the factor L - 3 = 2 on cost **and** land
      (the same two-step drag on the ground costs 5,000 DM + land). Booking **686 units** = 1,030 x 2 / 3 (3 cells visited, the slope top is
      not rewritten, 2 built); cells (12,22), (11,23) = 0x43 at level 5, supports 0x3f at levels 3 and 4.
    - **Bridge price verified (level 4, end (104,111) of Berlin's elevated line, pointer on the end piece at the level-4 position).** Rail bridge
      drag of 3 steps: **375,180 DM** = (3 x 50 x 250 x 1 + land 18) x 10; booked **9,379 units** = 37,518 x 1 / 4 (only the start cell was
      written: the other three lay on land and were skipped, 3.8.2b); 4 steps: **500,180 DM**, booked 10,003 = 50,018 x 1 / 5, the start cell
      0x43 -> 0x5b. Pressing the bridge tool on the new level-5 rail end (11,23) showed only a dash (start refused, reason not found), so the
      L5 bridge multiplier and the pieces over **water** were not seen (no water cell lay on the dragged lines).
    - **Road junction removal verified.** A road drag across a road (0x8C) gave 0x8E at the crossing and 0x8D arms; a REMOVE drag over one arm
      cell and the junction turned 0x8E back into 0x8C and removed that arm cell (the arm beyond the junction stays), price box 580 DM, booked
      58 units (= 250 / 5 + land 8).
    - **Still not seen** (they stay covered by the oracle): station removal (no preview appeared for a rail drag in the second meadow tried,
      so no station could be laid), the monorail start on a fifth track (needs a station expanded twice at level 4 or higher, not attempted),
      a bridge over water, quirk 10 and the bus part of item 4.
    (#243g failed only because the pointer helper edge-scrolled the map; see `original/README.md`, "Mouse without edge scroll".)