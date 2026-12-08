# Main loop, simulation tick and time (German CD build)

Work package M1.1 (`docs/roadmap/m0-m1.md`). Behaviour description in our own words (clean-room rule, ADR 0009).
Source: static analysis of `_.EXE.orig` (463,185 bytes, sha256 `1348…f1ccd`) with Ghidra 12.1.4 and capstone,
2026-12-04. Every statement is a *hypothesis* unless marked *verified* (checked in DOSBox with the tick gate, see
[*Verified in DOSBox*](#verified-in-dosbox-m12-2026-12-04)). Items marked *(code)* are read directly from the code and
are very likely right; items marked *(guess)* are interpretations of what a routine is for.

## Address conventions

- **Image offset** = file offset − 0x5E00. Ghidra loads the image at segment 0x1000, so Ghidra `SSSS:OOOO`
  = image offset `SSSS*16 + OOOO − 0x10000`. Example: `1177:14de` = image `0x2C4E`.
- **DGROUP** (DS = SS of the game) is Ghidra segment `7444` = image paragraph `0x6444`. A variable `DS:X` appears in
  Ghidra as `7448:(X−0x40)` because Ghidra starts the data block at `7448`. At run time,
  `load_segment = DGROUP − 0x6444` and **physical address of image offset X = load_segment*16 + X**
  (e.g. DGROUP `0x65E8` → load segment `0x01A4`).
- Most code reads globals as `mov es,[DS:61xx]` + `es:[var]`; the `DS:0x6100…0x6DFF` table holds the (relocated)
  segment of each variable. All clock/speed variables below resolve to DGROUP, but not every entry does:
  `DS:[0x6102]` points to the far data segment Ghidra `5c31` (e.g. `bios_tick_base` at `5c31:d738`) *(verified)*.
- Variables named in this file are listed in [`../re/labels.csv`](../re/labels.csv).

## Call chain to the main loop *(code)*

| Step | Ghidra | Image | What |
|---|---|---|---|
| entry | `59aa:0016` | `0x49AB6` | MS C startup, calls `main` with argc/argv/envp |
| `main` | `1000:04b8` | `0x004B8` | parses args, video/sound/EMS init (`ems_manager_init` `2965:27c2`), then `game_init_and_run` |
| `game_init_and_run` | `113c:00ae` | `0x0146E` | loads resources, sets the real-time base (`bios_ticks_set_base` `113c:0064`), then repeats `main_loop` while `DS:0x0DBA` ≠ 0xFF |
| `main_loop` | `1177:0004` | `0x01774` | setup, then the endless **tick loop** (top at `1177:0170` = image `0x18E0`, back-edge `jne` at image `0x1CDA`); returns when the event code `DS:0x0DBA` is 0xFE or 0xFF (quit / restart) |

## What a tick is

- **One tick = one pass of the loop in `main_loop`.** There is no timer interrupt and no frame clock: the loop runs
  as fast as the CPU allows and is slowed only by a CPU-speed-dependent busy-wait (see *Game speed*). *(code)*
- Every tick increments the sub-hour counter `DS:0x0FB4` (0…311). **312 ticks = 1 game hour, 7,488 ticks = 1 day.**
  *(verified)*
- One vehicle is moved per tick, round robin over 52 slots (`DS:0x0FA8`, 0…51), so each vehicle slot is processed
  6 times per game hour. *(code; consistent with the test: same slot after 7,800 = 150 × 52 ticks)*
- While a modal window is open (System menu, message box, *Focus* cover, dialogs) the game runs that window's own
  input loop inside one tick, so the simulation stands still. This matches the README observation that open
  messages pause game time. *(verified for messages and Focus covers raised by the hourly/weekly jobs)*

## Order of work inside one tick *(code)*

| # | Image | Call | What happens |
|---|---|---|---|
| 1 | `0x18E0` | `2965:0136` (`ui_get_event`, *guess*) | read one input event (mouse/keyboard, menu bar) → `DS:0x0DBA`. In **fast-forward mode** (`DS:0x0EC8` ≠ 0) a reduced event set is polled and `DS:0x762C` is incremented; Esc ends fast-forward and restores the speed |
| 2 | `0x1B31` | `4ccc:0324` | only for event 0x42 (some window) |
| 3 | `0x1B50` | `3df6:13c4` | map-view interaction (scrolling, tool preview, window events) *(guess)* |
| 4 | `0x1B55…0x1BC3` | inline | **speed throttle busy-wait** (see *Game speed*) |
| 5 | `0x1BC4` | inline | if `DS:0x0FA4` < 1 (no game loaded yet) the event becomes 0x88 → opens the start/System menu |
| 6 | `0x1BDB…0x1C45` | dispatch | event 0xA0 → `1177:3902`; 0x88 or 0x0D → `2ef4:000e` (System menu: new/load/save/quit, *guess*); 0x80…0x8E → `1177:0580` (bottom command buttons, *guess*); 0x100…0x11A → `2142:000a` (construction tools, *guess*) |
| 7 | `0x1C4A` | `sim_clock_advance` `1177:14de` | advance the clock by one tick; returns nonzero when the hour changed (details below) |
| 8 | `0x1C51` | `daylight_palette_update(0)` `1177:1f9a` | at the start of each hour: pick the day/night palette from hour and season (visual only) |
| 9 | `0x1C5A` | `sim_hourly` `1177:177e` | only if step 7 reported a new hour (details below) |
| 10 | `0x1C64` | `4e91:017a` | graph/statistics window events (UI) |
| 11 | `0x1C69` | `vehicle_step(DS:0x0FA8)` `4390:00e4` | move/load/unload the vehicle in the current round-robin slot; revenue and costs booked here |
| 12 | `0x1C7A` | `planes_tick` `4fa9:0360` | the two **airport planes**: countdown `DS:0xAE40` 11…1, one step of plane 0 at 0 and of plane 1 at 6; without an airport both are switched off and erased, see [`transport.md`](transport.md) 4.13 |
| 13 | `0x1C7F` | `ships_hourly` `41ce:04ba` | at sub-tick 7 of each hour: one step of the **port ship** (6-phase machine `6a1a:0x6420`; a trip starts at 14:00), see [`transport.md`](transport.md) 4.12 |
| 14 | `0x1C84` | `5051:0e66` | Mon–Fri 15:00, sub-tick 21: build step of the **Schwebebahn** Super Project (state `DS:0x1C1A` = 1: one cell, [`super-projects.md`](super-projects.md) 5) *(code; verified: DOSBox)* |
| 15 | `0x1C89` | `5051:0dee` | Mon–Fri 16:00, sub-tick 55: same for the **HGV** Super Project (manual: Starlight, `DS:0x1C02`) |
| 16 | `0x1C8E` | `town_growth_tick` `1bba:14a8` | every 78 sub-ticks (0, 78, 156, 234): advance the growth index `DS:0x398E` (0…100) and grow the town around one development site (uses the RNG) |
| 17 | `0x1C94` | `check_game_end` `1177:1b0e` | at the start of each hour: win/lose checks and cash cap; nonzero → event 0xFF (leave loop) |
| 18 | `0x1CAE` | inline | `DS:0x0FA8` += 1, wraps at 52 |
| 19 | `0x1CC6` | inline | leave the loop on event 0xFE/0xFF, else back to step 1 |

## Game speed ("Spieltakt") *(code)*

- Speed is `DS:0x0FAA`, range 0…80 (0x50). The speed dialog (`586a:000a` / `586a:0148`) sets it to
  `(slider event − 0x100) × 2` and clamps it to 0…80.
- **Start value: 80** (the fastest), a static initial value of `DS:0x0FAA` *(verified: headless DOSBox, read at the title
  menu right after program start)*. Only the speed dialog and fast-forward write it (`1177`/`4e5a0` and the
  restores at `0x7728`, `0x90e2`); **new game and loading a save do not touch it** (verified: set to 20, new game ->
  20; set to 34, load a save -> 34), so the speed carries over within a session. The remake starts at 80 too
  (`kDefaultSpeed`, Classic and Modern) and keeps its stored speed across games.
- Throttle (step 4): **only when no input event is pending** and speed < 80, the loop spins
  `(80 − speed) × 1000` empty iterations (each does a 32-bit shift of a stack variable). The delay is in CPU
  instructions, so real-time speed depends on the CPU (DOSBox `cycles`). At speed 80 there is no delay.
  *(verified: with `dosbox-test.conf`, 25,000 cycles, the original runs 44.2 ticks/s at speed 0 and 87.6 at speed 40;
  at speed 80 several thousand ticks/s)*
- Speed has **no effect on simulation results**: the same work happens per tick at every speed. Exceptions that are
  not simulation: the day/holiday music changes in `sim_clock_advance`/`sim_hourly` happen only when speed ≤ 61
  (0x3D).
- **Fast-forward mode** (SCHNELLGANG, `1177:0e0e`): `1177:0844(w)` is the right panel's button dispatcher (events
  0x96…0x9C of window 0, 0xCB…0xD1 of window 1, called by the panel handler `3df6:13c4`); its case 0x9C / 0xD1 (the
  hourglass of either panel) enters fast-forward **only when no tool is open** (`DS:0x0E8E` = −1): it stores
  speed+1 in `DS:0x0EC8` and sets speed to 80; Esc (or the hourly end check) restores the old speed **(verified:
  DOSBox, #225: the hourglass at speed 80 set `0x0EC8` = 81, Esc cleared it; with the tunnel tool open,
  `0x0E8E` = 20, the same click left it 0 while the panel still highlighted)**. While active, the
  hourly start-of-hour event and the event polling differ slightly, and `DS:0x762C` counts ticks (this counter
  feeds the random generator, see [`rng.md`](rng.md)).

### The remake: ticks per frame

The remake has a frame clock instead of the busy-wait. Each frame polls the input first, then runs the ticks that are
due for the real time since the last frame (`app/pacing.hpp`): a tick period of 220 + 280 × (80 − speed) µs, the
remainder carried to the next frame, at most 2,000 ticks per frame (the rest of the time is dropped, so a slow frame
does not make the game race afterwards). A message, a programmed pause or the game end stops the frame's ticks at once.

**Turbo (Modern only, #204).** While fast-forward runs, each further click on the hourglass raises a time multiplier:
×1 (the first click), ×1.5, ×2, ×3, ×4, ×5; more clicks stay at ×5. The multiplier only scales the real time fed to the
pacer (kept in tenths of a µs, so ×1.5 keeps its fraction), so more of the **same** ticks run per second: the game
after N ticks is identical at every multiplier and at every speed, and replays stay exact. Modern fast-forward also
caps the frame's tick work in real time (12 ms): the ticks that do not fit are dropped, so a PC that cannot keep up
runs at a lower effective rate instead of freezing, and the next frame's poll (Esc, a right click) still comes within
one frame. The multiplier is logged at DEBUG (`app`). Classic keeps the original's single fast-forward and only the
2,000-tick cap.

## Clock: `sim_clock_advance` (`1177:14de`, image `0x2C4E`) *(code)*

Variables (all u16, DGROUP): year `0x0FAC`, month `0x0FAE`, day `0x0FB0`, hour `0x0FB2`, sub-tick `0x0FB4`, weekday
`0x0FB6` (0…6), season `0x0FC2` (0…3). (The README's "hourly tick at image 0x2C60" points into this routine; the
hour increment itself is at image `0x2C6F`.)

1. sub-tick += 1; at 312: sub-tick = 0, hour += 1, at 24 hour = 0.
2. If sub-tick ≠ 0: return 0 (no new hour).
3. Office-hours flag (`[0x619C]` in segment `DS:[0x61A4]`): 0 for 9–16 h, 1 from 17 h, 2 before 9 h.
4. If hour ≠ 0: return −1 (new hour).
5. New day: weekday += 1; when it passes 6 it wraps to 0 and the **weekly routines** run first:
   `stock_weekly_volume` (`518d:00f6`, tradable share volume 4–10 % per company, uses the RNG),
   `4d31:1318` (count down news/event timers, fire due news), `4d31:1542` (wealth-dependent news events).
   Weekday 5 and 6 are the weekend (see `calendar_day_type`); **weekday 0 is Monday** *(verified: 1 April of year 1
   is shown as "DI" with weekday 1)*. The weekly jobs run *before* the day is incremented: a *Focus* cover raised
   there shows the old date with hour 0, sub-tick 0 *(verified)*.
6. day += 1; holiday music handling (`DS:0x2A86`); `DS:0xDDB6` = `DS:0xDDB4` (keep yesterday's day type).
7. Month end: days per month from the byte table at DGROUP `0x0E71` (index = month, values 31 28 31 30 31 30 31 31
   30 31 30 31); February has 29 days when `year & 3 == 0` (no century rule). On overflow: day = 1, month += 1.
8. New month (jump table at image `0x2E52`): season by month (Dec–Feb 3, Mar–Jun 0, Jul–Sep 1, Oct–Nov 2) plus
   news on some months (Jun: 0x64 if `DS:0x2546`, 0x28 if year = `DS:0x2542`; Oct: 0x58; Dec: 6); July also clears
   the counters `0x4B46…0x4B48`. On a season change: `1177:259a`, palette refresh, season music.
9. month > 12: month = 1, year += 1; year > 999: year = 1 and bit 0 of `[0x61BE]` is set once (with `58e8:00a2`);
   `check_game_end` treats that bit as game over.
10. Return −1.

## Hourly: `sim_hourly` (`1177:177e`, image `0x2EEE`) *(code)*

Runs once per game hour, in this order:

1. Redraw the date/time in the status bar (`draw_status_clock` `1177:2154`).
2. Scheduled date event: if `DS:0x0FD2` ≠ 0 and today = (`0x0FD4` year, `0x0FD6` month, `0x0FD8` day), clear the flag
   and open a fixed window *(guess: an appointment/deadline message)*.
3. Hour-specific job (jump table at image `0x3044`):

   | Hour | Call | What |
   |---|---|---|
   | 0 | `calendar_day_type` `1177:244c` → `5c31:DDB4` | 0 = working day, 1 = Sunday, 6 = Saturday, 2 = holiday (1 January, 25/26 December from the table `DS:0x3296`; Mondays 14–20 April, 1–7 May, 24–30 May and 24–30 August), 4 = New Year (Jan 1–3, Dec 26–31); the rules and their order are in [`economy.md`](economy.md) *Day type* **(verified: lock-step, 2026-12-05)** |
   | 4 | `stock_prices_daily` `2696:0040` | only on working days: new prices for 36 stocks, driven by the market trend state `DS:0x16C2` and the economy index `DS:0x1C00`; uses the RNG heavily |
   | 9 | `408a:0084` (image `0x30924`) | tax due is cleared outside April–June; **on June 1 the tax due is paid** (see README); then on working days a stock-trend news message |
   | 10 | `finance_10h_dividends` `4178:02c2` | Tuesdays (weekday 1): `2696:0602` (random market event); **July 1: dividends** for held shares are added to cash |
   | 11 | `4178:039e` (image `0x31B1E`) | day 24: cash += `DS:0x117C` / 1000 *(guess: interest)*; then the 5 loan slots: repayment when due (README `0x31CA7/0x31CB1`) |
   | 22 | `4178:0100` (image `0x31880`) | economy index `DS:0x1C00` random walk: with 10 % chance it moves (direction depends on `DS:0xDE84`), clamped 5…220 *(code; meaning guessed)* |

4. Every hour: `land_valuation_row` (`1177:3758`): from day 20 on, one map row per hour is valued (rows 0…126 only, row 127 never (verified, see [`city-and-market.md`](city-and-market.md))); after
   the last row the land asset value `DS:0x1180` is replaced.
5. Every hour: `map_tiles_hourly_scan` (`4178:00a2`): 50 of the 16,384 map tiles, round robin (`[0xA278]` in
   segment `6a1a`).
6. Odd hours: `4178:000c` (advances one tile of type 0xB8 by one stage, round robin over all tiles *(guess)*).
7. Every hour: `city_block_update_hourly` (`1bba:009a`): one of 256 city blocks; after a full round the city
   statistics (`DS:0x1674`, `DS:0x1678`) are recomputed.
8. Odd hours 9…19: `1b60:0002` (32 items, *purpose unknown*).
9. Music/news by calendar: Friday 19:00 weekend music (only if speed ≤ 61), Monday 0:00 back to season music;
   Dec 25 8:00 news 0x37 + the secretary's Christmas greeting ([`ui.md`](ui.md) 3.3), music 6; Dec 26 0:00 music; news 0x63 at 8:00 on the first Tuesday of October (day < 8, weekday word `DS:0x0FB6` = 1, `1177:1a25`; if `DS:0x2546`; verified: lock-step, #55);
   Jan 1 8:00 counters `0x4B46…0x4B48` reset, news 0x73, the New Year greeting (ui.md 3.3).
10. `hourly_daily_and_graph_refresh` (`4e91:03c8`): calls **`sim_daily`** (which does nothing except at 0:00) and
    refreshes open graph windows.
11. Refresh of two map windows if open (`3df6:19a4`).

## Daily: `sim_daily` (`408a:0120`, image `0x309C0`) *(code; meaning partly guessed)*

Runs only at hour 0, sub-tick 0 (also called once when a new game starts, from `4917:000c`).

1. Day 1: monthly income for the building/asset categories 1…20, category 0 is skipped (per object: value → income
   booked to the month, [`economy.md`](economy.md) 4);
   then `408a:0b64`.
2. **April 1** (unless `DS:0x255A`): fiscal year end: yearly snapshot of per-object values, **annual report**
   windows, profit comparison message, report screen `2767:036a` (uses a temporary 4-page EMS handle).
3. Every day: clear per-vehicle daily counters (52 slots), roll the daily accounts (`408a:087c(0)`).
4. Weekday 5: `2696:0002` (stock market weekly job *(guess)*).
5. Day 20: start land valuation (`DS:0x15EC` = 1, sum `DS:0x15EE` = 0).
6. Day 1: clear monthly counters of 60 stations (stride 0x3C at `0x7C08`) and 40 other sites (stride 0x34 at
   `0x04C4`), decay `DS:0x15FC` by 3, roll the monthly accounts (`408a:087c(1)`); in **April** also the yearly
   accounts (`408a:087c(2)`), **fix the tax due** `[0x64CA]` = VERBINDLICH − loans (image `0x30F04`, README), shift
   the city statistics `0x1678…` one year back (also at a new game) and clear the yearly sums.
7. Every day: per station/site bookkeeping (`1177:2dc0`), then `1177:2a52`.

## Game end: `check_game_end` (`1177:1b0e`, image `0x327E`) *(code; outcome codes guessed)*

At sub-tick 0 only: cash (`DS:0x1178`) ≥ 1,900,000,000 units (19 billion DM) → win message 0x3A, returns 3;
cash ≤ 0 or the year-overflow bit → lose sequence (fast-forward is cancelled first), returns nonzero;
otherwise cash is capped at 2,000,000,000 units (the README's 20 billion cap at image `0x33E8`).
The caller turns a nonzero result into event 0xFF; `_.EXE` exit code 2/3 = lost/won (README).

## Timers, interrupts and determinism risks

Interrupt hooks found (byte-pattern search over the whole image + reading the code) *(code)*:

| Hook | Where | Effect on simulation |
|---|---|---|
| Sound Blaster IRQ (INT 0Ah/0Bh/0Dh/0Fh for IRQ 2/3/5/7) + PIC mask | driver in segment `1082` (image `0x0CC7…`) | audio only (*guess*); `/C` disables digitised sound. The handler switches to its own stack in its code segment (top `1082:0154`, saved SS:SP at `1082:0155`), so those bytes differ between runs |
| Mouse user event handler (INT 33h AX=0Ch, mask 1 = movement) | `2f8a:0490` (image `0x1FD30`) | cursor drawing only (*guess*) |
| INT 24h critical error, INT 0 divide error | C runtime / library | none |
| INT 8 / INT 1Ch / INT 9 | **none found** | — |
| PIT (ports 0x40/0x43) | **never programmed or read** | — |

Time-dependent code:

1. **The random generator reads real time** (BIOS tick count via INT 1Ah, `bios_ticks_since_start` `113c:000e`)
   on every call. This is the main determinism risk; details and mitigation in [`rng.md`](rng.md).
2. The speed throttle is a CPU busy-wait: affects only wall-clock pace, not results.
3. The CD-audio module (`4820`) reads the DOS time (`_dos_gettime`) to time tracks: music only. Four bytes at
   `5c31:ddb0` (hour, minute, second, hundredths) hold a wall-clock time and differ between runs *(verified; which
   routine writes them is a guess)*.
4. Input timing: which tick an event arrives in changes the outcome (normal; the tick gate below fixes it for tests).
5. The fast-forward mode and every construction action (`2282:000a`) increment `DS:0x762C`, which also feeds the
   RNG.
6. Many drawing routines wait for the VGA retrace (port 0x3DA): pace only.

## EMS (for snapshots) *(code)*

- Library in segment `3160` (image `0x21A3A…`): `ems_init` (checks the `EMMXXXX0` driver, status, page-frame
  segment), `ems_alloc_all` (allocates **all free pages minus 4** under one handle), `ems_map4` (maps 4 logical
  pages into physical pages 0–3), `ems_map4_restore_prev`, `ems_get_mapping`, `ems_free`, mappable-address query.
- **The EMS state lives in the code segment `3160`**: current 4 logical pages at `3160:0006…000D`, previous mapping
  at `000E…0015`, scratch at `0016…001D`, page count at `001E`, handle at `0020`, physical-page array at `0022`.
  A snapshot must therefore include that code segment (or all conventional memory) and not treat code as constant.
- `ems_manager_init` (`2965:27c2`) keeps its own bookkeeping in conventional memory (used pages capped at 256 =
  4 MB, a 256-byte page table and a 4 KB block table) and the page-frame far pointer at `DS:0x63D0/0x63D2`.
- Usage pattern: resource loading (`2965:2206` and friends) and map/tile access (`31c9:13be`, `31c9:16aa`,
  `31c9:1996`, drawing `152e:2728`, `4ccc:0040`) save the current mapping, map their pages, work, and map back.
  The simulation reaches EMS data through these wrappers (e.g. tile lookups during town growth), so the mapping
  at the start of a tick is restored after each call.
- `2767:08ae` allocates a separate 4-page handle temporarily (image `0x17F1E`, report/picture screen) and frees it.
- For a snapshot: dump all pages of the main handle (at least the first 256), the 64 KB page frame, the current
  mapping from `3160:0006`, and conventional memory. Restoring needs the same EMS page count and frame segment.

## Tick gate (patch `tick-gate`, M1.2)

Optional test patch in `original/tools/a4patch.py` (`apply tick-gate` / `revert tick-gate`; never applied by
`Install.ps1`). It replaces the speed throttle (step 4, image `0x1B55…0x1BC3` = `1177:03E5…0453`, 111 bytes, no
relocations) with new code plus its variables, all inside the block (code segment):

| Image | Bytes / field | Meaning |
|---|---|---|
| `0x1B55…0x1BB2` | 94 bytes of code | the gate logic below; saves AX and CX, clobbers ES and flags like the original block (the code at `0x1BC4` reloads ES and uses no register) |
| `0x1BB3` | `41 34 54 47` | signature "A4TG": the harness finds the block by searching memory for the code + signature |
| `0x1BB7` | GATE (u8) | `0xFF` = run free (default in the EXE), `0` = stop, `N` = 1…254: run N more ticks, then stop |
| `0x1BB8` | STOPPED (u8) | 1 while the loop waits at the gate |
| `0x1BB9` | TICKS (u32) | +1 on every pass of the main loop (gated or free); 0 at program start |
| `0x1BBD…0x1BC3` | `90` × 7 | padding |

Logic per pass: GATE = `0xFF` → the original throttle, reimplemented compactly (no delay while an input event is
pending; otherwise `(80 − speed)` × a `loop` of 7,000, which takes the same number of emulated instructions as the
original's 1,000 iterations × 7 instructions). GATE = 0 → set STOPPED, `sti` + `hlt` until GATE changes, clear
STOPPED, re-check from the top. GATE = N → decrement, no delay. Every path then increments TICKS and jumps to
`0x1BC4` (the original continuation).

The gate is passed after the input poll and the map-view UI of a pass and before the event dispatch and all
simulation steps. A stopped game has therefore finished every step of the previous tick; the snapshot point is
"between ticks". Physical address of image offset X = (DGROUP − 0x6444) × 16 + X.

Harness: `original/tools/dosbox/tickgate.py` (`status`, `stop [--no-wait]`, `run N`, `run --to T`, `free`,
`step-dump N --out DIR`). `run` writes GATE in chunks of ≤ 254 and waits until TICKS reached the chunk's end and
STOPPED = 1 with GATE = 0; if TICKS stalls (a modal window inside a tick) it exits with code 2 and the target, so the
window can be dismissed and the run continued with `run --to T`.

## Verified in DOSBox (M1.2, 2026-12-04)

Windows Sandbox, `dosbox-test.conf` (normal core, 25,000 fixed cycles, no sound), German CD `_.EXE` with
`bank-open`, `no-tax`, `tick-gate` (and `rng-gameclock` for runs C–E, see [`rng.md`](rng.md)); new game *Plan Berlin*.
The patched code disassembles as intended (capstone) and the game plays normally with GATE = `0xFF`.

- **Gate:** the gate closed in the System menu (`stop --no-wait`) held the game after the new-game setup
  (TICKS = 1, 1 April year 1, 0:00, sub-tick 1). `free` lets it run normally again; `stop` from free running stops
  at the next pass.
- **Tick = 1/312 hour:** `run 312` from 0:00 sub-tick 1 (TICKS 1 → 313) gave 1:00 sub-tick 1; again from
  28 April 0:00 sub-tick 0 → 1:00 sub-tick 0. `run 7488` (TICKS 313 → 7801) gave 2 April 1:00 sub-tick 1:
  exactly one day.
- **Modal windows block inside the tick:** on day 1 the tick reaching 10:00 (TICKS 3120) opened a stock-broker
  message; TICKS stood still until it was clicked away, then the run finished with the exact target. A *Focus*
  cover from the weekly jobs (TICKS 202176) behaved the same.
- **Throttle replacement:** at speed 0 / 40 the patched game runs 43.8 / 87.0 ticks/s, the original 44.2 / 87.6
  ticks/s (within 1 %).
- **Determinism** (identical scripted sequence after a DOSBox restart: gate closed in the System menu, new game,
  two clicks, snapshot at TICKS 1, run to TICKS 7801 with one click on the 10:00 message, snapshot):
  - *without* `rng-gameclock` (runs A, B): 101–142 DGROUP bytes differ, all from random numbers: the 36 stock
    records (`DS:0x16CE…0x1A5C`, stride 0x1A), `DS:0x1B0A…0x1B4E` and the `rand()` state `DS:0x60B8`; the far heap
    differs too. The new-game setup already draws a different number of random values (18,803 vs 18,812).
  - *with* `rng-gameclock` (runs C, D, E): **DGROUP identical** at TICKS 7801 (at TICKS 1 only the dead stack below
    SP, `DS:0xBFA0…0xBFC3`, differs). Conventional memory differs only in the Sound Blaster IRQ stack
    (`1082:013C…0155`, 2–4 bytes) and the wall-clock bytes `5c31:ddb0…ddb3`; VRAM and the EMS page frame are
    identical; upper memory differs in 2–6 bytes of the DOS area at `0x100000`/`0x102000` (HMA).
  - Comparisons must therefore mask: the stack below SP, `1082:0000…0157`, `5c31:ddb0…ddb3`, and the gate
    variables themselves.

## Open questions / to verify in DOSBox

- Closed 2026-12-08 (#225): fast-forward is entered by the hourglass buttons 0x9C / 0xD1 with no tool open (see
  *Fast-forward mode* above).
- Closed 2026-12-06: `4fa9:0360` = the airport planes (transport.md 4.13). Known before: `5051:0dee/0e66` = super projects, `1b60:0002` = factory production, `4178:000c` = growth stage of sprite 0xB8: see [`city-and-market.md`](city-and-market.md).
- Closed: outcome codes of `check_game_end` (won 3, lost 2; takeover and year 999 set the game-over bit): [`economy.md`](economy.md) 11.
- Closed 2026-12-08 (#243c): extended memory (the 15 MB at 0x110000, where DOSBox keeps the EMS logical pages) is identical
  too. Two independent runs with `tick-gate` and `rng-gameclock` (headless, German CD, *Plan Berlin*, gate closed before the
  new game, one click on the Focus cover, snapshots with `--extended` at TICKS 1 and TICKS 7801, `run --to 7801` ran 7,800
  ticks in 8 s): the `mem_ext.bin` dumps are byte-identical at both points. The run itself changes that memory (TICKS 1 vs
  7801: 6 pages of 4 KB, 648 bytes differ), so the test can tell. Conventional and upper memory differ only in the known
  places (the SB IRQ stack `1082:013C…0155`, the wall-clock bytes, the BIOS tick at 0x46C, a few HMA bytes; at TICKS 1 and
  7801: 25 and 7 bytes). *(verified: headless DOSBox)*
