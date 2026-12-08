# Super Projects: HGV and Schwebebahn (German CD build)

Work package SP.0 ([`../design/super-project.md`](../design/super-project.md), roadmap M9.15): the complete behaviour of
the two Super Projects, from the dialog to the finished line and its train. Behaviour description in our own words
(clean-room rule, ADR 0009). Conventions as in [`transport.md`](transport.md): Ghidra addresses `SSSS:OOOO`, `DS:X` =
DGROUP, `5c31:X` / `6a1a:X` far data segments, money in units of 10 DM, i16 = signed 16-bit word, divisions truncate
toward zero; cells (x, y) and directions d as in [`transport.md`](transport.md) 3.2 (staggered grid; d = 3 goes to
x − 1 on even rows / same x on odd rows and y + 1, d = 5 to same x on even rows / x + 1 on odd rows and y + 1).

Markers: *(code)* read from the instructions; *(verified: oracle)* the original routine ran in the Unicorn emulator
against a model of this text (cases given); *(verified: DOSBox)* observed in the running original (headless DOSBox,
vanilla `_.EXE`, new game *Berlin*, 2026-12-05); *(hypothesis)* interpretation.

## 1. Names and ids

| | Project 0 | Project 1 |
|---|---|---|
| German build (menu, window caption) | **HGV** (HOCHGESCHWINDIGKEITSZUG) | **SCHWEBEBAHN** (SCHWEBE-B. in the menu) |
| English floppy build | EURO-TGV | MAG-LEV |
| manual / older spec text | Starlight | Mag-Lev |
| tool, window | 25, window 55 (handler `5051:003c`, opening `5051:03c0`) | 26, window 56 (`5051:0918`, opening `5051:0ba4`) |
| state word, record | `DS:0x1C02`, `DS:0x1C02…0x1C18` | `DS:0x1C1A`, `DS:0x1C1A…0x1C30` |
| build tick (main-loop step) | `5051:0dee`, Mon–Fri 16:00 sub-tick 55 (step 15) | `5051:0e66`, Mon–Fri 15:00 sub-tick 21 (step 14) |
| train | slot 50, model 53 | slot 51, model 54 |
| cost multiplier | 2,500 | 3,750 |

Both windows sit in the PROJEKT menu (lower left panel, `SUPERPROJEKT` group: HGV at (21, 376), SCHWEBE-B. at
(21, 397), cells 101 × 18) *(verified: DOSBox)*.

## 2. The project record (12 words per project; all saved)

p = 0 uses the left offsets, p = 1 the right ones. AV = offset in a save / map file `AV.DAT`
([`formats/saves.md`](formats/saves.md) 4.2).

| HGV `DS:` | AV | Schwebebahn `DS:` | AV | Meaning |
|---|---|---|---|---|
| `0x1C02` | `0x12CA` | `0x1C1A` | `0x12E0` | state: 0 none, 1 under construction, 2 finished |
| `0x1C04` | `0x12CC` | `0x1C1C` | `0x12E2` | direction flag: 0 → d = 3, 1 → d = 5 |
| `0x1C06` | `0x12CE` | `0x1C1E` | `0x12E4` | project level L (3 or 4); −1 = no valid pick (new game, refused pick) |
| `0x1C08`, `0x1C0A` | `0x12D0`, `0x12D2` | `0x1C20`, `0x1C22` | `0x12E6`, `0x12E8` | picked point P = (column, reduced-map row) – **not a cell of the line**: the start cell is S = (P.x, P.y + 6) |
| `0x1C0C`, `0x1C0E` | `0x12D4`, `0x12D6` | `0x1C24`, `0x1C26` | `0x12EA`, `0x12EC` | head cell H (= S at ACCEPT; advanced by the build step; the last cell when finished) |
| `0x1C10` | `0x12F6` | `0x1C28` | `0x12F8` | cost line 1 (right of way, WEGERECHTE) |
| `0x1C12` | `0x12D8` | `0x1C2A` | `0x12EE` | cost line 2 (research and development, FORSCHUNG/ENTW) |
| `0x1C14` | `0x12DA` | `0x1C2C` | `0x12F0` | cost line 3 (foundations, FUNDAMENTE) |
| `0x1C16` | `0x12DC` | `0x1C2E` | `0x12F2` | cost line 4 (infrastructure, INFRASTRUKTUR) |
| `0x1C18` | `0x12DE` | `0x1C30` | `0x12F4` | cost line 5 (miscellaneous, SONST. KOSTEN) |

*(code: save writer `55c5:0e7d…`, loader `55c5:2275…`, both in this order: 0x1C02…0x1C0E, 0x1C12…0x1C18, 0x1C1A…0x1C26,
0x1C2A…0x1C30, then 0x1C10, 0x1C28; verified: DOSBox – the Berlin map file holds HGV (0, 0, −1, P (15, 0), H (15, 6),
lines 60, 450, 2,400, 2,730, 558) and the game had exactly these words after *Neues Spiel*)*. The cost lines are only
read by the window and by ACCEPT. The shipped maps carry stale dialog values in state 0 (Berlin: both projects;
Como: the values seen in the catalogue capture), which the window shows until the first pick.

Other game state the projects touch: the map (pieces, section 5), the AT records of slots 50/51 (section 6), the news
flags of events 0x2D / 0x55 (section 4.6). No other routine reads the 24 words *(code: search of all exported
functions for the addresses; only `5051`, the save/load code and the line guard `454e:175a`)*.

**New game:** `5051:000c` sets L = −1 for every project in state 0; nothing else *(code)*. Map files are loaded
first, so a map could ship a project in state 1 or 2 *(code)*. No CD map does; the floppy-only **Vancouver** ships
the HGV finished (state 2, direction flag 0, L = 4, P (45, 0), H (0, 90)) with its train in AT slot 50 (model 53) and
map-edge portals at both ends *(data: the map file, 2026-12-07)*.

## 3. Life cycle

0 → (ACCEPT) 1 → (line reaches the map edge) 2. There is no cancel, pause, removal or sale: once accepted, the money
is gone and the build step runs every working day until the edge; a blocked cell only delays it (section 5.3). The
train of a finished project cannot be sold or removed (refusal 0x54 of the vehicle tool, [`transport.md`](transport.md)
6.2).

## 4. The dialog (windows 55 / 56)

### 4.1 Opening and display *(code; verified: DOSBox)*

The opening entry draws the window and redraws the stored line: the reduced map gets the line through the start point
`(2·P.x + 25, P.y + 70)` (marked as picked), the direction button of the stored flag is highlighted (state 0 only),
and the five cost lines are printed as **line × multiplier** and the total as **(i16 sum of the lines) × multiplier**,
shown in DM (×10). In state 1 the direction-button row is replaced by the label **GEPLANTE STRECKE** and the ANNEHMEN
row by **DERZEIT IN BAU**; in state 2 by **FERTIGE STRECKE** / **PROJEKT FERTIG**. The handler ignores all input
while the state is not 0. The simulation does not advance while the window is open *(verified: DOSBox: date and
sub-tick unchanged across a minute of dialog input)*.

HGV only: opening the window (and the redraw after ACCEPT) in state 1 raises news **0x2D**, in state 2 news **0x55**
(section 4.6). The Schwebebahn window raises no news.

### 4.2 Reduced map and direction *(code; verified: oracle, DOSBox)*

- Buttons 1000 / 1001 (left / right arrow of ROUTENPLAN) set the direction flag to 0 / 1 (d = 3: the line runs from
  upper right to lower left on the reduced map; d = 5: upper left to lower right). Only these two diagonal axes
  exist; there is no rotation beyond them.
- The reduced map (`3df6:0b4c`) is drawn at screen (25, 70): **rows 6…126** of the map, one pixel per row
  (screen y = 70 + row − 6), two pixels per column (x = 25 + 2·column, odd rows shifted one pixel). Rows 0…5 and
  127 are not shown.
- On every input event the handler takes the cursor (u, w) = (mouse x − 25, mouse y − 70). Outside 0 ≤ u < 255,
  0 ≤ w < 121 it only erases a hover line. Inside it computes the 45° diagonal through the cursor: with u' = u for
  flag 1 and u' = 254 − u for flag 0, the start point is (u' − w, 0) if w < u', else (0, w − u'); the end point is
  (254, w − u' + 254) if 254 − u' < 120 − w, else (u' − w + 120, 120); flag 0 mirrors both x back (254 − x). The line
  between them is drawn as hover preview (colour 0x90) whenever the start point changes; the pick draws it in 0xB7.
  The start point is kept in `DS:0x5830/0x5832` (screen coordinates, end point `0x5834/0x5836`, hover flag
  `0x5838`; UI state only).
- A pick happens when the left button is down (`DS:0x0DBE` = 1) inside the map: **P = ((start x − 25) / 2, start y −
  70)**, start cell **S = (P.x, P.y + 6)**. So the line always begins on the edge of the reduced map: on row 6
  (P.y = 0) at any column, or for P.y = 1…120 on column 0 (d = 5) / column 127 (d = 3), and it always runs to the
  opposite map edge. The player chooses only the axis and one of 248 start positions per direction; the cost
  estimate is computed on the pick, not on hover (the manual's "recomputes when the cursor moves" means each click).

### 4.3 Level choice and refusal *(code; verified: oracle)*

`line_free(d, S, l)` (`5051:0312`): the start cell is tested with the blocked test `4fa9:0600` at level l **only if
its terrain class is neither 1 nor 2**; then the walk steps from S along d (at most 128 cells, until x < 0, x > 127
or y > 127) and fails on the first cell that is blocked at l or has terrain class 4. Level (`5051:02be`): if
`line_free(4)` fails → refused; else L = 3 if `line_free(3)` succeeds, else L = 4 if `line_free(5)` succeeds, else
refused. So the track level L + 1 (4 or 5) and the guideway level L must both be free along the whole line.

Refused (L = −1): word L := −1 and message (speaker 0x16, text 0x39: "the chosen site is unsuitable"). Quirk: the
Schwebebahn handler stores P **before** the test (the HGV handler only on success), so a refused Schwebebahn pick
still moves P but not H or the cost lines.

Blocked test and terrain class are those of the build step ([`transport.md`](transport.md) 6.3 step 3 / `5051:11b4`):
blocked = a `DB` sprite or a track piece at l, or `MA` ≠ 0 with ground level + (`MA` & 8) > l (cells outside the map
are free); terrain class from the land class c (`DS:0x1C32`) of the `DB` sprite at the cell's ground level: c = 0x81
→ 0 (water); 0x00, 0x80 → 1 (open ground); 0x82, 0x84, 0xFE → 2; 0x85, 0x86 → 3; 0x8A…0x97, 0xF0…0xF2, 0xFD → 4
(buildings, stations, towers: never crossed); any other → −1 *(code; verified: oracle, SP.1 comparison)*.

### 4.4 Survey and cost lines *(code; verified: oracle, DOSBox)*

On a successful pick: P, H := S, L are stored, then the survey `5051:0d38(P, d)` runs **from P, not from S**: it
steps from P along d and stops before the first cell with x < 0, x > 127 or **y > 126** (at most 128 cells); for each
cell n += 1, land += `land_class_price(x, y)` (`2142:0a06`, 1…15, [`city-and-market.md`](city-and-market.md) 2), and
if the terrain class c is 0…4: T += `DS:0x587A[c]` = 5, 1, 6, 2, 2 (water 5, open ground 1, class 2 → 6, class 3 → 2,
class 4 → 2). The sums are i32 (`6a1a:753A`, `5c31:1A5E`); the formulas use their low words.

**Survey quirk:** P lies six rows above S, so the survey walks the parallel diagonal three columns away from the
line (towards +x for d = 5, −x for d = 3) and down to row 126. The estimate therefore samples other cells than the
ones that get built, and n is usually **five more** than the cells built after S (oracle: of 1,004 completed lines on
three maps, n − cells = 5 for 738, 0 for 258 (lines leaving through a side edge), 1…4 for 8).

Cost lines (each an i16 word, every product and sum wraps at 16 bits):

| line | HGV | Schwebebahn |
|---|---|---|
| right of way | land + n | land + n |
| research and development | 15 n | 30 n |
| foundations | 50 T + 30 n | 50 T + 35 n |
| infrastructure | land + 40 T + 50 n | land + 45 T + 50 n |
| miscellaneous | infra / 10 + found. / 10 + R&D / 10 | same |
| **total (booked)** | (i16 sum of the five) × 2,500 | (i16 sum) × 3,750 |

**Overflow quirk** *(verified: oracle, 3,000 cases with a substituted survey, 1,858 with wrapping)*: the sum of the
five lines is kept in 16 bits and sign-extended before the multiplication. Above 32,767 the total turns **negative**:
the window shows a negative GESAMT under five positive lines, `cash_check_afford` passes, and ACCEPT **credits** the
amount. Real case: on the Berlin start snapshot (1 April, 10:00) the pick P = (70, 0), d = 5 (L 4, n 115, land 587,
T 250) gives sums 38,114 / 42,019 → totals −68,555,000 / −88,188,750 units (a gain of 685.6 / 881.9 million DM). It
is the only such pick on Berlin, none on Seattle or Wien; by 15 April the city had grown onto that line in the DOSBox
run (refused), so the credit was not observed in the game. Lines through the city (high land prices) are the ones
that wrap, and the original refuses most of them; the remake extra *build over* (12) accepts them, which is how the
credit showed up in the remake (issue #79, Wien P = (124, 0)). The remake keeps the credit only on the original's own
path (fix option off, nothing bought); see 12.

**Remake fix option `fix.construction.super_project_cost`** (owner decision 2026-12-06: the overflow is a bug; off in
vanilla, part of *ALLES EIN* / Fix all): the formulas of the table are evaluated in 32 bits, the miscellaneous line from the
unwrapped lines, and the total is the 32-bit sum × multiplier. Ranges (n ≤ 128, land ≤ 15 n, T ≤ 6 n): right of way
≤ 2,048, R&D ≤ 3,840, foundations ≤ 42,880, infrastructure ≤ 42,880, miscellaneous ≤ 8,960 – so single lines can pass
32,767 too (only with T > about 580, i.e. lines almost all over water), but every line stays below 65,536. The record
keeps each fixed line as its low word (the saved i16 word, read back unsigned with the option on), so the save layout
does not change. Largest total: 100,608 × 3,750 = 377,280,000 units (3.77 billion DM), well inside the i32 range of
`cash_check_afford` and of `book_expense` (`1177:2dc0`: cash and the expense arrays are i32, the add saturates at
2,000,000,000 units, [`economy.md`](economy.md) 2). The Berlin pick costs 38,114 × 2,500 = 95,285,000 / 42,019 × 3,750 = 157,571,250
units (952.9 / 1,575.7 million DM). Where nothing wraps the option gives the original's lines and total; a vanilla
pick that wrapped a single line keeps its signed miscellaneous line in the record (pick again with the option on).
The original loading such a save shows a fixed line above 32,767 as negative; it only displays the lines of a project
in state 1 or 2. The editor (map files for the original) and its validator warning stay vanilla.

Checked against the game: the catalogue capture of the Schwebebahn window (Como: n 33, T 33, land 48 → lines 81, 990,
2,805, 3,183, 697 → 3,037,500 … GESAMT 290,850,000 DM) *(verified: capture)*; Berlin picks P = (116, 0) and (121, 0)
(Schwebebahn, d = 5) and P = (113, 0) (HGV, d = 5): the stored lines equalled the oracle survey on a snapshot of the
same moment (e.g. n 29, land 29, T 29 → 58, 435, 2,320, 2,639, 538) *(verified: DOSBox)*.

### 4.5 ACCEPT (button 0x3EA) *(code; verified: oracle, DOSBox)*

1. total = (i16 sum of the five lines) × multiplier.
2. If the **other** project's direction flag and point P are equal to this one's → refusal message (0x16, 0x39). This
   uses the other project's stored words in any state, including stale map values (quirk; e.g. with all words of the
   other project 0, the pick d = 3 at P = (0, 0) is refused: 6 such refusals in the whole-line oracle).
3. `cash_check_afford(total)`: if cash − total < 0 the message (0x21, 0x0C) is shown and nothing changes
   *(verified: DOSBox: 201,862,500 DM with 125 million DM cash – state and cash unchanged)*.
4. If L > 0: `book_expense(0, total)` (category 0, the train line of the accounts), state := 1, redraw (HGV: news
   0x2D). Else (no valid pick since the new game, or the last pick was refused): refusal message (0x16, 0x39).

DOSBox: Schwebebahn P (121, 0): cash −11,407,500 units, state 1; HGV P (113, 0): cash −14,975,000 units, state 1 and
the newspaper of news 0x2D ("construction of the HGV begins") *(verified: DOSBox)*.

### 4.6 News of the HGV window *(code; verified: DOSBox)*

| news | when | tables (A / CEinit / CJ) | effect ([`city-and-market.md`](city-and-market.md) 6.2) |
|---|---|---|---|
| 0x2D | HGV window drawn in state 1 (ACCEPT, every later opening) | 0x40 / 1 / 0x40 | one-shot: shown once per game (CJ bit 7 stays set: 0x40 → 0xC0 after ACCEPT, no news on reopening); A-IV price op 0x40 (up) |
| 0x55 | HGV window drawn in state 2 | 0x80 / 1 / 0x46 | "work on the HGV line completed"; phase +1 and A-IV price op 0x40; **not one-shot** |

**Quirk:** because 0x55 is not one-shot and CEinit = 1, the Monday countdown clears its CJ bit 7 again; every
opening of the finished HGV window in a later week shows the news again and repeats the phase +1 and the A-IV price
rise *(verified: DOSBox: CJ 0x46 → 0xC6 at the first opening, 0x46 again after the next Monday, second opening showed
the news again)*. This is the only economic effect of a finished project besides its train.

## 5. Construction

### 5.1 Build tick *(code; verified: oracle, DOSBox)*

HGV `5051:0dee`: state 1, weekday (`DS:0x0FB6`, 0 = Monday) not 5 or 6, hour 16, sub-tick 55; Schwebebahn
`5051:0e66`: the same at hour 15, sub-tick 21. Each calls the step `5051:0ede(p, flag, &H, L)` once; result 1 →
state 2 and completion (section 6); 0 or −1 → nothing more (no message, no news). DOSBox: Schwebebahn S (121, 6),
d = 5: one cell on each weekday from Monday 18 April, none on Saturdays and Sundays, H = (127, 19) on 4 May and state
2 on Thursday 5 May (the call after the last cell, when the next cell leaves the map); HGV S (113, 6), accepted Wednesday 1 June 11:00:
the first cell the same day, 29 cells in all, state 2 on 12 July *(verified: DOSBox)*.

### 5.2 Build step `5051:0ede` *(code; verified: oracle 4,309 steps on Seattle, Wien and Berlin; whole lines: 1,004)*

H = head, d = 3 (flag 0) or 5 (flag 1); "above terrain at l" = all four corners ≤ 4l.

1. The cell behind H (H − d) gets at level L + 1 the track piece 0x43 (d = 3) / 0x41 (d = 5), or the tunnel piece
   0x47 / 0x45 if it is not above terrain at L + 1 – on every call, even when the step then fails. On the first call
   this is the cell **behind S** (row S.y − 1, outside the reduced map for top starts): the finished line has one
   extra track piece before its start portal *(verified: DOSBox: the Berlin line from S (121, 6) has 0x41 at level 5
   on the cell behind it, (120, 5) – the neighbour against d = 5 of an even row; an earlier version of this text said
   (121, 5))*. Behind a
   start on column 0 / 127 the cell is off the map and nothing appeared on the map in the oracle.
2. N = H + d; N.x < 0 (d = 3), N.x > 127 (d = 5) or N.y > 127 → return **1** (edge reached).
3. Both H and N must be free: not blocked at L (4.3), no track at L + 1, `MA` = 0, terrain class ≠ 4; else return
   **−1**.
4. H := N. If the old head is above terrain at L + 1: its piece at L = the guideway 0x65 (d = 3) / 0x64 (d = 5) if
   the piece at L − 1 is a pillar 0x37, else 0x67 / 0x66; its piece at L + 1 = **0x1C** (construction marker, replaced
   by step 1 of the next call). Cells inside terrain get no guideway, only the tunnel pieces of step 1.
5. If N's terrain class < 2 and N.y is even: supports under N with the pseudo tool 100 (HGV) / 101 (Schwebebahn) as
   in [`transport.md`](transport.md) 3.8.2b (piece 0x37 from the bottom up to L − 1, 0x0F on soil levels; skipped when a
   level between the ground and L − 1 holds track or a sprite that is neither water 0x34 nor buildable).
   Return 0.

### 5.3 Halts *(code; verified: oracle)*

There is no competitor in the simulation; "a competitor builds on the planned path" of the manual is anything that
makes step 3 fail: city growth (a building sprite or tower at L, terrain class 4), the player's track at L or L + 1,
a station, `MA` ≠ 0. The step then returns −1 without any change, message or news, and the same cell is tried on
the next working day; construction resumes by itself once the cell is free again (e.g. after demolition). Nothing
protects the planned cells ahead of the head *(code)*.

**Start-cell quirk:** the level check skips the start cell when its terrain class is 1 or 2 (4.3), but step 3 always
tests it. A start cell with a sprite at L (Seattle: right-edge starts on rows 114…126 with sprite 0x00 at level 3;
Berlin: the right-edge start on row 126; Wien: row 126 right edge and row 120 left edge) is accepted and paid but **never builds a single cell** (oracle: 18 of
1,022 accepted lines on three maps).

## 6. Completion `5051:1250` *(code; verified: oracle 1,004 lines, DOSBox)*

- Map: the track sprite 0x08 (map-edge portal) at S and at the last cell H, both on level L + 1 (S keeps its
  guideway at L; H has none).
- Slot 50 (HGV) / 51 (Schwebebahn), the 64-byte AT record ([`transport.md`](transport.md) 4.1) zeroed, then: flags
  `+0x00` = 1 (on the map), model `+0x01` = 53 / 54, the five cars all at (H.x, H.y, L + 1) (`+0x02…+0x10`), d at
  `+0x11…+0x16`, n `+0x17` = 5. Name, state (`+0x1C` = 0), speed delay and everything else stay 0.
- DOSBox, Berlin Schwebebahn line S (121, 6) → H (127, 19), L 4: guideway 0x66 on level 4 except 0x64 over the
  pillars 0x37 (level 3) at (122, 8), (125, 14), (126, 16), (127, 18); track 0x41 on level 5; portals at both ends;
  slot 51 model 54 running *(verified: DOSBox)*.

## 7. After completion

- **Train** *(verified: oracle, transport.md 6.3; DOSBox: both trains were found back at their start portal after
  some weeks)*: from the last cell it runs like any train of class 3 (rail tables without slopes): to the start
  portal, waits there (portal rule, [`transport.md`](transport.md) 4.5), comes back. Both ends are portals: without a
  station on the line it never earns anything.
- **Stations on the line** *(verified: oracle `test_sp_station.py`)*: the project track at L + 1 is plain straight rail
  0x41/0x43, so the station tool can build an elevated station (type ≥ 4) on it (it writes through `set_piece`, not
  the guarded piece writer); the train stops there and earns fares. **Stop length** *(verified in DOSBox 2026-12-06,
  Berlin, Schwebebahn line, elevated station 33 at (125, 39))*: the departure nibble of slots 50/51 is read one byte
  past the station record, at byte 7 of the next AS record (high byte of its monthly passenger counter; for station 59
  byte 7 of AT slot 0). A new station on the line is the last record, so the nibble is 0 and the train waits until
  12:00 at every stop (countdowns 72 and 63 measured at 00:00 and 01:30); poking that byte to 0x5A moved the
  Schwebebahn's departure to 17:00 (high nibble 5). Details: [`transport.md`](transport.md) 6.3.
- **Line guard** (`454e:175a`, used by the piece writer of all track tools): a write at level (project L + 1) is
  refused when the piece at L is the project guideway (kind 3). For tunnel pieces 0x45/0x47 at L + 1 (no guideway
  below) it walks back along the line to the map edge and compares the end cell with P – which never matches,
  because P is six rows above the line (quirk): **the tunnel parts of a project line are not protected** and can be
  changed or removed with the rail tools *(verified: oracle: on 1,004 finished lines all 58,212 guideway cells were
  refused, all 2,896 tunnel cells allowed)*. Consequences for the train: *hypothesis* (it is blocked or leaves the
  line like any train).
- **Other effects:** none in code besides the train, its stations and the HGV news 0x55 (4.6). The manual's "many
  positive effects" reduce to that.

## 8. Quirks to reproduce in vanilla mode

1. The survey runs from P, six rows above the start cell: other cells, usually five more (4.4).
2. Cost lines and their sum are 16-bit; a sum above 32,767 gives a negative total that ACCEPT credits (4.4). Fix
   option `fix.construction.super_project_cost`.
3. Schwebebahn stores P before the level test; HGV only after it (4.3).
4. ACCEPT compares with the other project's stored point and direction in every state (4.5).
5. The start cell is not tested by the level check when its terrain class is 1 or 2, so a blocked start stalls for
   good (5.3).
6. The first build step writes a track piece on the cell behind the start (5.2).
7. News 0x55 repeats on every opening of the finished HGV window in a new week (4.6).
8. Tunnel parts of a finished line are not protected from the rail tools (7).

## 9. What an implementation needs

**Sim command** `super_project_pick(p, flag, cursor or start)` / `super_project_accept(p)`: the reduced-map geometry
of 4.2 (or a start cell on the allowed edge positions), the level choice of 4.3, the survey from P and the i16 cost
lines of 4.4, the ACCEPT order of 4.5; the build ticks of 5.1 are main-loop steps 14/15; completion as in 6.

**Map editor (E10 b)** – to write a project that the original loads and continues:

- Allowed starts: flag 1: S = (x, 6) for x = 0…127 or (0, y) for y = 7…126; flag 0: S = (x, 6) or (127, y). P =
  (S.x, S.y − 6). Create L with the rule of 4.3 on the current map; the original never re-checks it later, it only
  builds at the stored L.
- State 0: only the words; L = −1 unless a pick is kept (the new-game reset sets −1 anyway).
- State 1 with k cells built: H = S, then run the build step k times on the map (free mode, no booking); this writes
  the pieces of 5.2 exactly, including the extra piece behind S, the 0x1C marker on the newest built cell and the
  supports. A blocked cell in the replay ends the replay (the project then waits there, like in the game).
- State 2: replay until the step returns 1, then the completion of 6 (portals, slot record). Slot 50 / 51 must be
  empty or hold only the project train; the record of 6 is the creation state (the editor may keep a running state
  of an opened map unchanged).
- Cost lines: free to set (only displayed after ACCEPT); computing them with the survey of 4.4 reproduces the
  original window. A total that wraps negative should get a validator warning.
- Validator: state ∈ {0, 1, 2}; flag ∈ {0, 1}; S on an allowed edge position and P = S − (0, 6); L ∈ {3, 4} (or −1 in
  state 0); H on the line from S along d and inside the map; in state ≥ 1 the pieces equal the replay; slot record
  and portals iff state 2; the two projects differ in (flag, P).
- Not needed: the news flags (0x2D / 0x55 work from the window alone).

**Main-map placement extra (SP.4):** a cursor cell C maps to exactly one pick: walk back from C against d to the
first cell that is an allowed start (row 6 or column 0 / 127); the ghost is the line from that S to the edge; red
cells are those failing 4.3 at L and L + 1 (and the start-cell rule of 5.3 as a warning); the cost shown must come
from the survey from P (quirk 1), not from the ghost cells.

## 10. Verification record

| What | How | Result |
|---|---|---|
| dialog handlers (pick geometry, level, survey, cost lines, ACCEPT, refusals, messages, news, bookings, `0x5830…0x5838`) | `local/tmp/sp0/oracle_dialog.py`, model of 4.2–4.5, random states, cursor, events | 6,000 / 6,000 on Berlin, Seattle, Wien (639 accepted, 414 picks, 2,058 refused) |
| i16 arithmetic of lines and total | `oracle_overflow.py`, survey replaced by random n, land, T (incl. high words) | 3,000 / 3,000 (1,858 wrapping) |
| whole lines: pick + ACCEPT + steps to the edge + completion + guard | `oracle_build.py`, every start position, both projects | 992 picks per map (248 start positions × 2 directions × 2 projects); 1,004 completed lines equal the model of 6; 18 permanent stalls (5.3); guard as in 7 |
| build step | M9.0 `cmp_project.py` | 4,309 / 4,309 |
| **remake (SP.1)** against the original routines: whole lines (pick, ACCEPT, steps, completion; 12 state files, 24 words, messages, afford, bookings, news), random build steps, cursor → P, line guard | `local/tmp/sp1/cmp_sp.py` with `openA4-cli construction-step` ('S' frames), every start position × direction × project on the 12 maps | 11,904 / 11,904 lines, 29,192 / 29,192 steps, 3,600 / 3,600 cursors, 4,800 / 4,800 guard probes |
| game: map words after a new game, pick → lines, refusal for cash, ACCEPT booking, labels of states 1/2, construction days, completion pieces and slot, news 0x2D/0x55 and its repeat | headless DOSBox instance 13, Berlin, vanilla `_.EXE`; cash raised once with the trainer (REST write of `DS:0x1178`) before the HGV order | as described in 2, 4.5, 4.6, 5.1, 6 |

## 11. Open

All still open (2026-12-07 cleanup, #229). The train after a removed tunnel part and a save for the negative total belong to #221; the rest is #243.

- On the Berlin map file and the start snapshot the level rule refuses P (121, 0) with d = 5 (oracle and remake
  agree), while the DOSBox run of 5.1 accepted that pick later in April. **Checked again 2026-12-08 (#225):** the
  original refuses it in DOSBox too (vanilla code plus the tick gate, Berlin, 19 April: message (0x16, 0x39), words
  flag 1, L −1, P (121, 0)), and the oracle refuses it with the map layers of that save and of three Berlin saves of
  3 April, 5 May and 15 June. The blockers: levels 4 and 5 fail only at (124, 13) and (125, 14), ground sprites 0x95 /
  0x93 of land class 0x91 (terrain class 4, buildings); level 3 fails already at (121, 7) (rail piece 0x43). So the
  pick becomes possible only when town growth replaces those two buildings, which depends on the run's random
  numbers; that is the likely reason for the earlier acceptance (*hypothesis*: that run's map was not saved). The
  snapshots `sp0-berlin-live1…4` of that run are **not usable for map questions**: their EMS page frame did not
  hold the map layers when they were taken (`MH` differs from the map file in 8,086 of 16,384 bytes, heights never
  change), so oracle calls on them read other data. The remake's round trip used P (108, 0) (design doc 7).
- The hover preview colours and the one-pixel shift of odd rows on the reduced map were read from the code, not
  compared pixel by pixel.
- Whether the message box of a cash refusal is visible in every case: in the headless run the state stayed 0 and the
  cash unchanged, but the box was not caught on a screenshot.
- Behaviour of the train after the player removes a tunnel part of the line (7): not tested.
- The negative total (quirk 2) was not reproduced in DOSBox (the only Berlin pick was blocked by then); a save with a
  suitable line would allow it. The remake's tests cover it with the Berlin lines, with and without the fix option.

## 12. Remake extra: build over (`sp_build_over`, issue #33)

Not in the original. Optionen **PROJEKT ÜBERBAUEN / PROJECT BUILDS OVER** (`openA4.json` `extras.sp_build_over`, off
by default and in the vanilla reference; rule-changing, so it sits last in the extras list next to *Überbauen (Shift)*,
[`ui.md`](ui.md) 17). The commands `super_project_pick` and `super_project_start` carry `build_over = 1` while it is on.
It reuses the rules of the building tools' extra P1 ([`transport.md`](transport.md) 3.8.5g, `city::building_replace`);
nothing of the project's own rules changes.

- **What is bought.** On the cells of the line (S and its successors along d to the map edge: the cells the level rule
  4.3 and the build step 5.2 test), every building that P1 may replace: a single-cell building with a market category
  (sprites 0x93…0xA1, 0xE0…0xE5, 0xE8…0xED, 0xF0…0xF5, 0xF8…0xFA) on the cell's ground level (the level the terrain
  class reads) that the player does not own (no subsidiary of its category at the cell, `MA` bit 3 clear) and with no
  track piece on that level. Everything else still blocks exactly as in the original: the player's own buildings,
  stations, track (the player's and the other project's), multi-cell buildings, the big towers, tool-15 objects, water
  and slopes, and the start-cell quirk 5.3 for anything that is not a bought building.
- **Price.** Per building P1's figures: purchase = (value + commission) × 100 of a Filialen offer for the cell
  ([`city-and-market.md`](city-and-market.md) 3.5), removal = the remove click's price (towers of tool 18 scaled to their
  built storeys). The window's five lines and GESAMT stay the original's (with or without
  `fix.construction.super_project_cost`); a panel below the window shows **ABLÖSE / BUY-OUT** (the buildings' sum),
  **GRUNDSTÜCKE / LAND** (the land below) and **MIT ABLÖSE / WITH BUY-OUT** (GESAMT + both). The five lines keep their
  16-bit rule unless the fix option is on (a vanilla line sum above 32,767 still gives a negative GESAMT, quirk 2). The
  buy-out parts (each building's purchase and removal, the land price) are never negative, and they and their sum with
  GESAMT are taken in 64 bits and saturate at 2,147,483,647 units (above the cash cap, so `cash_check_afford` refuses
  such a sum with the original's message 0x21, 0x0C); they never wrap.
- **Never a credit** *(issue #79)*: only the original's own path (fix option off, nothing bought) books a negative
  total (quirk 2). When the extra buys at least one building or land cell and GESAMT is negative, ACCEPT is refused
  with the original's message (0x16, 0x39) and nothing is bought or booked; the panel then shows the plain sum. Turning
  on `fix.construction.super_project_cost` gives the line its real (positive) price. The owner's game of 2026-12-06 hit
  this: a Schwebebahn line on Wien with GESAMT −105,870,000 units plus a buy-out of 7,980,500 booked −97,889,500 units,
  a credit of 978.9 million DM. Code: `transport::project_charge`, used by the pick amount, ACCEPT and the panel.
- **Land** (issue #42, owner decision 2026-12-06). ACCEPT also buys the line's **empty cells that are not own land
  yet**, so the town's growth cannot build there before the construction arrives (loops B / C of
  [`city-and-market.md`](city-and-market.md) 1.3 build only on 0x00, 0xB3, 0xBD, 0xBC and end on own land 0x01; a line
  cell with a building is never crossed, 5.3). The cells: every line cell (as above) that a KAUF drag of the **land
  tool** ([`transport.md`](transport.md) 3.8.5f, tool 19, `2282:2f5e` / `2282:291a`) would buy on the cell's ground
  level – `cell_free(x, y, l, 1, 1, 0)` ≠ 0 (`2142:079e`; refuses water, soil on the surface, buildings of land class
  0, slopes under other sprites), sprite ≠ 0xFF and ≠ 0x01 – except the houses 0xBC / 0xBD (buildings, not empty; the
  land tool would turn them into own land) and cells with a track piece on that level (not empty; growth never builds
  under track). The price is the land tool's own rule as one drag over these cells, read on the map before ACCEPT
  changes it: sum = Σ 2 · `land_price(x, y, 1, 1)` (`2142:0b6c`: the 2 × 2 cells from (x, y), each not own land adds its
  price class 1…15, capped at 3, × 100), price = (sum ≤ 0 ? 100 : sum) × 5 / 4, passed through the `construction.price`
  mod filter of tool 19 (cells = their count, level = the first cell's level). It is the only land price rule of the
  game for buying cells; the Filialen valuation and P1's purchase price buildings, not land. Booked like the land tool:
  cash −= price, land assets `DS:0x1180` += price (no expense category); the cells become own land (sprite 0x01) on
  their level. The level rule ignores the land: a bought cell keeps a sprite at its level, so it neither blocks nor
  frees the line, and the start-cell test (4.3) must read the terrain class the original reads. The build step runs
  over own land as over any open ground (terrain class 1; a cell that was 0xB3 now gets the supports of 5.2 step 5).
  If the player later builds on a bought cell (own land takes the player's buildings, track and stations), the step
  halts there as in the original (5.3) and resumes once the object is gone.
- **Pick.** The level rule (4.3) reads a copy of the map on which the bought buildings are gone (cells as below); the
  survey and the cost lines read the real map, as in the original. A line that only bought buildings block is
  accepted; a line with any other obstacle is refused with the original's message (0x16, 0x39). Without a building to
  buy the pick is the original's, bit for bit (the record; the command's amount adds the land); without buildings and
  empty land, pick and ACCEPT are.
- **ACCEPT.** The buy-out (buildings and land) is recomputed on the current map for the stored pick (the window shows
  the same figures). After the duplicate test a sum that would credit is refused (above); `cash_check_afford` tests
  GESAMT + buildings + land; then the five lines are booked as in the
  original (category 0), the buildings like P1 (each commission to fees, the rest of each purchase and the removals as
  subsidiary expense) and the land like the land tool, and the bought cells change at once: own land (sprite 1) on the
  building's level, a tower's `MA` cleared – the state a purchase plus the remove click leaves – and the land cells own
  land. ACCEPT does not re-check the level, like the original (with the extra off at
  ACCEPT nothing is bought and the line waits at those cells). The editor's free commands refuse `build_over = 1`.
- **When the buildings go: at ACCEPT, not when the construction reaches them** *(decided by Claude, pending owner
  review)*. Reasons: the original books the whole project at ACCEPT and never later (the first cost line is the right of
  way), so the price shown is the price paid; own land is a cell the town's growth never builds on
  ([`city-and-market.md`](city-and-market.md) 1.3, loops B / C end on any other sprite), so the cleared cells stay free
  for the weeks or months until the build step arrives (one cell per working day); with removal on arrival a paid
  building could change in between (decline, a tower start) and the paid cells would need a saved list (AV.DAT has no
  room). Cost: the city loses the buildings along the whole line at once. A building that grows on a line cell **after**
  ACCEPT is not bought: the step waits there as in the original (5.3) until it is gone.
- **Saves.** A game in which ACCEPT bought at least one building or land cell is marked remake-only in `OPENA4.JSON`
  (`"remake_extras": ["sp_build_over"]`, next to `"build_over"`); a pick alone marks nothing.

Code: `city::project_line_buy_out` (buildings and land: the one helper for the panel, the hover estimate of #18, pick
and ACCEPT), `city::project_line_land`, `city::claim_land`, `city::book_land`, `city::apply_buy_out`,
`city::clear_bought`, `city::book_bought` (shared with `building_replace`), `transport::project_cells`,
`project_pick(…, level_net)`, `transport::project_charge` (the booked amount; tests in
`tests/sim/super_project_test.cpp` and the never-a-credit combinations in `city_buildings_test.cpp`), commands in
`sim/src/commands/execute.cpp`, dialog
`app/src/tools/super_project.cpp`. Tests: `tests/sim/city_buildings_test.cpp` `[sp_build_over]` (cost lines and
bookings, construction over the bought cells and a later building that waits, protected objects, identity without
buildings and empty land, the cost fix option; `[sp_land]`: land cells and price, booking, own land, the cash test,
the extra off unchanged, the player's object on the line halts the step), `tests/app/tools/ghost_preview_test.cpp` (panel, pick and ACCEPT in the dialog),
`tests/app/app_test.cpp` (save marking), `tests/app/app_test.cpp` Optionen.

## 13. Port ships and the line's pillars (issue #142)

**Original** *(code; verified: oracle 2026-12-07, the original's `5051:0ede` and `41ce:0254` in Unicorn on the Seattle
snapshot)*:

- **Over water the line runs at L = 4.** The water sprite 0x34 sits on level 3, so the level rule (4.3) never gives
  L = 3 there: guideway on level 4, track on level 5. The build step's supports (5.2 step 5) stand on every cell of an
  even row whose terrain class is 0 (water) or 1; the project's pseudo tool passes the water level, so the pillar 0x37
  fills levels 2 and 3 of a sea cell (oracle: a 30-cell run over the Seattle sea from S (70, 45), d = 5: 0x37 on levels
  2–3 and guideway 0x64 on every second cell, 0x66 between them).
- **What decides where a ship sails:** only level 3 (transport.md 4.12). A water cell with a track piece on level 3
  reads as that piece (`41ce:0e0a`), so a pillar is land for the ship; the guideway on level 4 and the track on
  level 5 are not seen. The route (`41ce:0254`) needs one straight lane of water from the dock's first neighbour, the
  dock or its second neighbour to the map edge, along the shore either way; a pillar on that lane makes it take the
  next of its six choices, and with all six closed it answers −1 (oracle: Seattle dock (89, 12), d = 5: the first
  pillar on the lane moved the route from 0x13 to 0x03, the second closed it).
- **Line after the harbour:** the pick and ACCEPT never look at ships or ports (4.3 tests levels L and L + 1 only), and
  the build step puts its pillars on the lane like anywhere else. At the next trip start (14:00) the plan fails and the
  record's ship stays away – for good, while the pillars stand. Quirk on top: the ship itself sails one cell further
  out than the lane the route tested (entry E = dock + (k + 1) d, 41ce:012a, while the route tested the line from
  dock + k d), so a pillar on that line, which the route never tested, meets the ship under way: it steps diagonally
  past when the three cells there are water (cruise, 4.12), else it waits in front of the pillar for good, and as only
  one ship sails at a time, the ships of every port stop *(code, transport.md 4.12)*.
- **Harbour after the line:** the port tool tests only the water sprites of its 3 × 3 cells (a pillar is a track
  piece, so even pillar cells pass) and adds a ship record only when the route answers ≥ 0 (3.8.5e). With the lanes
  closed by pillars the port is built and booked but never gets a ship; nothing is refused and no pillar is removed.
- **Span:** the original has no span rule. Pillars stand only under even rows of terrain class 0 / 1, and only where
  every level below the guideway is pillar-free; elsewhere (houses, soil and slopes of class 2 / 3, track, buildings
  below) the guideway runs on without support. Longest pillar-free runs of guideway the original's step built at
  level 4 from every top start (oracle): **110 cells** on Berlin, 45 on Wien, 21 on Seattle.

**Remake, Modern run** (`RuleOptions::modern_construction`, set by the game for every Modern run; Classic is the
original): *pillars give way to the ships*.

- The **ship lane** of a port record = the cells its ship uses, worked out with project pillars counted as water: the
  lane the route tests (from k cells out to the edge), the ship's own way in and out (one cell further out, from E to
  the edge, and E + course), and the band from the dock to E with the ship's three cells along its course
  (`city::ship_lane`).
- The build tick puts **no supports** on a lane cell of any port record in use (`city::ship_lanes`); the guideway there
  is the one without a pillar (0x66 / 0x67), as on the original's odd rows. The dialog's finished-line ghost shows the
  same.
- When a ship sets out (14:00) and when a port is built, project pillars on its lane are **removed**
  (`city::clear_ship_lane`: the support pieces 0x37 / 0x0F below the guideway go, 0x64 / 0x65 become 0x66 / 0x67). So
  a game whose line was built before (harbour first in an older save, or the line first) gets its ships back at the
  next trip. Road-bridge pillars (0x37 under a road piece) and everything else that blocks the water stay.
- **Maximum span:** a line that crosses a lane loses one pillar per crossing lane (pillars stand on every second cell,
  so the span is 4 cells instead of 2) and up to two more where it runs through a dock's approach band; a line that
  runs along a ship's course over the same cells loses every pillar of that stretch. No limit is applied: the
  original itself builds pillar-free runs of up to 110 cells (above), so a longer span breaks none of its rules.
- **Picture over the gap (#149, Modern only, render only):** `render::MapViewport::project_girders` (set like
  `portal_tunnels`: every map viewport of a Modern run) draws a pillar-less guideway over water (0x66 / 0x67 on level 4,
  no pillar on level 3, water on level 3) that has another such cell among its eight map neighbours - i.e. the wider
  gap a ship lane makes, not the original's single odd-row cell - with a deeper girder: the deck sprite is drawn up to
  three more times, 1..3 pixels lower (one real pixel at half size), under the deck. No state, save or lock-step
  change; Classic and the editor draw the original picture. Test: `tests/render/map_view_test.cpp` `[girder]`.
  *Design note:* bent / portal supports and symmetric span placement were not done: the first needs new art, the second
  changes where the sim puts pillars (state); both stay open ideas.
- Tests: `tests/sim/super_project_test.cpp` `[ships]` (Classic: no trip with the ways closed; Modern: harbour first,
  line first, an older game cleared at the next trip, the ghost; road-bridge pillars stay).
