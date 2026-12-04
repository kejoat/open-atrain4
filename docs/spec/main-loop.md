# Main loop, simulation tick and time (German CD build)

Work package M1.1 (`docs/roadmap/m0-m1.md`). Behaviour description in our own words (clean-room rule, ADR 0009).
Source: static analysis of `_.EXE.orig` (463,185 bytes, sha256 `1348…f1ccd`) with Ghidra 12.1.4 and capstone,
2026-12-04. **Nothing in this file has been verified in the running game yet**: every statement is a *hypothesis*
unless marked *verified*. Items marked *(code)* are read directly from the code and are very likely right; items
marked *(guess)* are interpretations of what a routine is for.

## Address conventions

- **Image offset** = file offset − 0x5E00. Ghidra loads the image at segment 0x1000, so Ghidra `SSSS:OOOO`
  = image offset `SSSS*16 + OOOO − 0x10000`. Example: `1177:14de` = image `0x2C4E`.
- **DGROUP** (DS = SS of the game) is Ghidra segment `7444` = image paragraph `0x6444`. A variable `DS:X` appears in
  Ghidra as `7448:(X−0x40)` because Ghidra starts the data block at `7448`. At run time,
  `load_segment = DGROUP − 0x6444` and **physical address of image offset X = load_segment*16 + X**
  (e.g. DGROUP `0x65E8` → load segment `0x01A4`).
- Most code reads globals as `mov es,[DS:61xx]` + `es:[var]`; the `DS:0x6100…0x6DFF` table holds the (relocated)
  segment of each variable. All clock/speed variables below resolve to DGROUP.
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
  *(code)*
- One vehicle is moved per tick, round robin over 52 slots (`DS:0x0FA8`, 0…51), so each vehicle slot is processed
  6 times per game hour. *(code)*
- While a modal window is open (System menu, message box, *Focus* cover, dialogs) the game runs that window's own
  input loop inside one tick, so the simulation stands still. This matches the README observation that open
  messages pause game time. *(code for menus; message boxes not traced)*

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
| 12 | `0x1C7A` | `4fa9:0360` | countdown 11→0 for a blinking UI element *(guess)* |
| 13 | `0x1C7F` | `41ce:04ba` | at sub-tick 7 of each hour: a 6-state event state machine (`DS:0x6420`), started at 14:00 *(purpose unknown)* |
| 14 | `0x1C84` | `5051:0e66` | Mon–Fri 15:00, sub-tick 21: executes a pending order of kind 1 if state `DS:0x1C1A` = 1 *(guess: stock order)* |
| 15 | `0x1C89` | `5051:0dee` | Mon–Fri 16:00, sub-tick 55: same for kind 0 (`DS:0x1C02`) |
| 16 | `0x1C8E` | `town_growth_tick` `1bba:14a8` | every 78 sub-ticks (0, 78, 156, 234): advance the growth index `DS:0x398E` (0…100) and grow the town around one development site (uses the RNG) |
| 17 | `0x1C94` | `check_game_end` `1177:1b0e` | at the start of each hour: win/lose checks and cash cap; nonzero → event 0xFF (leave loop) |
| 18 | `0x1CAE` | inline | `DS:0x0FA8` += 1, wraps at 52 |
| 19 | `0x1CC6` | inline | leave the loop on event 0xFE/0xFF, else back to step 1 |

## Game speed ("Spieltakt") *(code)*

- Speed is `DS:0x0FAA`, range 0…80 (0x50). The speed dialog (`586a:000a` / `586a:0148`) sets it to
  `(slider event − 0x100) × 2` and clamps it to 0…80.
- Throttle (step 4): **only when no input event is pending** and speed < 80, the loop spins
  `(80 − speed) × 1000` empty iterations (each does a 32-bit shift of a stack variable). The delay is in CPU
  instructions, so real-time speed depends on the CPU (DOSBox `cycles`). At speed 80 there is no delay.
- Speed has **no effect on simulation results**: the same work happens per tick at every speed. Exceptions that are
  not simulation: the day/holiday music changes in `sim_clock_advance`/`sim_hourly` happen only when speed ≤ 61
  (0x3D).
- **Fast-forward mode** (`1177:0844`, entered by some command when `DS:0x0E8E` = −1): stores speed+1 in
  `DS:0x0EC8` and sets speed to 80; Esc (or the hourly end check) restores the old speed. While active, the
  hourly start-of-hour event and the event polling differ slightly, and `DS:0x762C` counts ticks (this counter
  feeds the random generator, see [`rng.md`](rng.md)).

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
   Weekday 5 and 6 are the weekend (see `calendar_day_type`), so weekday 0 is most likely Monday.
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
   | 0 | `calendar_day_type` `1177:244c` → `DS:0xDDB4` | 0 = working day, 1 = Sunday-type, 6 = Saturday-type, 2 = holiday (fixed dates table `DS:0x3296` + some Mondays in Apr/May/Aug), 4 = New Year (Jan 1–3, Dec 26–31) *(code; names guessed)* |
   | 4 | `stock_prices_daily` `2696:0040` | only on working days: new prices for 36 stocks, driven by the market trend state `DS:0x16C2` and the economy index `DS:0x1C00`; uses the RNG heavily |
   | 9 | `408a:0084` (image `0x30924`) | tax due is cleared outside April–June; **on June 1 the tax due is paid** (see README); then on working days a stock-trend news message |
   | 10 | `finance_10h_dividends` `4178:02c2` | Mondays: `2696:0602` (random market event); **July 1: dividends** for held shares are added to cash |
   | 11 | `4178:039e` (image `0x31B1E`) | day 24: cash += `DS:0x117C` / 1000 *(guess: interest)*; then the 5 loan slots: repayment when due (README `0x31CA7/0x31CB1`) |
   | 22 | `4178:0100` (image `0x31880`) | economy index `DS:0x1C00` random walk: with 10 % chance it moves (direction depends on `DS:0xDE84`), clamped 5…220 *(code; meaning guessed)* |

4. Every hour: `land_valuation_row` (`1177:3758`): from day 20 on, one map row per hour (128 rows) is valued; after
   the last row the land asset value `DS:0x1180` is replaced.
5. Every hour: `map_tiles_hourly_scan` (`4178:00a2`): 50 of the 16,384 map tiles, round robin (`[0xA278]` in
   segment `6a1a`).
6. Odd hours: `4178:000c` (advances one tile of type 0xB8 by one stage, round robin over all tiles *(guess)*).
7. Every hour: `city_block_update_hourly` (`1bba:009a`): one of 256 city blocks; after a full round the city
   statistics (`DS:0x1674`, `DS:0x1678`) are recomputed.
8. Odd hours 9…19: `1b60:0002` (32 items, *purpose unknown*).
9. Music/news by calendar: Friday 19:00 weekend music (only if speed ≤ 61), Monday 0:00 back to season music;
   Dec 25 8:00 news 0x37 + window; Dec 26 0:00 music; October Monday 8:00 in week 1 news 0x63 (if `DS:0x2546`);
   Jan 1 8:00 news 0x73, counters `0x4B46…0x4B48` reset, window.
10. `hourly_daily_and_graph_refresh` (`4e91:03c8`): calls **`sim_daily`** (which does nothing except at 0:00) and
    refreshes open graph windows.
11. Refresh of two map windows if open (`3df6:19a4`).

## Daily: `sim_daily` (`408a:0120`, image `0x309C0`) *(code; meaning partly guessed)*

Runs only at hour 0, sub-tick 0 (also called once when a new game starts, from `4917:000c`).

1. Day 1: monthly income for 21 building/asset categories (per object: value → income booked to the month);
   then `408a:0b64`.
2. **April 1** (unless `DS:0x255A`): fiscal year end: yearly snapshot of per-object values, **annual report**
   windows, profit comparison message, report screen `2767:036a` (uses a temporary 4-page EMS handle).
3. Every day: clear per-vehicle daily counters (52 slots), roll the daily accounts (`408a:087c(0)`).
4. Weekday 5: `2696:0002` (stock market weekly job *(guess)*).
5. Day 20: start land valuation (`DS:0x15EC` = 1, sum `DS:0x15EE` = 0).
6. Day 1: clear monthly counters of 60 stations (stride 0x3C at `0x7C08`) and 40 other sites (stride 0x34 at
   `0x04C4`), decay `DS:0x15FC` by 3, roll the monthly accounts (`408a:087c(1)`); in **April** also the yearly
   accounts (`408a:087c(2)`), **fix the tax due** `[0x64CA]` = VERBINDLICH − loans (image `0x30F04`, README), and
   clear the yearly sums.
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
| Sound Blaster IRQ (INT 0Ah/0Bh/0Dh/0Fh for IRQ 2/3/5/7) + PIC mask | driver in segment `1082` (image `0x0CC7…`) | audio only (*guess*); `/C` disables digitised sound |
| Mouse user event handler (INT 33h AX=0Ch, mask 1 = movement) | `2f8a:0490` (image `0x1FD30`) | cursor drawing only (*guess*) |
| INT 24h critical error, INT 0 divide error | C runtime / library | none |
| INT 8 / INT 1Ch / INT 9 | **none found** | — |
| PIT (ports 0x40/0x43) | **never programmed or read** | — |

Time-dependent code:

1. **The random generator reads real time** (BIOS tick count via INT 1Ah, `bios_ticks_since_start` `113c:000e`)
   on every call. This is the main determinism risk; details and mitigation in [`rng.md`](rng.md).
2. The speed throttle is a CPU busy-wait: affects only wall-clock pace, not results.
3. The CD-audio module (`4820`) reads the DOS time (`_dos_gettime`) to time tracks: music only.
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

## Open questions / to verify in DOSBox

- Verify the tick definition: read `DS:0x0FB4`/`0x0FB2` while stepping with the tick gate (M1.2): 312 ticks per hour.
- Which command enters fast-forward mode (`1177:0844`, `DS:0x0E8E` = −1)?
- Meaning of `41ce:04ba` (event state machine), `5051:0dee/0e66`, `1b60:0002`, `4178:000c`, `4fa9:0360`.
- Do message boxes raised inside `sim_hourly`/`sim_daily` block within the tick (modal) or are they queued?
- Weekday numbering (is 0 Monday?) and the outcome codes of `check_game_end`.
