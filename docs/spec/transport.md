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
| 50, 51 | the two **Super Project** trains: slot 50 = Starlight (model 53), slot 51 = Mag-Lev (model 54), created by the project code when the line reaches the map edge (6.3); class 3 | AS, but see quirks 4.6 | AP bit per slot |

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
| 10…19, 22, 23 | `2282:000a` | buildings, subsidiaries and the projects airport (22) and port (23) (price see 3.8.5) |
| 20 | `454e:1262` | **tunnel** (Project menu), rail or road by `DS:0x107E` |
| 21 | `454e:1262` | **bridge** (Project menu), rail or road by `DS:0x1080` |
| 24 | `454e:1262` | **monorail track** (Project menu) |
| 25, 26 | `5051:003c`, `5051:0918` | Super Projects Starlight / Mag-Lev (6.3) |

The track tools set the piece kinds they work with (`454e:1262`): main kind `5c31:032E`, slope kind `5c31:04C2`,
second kind `5c31:1A6E`, third kind `5c31:1ADE` (−9 = none) and the route class `5c31:DE7A`:
rail (k 0, k 21 rail) 1/4/5/9, class 0; road (k 5, k 21 road) 6/8/7/−9, class 1; tunnel rail −3/−9/5/−9, tunnel
road −4/−9/7/−9 (so the tunnel pieces are kind 5 = sprites 0x45/0x47 and kind 7 = 0x79/0x7B); monorail 2/−9/−9/−9,
class 2.

#### 3.8.2 Straight drag: rails, roads, tunnels, bridges, monorail (`454e:0006`) *(code; partly open)*

The start cell under the cursor gives the level: tunnel → the view's current level `DS:0x0ED4 + 2·view`; otherwise
the top occupied level of the cell (`1f6e:07e8`) or, if higher, the level of a matching track piece found from the
view level downwards (`1f6e:0996`). Start checks (messages are `show_message(0x14, id)`):

- **Remove mode:** rail/road tool: the piece must be of the tool's main, second or third kind or a level crossing
  (12, 13), not a tunnel piece (5/7) – else 0x28; tunnel tool: only kinds 5/7.
- **Build mode:** level 0…11 (else 0x39); rail must not start on a road, road slope, tunnel-road or monorail piece
  (kinds 6, 8, 7, 2 → 0x4F); road not on rail, rail slope, rail tunnel or monorail (1, 4, 5, 2 → 0x4F); monorail
  must start on monorail track (kind 2) or on a station track piece (kind 11) that `1f6e:1a4e` reports as platform
  index 4 = the **fifth platform** (else message (0x17, 0x61)), other pieces → 0x4F / 0x4E *(manual agrees)*;
  tunnel: at least one corner height must be ≥ 4 × level (the level lies inside the terrain), else 0x39.
- **Bridge and monorail:** the start level must be ≥ 4 (above ground) and `1f6e:0b48` > 0, else 0x4E (build) / 0x28
  (remove).

The drag follows one of the 8 directions (`1e54:070a`); per cell (`454e:0536…09b6`) a cell with a vehicle on it is
skipped; the new piece comes from per-direction tables (`DS:0x4B2E` rail, `0x4B36` bridge rail, `0x4B3E` road and
bridge road, `0x4B46` monorail; tunnel: `0x45 + 0x34·DS:0x107E + (d & 2)`); existing pieces are combined into
switches/crossings by the junction setters `1f6e:0f3c/0fa2/1006/1094` and written with `454e:1570` (track setter
`1f6e:037e`, DC counts). The detailed combination rules of `454e:0536…09b6` and `454e:1570` are **not decoded**
(open); the manual's rules (no right-angle crossings, crossings need two switch points, no diagonal roads) are the
reference *(manual)*.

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
1,350× (×3/×6/×9 on the underground levels 2/1/0), elevated levels L > 3 × (L − 3); removing costs one fifth and
refunds nothing.

**Booking** (`454e:09d6…0b2f`): `cash_check_afford(cost + land)` once before the first cell; if refused nothing
is built. After the drag `book_expense(c, (cost + land) × built / visited)` with `built` = cells actually changed
and `visited` = cells walked (+1); c = **0** for rail, rail tunnel, rail bridge and monorail, **1** for road, road
tunnel and road bridge *(code)*. Track construction therefore books like a vehicle expense of its category (no
`DS:0x1374` construction sum, unlike the building tools of 3.8.5).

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

#### 3.8.3 Slopes (`454e:0b3c`, rail/road variant 1…4) *(code; price verified: oracle)*

A slope is 4 cells long in direction 1, 3, 5, 7 for variant 1, 2, 3, 4, with the pieces `0x70 + 4·class + {0, 3, 1,
2}[variant−1]` (rail 0x70…0x73, road 0x74…0x77); the cells' MH bits 6–7 get the sub-step 0…3 (`5c31:D720` = MH
pointer). Build checks: both ends must connect (`route_next` ≠ −1 with an existing piece found by `1f6e:0996`; else
message `0x48 + class`), level < 11 (else 100); for each of the 4 cells: not cancelled by `2142:13b4(4, 1)`, MH bits
6–7 = 0 (else 0x4A, already a slope), no piece at L + 1 (else 0x4B), `cell_free` at L and L + 1 (else 0x7C), cell type
not 0x81 at level 3 (else 0x60, *hypothesis*: water). Remove: the piece must be the slope kind (4 / 8, else
`0x4C + class`), no vehicle on the 4 cells (else 99).

Price (`454e:22f8` second branch, no land part): `c = 120·(3 − L)` for L < 3, 40 for L = 3, `40·(L − 3)` above;
cost = c × 1000 (/5 when removing) / 4. Booking `book_expense(0 rail / 1 road, cost)`; **quirk:** the affordability
test uses cost / 4.

#### 3.8.4 Stations *(code; price verified: oracle)*

- Build price shown by `3c1f:0ab8`: `tool_price(3/8) × 1000 / 4` (/5 when removing) plus, when building,
  `land_price(anchor, w, h) / 4`; stored in `5c31:D730` / `5c31:1AE0`. The build handler `3c1f:0000` and its
  validity checks are **not decoded** (open; manual rules in [`manual-rules.md`](manual-rules.md) 4.2).
- **Station window** (`3c1f:0f8a`, from a click on a station): passengers today = AS/SB `+6` × 10, freight = AS `+0xA`
  × 2, rank = 1 + number of records with a larger `+8` (revenue) (`2142:1136`), name (button 1000).
- **Expand / reduce** (train stations; the price hook reads AS records only, so bus stops presumably have no such
  buttons – *hypothesis*): prices from `3c1f:0e26` *(verified: oracle 600/600)* with
  `base = 400,000` units if the size class (AS `+3` bits 4–6) < 4, else 800,000:
  - EXPAND (button 0x3EA): `6a1a:4B3E = base + land_price(anchor, w, h)` (w × h = 5 × 1 or 1 × 5 by orientation),
    0 when platform field 6 is already used (AS `+0x3B` & 0x30);
  - REDUCE (button 0x3E9): `6a1a:4B42 = base / 5`, 0 when platform field 1 is empty (AS `+0x3A` & 0x0C = 0).
  - Click: `cash_check_afford(price / 4)`, then `3c1f:1232 → 3c1f:1a36` applies a **stage**: expand = stage 3 (1 →
    4 platform cells) or 4 (→ 7; refused with result −23 when already full), reduce = stage 5 (7 → 4) or 6 (4 → 1;
    refused with −24); a refused stage books nothing. The platform bytes become `AS+0x3A = DS:0x4872[2·stage]`, `AS+0x3B = DS:0x4880[2·stage]`
    (stage 3: 0x75/0x00 = fields 1, 1, 3, 1; stage 4: 0x75/0x1D = 1, 1, 3, 1, 1, 3, 1; stage 1 = initial: 0x01) and
    `3c1f:15ae` rebuilds the map; on success `book_expense(0, price / 4)` (`6a1a:4B3A + 4·k`, k = 1 expand, 2 reduce).
  - `3c1f:1232` refuses while `2142:135e(w, h)` ≠ 0 (meaning open).
- Monthly station value and daily upkeep: [`economy.md`](economy.md) sections 4 and 6.

#### 3.8.5 Building tools (`2282:000a`; tools 10…19, 22, 23) *(code)*

Not transport, kept here because the old text mixed them up: the tool state (`DS:0x103C + 2k`) selects a category
and a building id (e.g. tool 22 airport = category 7, id 0xBA; tool 23 port = category 6, id 1). Price
(`2282:17a6`): `build = base(tool) × 1000 × 2` (÷ 10 for tool 0x17) and, in build mode, `land = land_price × 4`;
stored in `5c31:D73C` (build) and `5c31:DE6C` (land). `base(tool)` (`2142:0c64` → `2142:0d58`) = i16
`DS:0x0F02[group(tool) + variant]`, group offset = Σ of the counts `DS:0x3DC4[0…tool−1]`. **Booking**
(`2282:0c66…0cf0`): build mode: cash −= (build + land) (plain i32, no saturation) and the fiscal-year construction
sum `DS:0x1374` += the same ([`economy.md`](economy.md) 3.2); other branches: cash −= cost, or `book_expense(2,
cost)` (subsidiaries). Affordability first (`cash_check_afford`, message 0x0C). Details belong to M7.

## 4. Vehicle update `vehicle_step(slot)` (`4390:00e4`)

### 4.1 AT record (64 bytes) *(code; corrects saves.md 5)*

| Off | Meaning |
|---|---|
| `0x00` | flags: bit 0 on the map (otherwise skipped); bit 3 waiting outside the map (4.5); bit 4 toggled by every reversal; bit 5 = **freight model** (set at purchase for models 33…42, 6.1; selects the freight portal rule 4.5); bit 2 = byte `DS:0x00B2[slot]` at purchase (0 for slot 0, 1 for slots 1…29) – **no reader found** (scan of all flag-byte tests), so no effect; bits 2 and 5 survive removal from the map |
| `0x01` | model id |
| `0x02 + 3j` | car j = 0…4: x, y, level byte (bits 0–3 level, bits 4–7 slope sub-step); car 0 = head |
| `0x11…0x16` | direction history d[0…5]: d[0] = head's travel direction, shifted down one entry per move; the links between cars |
| `0x17` | number of cars n (1…5; the bus dialog sets 1); also the `vehicle_book_value` parameter |
| `0x18` | load: passengers / 10 for passenger vehicles, material units for freight |
| `0x19` | stop countdown in turns |
| `0x1A`, `0x1B` | x, y of the last stopping place (station anchor cell or map-edge cell) – the distance base for fares |
| `0x1C` | state: 1 = bought or removed from the map, 2 = placed/running, 3 = stopping (< 7 turns), 4 = stopping (≥ 7 turns), 6 = blocked; 0 for the Super Project trains until their first stop |
| `0x1D` | speed delay (from `DS:0x007A[model]`) |
| `0x1E` | speed countdown |
| `0x1F…0x22` | today's income (`0x1F/0x20`) and cost (`0x21/0x22`) counters, u16 **big-endian** (high byte first, `408a:0abc` / `408a:0b10`), wrapping at 16 bits, cleared at 0:00 ([`economy.md`](economy.md) 4) *(verified: lock-step)* |
| `0x23`, `0x24` | month mask: no update in month m if bit m−1 of the u16 is set (SPECIAL schedule) |
| `0x25`, `0x26` | schedule-diagram link (UI only): `0x26` = id of an entry of the 6-byte table `5c31:DDBE` (0xFF = none; set to 0xFF at placement), `0x25` = that entry's byte 5; written by the schedule windows (`36bd:301a`, `36bd:3666`, `3a59:0748`), read only by the diagram code (`3a59:0402`, `34c3:1744`); `vehicle_step` never reads them *(code)* |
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

`DS:0x1674` is the **city size class** 0…4 = min(Σ c5 / 300, 4) over the 256 city blocks, recomputed after every
full round of the hourly block update and at load ([`city-and-market.md`](city-and-market.md) 1.9) *(code)*. A
bigger city sends more passengers through the portals and shortens the wait (0: 255 turns, 4: 152 turns).

### 4.6 Stations: stop, schedule, revenue *(code; money verified: oracle)*

**Stop test** after a normal move (r = 0):

- Trains/monorails (`1f6e:1118`): with m = (n − 1) / 2, all d[0…n−1] must equal d[m] and d[m] must be odd (train
  straight along the station axis); station = `station_at(car m)` (`1f6e:1444`): the first AS record s (in table
  order, ending at the first record with byte 0 = 0) such that the car's (x, y, level byte) equals one of the
  station's track cells `anchor + (j+1)·dir` (j = 0…6, dir = `AS+3 & 7`, level = `AS+2`) whose track byte
  test passes: `(AS[0x3A + j/4] >> (j % 4))` must be ≠ 0 (else stop scanning this station) and ≠ 3 (quirk: shift by
  j % 4 instead of 2·(j % 4); the platform index returned is j minus 1 for j > 2 and minus 1 again for j > 5).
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

### 4.7 Blocked vehicles *(code)*

r ∉ {0, −1, −2} (−3, −4): if the hour is 8, news event 3 is raised (`4d31:0852(3)`, a modal message; event 3 draws
no random number in `4d31:06ac`); state = 6. The call is made on **every** blocked turn during hour 8, but the news
routine shows event 3 only while its "shown" mark (bit 7 of `DS:0x5605 + 3`) is clear: showing it sets the mark and
its countdown `DS:0x5731 + 3` = `DS:0x556F[3]` (= 1 in the German build); the weekly countdown `4d31:1318` (Monday
0:00, [`city-and-market.md`](city-and-market.md) 6.4) runs it down and `4d31:04c8` clears the mark. So the message
appears **at most once per week** (the first blocked turn in an 8 o'clock hour, then not again before the next
Monday 0:00) *(code)*. The remake should raise the event once and suppress repeats the same way. For −4 (and not −3): if the head cell is visible on screen and the
countdown is 0, `DS:0x0E02` = 3 (*hypothesis*: crash/jam sound or animation flag, UI). The vehicle retries on its
next turn. No money is booked.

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
day counters, 0xFE catalogue fill, reversal sprite codes, signed statistics cap, freight `stat(8) += 0`). Not covered
by these maps: PB choices at road junctions, bus stops, news at 8:00, monorails, Super Project trains, stock on two
levels.

Follow-up (same day): `local/tmp/m6-transport/oracle_build.py` – `land_class_price` 2,000/2,000, track step/land
cost `454e:25ec` 1,494/1,494 (cell helper replaced by a data-driven stub), drag price `454e:22f8` 1,500/1,500 (all
track tools, both modes, slope branch), `land_price` 800/800, station expansion prices `3c1f:0e26` 600/600;
`oracle_buy.py` – train buy + sell `33d2:0006` 300/300 (record fields, name, cash). Note for oracle work: Unicorn
caches translated code, so a routine patched after it has run once keeps the old code – stubs must read their return
value from memory or the emulator must be reloaded.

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

(*hypothesis*: A = homes, B = shops/leisure, C = offices/industry.)

### 5.2 Fares and travel time

There is **no time component** in the fare: revenue depends only on fare[model], the load and the cell distance
between consecutive stopping places (capped at 96 cells → d = 24). Waiting time enters only through the boarding
factor f (hours since the last boarding at that station, 2…12) *(code)*.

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
    the same flag makes the monthly vehicle valuation 60 %, economy.md 6: quirk).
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

**Remove** (click on a vehicle): the piece must be of kind 1, 2, 6, 10 or 11 (else 0x39) and a vehicle must be there
(else (0x23, 0x46 / 0x47)); the train tool refuses buses (0x43), the bus tool trains (0x42), and slots 50/51 are
refused (0x54). Then flags &= 0x24 (bits 2, 5 kept), state 1, bytes 0x02…0x16, 0x18…0x1B and 0x1E…0x2D zeroed (model,
n, speed delay and name stay), redraw, `book_expense(v / 30, c / 4)` with v = the clicked vehicle. **Quirk:** c is
the fee of the vehicle **selected in the list**, not of the one removed.

### 6.3 Super Projects: Starlight and Mag-Lev (tools 25, 26; `5051`) *(code; manual: [`manual-rules.md`](manual-rules.md) 3.3)*

Two projects p = 0 (Starlight, state `DS:0x1C02`, data `DS:0x1C04…0x1C18`) and p = 1 (Mag-Lev, `DS:0x1C1A`,
`DS:0x1C1C…0x1C30`); state 0 = none, 1 = under construction, 2 = finished.

- **Dialog** (`5051:003c` / `5051:0918`, only in state 0): buttons 1000/1001 choose the direction (0 → 3, 1 → 5,
  stored in `0x1C04`/`0x1C1C`); a point picked on the reduced map (`DS:0x5830/0x5832`) gives the start cell; `5051:02be`
  picks the project level: 3, or 4 if level 3 is blocked (the straight line to the map edge is tested at levels 3,
  4 and 5 by `5051:0312`; none free → message (0x16, 0x39)); the survey
  `5051:0d38` walks to the edge and returns the cell count n, the land sum `6a1a:753A` = Σ land_class_price and the
  terrain sum `5c31:1A5E` = Σ `DS:0x587A[terrain class]` (class from `5051:11b4`, 0…4). Cost lines (i16):
  Starlight: right of way `land + n`, R&D `15n`, foundations `50T + 30n`, infrastructure `land + 40T + 50n`,
  miscellaneous = infrastructure/10 + foundations/10 + R&D/10; total = Σ of the five × **2,500**. Mag-Lev: `land + n`, `30n`,
  `50T + 35n`, `land + 45T + 50n`, misc; total = Σ × **3,750**.
- **ACCEPT** (0x3EA): refused when both projects would start at the same cell with the same direction; then
  `cash_check_afford(total)`, `book_expense(0, total)`, state 1.
- **Construction:** working days only (day type ≠ 5, 6) at 16:00 sub-tick 55 (Starlight, `5051:0dee`) / 15:00 sub-tick
  21 (Mag-Lev, `5051:0e66`), main-loop steps 15/14: `5051:0ede` builds one cell (pieces in the 0x41…0x47 / 0x64…0x67
  ranges plus a sprite 0x1C above; exact choice open); it stops (returns −1, retried next day) when the next cell is
  occupied or not free; it returns 1 when the next cell would leave the map.
- **Completion** (`5051:1250`): state 2; track sprite 0x08 (map-edge portal) at the start cell and at the last cell,
  on the project level + 1; slot 50 (Starlight) / 51 (Mag-Lev) is set to flags 1, model 53 / 54, 5 cars
  all on the last cell, d[0…5] = the project direction. From then on the train runs like any vehicle (class 3:
  portals, stations, revenue); it cannot be sold or removed (6.2).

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

1. Station track test shifts by j % 4 instead of 2·(j % 4) (4.6).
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
17. The catalogue setter fills a freed DR row with 0xFE and may free entry 0 (3.6a).
18. Bus boarding halves the demand with a logical shift of the u16 (negative demand → large value); portal loads
    compare unsigned (negative demand → full train) (4.5, 4.6).
19. News 3 (blocked at 8:00) at most once per week (4.7).

## 9. RNG and determinism (for bit-exact runs)

- No `random_range` call in `vehicle_step`, the follower, stations, demand, freight, purchase or placement *(code:
  call graph)*. The only reachable RNG user is the news handler: `4d31:0852` → `4d31:06ac` draws for some event ids,
  **not** for event 3 (blocked vehicle) *(code)*. Note: `4d31:06ac` is missing from the call-site table of
  [`rng.md`](rng.md).
- Every call of the building-tool handler `2282:000a` (tools 10…19, 22, 23) increments the RNG mix counter
  *(code, rng.md)*; the track, slope, station-expansion, vehicle and Super Project handlers do not. Note: the counter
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

- Per-cell rules of the track drag (`454e:0536…09b6`, piece setter `454e:1570`, junction setters
  `1f6e:0f3c/0fa2/1006/1094`): how existing pieces combine into switches and crossings, which cells are skipped.
- Station building `3c1f:0000` (validity, booking) and the map rebuild of a stage `3c1f:15ae`; `2142:135e`.
- Super Project build step `5051:0ede`: exact pieces and the blocking tests; meaning of `DS:0x5830/0x5832`.
- `1f6e:0b48` (bridge/monorail height test) and `1f6e:1a4e` (station platform lookup) in detail.
- Slope edge cases (levels < 3 / tunnels) in the follower: decoded (4.3) but not exercised by the lock-step maps.
- Lock-step gaps (4.9): PB choices at road junctions, bus stops (incl. nibbles 12/13 in `1f6e:12da`), news 3,
  monorails, Super Project trains, stock on two levels – need a save that contains them.

## 11. Requested in-game checks (DOSBox)

1. Watch one Berlin train for a day: arrival income at each station = fare × max(1, f/4) × load / 100 / 4.
2. Set a departure time (SCHEDULE) and confirm the stop lasts until that time; TURN reverses at the station; PASS
   (nibble 15) runs through.
3. Buy a bus and sell it with little cash (sale refused), check price p × 25/4 and sale 60 %.
4. Let a train pass a level crossing: closed piece before, reopened after the last car; a bus waits.
5. Follow a train into a map-edge portal: it disappears for ≈ 25 h (Berlin) and returns loaded.
6. Block two trains head-on at 8:00: news 3 appears.
7. Buy a train (model, 5 cars): cash falls by the dialog price; sell it unplaced: cash rises by the shown 60 %.
8. Place a train: fee (p/50)·n/4 charged; it appears ahead of the clicked cell facing it and moves at once; remove it
   with another vehicle selected in the list and compare the fee charged (quirk 10).
9. Drag 10 cells of flat rail on own land at ground level: price shown = 9 steps × 250 + land; the same on level 4/5
   (elevated), a tunnel (underground view) and a bridge; remove a stretch (one fifth).
10. Station window: EXPAND price = (400,000 + land) / 4 for a small station, REDUCE = 80,000 / 4; check the platform
    count after each step.
11. Order Starlight: compare the five cost lines with 6.3; watch one cell per working day at 16:00 and the train
    appearing in slot 50 when the edge is reached.
