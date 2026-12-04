# Transport: tracks, vehicles, stations, passengers and freight (German CD build)

Work package M6 RE ([`../plan.md`](../plan.md) M6, [`../roadmap/dependencies.md`](../roadmap/dependencies.md)).
Behaviour description in our own words (clean-room rule, ADR 0009). Source: static analysis of `_.EXE.orig`
(sha256 `1348…f1ccd`, Ghidra text export + capstone), the snapshot `m3-berlin-start` (new game *Berlin*, 1 April
year 1, 10:00) and Unicorn runs of the original routines on that snapshot (`original/tools/oracle/`), 2026-12-04.

Markers: *(code)* read from the instructions, very likely right; *(verified: oracle)* the original routine was run in
the Unicorn emulator and matched the rule every time (count given); *(manual)* from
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
- `vehicle_step` is also called once from the vehicle placement handler (`4fa9:03ba` body, call at `42b4:04fe`)
  outside the round robin *(code; purpose hypothesis: initialise the placed vehicle)*.
- The transport code calls **no random numbers** in the normal flow; the only path to the RNG is the blocked-vehicle
  news (section 4.7) *(code)*. Section 9 lists everything that matters for bit-exact runs.

## 2. Vehicle classes, slots and model tables

### 2.1 Slots *(code)*

52 records of 64 bytes at `5c31:8A18 + 0x40·slot` (= `AT.DAT`).

| Slots | Use | Stations | Junction choices |
|---|---|---|---|
| 0…29 | trains (passenger, freight) | AS (60 records) | AP bit per slot |
| 30…49 | buses (`BUS 01…20`) | SB (40 records) | PB 2-bit field per slot |
| 50…51 | monorails *(hypothesis from the code paths; the purchase dialog for them was not read)* | AS, but see quirks 4.4 | AP bit per slot |

### 2.2 Model ids and class *(code)*

Model id = AT byte `+0x01` (0 = empty slot). `vehicle_class(model)` (`1e54:03f6`): 1…30 passenger trains → class 0
(rail), 31…32 monorails → class 2, 33…42 freight trains → class 0, 43…52 buses → class 1 (road), ≥ 53 → class 3
(not used by vehicles).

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
- Buses (slots 30…49): `PB` record (`1f6e:0c92`); field = (byte `3 + slot − 30` >> ((r/2)·2)) & 3 (`1f6e:0d58`), i.e.
  one 2-bit field per pair of incoming directions. 1 → r + 2, 2 → r − 2, else r (mod 8). Then the road check
  (3.6) is applied to that direction, then to r, r + 2, r − 2 in this order; the first passing direction wins; if none
  passes, r is used.
- Default (all maps): every choice 0 = "the most direct line" *(manual)*. Setters: `1f6e:0d9e`, `0e74`, `0f3c`,
  `0fa2`, `1006`, `1094` (indirect callers; PB setter bug see saves.md 7).

### 3.6 Road check `road_can_enter(x, y, level, d, class)` (`1177:355e`) *(code)*

Cell (x', y') = neighbour(d). Pass if the piece at (x', y', level) has kind 6, 7, 12 or 13, or kind 8 with
`MH(x', y')` bits 6–7 = 0; or, if level > 0 and the piece there is none of these, the piece at level − 1 has kind 8
and `MH` bits 6–7 = 3 (descending slope). In addition `route_next(class, that piece, d)` must not be −1.

### 3.7 Level crossings *(code)*

- Closing: before moving, rail vehicles of models 1…30 and 33…42 (not monorails, not buses) look up to 4 cells ahead
  with the path follower in look-ahead mode (4.3, mode 1). Whenever the next cell's piece is 0x85 or 0x87 (open
  crossing), that cell's piece is replaced by `0x88 + (t & 3)` (0x89 / 0x8B, closed) through the track setter
  `1f6e:037e` (catalogue change, DC counts change), and the cell is redrawn. The look-ahead continues while the
  follower returns 0 or "crossing" and stops at any other result.
- Opening: after a successful move, for the same vehicle classes, if the cell **vacated by the last car** holds a
  kind-13 piece, it becomes `0x84 + (t & 3)` (0x85 / 0x87).
- Buses refuse to enter pieces 0x88–0x8B (result "blocked", 4.3). A bus therefore waits while a train passes.

### 3.8 Building track, roads and stations *(code for the booking; costs partly open)*

Construction tool handler `2282:04d6` (called through `2282:000a`, which also increments the RNG mix counter
`DS:0x762C`, see [`rng.md`](rng.md)); current tool `DS:0x0E8E`.

- **Price shown and charged** (`2282:17a6`): `build = base(tool) × 1000 × 2` (÷ 10 for tool 0x17) and, for tools
  whose flag byte `DS:0x1002 + tool` is 0, `land = L × 4`; stored in `5c31:D73C` (build) and `5c31:DE6C` (land).
  `base(tool)` (`2142:0c64` → `2142:0d58`) = i16 `DS:0x0F02[group(tool) + variant]`, group offset = Σ of the counts
  `DS:0x3DC4[0…tool−1]`, variant from the tool state (`DS:0x108A` for tool 3, `DS:0x1092` for tool 8,
  `DS:0x103C + 2·tool` for tools 10…19, `DS:0x0FDC·5 + DS:0x1060` for tool 0x12 – which also scales by the
  tables `DS:0x0FE2`/`DS:0x0210`); L from `2142:0b6c` over the drag rectangle (*open*: its exact meaning; it is
  capped at 3 × 100).
- **Booking** (`2282:0c66…0cf0`): if the tool flag is 0: cash −= (build + land) (plain i32 subtraction, no
  saturation) and the fiscal-year construction sum `DS:0x1374` += the same (an expense line of the balance sheet,
  [`economy.md`](economy.md) 3.2); in a second branch only cash −= cost; in a third `book_expense(2, cost)`
  (subsidiaries). Affordability is checked first (`cash_check_afford`, message 0x0C) *(code)*.
- Validity rules (straight 5-block platform, no slopes/curves/switches for stations, bridges only at level 0 over
  water, no diagonal roads, crossings need two switch points, 13 levels above / 3 below) are stated by the manual
  *(manual)*; the checking code (`2282:19f4`, `1ca2`, `1ea6`, `2004…2b6a`, `1f6e:05ec/07e8/0852`) is **not yet
  decoded** (open).
- **Station expansion** (station window `3c1f:0f8a`): two buttons with prices `DS:0x4B3E`/`0x4B42` (computed by
  `3c1f:1232`, open); the chosen amount `/4` is checked and booked as `book_expense(0, DS:0x4B3A + 4·choice / 4)`
  *(code; price formula open)*.
- Monthly station value and daily upkeep: [`economy.md`](economy.md) sections 4 and 6.

## 4. Vehicle update `vehicle_step(slot)` (`4390:00e4`)

### 4.1 AT record (64 bytes) *(code; corrects saves.md 5)*

| Off | Meaning |
|---|---|
| `0x00` | flags: bit 0 on the map (otherwise skipped); bit 3 waiting outside the map (4.5); bit 4 toggled by every reversal; bit 5 "freight portal mode" (4.5; *hypothesis*: set for freight trains); bit 2 kept on removal (meaning open) |
| `0x01` | model id |
| `0x02 + 3j` | car j = 0…4: x, y, level byte (bits 0–3 level, bits 4–7 slope sub-step); car 0 = head |
| `0x11…0x16` | direction history d[0…5]: d[0] = head's travel direction, shifted down one entry per move; the links between cars |
| `0x17` | number of cars n (1…5; the bus dialog sets 1); also the `vehicle_book_value` parameter |
| `0x18` | load: passengers / 10 for passenger vehicles, material units for freight |
| `0x19` | stop countdown in turns |
| `0x1A`, `0x1B` | x, y of the last stopping place (station anchor cell or map-edge cell) – the distance base for fares |
| `0x1C` | state: 1 = bought/placed, 2 = running, 3 = stopping (< 7 turns), 4 = stopping (≥ 7 turns), 6 = blocked |
| `0x1D` | speed delay (from `DS:0x007A[model]`) |
| `0x1E` | speed countdown |
| `0x1F…0x22` | today's income / cost counters (u16, [`economy.md`](economy.md) 4) |
| `0x23`, `0x24` | month mask: no update in month m if bit m−1 of the u16 is set (SPECIAL schedule) |
| `0x25`, `0x26` | open (`0x26` = 0xFF in Berlin) |
| `0x27…0x2B` | car sprite codes (drawn as sprite 0x140 + code, maps.md) |
| `0x2C` | current station index (AS or SB) |
| `0x2D` | running-cost turn counter 0…9 |
| `0x2E…0x3F` | name (`TRAIN n`, `BUS nn`) |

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
   (x, y and level byte equal), else 0 (the train shrinks into the portal one car per move).
3. (x', y') = neighbour(d). Slope handling: if k0 is a slope, s0 > 0 and a = 4 → a = 0, L += 1 (top reached).
   Otherwise: if the piece at (x', y', L) has kind 0, L > 0, `MH(x', y')` bits 6–7 = 3 and the piece at
   (x', y', L−1) is a slope → a = 4, L −= 1 and skip step 4's adjustment; else if k0 and the next kind are both
   slopes with different step signs → return −1.
4. `t1` = piece at (x', y', L), `k1` its kind. Unless skipped: if k1 is a slope: a += its step; a < 1 → a = 4, L −= 1;
   a > 4 → a = 1, L += 1; otherwise (flat): if a > 1 then L += 1; a = 0. Clamp L to 0…11.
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
4. Sprite codes for every car (`1e54:000a` → `1e54:00a6`, from class, piece and direction; for freight models the
   code's high nibble also shows whether car j is loaded: `load ≥ j` – after a reversal counted from the other end);
   when a car's level byte has a sub-step, code = (code & 0xF0) + (piece − base) + 12 with base 0x70 for slots < 30,
   else 0x74 (also for monorail slots 50/51 – quirk). These codes are stored in AT and drawn (maps.md).
5. Crossing reopening on the vacated cell (3.7); redraw (`152e:2c94`, UI only).

**Reversal** `reverse(slot)` (`1177:30e4`): the n car positions and the n+1 directions d[0…n] are reversed in order,
then all six d[0…5] += 4 (mod 8), flag bit 4 toggles, sprite codes are recomputed *(code)*.

### 4.5 Map-edge portals (sprite 0x08) *(code)*

A train heading into a portal drains into it (4.3 step 2). When the last car is in, r = −2:

- reverse; if flag bit 5 is clear: passengers P = demand(head cell) × `DS:0x1674` × 2 + capacity[model] (16-bit),
  capped at capacity × n × 2 and at 2,500; load = P / 10. If bit 5 is set: load = 0 if it was non-zero, else n − 1
  (material bought outside the map: freight trains leave loaded and come back empty or the other way round).
- `0x1A/0x1B` = head cell; countdown = 128 / (`DS:0x1674` + 1) + 127 (byte; Berlin: `0x1674` = 4 → 152 turns
  ≈ 25 h 20 min); set flag bit 3 (no boarding while waiting; the next move clears it).

`DS:0x1674` is a city statistic recomputed after every round of the hourly city-block update (M7) *(code; meaning
open)*.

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
  - h = 12 or 13: w is an uninitialised stack value in the original (quirk; never produced by the UI as far as
    known).
- On a stop: d = min(24, (|x_last − x_s| + |y_last − y_s|) / 4) with (x_s, y_s) = station anchor (AS/SB bytes 0, 1)
  and (x_last, y_last) = AT `0x1A/0x1B`; **distance factor** f = `DS:0x4B04[d]` / 5 (table 1, 20, 30, …, 255;
  f = 0, 4, 6, …, 51); AT `0x1A/0x1B` = anchor; state = 3 if w < 7 else 4; countdown = w; `0x2C` = station index.
- **TURN bit**: bit (index % 8) of byte `0x22 + index/8` (AS for slots < 30; **SB for slots ≥ 30**, also for the
  monorail slots 50/51 with the AS index – quirk) → reverse now.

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
`((u16(fare × Δ) × f) mod 65536) / 150 >> 2` (two u16 MULs – quirk). Then `stat(10) += Δ`, `stat(4) += Δ`;
`stat(8) += 0`.

**Departure look-ahead** (trains/monorails only, when no TURN): from the head, step 2 cells ahead for n = 2, 1 cell
for n = 3 or 4, none for n = 1 or 5, then `follow(…, mode 1)`; −1 → reverse at the station (terminus).

**Boarding** happens later, on the turn the countdown reaches 3 (so stops shorter than 4 turns load nobody, and the
map-edge wait loads nothing), for non-freight vehicles without flag bit 3:

```
D = demand(head x, head y)                     (5.1; buses: D >> 1)
f = 12 if station.last_hour == 0 else clamp(u16(hour − station.last_hour), 2, 12)
P = u16(f × D) / 12 ; station.last_hour = hour
P = min(P, capacity[model] × n × 2, 2500)
load = P / 10
vehicle_book_expense(0, (2·(load / 10)) / 4)   # also for buses: category 0 (quirk)
stat(station, 6) += load
```

*(verified: oracle, 154 boardings)*. `station.last_hour` = AS/SB byte `0x21` (cleared for all stations every day at
0:00, so the first train of the day sees f = 12; also stays "0" when a train boards at hour 0 – quirk). A sound is
played when the station is visible (`4390:13b4`, `4820:02fa`; UI only).

**Station statistics** `stat(s, k) += v` (`4390:000c`): big-endian u16 at AS/SB offset k (4, 6, 8, 10), saturating at
30,000; trains use AS, buses SB. Day 1 at 0:00 clears offsets 6…0xB of every record; offset 4/5 is not cleared there
*(code; meaning of the four counters: hypothesis – 4 = passengers/freight handled, 6 = boarded, 8 = revenue, 10 =
freight)*.

### 4.7 Blocked vehicles *(code)*

r ∉ {0, −1, −2} (−3, −4): if the hour is 8, news event 3 is raised (`4d31:0852(3)`, a modal message; event 3 draws
no random number in `4d31:06ac`); state = 6. For −4 (and not −3): if the head cell is visible on screen and the
countdown is 0, `DS:0x0E02` = 3 (*hypothesis*: crash/jam sound or animation flag, UI). The vehicle retries on its
next turn. No money is booked.

### 4.8 Station records (complements saves.md 6) *(code)*

| Off | AS (60 B) | SB (52 B) |
|---|---|---|
| `0x00/0x01/0x02` | anchor x, y, **level** | same |
| `0x03` | bits 0–2 orientation (direction of the track cells), bits 4–6 size class | same |
| `0x04…0x0B` | 4 statistics (u16 big-endian) | same |
| `0x21` | hour of the last boarding (0 = none today) | same |
| `0x22…0x25` | TURN bit per slot 0…31 | `0x22…0x24` slots 30…49 |
| `0x26…0x29` | PM bit per slot | `0x26…0x28` |
| `0x2A…0x39` | departure nibble per slot | `0x2A…0x33` |
| `0x3A…0x3B` | track bytes for the 7 track cells (2-bit fields; 3 = non-platform, read with the shift quirk) | — |

### 4.9 Verification *(verified: oracle)*

`local/tmp/m6-transport/oracle_veh.py`: (1) `demand` (5.1) against `1bba:0926` on 3,000 random block values,
hours, day types and economy indices – 3,000/3,000; (2) the original `vehicle_step` run round robin for 44,928 ticks
(6 game days) on the Berlin snapshot with UI/sound/news routines stubbed: every income/expense booking per call
predicted by sections 4.4 and 4.6 (running cost, boarding cost, arrival revenue) and every boarded load matched
(152 arrivals, 154 boardings, 2,378 moves). The clock was advanced by the script without the hourly jobs, so
city-driven inputs stayed constant.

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
- Per cell (`1b60:0438`): only cells inside the map whose DB sprite at the level is 1 (yard; delivery) or 1 or 0xB
  (take). The stock is the DR piece: 0xFF = 0, 0xFB…0xFE = 1…4 units; delivering raises it up to 0xFE, taking lowers
  it to 0xFF. A change rewrites the track entry (`1f6e:037e`, catalogue/DC change) and redraws. `03aa` tries the
  given level and the one above for levels < 3, else the cell's ground level and then level 2 *(code; level rule
  partly open)*.
- Producers: subsidiaries (`1b60:0046`, M7) put stock next to factories (sprites 0x38 / 0x3B: up to 4 units,
  costs `book_expense(2, 2)` / `(2, 25)`, income `book_income(2, 25 × placed)`); construction consumes it (M7).

### 5.4 Interface to the city (M7) *(code; effect hypothesis)*

Transport reads: block tables `6a1a:4818/4A18`, `DS:0x1674`, economy index, day type. Transport writes for the city:
the station records (positions, size class, statistics) used by town growth (`town_growth_site` grows around
stations/sites), material stock, and the level-crossing pieces. Growth triggers themselves are M7.

## 6. Purchase, sale, placement

### 6.1 Prices *(code; book value verified: oracle in M4)*

- **Trains** (dialog `33d2:03f2`): price(model, n) = `vehicle_book_value(model, n)` (`1177:386e`) =
  ((p·(n − 2) / g + p) × 333) / 4 with p = `DS:0x00EA[model]`, g = 3 for model < 33 else 6; the dialog shows it
  ×6/10 when it is in **sell** mode (`DS:0x1084` ≠ 0) – the same flag makes the monthly vehicle valuation 60 %
  (economy.md 6: quirk, the asset value depends on the dialog mode). Default n = 5 when the dialog value is < 2.
  The booking site of a train purchase was not isolated yet (open).
- **Buses** (`3465:000e`, slots 30…49): price = p × 25 / 4; sale value = p × 25 × 3 / 5 / 4. Buy: slot must be
  empty, `cash_check_afford`, record zeroed, model, n = 1, state 1, speed delay = `DS:0x007A[model]`, name
  `BUS nn`; `book_expense(1, price)`. Sell: the bus must not be on the map; quirk: `cash_check_afford(sale value)`
  is applied, so a bus cannot be sold while cash < its sale value; record zeroed; `book_income(1, value)`.

### 6.2 Placing and removing (`4fa9:03ba` body at `42b4:…`) *(code; partly open)*

Fee c = (`DS:0x00EA[model]` / 50) × n (u16), doubled in the second mode (`42b4:0890`); booked as
`book_expense(slot / 30, c / 4)` (quirk: monorail slots 50/51 book to category 1, buses). Placement needs a rail/road
piece of kind 1, 2, 6, 10 or 11 and no vehicle on the cell *(manual: not on a switch, slope or platform)*; removal
clears the position block and keeps flag bits 2 and 5. One extra `vehicle_step` runs on placement (section 1).

## 7. Feeding the economy *(code)*

| Event | Booking | Category |
|---|---|---|
| arrival revenue (passengers) | `vehicle_book_income` | trains/monorails 0, buses 1 |
| freight delivery | `vehicle_book_income` | 0 |
| running cost every 10 moves | `vehicle_book_expense` n / 4n | 0 / 1 |
| boarding cost | `vehicle_book_expense` load/10/2 | 0 (also buses) |
| freight pick-up | `vehicle_book_expense` Δ/2 | 0 |
| bus purchase / sale | `book_expense` / `book_income` | 1 |
| placement fee | `book_expense` | slot / 30 |
| station expansion | `book_expense` | 0 |
| track/road/station construction | cash − cost, `DS:0x1374` += cost | construction line |
| station/stop upkeep, station value | daily / monthly ([economy.md](economy.md)) | 0 / 1 |

All `vehicle_book_*` calls also add to the vehicle's u16 daily counters and saturate cash like `book_income/expense`.

## 8. Quirks to reproduce in vanilla mode

1. Station track test shifts by j % 4 instead of 2·(j % 4) (4.6).
2. Schedule nibbles 12/13 give an undefined stop length (4.6).
3. Monorail slots 50/51: TURN bit from the SB table, schedule nibbles/PM bits outside their AS record (index ≥ 32),
   slope sprite base 0x74, placement fee to category 1.
4. Train station revenue statistic counts 4 × the booked income.
5. Boarding cost always category 0; freight income formula with two 16-bit multiplications.
6. `last_hour` = 0 at hour 0 is read as "no boarding today".
7. A vehicle can block itself (collision test includes its own cars).
8. Bus sale needs cash ≥ sale value; vehicle valuation ×0.6 while the train dialog is in sell mode.
9. Running cost: trains n units, buses 4n units per 10 moves.

## 9. RNG and determinism (for bit-exact runs)

- No `random_range` call in `vehicle_step`, the follower, stations, demand, freight, purchase or placement *(code:
  call graph)*. The only reachable RNG user is the news handler: `4d31:0852` → `4d31:06ac` draws for some event ids,
  **not** for event 3 (blocked vehicle) *(code)*. Note: `4d31:06ac` is missing from the call-site table of
  [`rng.md`](rng.md).
- Every construction action increments `DS:0x762C` (RNG mix counter) *(code, rng.md)*.
- Determinism risks: the order of slots (one per tick, fixed), the 0:00 resets before the vehicle step, modal news
  windows (event 3 at 8:00) that stop the tick until dismissed, and UI-only branches (visibility tests) which must
  not change state (they only play sounds or set `DS:0x0E02`).

## 10. Open questions

- Train purchase booking site and dialog (`42b4`/`4fa9` region, Ghidra merged it badly); monorail purchase slots.
- Construction validity rules and the land part `2142:0b6c`; station expansion prices (`3c1f:1232`).
- Exact meaning of the four station statistics and AT `0x25/0x26`, flag bits 2 and 5; `DS:0x1674`.
- Car sprite selection `1e54:00a6` in detail (visual and stored in AT).
- Slope edge cases (levels < 3 / tunnels) in the follower and in the freight level rule.

## 11. Requested in-game checks (DOSBox)

1. Watch one Berlin train for a day: arrival income at each station = fare × max(1, f/4) × load / 100 / 4.
2. Set a departure time (SCHEDULE) and confirm the stop lasts until that time; TURN reverses at the station; PASS
   (nibble 15) runs through.
3. Buy a bus and sell it with little cash (sale refused), check price p × 25/4 and sale 60 %.
4. Let a train pass a level crossing: closed piece before, reopened after the last car; a bus waits.
5. Follow a train into a map-edge portal: it disappears for ≈ 25 h (Berlin) and returns loaded.
6. Block two trains head-on at 8:00: news 3 appears.
