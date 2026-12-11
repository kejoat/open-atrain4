# A IV Network$ (A4 Networks): German CD version, playable, modded, reverse-engineered

Economic simulation by Artdink / Infogrames (1995), international version of *A-Ressha de Ikou IV* (A-Train IV).
German title *A IV Network$ – Zug um Zug zum Erfolg*. This folder makes **your own German CD** playable in
DOSBox Staging, adds the two maps that only exist on the floppy version, and documents everything found about the
game: launch chain, mechanics, file formats, memory layout, code locations, cheats.

Everything below was verified in the running game unless marked *hypothesis* (findings since 2026-12-04). This file
is the full reverse-engineering reference.

- Start: double-click **`A4.cmd`** (or `A4.cmd dos` for a DOS prompt, `A4.cmd debug` for the DOSBox debugger build)
- (Re)install: `powershell -ExecutionPolicy Bypass -File original\Install.ps1` (idempotent; commands here run from the repository root)
- Repo overview: [`../README.md`](../README.md)

## Contents of this folder

| Path | What | In git |
|---|---|---|
| `cd/AIV.mds`, `AIV.mdf` | Alcohol 120% image of the German CD (raw 2448-byte sectors incl. subchannel) | no (media) |
| `floppy/` | English floppy release (installer archive + unpacked `Disk/`) | no (media) |
| `summary.md` | notes from an earlier AI chat (see "Corrections" below) | no (local notes) |
| `image/AIV.cue` + `AIV.bin` | CD converted for DOSBox (data track + 12 CD-audio tracks), made by `tools/mdf2cue.py` | no (generated) |
| `drive_c/` | DOSBox drive C:; game installed in `drive_c\INFOGRAM\A4\` incl. saves `SAV01..10` and the extra maps | no (generated) |
| `capture/` | DOSBox screenshots (Ctrl+F5) | no |
| `dosbox-a4.conf` | DOSBox Staging settings (S3 SVGA, 16 MB, EMS, SB16, mouse captured, **REST API on 127.0.0.1:8086**) | yes |
| `A4.cmd` | launcher (mounts C: and the CUE as D:, runs `A4.BAT`, exits) | yes |
| `Install.ps1` | installer (DOSBox Staging, image, game files, extra maps, patches) | yes |
| `tools/` | own tools (below) | yes |

### Tools (`tools/`, Python 3 stdlib only)

| Tool | Purpose |
|---|---|
| `a4trainer.py` | **live trainer** while the game runs: `status`, `cash --set/--add`, `clock`, `stipend` (money every in-game month, cash floor) |
| `a4save.py` | **save/map editor** offline: `list`, `show`, `cash --set/--add`, `rename` |
| `a4patch.py` | **EXE patches** (`status`, `apply`, `revert`): `bank-open`, `no-tax`; keeps `_.EXE.orig` |
| `a4gfx.py` | `.256` images → PNG |
| `capcompare.py` | compares a raw DOSBox capture with a `.256` picture + palette (finds the position, counts differing pixels, `--diff` PNG) |
| `mdf2cue.py` | Alcohol MDS/MDF → BIN/CUE (+ ISO of the data track) |
| `adlib_trace.py` | runs the English floppy's AdLib driver `ADLIBM.COM` in Unicorn (x86 emulation, no DOS) on an `NW<n>.ADD` and prints the OPL register writes per 60 Hz tick: the reference for `src/formats/src/adlib_music.cpp` (format: `docs/spec/formats/adlib-music.md`; needs `unicorn`, e.g. `local/tools/oracle-venv`) |
| `dosbox/keys.ps1`, `mouse.ps1`, `snap.ps1`, `textscr.py` | drive DOSBox from scripts (keys as scancodes, mouse, screenshots, text screen); see "Automating" |
| `dosbox/tickgate.py` | steps the original tick by tick (needs patch `tick-gate`): `status`, `stop`, `run N`, `run --to T`, `free`, `step-dump N --out DIR` |
| `dosbox/snapshot.py` | full memory snapshot of the running game (`save`, `info`): 0-0x10FFEF (+ `--extended` up to 16 MB), CPU state, manifest with edition, DGROUP base, date, cash; into `local/snapshots/` |
| `oracle/` | function-level comparison with the original's machine code (Unicorn 16-bit emulator on a snapshot; venv `local/tools/oracle-venv`, pinned `requirements.txt`): `unicorn_runner.py`, tax fuzzer `fuzz_tax.py` + reference `ref_tax.py` |
| `a4lib.py` | shared helpers (REST access, DGROUP locator) used by the trainer and the snapshot tool |
| `dosbox/memscan.py` | find variables in emulated RAM: `find <value>`, `dump`, `diff` two dumps (what changed after an in-game action) |
| `sandbox/sandbox.ps1` (+ `agent.ps1`) | runs DOSBox and all key/mouse/screenshot helpers **inside Windows Sandbox**, isolated from the user's desktop (see "Automating") |
| `headless/a4headless.py` (+ `headless.ps1`) | runs the game **headless in WSL** (Xvfb + DOSBox Staging for Linux): invisible, muted, several instances in parallel, each with its own unpatched copy of the game (see "Automating") |

The REST tools (`a4trainer.py`, `dosbox/memscan.py`, `snapshot.py`, `tickgate.py`, `textscr.py [port]`) take
`--port` (default 8086) to talk to another DOSBox, e.g. headless instance N on 8086+N. They reuse one HTTP keep-alive connection per process (`a4lib.request`; `a4headless.py` per instance), so long polling loops do not open a new TCP connection per request and exhaust ephemeral ports.

## Versions and maps

| | German CD (1995-06) | English floppy |
|---|---|---|
| Maps | 10 (`D:MAP01..MAP10`) | 5 (`map01..map05`) |
| Videos | MUX intro, James Coburn "Dwight Owen Barnes" messages (OV English or German dub), win/lose, n-tv news, Focus covers | none |
| Music | 12 CD-audio tracks (track 2–13) | AdLib/SB (`adlibm.com`) |
| Speech | German voice clips `*.CD` (VOC) | `*.voc` (few) |
| EXE | `_.EXE` 463,185 bytes, MS C 16-bit real mode + EMS | `_.exe` 455,937 bytes, same engine |

### Editions (own copies, for testing)

Further editions are kept locally in `original/editions/` (git-ignored; partly still packed). The game EXE `_.EXE`
identifies the build:

| Edition | Local copy | `_.EXE` size | `_.EXE` sha256 |
|---|---|---|---|
| German CD (reference, installed here) | `cd/AIV.mds/.mdf`; a second image of the same CD in `editions/archive/` (not compared byte-wise) | 463,185 | `1348329386524602ac2cec1674147d779dcaccf302ac3d82326a8b3b3f8f1ccd` |
| US CD *C.E.O.* (I-Motion) | `editions/ceo-us/` (CD image + installed copy); a CloneCD image in `editions/archive/` | 463,009 | `3e4e4940a8de484980ac1d9563ebf0eef4d5e1752065ae32735a4f6d896aacdb` |
| US *C.E.O.* standalone install (with `NETPLAY.EXE`) | `editions/archive/` | 463,009 | `b23029eafa9af1f88a773871a10ddf67b59d4f09c5a80d23f420f796a70b3a62` (other revision) |
| French CD *L'art supreme c'est le business* | `editions/archive/` (installer + CD image) | 462,023 | `a90877239e821864256cd589e2f6e99130ee4d47ef705c870753e23296fbca25` |
| English floppy, build A | `floppy/` | 455,937 | `2847dbfca9167ff27339bf242008693651e92b28ee30d578a18c47caff314ea4` |
| English floppy v1.122 (`VER` "ENG/1.122"), build B | `editions/archive/` (installed + installer + disk images) | 455,937 | `ea9e941b34c337b1090dfc01a46c5a60370501ca2a36b99940ca1b5caceb7e14` |
| German floppy v1.06 (`VER` "ALL/1.06") | `editions/archive/` (installer + disk images) | 456,779 | `ca1d35a4...59c50658` |
| Korean *A-Train IV* (1994) | `editions/archive/` | `A4K.EXE` 564,374 | different engine lineage (Japanese original), for comparison only |

The Korean build (Artdink/SsangYong, 1994) is a research aid: same save/map file set **with the same sizes**
(`USR\AV1.DAT` 7,168, `MB1/MH1/MA1` 16,384, `MR1` 32,768, `DR1` 12,288, `AP1` 700, ...: one map set `*1.DAT`),
`SYS\DIALOG.TXT` 17,223 bytes (international `DIALF.TXT` 17,221), `SYS\A4.FMT`, `PNAME.TXT` 1,333 (identical size),
but other graphics formats (`*.DD9`, `*.DDT`, `*.M16`, `BMP\A4.BMP`, Hangul font `HAN844.FNT`) with Japanese names
(`USR\SYARYO1-4.DD9` = 車両 vehicles), a demo/attract mode (`DEMO\A4DEMO.DAT`, `MAPREC.DAT`) and `END\ENDING.DAT`,
`OVER\GOVER.DAT`. Only listed so far (2026-12-04), not unpacked or run.

**Edition comparison** (static, 2026-12-04; details in [`docs/editions.md`](../docs/editions.md)): money constants are
**scaled per edition** (vs German CD: US ×2/3, French ×4, English floppy ×0.4; e.g. stock price range 25…1525 →
16…1016 / 100… / 10…610), so economies are rebalanced per currency, not only relabelled. Core routines
(`random_range`, `sim_daily`, balance/tax `1177:2a52`, `main_loop`) have identical code in the German, US and French
CD builds; the floppy build has a different module layout. Holiday calendar differs in US/French; a loan limit of 5
exists only in the CD builds. Maps: Como and Vancouver floppy-only; the German CD's Berlin, Paris and London are
different scenarios (start date, cash, stations, tiles) from the US/French ones; Washington is identical on all CDs.
French CD has two speech sets (female/male address variants of the dialogue). Not yet verified in the running game.

Manuals and documents (local): C.E.O. manual PDF (+ an mp3 and an mp4) in `editions/ceo-us/extras/`; German handbook
`A4_HB.PDF` (*Zug um Zug zum Erfolg*), code sheet and warning leaflet scans and a Korean manual in
`editions/archive/`. The English `README.TXT` of C.E.O. lists last-minute changes not in the manual.

Map list (name = 16 bytes at `AV.DAT+0x20`):

| CD | Name | Floppy | Name | Relation |
|---|---|---|---|---|
| MAP01 | BERLIN | – | | CD only |
| MAP02 | GÖTEBORG | map03 | GOTEBORG | same map grids; `AS`/`AT`/`AV.DAT` differ |
| MAP03 | SEATTLE | map02 | CLEVELAND | same map, renamed (`AS`/`AT`/`AV.DAT` differ) |
| MAP04 | BARCELONA | – | | CD only |
| MAP05 | WIEN | – | | CD only |
| MAP06 | MOSKAU | – | | CD only |
| MAP07 | PARIS | – | | CD only |
| MAP08 | LONDON | – | | CD only |
| MAP09 | KAIMAN INSELN | map05 | CAYMAN ISLANDS | identical except `AV.DAT` (name, company) |
| MAP10 | WASHINGTON D.C. | – | | CD only (layout similar to Vancouver, different map) |
| – | | map01 | COME (Como) | **floppy only → installed as C:MAP01 "COMO"** |
| – | | map04 | VANCOUVER | **floppy only → installed as C:MAP02** |

**How the extra maps work without any EXE change:** in *Neues Spiel* the box left of the list is a drive selector
(shows `D:`). Clicking it cycles the drive letter; the game reads `X:MAP01..MAP10\AV.DAT` from the current directory
of that drive. On `C:` the current directory is `\INFOGRAM\A4`, so `C:\INFOGRAM\A4\MAP01..02` show up as
*PLAN COMO* and *PLAN VANCOUVER* (empty slots show `PLAN --------`). Como was loaded and played in the CD engine.
8 more slots are free on C: for further maps (any save can serve as a map, see formats).
Verified 2026-12-11 (#417, headless): the selector cycles D: -> Y: -> C: -> D: (one click each; a generated map exported by
`openA4-cli map dosbox/generate --drive-c` into `C:\INFOGRAM\A4\MAP04` is listed there as *PLAN <name>*, starts on 1 April with
the slot's profile and runs; an exported `SAV01` shows in *Spiel laden* as `PL 4 01 APR J 001 00:00`).

### Corrections to `summary.md`

- The **German CD has the James Coburn videos too** (English original or German dub, chosen at every start).
- The floppy does have maps the CD lacks: **Como and Vancouver** (verified by comparing all map files; file-by-file
  hash comparison 2026-12-04: the shared maps have identical `MA/MB/MH/MR/AP/DB/DC/DR/PB/SB.DAT`, the importer uses
  the four grids `MA/MB/MH/MR` to mark duplicates).
- Floppy maps: 5, CD: 10 (as noted); "Berlin, London, Washington" are CD maps, not floppy ones.

## Series background

Owner-supplied overview, unverified; full page: `docs/background/a-train-series.md`.

- A-Train (*A列車で行こう*) is Artdink's series since 1985; Western titles often differ (II = Railroad Empire,
  9 = The Train Giant).
- A IV Network$ (US: C.E.O.) is **not a port** of the Japanese A-Train IV (1993: PC-98, FM Towns, Windows). It is a
  separate 1995 MS-DOS game, reportedly by ERE Informatique with Artdink's help, reusing some A4 assets.
- So Japanese/Korean "A-Train IV" releases are most likely a different game with different files. The importer
  supports only A IV Network$ / C.E.O. editions; other editions need analysis first.
- Cast and publisher claims in the overview are unverified trivia.

## Playing

- `A4.cmd` → language screen (flag: **US = original English video, German flag = German dub**) → intro (Esc skips)
  → *Identification* form of `ACCRED.EXE` (**at every start**, cannot be skipped: Mr/Mrs, name, forename, address,
  "personal save file" code, OK; only the Mr/Mrs word and the code are stored, as `NAME.DAT`, harmless; details
  [`docs/spec/formats/accred.md`](../docs/spec/formats/accred.md)) → video message (Esc) → game menu.
- Mouse is captured on start; **Ctrl+F10** releases it. Fullscreen: Alt+Enter. Speed: Ctrl+F11/F12.
- **Right-click closes menus/windows**; a click dismisses messages. Game speed: *System → Spieltakt*.
- Bank (*Bank*): loans of 1/2/3 years, rate from the economy index (6–14 %), limit 0.7 × AKTIVA − existing loans; open Mon–Fri on working days 9:00–16:59 (always with patch `bank-open`). Details: [`docs/spec/economy.md`](../docs/spec/economy.md).
- UI layer (windows, message box, input, title flow): [`docs/spec/ui.md`](../docs/spec/ui.md). Right click = Esc; 1 mickey = 1 px; message box at (224,336), closes on a key, a right click or a left click above y=400; while its voice plays only a right click (stops it and closes the box) or Esc (stops it only) count, left clicks and other keys are lost (verified 2026-12-06); cursor hotspot is mouse−1. System button hit box 250–389 × 4–12 (`DS:0x2A8A`, verified 2026-12-06).
- Saves: *System → Spiel sichern/laden*, 10 slots on C: (`SAV01..SAV10`), list shows `PL n DD MON J YYY HH:MM`.

## Cheats and mods (all verified in the running game)

### Live trainer (DOSBox REST API)

```powershell
python original\tools\a4trainer.py status                       # date + balance sheet
python original\tools\a4trainer.py cash --set 5000000000          # 5 billion DM cash
python original\tools\a4trainer.py stipend 50000000               # +50 million DM each in-game month
python original\tools\a4trainer.py stipend 0 --floor 100000000    # cash never below 100 million
python original\tools\a4trainer.py clock --hour 22                # set the clock
```
Amounts are DM as shown in the game. `stipend` runs until Ctrl+C and survives loading another save.

### Save editor

```powershell
python original\tools\a4save.py list
python original\tools\a4save.py cash SAV01 --set 2000000000     # then load slot 1 in the game
python original\tools\a4save.py rename MAP03 "MEINE STADT"       # name a custom map on C:
```

### EXE patches (applied by `Install.ps1`; `-NoPatches` leaves the EXE original)

| Patch | Effect | Change (image offset) |
|---|---|---|
| `bank-open` | bank and stock exchange open 24 h | `0x2CC2`/`0x2CD8`: `mov word es:[0x619C],1/2` → `,0` |
| `no-tax` | the tax due on June 1st is not deducted (otherwise cash ≤ 0 means bankruptcy; DS `0x0FBC` is only the cash-milestone level, not a game-over flag) | `0x30990` `jle`→`jmp`; `0x309AA` `sub dword es:[0x1178],eax` → 6×`nop` |

`python tools\a4patch.py status` / `revert all`; the backup is `drive_c\INFOGRAM\A4\_.EXE.orig`.

## How the game works

### Launch chain (`A4.BAT` in `C:\INFOGRAM\A4`)

```
SET DOS4G=QUIET
___            DOS/4G program: "Software Hersteller Message" (US/DE flag) → errorlevel 3 = original (/VO), else /VF
__ /VO|/VF     Borland C launcher: finds the CD (MSCDEX), plays MUX videos via NETMUX.EXE: MUXS1.CFG, then ACCRED.EXE (the
               identification form, every start; writes NAME.DAT), then MUXS2*.CFG
_              the game (MS C 16-bit real mode, EMS); exit code 2 = lost, 3 = won
__ /PLOS|/PWIN plays the lose / win video
```
`_.EXE` command line: `/C` = no digitised sound (also frees memory), `/D<x>` only prints `DEBUG MODE:<x>` (no hidden
cheat mode). The CD installer (`INSTALL.EXE`) does nothing but copy the CD's `\HD` folder to `C:\INFOGRAM\A4`
(byte-identical, incl. empty `SAV01..10\SAV`); `Install.ps1` does the same with 7-Zip. Maps and media stay on the CD.

### Rules from the manuals

All rules and UI facts from the US manual, the German booklet and the US README are in
[`docs/spec/manual-rules.md`](../docs/spec/manual-rules.md) (own words, page references, each fact marked known /
consistent / new / contradicting, plus 23 open questions for reverse engineering). Highlights: keyboard shortcuts
(Alt-1…9, Alt-S menus, Ctrl-S satellite, Insert/Delete = mouse buttons, right Shift + arrows scroll); map view (spec `docs/spec/ui.md` 4.4, `formats/maps.md`): scroll step = movement index s (1..99) = +-s columns / +-2s rows (keys 1-9 or right Shift + pad), camera clamped per window; satellite map stages 48/96/160 px wide, 2 px per map column; half size = button "DISPLAY SET WIDE" (zoom 2); cut view = deepest level only (`1177:2650`); 180 degree view = own modal picture (`1177:0ea6`); which windows
stop the clock; bank balance earns 0.1 %/month (code: 0.1 % of the lowest midnight cash, paid on day 24); hard limits (512 branches, 36 stocks, 30 passenger + 10 freight
trains, 2 monorails, 10 buses, 1-5 cars, 5 ports, 1 airport); bankruptcy on negative cash or a missed loan payment.
Contradictions resolved in code ([`economy.md`](../docs/spec/economy.md)): tax is fixed 1 April (manual: 1 March); loans are
discount loans, no monthly payments (manual: monthly); the rate follows the economy index (not fixed 8 %); the code
has a win at cash ≥ 19 bn DM.

### Mechanics found in the code

- **Clock**: year/month/day/hour as u16 (DGROUP `0xFAC/0xFAE/0xFB0/0xFB2`); the hourly tick (image `0x2C60`) also sets
  the office-hours flag `[0x619C]` (seg via `DS:[0x61A4]`): 0 = 9–16 h, 1 = from 17 h, 2 = before 9 h. Bank (portrait
  0x20, image `0x41B76`) and stock exchange (portrait 0x1C, `0x4900E`) refuse with message 6+flag when it is ≠ 0.
- **Cash** is an i32 in units of **10 DM** (DGROUP `0x1178`); bookings saturate at 2,000,000,000 units = **20
  billion DM**. `check_game_end` (`1177:1b0e`): **win at cash ≥ 19 bn DM**, **lose at cash ≤ 0 or year 1000**; its own
  cash clamp is unreachable. Milestone messages ("Ihr Kapital beträgt über 1 Milliarden", levels in DS `0x0FBC`) in the same routine.
- **Balance sheet**: AKTIVA = cash + land + buildings + vehicles + branches + shares (recomputed about monthly).
  VERBINDLICH = loans + income tax + wealth tax.
- **Taxes** (image `0x4335…0x43CE`): income tax = max(short-term profit, 0) / 2 + 10; wealth tax = (AKTIVA − shares −
  vehicles − cash) / 20, i.e. 5 % of land + buildings + branches. In **April** (`0x30F04`) the amount due
  (VERBINDLICH − loans) is fixed into `[0x64CA]` (seg via `DS:[0x67B8]`); on **June 1st** (`0x30924`) it is
  subtracted from cash (only at sub-tick 0 of hour 9, `DS:0x0FB4` = 0; far routine `408a:0084`..`408a:011e`, only caller the hour-9 case of `sim_hourly` at `1177:185a`; it also calls `fiscal_month_column` and discards the result); if it is larger than cash, `[0xFBC] = 0x10`, then reset to 0 (`0x0FBC` is the cash-milestone level, 0x10 is only a fallback marker; the real consequence is cash ≤ 0 = bankruptcy). Taxes are fixed on **1 April** and paid **1 June 09:00** (**verified in the vanilla game 2026-12-05**: Berlin y1 due 408,395, cash dropped by it; a save made 1 June 08:xx and reloaded **skips the payment**: the load moves the clock to the next full hour without running that hour's jobs (`55c5:1604` sets sub-tick 10000, then `sim_clock_advance` `55c5:29de`), so the game resumes at 09:00 with sub-tick != 0; the load tail `4917:05ca` additionally clears the due when month == 6 (covers 00:00-07:59). Verified headless (#4). The earlier "due still set after load" came from the patched EXE). Also verified in game: share sale books 35 % of the value to `DS:0x1378`; a loan taken on 29 Feb is never repaid. **Test pitfall:** the installed `_.EXE` has `no-tax` (clears the due, no cash drop), so tax checks need the vanilla EXE (`a4patch.py status`; headless default).
- **Tax formula verified by oracle** (2026-12-04, M1.4): the tax block (image 0x4335…, inside the far balance-sheet
  routine `1177:2a52` = image 0x41C2…0x4481) matches the formulas above on 10,000/10,000 random inputs incl. negative
  values (division truncates toward zero, i32 wrap-around). The balance sheet keeps columns: AKTIVA at
  `0x1148 + 4*idx`, VERBINDLICH at `0x1384 + 4*idx`, equity (AKTIVA − VERBINDLICH) at `0x13C4 + 4*idx`, current
  column idx = 11 (hence AKTIVA `0x1174`). Short-term profit `0x1380` is computed by the same routine from the revenue
  and expense sums. VERBINDLICH = income tax + wealth tax + loans (confirmed).
- **Loans**: DGROUP `0x13B4` (sum of 5 slots at `0x1B60/0x1BA0/0x1BE0`). Discount loans: interest = amount/100 × rate × years is paid up front (cash += amount − interest), the full amount is repaid at maturity (11:00, image `0x31CA7/0x31CB1`), no instalments, no early repayment. Limit 0.7 × AKTIVA − loans. Deposit interest 0.1 % of the lowest midnight cash on day 24.
- **Settings** `DIP.DAT` (32 bytes, 8 UI option words: music, messages, grid, SYMBOLLEISTE, 12/24 h clock, day/night): no economy rule. Word 0x08 = `DS:0x0EE4` = **SYMBOLLEISTE** (0 AUS default, 1 EIN): EIN replaces both left text panels by the icon strip `MENUQK.256` (all 27 tools as icons, no sub-menus), switched at once from the Optionen dialog *(verified headless 2026-12-06: capture equals MENUQK at (0,16), DIP.DAT word 0x08 written on close)*. `DS:0x0EE2` = **Mesh option** (4th word, 0 or 4; with 4 ground sprites 0/1 become 4/5 = grid lines), not a season or ground offset.
- New game (lock-step verified 2026-12-05, `docs/spec/economy.md` 12): cash is fixed at 12,500,000 units, not taken from the map's `AV.DAT`; the map's share capital and loans are divided by 4. Start cash after the day-1 bookings: Como 12,539,156, Berlin 12,499,848 (the older 125,442,650 DM was a reading days into the game). `5388:1002` (subsidiary market list; the game also reruns it on every opening of the Filialen window) runs once here and makes about 18,400 draws (Como 18,380, Berlin 18,549) before the first stock prices; weekday and A-IV price come from `AV.DAT` (Como Friday, price 2000), not reset. Subsidiary value (`2142:11f4`) uses the fiscal-year counters `6a1a:9364` / last year `6a1a:9764`, not the turnover (Como start 120,865,375 units, wealth tax about 6.2 million units each June; Como's bankruptcy in year 2 is the original's own behaviour). Spec: `docs/spec/city-and-market.md` 3.4, 11.
- Market list `5388:1002` draw order: `rr(0,127)` twice (origin), then per cell (16x16x8x8 walk) `rr(0,60)`, a listed cell costs one more `rr(45,145)`, finally 1,856 x `rr(0,20)` (spec `city-and-market.md` 3.5). Land-class sum `1bba:07fe` skips neighbours with x or y outside 0..127 (unlike the aliased cell readers; 1.9). The 16 bytes `6a1a:4B18..4B27` (UI rectangles) that the price class reads past row 127 are `00 00 6A 02 F2 01 8F 00 17 00 00 00 C0 01 E0 01` on both maps and serve as the remake's vanilla substitute (section 2). Result: the remake runs exactly like the original's true new game for 400 days on Como (89,289 draws) and Berlin (332,203), every draw and argument equal; both go bankrupt on 1 June year 2. The lock-step harness is local only.
- Day type (`1177:244c`): 0 working day; fixed holidays from the byte table `DS:0x3296` (1 Jan, 25/26 Dec) and Monday date windows in April, May and August give 2; Sunday 1, Saturday 6, New-Year period 4. Only type 0 has stock prices (04:00), open exchange and bank. Spec: `docs/spec/economy.md` *Day type*.
- News details (verified in lock-step, `docs/spec/city-and-market.md` 6.3/6.5): news 3 (blocked vehicle at 8:00) costs 500,000 units each showing; 0x40 raises the 82 construction prices `DS:0x0F02...` by 10 %; sector booms 0x85...0x95 add 200 to fixed companies' price; the group-1 counter `6a1a:4B48` can reach -1 after the July/January reset and then blocks group-1 random news until the next reset; the random pick never takes the first candidate; `DS:0x1AC2` is an EXE constant, `DS:0x16A0` the flag for construction item 0x16.
- Off-map cells: sprite/type readers do no range check (the land-class sum `1bba:07fe` does and skips them); reads at x/y outside 0..127 wrap inside the 64 KB segment and alias the neighbouring buffers (MB, MR, MH back to back). The land-price walk at column 126/127 reaches y = 128/129 this way (row 52 = 5,100). Beyond the EMS frame the reads hit `F000:3E00..3FFF` (zero in DOSBox, BIOS ROM on real hardware; the remake follows DOSBox). Spec: `docs/spec/city-and-market.md` 1.12, 2.
- **RE guide answers (2026-12-05, specs `transport.md` 5.2/6.3, `city-and-market.md` 1.1/1.8/1.9/2/5, `economy.md` 4.1/6/9.7; markers there):**
  fare = fare[model] x q x load / 100 with q = 1…12 from the distance table `DS:0x4B04` (d = min(24, (|dx|+|dy|)/4); freight uses f = table/5, 0 under 4 cells); a map-edge portal counts as a stop and passengers carried into a portal are lost unpaid; demand profiles `DS:0x395E/0x3976` (night 01–05 h about 3 % of peak; morning = workplaces, evening = housing, weekends = shops); block nibbles c0 housing, c1 tourism/shops, c2 offices/transport, c3 industry, c4 agriculture; materials per building `DS:0x3D22` (factory 12/16, hotel 8, Bürohaus 12/16/48 x S/F, airport 64; 32-ring dry run, a tower storey step needs 6 more units); a new station starts with growth G = 0 and erodes its surroundings every 25.25 h until traffic arrives (growth needs G > 100); a majority above 50 % has no economic effect (news 8, end code, Börse hint); phase table (Christmas news = boom, 1 December/1 October = -2, 1 January = +2), start phase/index per map (Göteborg 0 / 85, Paris 2 / 90, else 1); marina and large Bürohaus turnover `1bba:135e` (no month or news terms, 492 %); land under map track/roads can be bought for nothing extra (min 1,250 DM) but not sold; EIGEN = ground-level rails/roads plus cleared land, not "owned"; vehicle book value = current purchase price for n cars (record +0x17), no depreciation; stations may be built on a finished Super Project line (elevated type) and only then does it earn. Open: meaning of the end code (`4c42:000c`), land tool price 12,000 in one capture.
- **Super Project stop length (#5, verified Berlin):** SP slots 50 / 51 read byte 7 (the HIGH byte of the monthly passenger counter) of the NEXT station record (`1f6e:121c`); station 59 wraps to vehicle slot 0 byte 7; after the last record the nibble is 0 and the train waits until 12:00 (countdown 72 / 63; poke 0x5A -> 17:00).
- **Boerse and game end (#35):** share counts are shown x10 (like money), >1000 as 'K'; takeover when the investor holds more than half of the A-IV shares (Moskau 18,500 -> 9,250); in a slump the investor buys 30-54 % of the weekly released A-IV shares; weekly Monday warning; end news pictures 0x17 takeover, 0x1F bankruptcy.

## File formats

### CD image
Alcohol MDS v1.5: session block at `[0x50]`, 80-byte track blocks (mode `0xAA` data, `0xA9` audio, sector size 2448
= 2352 + 96 subchannel), extra block = pregap + length. Track 1 data 185,806 sectors; tracks 2–13 audio; track 2's
150-sector pregap is not stored in the MDF. `mdf2cue.py` strips the subchannel and writes the CUE (`PREGAP 00:02:00`).

CD contents (listed with `openA4-cli image ls <image> --recursive`; all file hashes in `data/editions/de-cd.tsv` and
`us-cd-ceo.tsv`, verified 2026-12-04):

- German CD (volume `AIV`, 1,027 files): `HD/` (428 files, the installed game), `MAP01..MAP10/` (14–15 files each:
  the 13 `*.DAT`, a `SAV` marker, some a `MAP` list), MUX videos for `NETMUX.EXE` (`SB?E/G`, `VB?E/G`, `CREDI_AL`,
  `ENTERING`, `HOST2`, `LOGO_EU`), n-tv news pictures `NEWS*.256` + `.PAL`, `RE_*.256` + `RE_*.FLC` (news animations, docs/spec/formats/flic.md),
  `MUXS*.CFG`, `ACCRED.EXE`, `TIME.CD`; not needed by a DOS install: `INSTALL.EXE/.OPT`, the Windows version
  (`INTRO?.AVI`, `LOOS?.AVI`, `WIN?.AVI`, `VFW/`, `WINSTALL.EXE`), demos of other games (`DEMO/CHAOS`, `FOCUS`,
  `ICE`), `LIESMICH.TXT/.WRI`. Audio tracks 2–13: 6801, 6916, 7122, 6807, 750, 1054, 713, 1237, 955, 1178, 4810,
  17267 sectors.
- US CD *C.E.O.* (volume `CEO`, 1,016 files): same structure (431 files in `HD/`, the same `NEWS`/`RE_` pictures),
  other MUX videos (CNN news `SCNN*`/`VCNN*`, `SGENE`/`VGENE`, `SSTEVEE`/`VSTEVEE`, `HOST1`, `LOGO_US`, `CREDI_US`);
  shorter audio tracks (6649, 6764, 6970, 6655, 598, 902, 561, 1085, 803, 1026, 4658, 14349 sectors). Two different
  rips (BIN/CUE and CloneCD) are identical in every file and every audio track.
- The installed German copy here (`drive_c`) differs from the CD's `HD/` only in `_.EXE` (patched; the original is
  `_.EXE.ORIG`) plus `NAME.DAT`, `END.DAT` (written on first start) and the two floppy maps in `MAP01/02`.

### Maps and saves (same format)
A map (`MAPnn\`) and a save slot (`SAVnn\`) are folders with the same files; a save adds `CE/CI/CJ.DAT` (149 bytes,
news-event tables) and the game writes them in a fixed order. A map is a save at its start date.

| File | Size | Content |
|---|---|---|
| `AV.DAT` | 7168 | game variables, assembled field by field (`55c5:0000` write / `55c5:1604` read); no checksum, version or compression; offsets below |
| `MB.DAT` | 16384 | 128×128, low 8 bits of the cell type (index `y×128+x`) → `DB.DAT` |
| `MH.DAT` | 16384 | 128×128, index `y×128+x` (not transposed): bits 2–5 height level (3 = normal ground), bits 0–1 quarter steps, bits 6–7 flags |
| `MA.DAT` | 16384 | 128×128, index `y×128+x`: office tower storeys (`MA&7`+1) and roof state |
| `MR.DAT` | 32768 | 128×128 × u16: bits 0–9 track/road entry → `DR.DAT`, bits 12–13 = bits 8–9 of the cell type |
| `DB.DAT` / `DR.DAT` | 8192 / 12288 | the map's catalogue: 512 cell types × 16 levels / 1024 track entries × 12 levels of sprite ids (`0xFF` = none) |
| `AP/AS/AT/DC/PB/SB.DAT` | 700…3600 | raw memory images: AT 52×64 vehicles, AS 60×60 stations, SB 40×52 bus stops, AP 100×7 / PB 150×23 junction route choices, DC u16[512+1024] usage counts |
| `SAV` (save) / `MAP` (some CD maps) | 0 / 182 | marker / list of the file names |

Isometric view: staggered grid, cell (x,y) at `X=(x−vx)·32+(y&1)·16+ox−16`, `Y=(y−vy−1)·8+oy`, 16 px per level,
drawn rows top→bottom, left→right, levels bottom→top. Office towers (ids 0x96–0xA7) are built from `MA&7`+1 storeys of 16 px plus a roof from tables `DS:0x3328`/`0x334C`; the ground is drawn from the four corner heights (MH) as slope masks of `MT.X32` plus wall rectangles. The prototype reproduces the Berlin start view pixel for pixel. Full spec: `docs/spec/formats/maps.md`.

Full spec of all save files and the load/save procedure: [`docs/spec/formats/saves.md`](../docs/spec/formats/saves.md).

`AV.DAT` offsets (u16 for date, i32 money in units of 10 DM):

| Offset | Field | | Offset | Field |
|---|---|---|---|---|
| `0x00` | scenario number (≠0 = slot used) | | `0x13B4` | **BAR (cash)** |
| `0x06` | year | | `0x13B8` | cash at start of period |
| `0x08` | month | | `0x13BC…0x13CC` | land, buildings, vehicles, branches, shares |
| `0x0A` | day | | `0x14AC` | AKTIVA |
| `0x0C` | hour | | `0x14B0/B4/B8/BC` | expenses, liabilities, KAPITAL, revenue |
| `0x20` | map name, 16 bytes, space-padded (`g` is drawn as Ö) | | `0x1830/34` | income tax, wealth tax |
| `0x46` | unused check value (not read on load) | | `0x183C/40` | Stammkapital, profit |

### Graphics and sound
- `.256`: 32-byte header (`name    .256` 8.3, `0x18` u16 flags (seen 1, 0x10, 0x1A, 0; meaning unknown), `0x1A` u16 height,
  `0x1C` u16 width), then raw 8-bit pixels. `a4gfx.py` converts them. `NEWS*.256` use `NEWS*.PAL` (768 bytes,
  8-bit RGB). `PLT*.COL` = 8 × 768 bytes of 6-bit VGA palettes (banks), all loaded into one buffer `6a1a:7b64`:
  `PLT1/2/3.COL` = map palette for spring+summer / autumn / winter, bank by hour (3 = daylight, 0/7 night;
  `1177:1f9a`); `PLTI.COL` bank 3 = title screen (`OVER0n.256`); `PLTJ.COL` bank 2 = stock exchange (`STOCK.256`),
  bank 3 = picture shows. With day/night colours off the map stays on bank 3 *(verified in memory: April 10:00 =
  `PLT1.COL` bank 3)*. Current palette `DS:0x1F2A`, black fade target `DS:0x222A`; fades move each value by 1 (2 when
  8+ apart) per step. Verified pixel-exact with `tools/capcompare.py` on raw captures: title, map UI, portraits,
  `STOCK.256`, newspaper covers (`NEWS*.PAL` reach the DAC as `v >> 2`). Full rules: `docs/spec/formats/palettes.md`.
- `*.CD` (208 files in the game folder) = Creative Voice files (one block type 1, 8-bit PCM, 11.1/11.4/22.7 kHz): the German speech, named `1%02i%i.CD`, except `TIME.CD` (288-byte u16 table, not a VOC); `*.VOC` sounds. Container details: `docs/spec/formats/images-and-sound.md`.
- `*.MUX` on the CD = videos for `NETMUX.EXE` (Watcom/DOS4GW player with debug names; symbol map in the exe: `main_`, `InitArg_`/`GetOption_`, `PlayMux_`, `Event_`, `InstallAudio_`/`ClrAudio_`, `MakeEvenMuxFrame_`, `ValideMuxSample_`, `GetRealTimeFrame_`, `MajTimeRate_`, `CleanList_`, `ExitMux_`): 32-byte header (signature
  0xAA07, 12 frames/s from the PIT divisor 8285, 22050 Hz 8-bit mono sound, 320x200 or 640x480), block table, chunks
  (audio, 8-bit palette shown as `v >> 2`, frames, frame numbers); the frame codec is a bit-coded RLE with skips plus an
  optional LZ packing. `SB*` = 640x480 "Video On Line" desktop, `VB*` = 320x200 (`/LOW` lists), `…E`/`…G` = English
  original / German dub (same pictures). The launcher `__.EXE` plays the lists `MUXS1` + `MUXS2H[P]` before the game
  and `MUXSLOSH`/`MUXSLHP`, `MUXSWINH`/`MUXSWHP` after it; Esc ends a list, S one video. Decoded frames match DOSBox
  captures pixel for pixel (verified 2026-12-05); 320x200 ones run in mode 13h as they are, their soft lettering is in
  the video, and the grey fields of the IDENTIFICATION card that ends `LOGO_EU` stay empty (the text form is
  `ACCRED.EXE` after the list; verified 2026-12-07). Spec: `docs/spec/formats/mux-video.md`. `*.AVI` = Windows version videos.
- `T01..T08.X32` = map sprite sheets (32 px wide raw pixels, up to 64 sprites each, sprite id = sheet×64 + n);
  `TILE.DAT` = directory: 512 × u32 offset in the sheet, 512 × u16 y offset (at 0x800), 512 × u16 height (at
  0xC00); half-size view built by shrinking (`152e:2728`). `MT.X32/X16` = 18 masks 32×32 / 16×16. Spec:
  `docs/spec/formats/sprites.md`.
- Fonts: `ASC16L/S.M16` 128 glyphs 8×16 stored as 16-px-wide pairs (row r of glyph g at (g÷2)·32 + 2r + g mod 2),
  `ASC08L/S.M08` 68 glyphs 8×8 sequential; glyph = code − 0x20; lower-case codes hold Ä Ö Ü ß ¿ ¡ etc. Spec:
  `docs/spec/formats/fonts.md`.
- `A4.FMT` = window layout script: 96 records `@NNN,WWW,HHH,` + lines `TYPE,fields,` (always 3-digit numbers,
  window-relative pixels; window id = position 0..95). Types: `A B C b c` buttons, `D E d e` boxes, `I J` strips,
  `L l` rectangles by corners, `M` hit box, `P` sprite, `0 1 5 6 7` texts, `3 4` pictograms. Texts end at a comma.
- `DIALH/DIALF.TXT` = 210 messages × 82 bytes (2 digits + text + NUL + padding + CRLF); German build always uses
  `DIALH` (`NAME.DAT` = `masculin` sets `DS:0x2985`). `PNAME.TXT` = 37 speakers × 36 bytes (portrait number + title).
  Voice clip of a message: `1%02i%i.CD` (*hypothesis* for the pairing). Message box `403b:00e6`, wrap at 32 chars.
- Text encoding: upper case only; `f`/`g`/`h` = Ä/Ö/Ü, `SS` for ß; other lower-case letters and bytes ≥ 0x80 are
  pictograms; no placeholders (only some EXE strings use `%s`/`%ld`). `BRAND.DAT` = 36 brand names × 9 bytes;
  `HENKOU.DAT` (only used by the BMP export, not the view), `ENDING.DAT` binary tables. Spec: `docs/spec/formats/texts.md`.

### Main loop, tick and random numbers (static analysis 2026-12-04, *hypothesis* until tested in DOSBox)

Full details: [`docs/spec/main-loop.md`](../docs/spec/main-loop.md), [`docs/spec/rng.md`](../docs/spec/rng.md), names in
[`docs/re/labels.csv`](../docs/re/labels.csv) (Ghidra `seg:off`; Ghidra loads the image at segment 0x1000, DGROUP = Ghidra
segment 7444).

- `main` (1000:04b8) → `game_init_and_run` (113c:00ae) → `main_loop` (1177:0004). **One tick = one pass of the main
  loop**; no timer interrupt, no frame clock. The sub-hour counter `DS:0x0FB4` counts 0…311: **312 ticks = 1 hour,
  7,488 ticks = 1 day**. One vehicle slot (of 52, round robin `DS:0x0FA8`) moves per tick.
- Order in a tick: input → map-view UI → speed busy-wait → input event → `sim_clock_advance` (1177:14de) → day/night
  palette → `sim_hourly` (1177:177e, on hour change; image 0x2C60 is in there) → graph windows → `vehicle_step`
  (4390:00e4) → four timed jobs → `town_growth_tick` (1bba:14a8, every 78 ticks) → `check_game_end` (1177:1b0e).
  `sim_daily` (408a:0120) runs at 0:00 (April tax fix, month/year rolls); the June-1 tax payment at 09:00 (408a:0084).
- **Game speed** (*Spieltakt*, `DS:0x0FAA`, 0…80, starts at 80, not reset by new game or load) only sets a CPU busy-wait of (80 − speed) × 1000 loops (skipped
  while input is pending): it does not change simulation results.
- Modal windows (System menu, messages, Focus cover) run their own input loop inside one tick: the simulation stands
  still (matches the observation above).
- **RNG:** standard MS C `rand()` (59aa:1f50, LCG ×214013 + 2531011, state u32 at `DS:0x60B8`, seed 1, `srand` never
  called). Its only caller `random_range(lo, hi)` (1177:2750) returns `lo + |c%100 + rand()%100 + T| % (hi − lo)`
  with `c` = counter `DS:0x762C` and **T = BIOS ticks since start-up (INT 1Ah)**: random results depend on real
  time, so two runs with the same input differ. 73 call sites in 17 routines (town growth, stock prices, news,
  subsidiary market list); vehicles, accounting and taxes use no randomness.
- **Transport (M6, static analysis + oracle, not yet checked in DOSBox):** vehicle record 52×64 in `AT.DAT` (slots 0-29 trains/monorails/freight, 30-49 buses, 50-51 Super Project trains (50 Starlight model 53, 51 Mag-Lev model 54; selling a train returns 60 % of book value)), stations `AS.DAT` (60), bus stops `SB.DAT` (40). One slot per tick = a move every 52 ticks (10 game minutes) times delay+1. Schedule = departure nibble per vehicle in the station record: PASS = 15, default 0xEE = one-hour stop. Passenger revenue = fare × max(1, f/4) × load / 100 (÷4 for trains and monorails), f = distance factor from `DS:0x4B04`; boarding load depends on the city demand and the hours since the last boarding. No randomness anywhere in transport. Spec: [`docs/spec/transport.md`](../docs/spec/transport.md).
- **Construction (M9.0 RE, oracle-verified, not yet checked in DOSBox):** a track drag walks the cells from start to end; on existing track the game joins the piece's direction set (table `DS:0x4B4E`) with the drag direction and looks the result up, so it gets switches (with an `AP.DAT` record), road junctions 0x8E (with a `PB.DAT` record) or level crossings (right angle only). Bridges need ground below level 3 and start at level 4 or higher; pillars stand under two of every three bridge cells. A train station has 8 rows of 5 cells (building, then up to 5 tracks with 2 platforms); expanding or reducing stamps the rows of the new stage. Station and stop tool: the affordability check uses only a quarter of the price. Spec: [`docs/spec/transport.md`](../docs/spec/transport.md) 3.8.
  - Tool prices: the price of construction tool k is the i16 word `DS:0x0F02[sum of DS:0x3DC4[0..k-1] + variant]`; news 0x40 raises all 82 words (transport.md 3.8.4).
  - Station prices 480 (small kind) / 960 (large kind), bus stops 2 / 10 in the German build (transport.md 3.8.4).
  - Drag counter `5c31:DE86` is reset to 0 at the start of every track drag; it sets the bridge pillar pattern (transport.md 3.8.2, 3.8.3).
  - Bridge start (#194, oracle + DOSBox): the press must hit the **end of an elevated line** of the tool's kind (level ≥ 4, free air at the clicked cell); a press on the ground or water below it, or with the view below the line, gives (0x14, 0x4E) "die Brücke muss erhöht und über dem Wasser sein". From there any allowed direction (rail 8, road 4), any length ≥ 1; land cells, the start included, are skipped (transport.md 3.8.2 "Where a bridge can start").
  - Price field of the straight track tools (DOSBox, #194): empty while hovering until the first click; `454e:1262` prints the dash (value 0) before and after each drag, 11 cells at x 108 like the prices; slopes use 10 cells at x 104 (ui.md 16.3).
  - Oracle: 169,178 construction commands on 12 maps gave 0 divergences from the original (transport.md 3.8.2c, 3.8.3, 3.8.4c).
  - Building tools (transport.md 3.8.5): tool 22 is the airport; its flag is `DS:0x16A0` (set by the tool switch of `2282:000a`).
  - Airport planes (transport.md 4.13, segment `4fa9`, main-loop step 12): two planes, records `5c31:1AAC` / `5c31:1A7C` (24 words each, saved at AV `0x192C` / `0x195C`). Each plane takes one step every 11 ticks: parked 300 steps, rolls 4 cells, climbs out of the map (direction 7), stays away 300…700 steps by city size, comes back on its line from direction 3, descends and lands. **Every landing earns +700 (7,000 DM, income category 2).** A plane is one map piece, sprite 0xC6: a building sprite in the air, a track piece on the ground. No randomness. Quirks: the last piece of a climb-out stays on the map; Wien's first plane flies away with wrapping coordinates and lands only after 2^17 steps (in a new game on day 177), then gets lost again. Verified: Unicorn lock-step (Wien 251 days, Vancouver 121 days) and headless DOSBox screens.
  - Some refusals come after the cash is already booked. Copy this quirk, do not "fix" it.
  - Adding or removing a subsidiary shifts the whole 512-entry table; the records after it move.
  - Oracle for the building tools: 8,958 cases on 12 maps, all matching except 3 cases with the cursor off the map.
- **City, stocks, news (M7, rules emulator-verified bit-exactly; the stock base-price bug reads a far pointer at DS:0x1F26: bases 0, 30249, then palette words, so A-IV base 0 sinks daily):** every station/bus stop has a growth budget (AS/SB `+4/+5`, filled by passengers); `town_growth_tick` visits one of 100 sites per 78 ticks and spends 1 per visit and 50 per change on flat, track-free cells that have at least one material pile nearby; the land class (stations, roads, passages) raises the building level, budget 0 makes the area decline. Stock prices (36 companies, 04:00 on working days) use a trend state machine plus mean reversion; **original bug:** `BASE.DAT` is read through its far pointer `DS:0x1F26` instead of the loaded array, so the effective base prices are the pointer words and VGA palette words. 149 news ids with weekly countdowns and a random pool (quirk: none matches in Jul-Sep). **Loss rule:** weekly, if the outside holder of A-IV shares (`5c31:D728`) exceeds half of the A-IV shares, news 0x17 is a hostile takeover and the game is lost; `5051:0dee/0e66` are the super projects, not stock orders. Spec: repo `docs/spec/city-and-market.md`.
- No INT 8/1Ch/9 hooks, PIT not reprogrammed. EMS library in segment 3160 keeps its page mapping in its own code
  segment (3160:0006…0x0021): snapshots must include code memory.
- **Verified in DOSBox (2026-12-04, tick gate):** 312 ticks = exactly 1 hour, 7,488 ticks = exactly 1 day; messages
  and Focus covers block inside a tick. `rand()` starts at seed 1 (new-game setup draws ~18.8k values: 18,380 of them are `5388:1002`, then 234 + 37 for the first prices and volumes); weekday 0 =
  Monday; `DS:0x762C` stays 0 in a normal day. The BIOS tick base is at `5c31:d738` (far segment via `DS:[0x6102]`),
  not in DGROUP.
- **Determinism:** without `rng-gameclock` two identical runs differ in the stock records `DS:0x16CE…0x1A5C`,
  `DS:0x1B0A…0x1B4E` and the rand state `DS:0x60B8`. With both test patches three runs gave identical DGROUP, VRAM and
  EMS page frame after one day. Bytes comparisons must mask: dead stack below SP, the Sound Blaster IRQ stack
  `1082:013C…0155`, DOS wall-clock bytes `5c31:ddb0`, a few HMA bytes (0x100000/0x102000).

### UI windows, drawing rules and map checks (2026-12-05, specs `docs/spec/ui.md`, `transport.md`, `city-and-market.md`)

- **Number printer `28ad:0150`** (ui.md 8.2): one 16-px cell per character of the thin ASC16L font (code = char - 0x20), drawn right to left, 8 px apart. Money is kept in units of 10 DM, so mode 0 writes an index-0 `0` cell first (1234 units show as `12,340`) and a `,` after every 3 digits. Cut-off rule: after each digit the printer stops when the value is used up or w cells are written, but a `,` after a third digit is written without that check, so a narrow field can end one cell wider than w (1,234,567 units, w 4 -> `5,670`). The digits are **black (index 0)** on the 0x0F (grey wrappers) or 0xBF (white-box wrappers) background; the style words 8 / 0x0A passed by the wrappers do not change the colour (earlier note "colour 8" was wrong).
- **`I` / `J` pictures `2282:3422`** (ui.md 2.10): composed off screen at row 480+ on 0x0B, ground tile 0x33 (0x34 in the triangular part of modes 9/10/13) under everything except a single tile; the base tile is omitted only in draw mode 12. Sprites 0x46 / 0x7A stack at the same y. p0 < 512 = one tile, else a 7 x 5 cell grid with draw mode from p0 - 512; the image is centred in the box and shifted by (p1, p2), where a value >= 100 means -(value - 100).
- **Bar charts `1822:26e0`** (ui.md 2.11): series table `DS:0x1E32` (n bars, height, grid step, label mode); index 0 is the rightmost bar; scale steps 1, 2, 10, 20, 100, ... (never 5); bars are hollow 3-px outlines; labels show only the mantissa. Rows 8, 9, 11, 13 of the table are scroll-bar tracks, not charts.
- **Window side effects** (ui.md 8.4, oracle-verified): opening Bericht reruns `balance_sheet_update` mid-day (loan limit follows current cash); opening Filialen rebuilds the market list `5388:1002` on **every** opening (18,545 RNG draws on the Berlin start snapshot, so it shifts all later randomness) and sets the zoom word `DS:0x0ECA` = 1; opening Wachstum runs `city_blocks_rebuild` `1bba:0182`; Boerse closes with news 0x26 when the shares held fell by more than 5,000 during the visit.
- **Filialen `5388:0002`** (ui.md 13): windows 79 (list) + 78 (detail); choices (category `0x15F4`, row `0x15F6`, list `0x15F8`, site view `0x15FA`) persist and are saved (AV 0x017C..0x0182). In KAUF the categories 11 (JACHTHAFEN) and 20 (WOLKENKRAT) are refused with message (0x23, 0xCF) because the market list never holds them. Sell `5388:18ce` has a construction-check quirk (entry k); for KAUF the site level is read from owned-table entry 64 c + k, mostly beyond the table. Land counts `1177:3630`: cells that fit no class count in the class of the previous cell (class variable is not reset). Offer figures: `5388:13d2`. Open: track drag `337a:022a`, first-row growth divisor, factory demolition on sale.
- **Station tool and window** (ui.md 16.6): a map click without a tool opens window 85 / 86 / 87 (`3c1f:0f8a`) at (128, 198) or (128, 16) so it never covers the cell. Pick: level L = highest level at which the cell holds track / `DB` sprite, class 0xF0 / 0xF1 required. Quirk: with no matching SB record the original still opens bus stop 40 when AS record 40 is in use. VERKL / VERGR test `cash_check_afford(price / 4)` first, the stage change is applied only after the window closed. The tool price field (tools 3 / 8) ends at (104, 274) and shows a dash while the position is refused; the status hook `3c1f:095a` is not read.
- **News animations** (ui.md 3.2, verified in DOSBox 2026-12-06): with video on (no `/NV`) and n ≠ 3, a news id with `RE_<n>.256` shows that picture (palette `PLTJ.COL` bank 3) and plays `RE_<n>.FLC` at (270, 90), 266 × 196, while `NEWS.VOC` runs; the FLC palette goes to DAC entries 0..223 only. The game's own player (`2767:03b6`) applies only COLOR and BYTE_RUN chunks (COPY / DELTA ignored), plays the header's frame count, cuts `RE_132` (270 × 200) to 266 × 196 and has no frame clock: the header `speed` is 0 in every file and frames come as fast as the PC reads them from the CD and decodes them (DOSBox: 139.5 ms per frame at 3,000 cycles, 18 ms at 25,000, 8.8 ms at 50,000; a 1995 PC with a double- to quad-speed drive about 6–12 frames per second); with sound the frames stop when the clip ends, otherwise the last one stays until then. The remake plays 8 frames per second (issue #30). Afterwards the player must click **twice** (two waits); Esc during the clip skips both. Test trigger used: the Dec-1 news call `push 6` (image 0x2DC2) patched in RAM to another id, date poked to 30 Nov 23:00 (vanilla `_.EXE` on disk).
- **Music** (ui.md 18.2): `music_play(n)` plays CD track n + 1; at speed > 61 the numbers 6, 8, 9, 11 are dropped after the stop and the loop check restarts the old track. 1..4 = season, 6 = 25 Dec 8:00, 7 = Spielinfo, 8 = holiday, 10 = game end, 11 = Friday 19:00 (weekend). **Number 9 (CD track 10) is never requested** in the CD build. `sound_effect_stub` `4820:02f4` is empty, so construction / purchase sound effects are silent.
- **Schedules, timetable window, land counts, UI facts (2026-12-05):** the original keeps **no per-vehicle stop list**: the 6-byte stop rows (`5c31:DDBE`) are built by a dry run of the vehicle (`route_trace` `3a59:02ea`, transport.md 4.10 / 4.11); schedule edits run a breadth-first router (`34c3:0660`) that rewrites the AP / PB junction choices, and stations passed without stopping become DURCH. Spielinfo -> Fahrpläne (window 8, caption "DIAGRAMM") is the **timetable of one vehicle** from the same dry run (ui.md 17.3); the chosen vehicle is AV.DAT word `0x131E` (`6a1a:A28E`) and is saved. The popup "BAHNHOF MINITALK" of a station click is station window 85 for the station named MINITALK, not a feature of its own. **Renaming** a station writes 17 bytes + a zero (`text_input` `5560:000c`) and so clears its last-boarding hour (AS/SB `+0x21`; oracle). **BAULAND EIGEN is not land owned:** `1177:3630` counts track/road/own-land cells and gives every other cell the category of the previous cell in scan order, so town growth makes EIGEN / OFFEN / HÜGEL drift without player input (PLAN COMO: 2171 -> 2168; city-and-market.md 2). **Buy windows** show no speed and no running cost, and a building's price only while the cursor is over a tile where it fits; ZUGAUSWAHL lists 42 trains in three columns (models 21-30 in column 3, no year gating). The stage-2 satellite panel carries a "COPYRIGHT 1994 BY ARTDINK" strip; the super projects in this build's menu are HGV and Schwebebahn (no Starlight entry). The ANZEIGE window is modal (a right click on the map does not close it).
- **M8.10 exit check passed (2026-12-05):** a save with the sample data mod, written by openA4, loads in the original under DOSBox (slot list "PL 1 02 APR J 001 05:08") and the game runs on without errors (the original ignores the sidecar file).
- **UI parity findings (2026-12-06, `docs/spec/ui.md` 4.4.1, 8.x, 13, 14, 16, 17):** the System menu stays drawn under its sub-windows and gets the input back when one closes (`2965:0341` runs them inside the menu loop); the Gesamtplan scale mark stays on the scale the window opened with (original quirk); the list-row hooks `4917:0cf8` / `0fe0` format the load/save rows and drive box; the Bank interest percent sign is the ASC16L glyph `e`; `NEWS*.PAL` values are 6-bit (written `v >> 2`, look at them with `dac_view`); picking a vehicle moves the map view (`1177:2f66`, only for a vehicle on the map); the FAHRPLAN window opens on the **first** bought on-map vehicle (`2965:01e0`), not the panel's choice; the freight stat in the vehicle info is x10; the building cursor is a diamond in XOR colour 2 (`2965:3c8f`); land hover shows `-` when a cell cannot be bought, a buyable cell shows 12,000; the satellite hover rectangle only appears after the cursor moves (*hypothesis*); the CODES window routine is `4c42:0574` (not 3c42) and its I.D. is the drive serial of C: (60876 in the DOSBox capture).
- **Port ships (`41ce`, spec `transport.md` 4.12, oracle lock-step; labels in `docs/re/labels.csv`):** one ship at a time per map, taken from five port records (AV `0x198C..`, `6a1a:6420` / `6466`); it sails in, docks (25 h), buys up to 2 material units at 90 each, unloading pays `30*(2-left)`, then leaves and the next record's ship starts at 14:00. A port whose way out leads across the top edge never starts a ship (row -1 counts as no route). Sound routines `4820:0386/0388` are empty in the German build; no RNG, no news.
- **Parity fixes found by lock-step (`city-and-market.md` 11, `economy.md` 4.1 / 11):** the track-length milestone also goes down (below 150 / 400 / 800 / 1600); the monthly subsidiary result skips category 0; the population history shifts every 1 April including a new game; marina (11) and large Bürohaus (20) use the gross turnover of `1bba:135e` (no month dependence).
- **Off-map read caveat:** cell reads outside the map that fall beyond the EMS page frame hit `F000:3E00..3FFF`: zero in DOSBox Staging, BIOS ROM (non-zero, machine-dependent) on real hardware. The remake follows DOSBox.
- **RNG time term T (`rng.md`):** T = BIOS ticks (18.2 Hz) minus the start-up base `[DS:0x6102]:0xD738`, 16 bit: first and second half of each real hour behave as two sign regimes of `|s|`; the CD-audio loop reads DOS time only (`4820:0214`). The remake uses a nominal clock instead (a fixed T gave a fixed daily share-price drift).
- **UI follow-ups (2026-12-06, `ui.md` 4.4 / 8 / 16, `super-projects.md` 4):** the open *Umsatz* bar shortens the map view (448 minus 32 / 96 / 144 px by stage; the bar keeps its clip below the map). Satellite hover marker: the map box band is **XOR 0xBF** (first moved left to an even x), the scroll-bar thumb band **XOR 0x0F**, drawn only after the cursor moves. In dual view only window 1 reacts to map clicks, tools and its vehicle grid (TRAIN 8-46 at stage 2). Building tools' chosen variants live in AV `0x0106`..`0x0119` plus the office group `0x00C8` and are saved (a fresh Como game: HOTEL on MOTEL 1, BUEROHAUS on row 4). Land tool hover: 4 x `land_price` of the cell (12,000 where the click books 7,500), `-` where the ground pick fails (water, unbuyable), and **owned land shows its price** (8,000) though a click buys nothing. Track drag outlines are XOR 0x0F lines. CODES window routine is `4c42:0574` (not 3c42). Remake option `fix.construction.super_project_cost`: the super-project cost lines are evaluated in 32 bits (the original's i16 sum wraps and can even pay out money); off in vanilla, part of *Fix all*. Schedule window: NACH sets a timed stop (time 0:00 until SETZEN), AB marks the list start (`transport.md` 4.10).
- **Schedule choosers and BMP export (2026-12-06, `ui.md` 16.4 / 17.4, headless DOSBox captures):** SETZEN / ALLE SET open window 23 FAHRPLAN and SPEZIAL opens window 28, both at **(232, 74)**. Window 23 (`36bd:0004` + `36bd:00c2`) shows the 24 hours as `HH:00` in 4 rows of 6 (ASC16L, no cell boxes) with one hit grid `DS:0x470C` (6 x 4 cells 56 x 18, gaps 2, flags 0x0B = inverting hover); Esc returns 100. Window 28 (`36bd:36a2`) labels its buttons **1..12** (`A4.FMT`, no month names); a click recolours only that button (the shared edge column follows the last recolour), the mask is written when the window closes. The TECHNISCHE ANGABEN texts follow the picture's model (`33d2:05e0`: the slot's model in VERK mode). BMP-ABZUG writes `<name>.BMP` exactly as specified (198,198 bytes for the 560 x 352 page, palette 4v+2, rows bottom-up) and its pixels equal the screen.
- **`SAV` file:** every German CD map folder holds an 8-byte ASCII file `SAV`; `_.EXE` never reads it and *Save as* does not copy it (`formats/saves.md`).
- **Message box voice** (ui.md 3 step 8, `1000:0000` / `1000:0190`): `voice_play` stops when INT 33 fn 3 reports the right button held or Esc is among the drained keys (other keys are drained = lost). A right click stops the clip AND closes the box; Esc only stops the clip; left clicks during the clip are lost (a ~3.5 s clip needed 10 clicks at 0.25 s). **System button hit box** (verified): `DS:0x2A8A` = kind 1, id 0x88, x 250..389, y 4..12; the mouse driver's y never goes below 1, so the top 4 rows never react.
- **Toolbar option (#29):** SYMBOLLEISTE = `DS:0x0EE4` = DIP.DAT word 0x08, default AUS; EIN replaces both left text panels by the icon strip `MENUQK.256` at (0, 16), icons start tools directly, events 0x80-0x83 inert; switching closes an open sub-menu and redraws at once; saved to DIP.DAT when the dialog closes (`270c:0000` cases 0x3F1 / 0x3F2, `1177:1276`, `3df6:1ef0`). Right click / Esc do NOT close sub-menus in the original.
- **Map view panel (2026-12-07, `ui.md` 4.4 / 4.4.2 / 4.4.3, `formats/maps.md` *Camera limits*, verified headless, Berlin, vanilla):** the "× 1" field with + / − is the **movement index** (scroll step 1..99 of the pad, the digit keys and Right Shift + arrows), not a zoom: + gave `DS:0x1F0C` = 2, the pad's right arrow moved the camera x 8 → 10, key `4` back to 8, zoom stayed NORMAL. The **BMP** button (0x42, `4ccc:0324(440, 232, 0, 0, 640, 480)`) opens window 29 at (440, 232) and writes the **whole screen** without the window as `A4.BMP` (308,278 bytes) in the game folder; window 29 then stays open until ABBRECHEN / Esc (also on the Spielinfo pages). **Dual view:** both panels have a split button (upper) and a single-view button (lower); in the right panel they switch the second view on / off, in the middle panel they only step the divider `DS:0x0EA6` 32 px left / right within 320..448 (the single-view button there does nothing at 448; the split is kept across off / on). The camera limits never show column 0, columns 126/127 or the rows below the middle of row 114 (map pixels x 32..3999, y 0..911 at both zooms); those border rows hold cut water and walls.
- **Build level (2026-12-07, `ui.md` 4.4.1 / 16.11, `transport.md` 3.8.4b, verified headless, Berlin, vanilla):** the only level control is the EBENE window (right panel button 0x98), which sets the deepest visible level `DS:0x0ED4` (0..15 = L−3..L12) and also works while a tool is open; no key changes it (PgUp, PgDn, Q, E, −, =, [, ], Home, End, F1..F4, arrows: unchanged, on the map, inside the window and in the station tool). Tool windows have no level buttons; the tools search down from min(D, 11). The station tool on open land reports code −1 (`DS:0x47EA`) for type 0 and type 4 (elevated) at D = 3 and D = 12: a station always needs track.
- **Spielinfo** (ui.md 17.1-17.4, transport.md 4.10): Gesamtplan = the real map view shrunk by dropping every 4th pixel; Linien = the network, not routes; Fahrplaene = one round on a copy of the movement rules; ZUGTYP = model name + speed class; BMP export header / palette formula / bottom-up rows come from code. `paint_chosen` label sits 1 row lower in 20-px boxes (all windows).
- **Map validator** (M9.7): the remake's validator over the 10 German CD maps and 5 English floppy maps, with the original `_.EXE`, reports 0 errors. Findings on the unchanged originals (info only): floppy MAP01 has portals at x = 126 / 127 (level 4), one cell inside the edge (portal band = outer two rows / columns) and 11 road junctions without a PB record; CD MAP08 / MAP10 have one PB record each on a non-junction piece; floppy MAP04 has 7 such PB and 2 such AP records.

## Memory (for trainers)

`_.EXE` runs in real mode; its data segment **DGROUP** (DS = SS) holds the variables. Its physical address changes
between starts (seen `0x65E80` and `0x65E70`), so tools locate it: **DGROUP contains the game's table of segment
pointers, and `DS:[0x61A2]` and `DS:[0x67B6]` both point back to DGROUP itself** (+ the date must be plausible).
Some variables live in other segments reached through that table (`DS:[0x61A4]`, `DS:[0x67B8]` → seg `0x5BBD` with
`0x619C` office-hours flag and `0x64CA` tax due).

| DGROUP | Field | | DGROUP | Field |
|---|---|---|---|---|
| `0x0FAC/AE/B0/B2` | year, month, day, hour (u16) | | `0x1380` | short-term profit |
| `0x1174` | AKTIVA | | `0x13B0` | VERBINDLICH |
| `0x1178` | **BAR (cash)** | | `0x13B4` | loans |
| `0x117C` | lowest cash since last interest payment | | `0x13B8` / `0x13BC` | income tax / wealth tax |
| `0x1180…0x1190` | land, buildings, vehicles, branches, shares | | `0x13F0/F4/F8` | KAPITAL, Stammkapital, profit |

### Code addresses
"Image offset" = file offset − 0x5E00 (MZ header of `_.EXE`, 5883 relocations). Code accesses most variables as
`mov es,[segtable]` + `es:[offset]`. Disassemble with capstone (16-bit mode) from the image offset; `a4patch.py`
refuses to patch relocated words.

**Ghidra** (12.1.4, verified 2026-12-04): imports `_.EXE` (use the unpatched `_.EXE.orig`) with the default MZ loader
as `x86:LE:16:Real Mode:default`; auto-analysis takes ~80–90 s and finds **1011 functions**, code from `1000:0000`,
entry point `59aa:0016` (Ghidra loads the image at segment `0x1000`). The decompiler fails on at least one function
(`AddressOutOfBoundsException`, offset outside the 1 MB real-mode space). MCP clients reach it through the headless
GhidraMCP server (project `local/ghidra/projects/a4`); setup: [`docs/tooling.md`](../docs/tooling.md).

## Automating DOSBox (how this was done)

**Every automated start is muted** (owner's rule, 2026-12-05): the headless tool always runs DOSBox with `nosound`,
`sandbox.ps1 a4` mutes unless `-Sound` is given. Only `A4.cmd` without extra settings (the owner's normal way to
play) has sound; launchers mute it through the environment variable `A4_DOSBOX_ARGS=--set nosound=on`, which
`A4.cmd` appends to the DOSBox command line (DOSBox Staging's `--set <setting>=<value>`).

Which runner: **headless in WSL** for anything scripted (verification runs, parallel comparisons, vanilla EXE,
REST-only work); **Windows Sandbox** when the Windows build of DOSBox itself matters, when the owner wants to watch,
or for the owner's own (patched) installation and saves.

### Headless in WSL (parallel, no desktop; verified 2026-12-05)

`tools/headless/a4headless.py` (Python 3 stdlib, runs inside WSL; `headless.ps1` calls it from Windows via
`wsl -d Ubuntu --exec python3 …`) starts the **DOSBox Staging 0.83.1 Linux release** (same version as on Windows,
REST API included; unpacked to `local/tools/dosbox-staging-linux/`, see below) on an invisible **Xvfb** screen.
Nothing appears on the Windows desktop (no WSLg window) and no audio device is opened.

```powershell
$h = '.\original\tools\headless\headless.ps1'
& $h start --id 1                       # Xvfb :1, REST port 8087, local\headless\1\ (game copy, captures, logs)
& $h a4 --id 1 fast                     # play = A4.BAT (flag screen, videos), fast = _.EXE, dos, test (dosbox-test.conf)
& $h mouse --id 1 320 22                # System menu → Neues Spiel; "right" / "move" as 4th argument
& $h keys --id 1 'cd \infogram\a4{ENTER}' # keys.ps1 syntax: {ENTER} {ESC} {F1} {CTRL+F5} {WAIT500}, US layout
& $h snap --id 1 title                  # DOSBox Ctrl+F5, raw 640x480 → local\headless\1\capture\title.png
& $h snap --id 1 now --screen           # grab of the X screen instead (also works without DOSBox)
& $h rest --id 1 memory/0xB8000/160     # REST passthrough (hex dump / JSON); --put HEX, --put-file, --out
py -3 -I .\original\tools\a4trainer.py --port 8087 status   # Windows tools reach WSL's 127.0.0.1 too
& $h list; & $h stop --id 1             # or stop --all
```

- **Instance N** (1..99): X display `:N`, REST port `8086+N`, folder `local/headless/N/` with its own copy of
  `original/drive_c` (first start or `--fresh`; saves stay per instance), `capture/`, `config/` (DOSBox's config
  home), `dosbox.log`, `xvfb.log`, `headless.conf`, `state.json`. The CD image is shared read-only.
- **Vanilla EXE by default:** every `start` copies `_.EXE.orig` over the instance's `_.EXE` (the installed one has
  `bank-open` + `no-tax`); `start --patch bank-open,no-tax` (any `a4patch.py` names) applies patches. `start` and
  `list` print the state (`vanilla` / `patched: …`).
- Config: `original/dosbox-a4.conf` (or `dosbox-test.conf` for `test`) plus a generated overlay: 640x480 window,
  `output = texture` with the software renderer (no GPU in Xvfb), `nosound = on`, `mididevice = none`, raw
  captures into the instance folder, the instance's REST port. The emulated Sound Blaster stays (same hardware the
  game detects on Windows); `SDL_AUDIODRIVER=dummy` on top.
- **Keys and mouse go through XTEST as raw keycodes** (X keycode = Linux `KEY_*` + 8, which equals the PC set-1
  scancode + 8 for the main block). `xdotool key ctrl+F5` does **not** work: on Xvfb's keymap F5 has a Ctrl+Alt
  level (VT switch), xdotool then adds Alt and DOSBox's hotkeys (Ctrl+F5 screenshot, Ctrl+F1 mapper) never fire.
  Mouse: relative XTEST motion reaches the game 1:1 (1 mickey = 1 px), same slam-to-(0,0) approach as
  `mouse.ps1`, measured exact at (100,300). Precisely *(2026-12-06)*: the slam stops at the mouse driver's minimum
  (1,1), so `mouse X Y` puts the **game's mouse at (X+1, Y+1)** and the cursor picture's corner (drawn at mouse − 1)
  at (X,Y); hit tests see X+1, Y+1 (System button probe: `mouse 249 8` hits the box 250–389, `mouse 320 3` hits y 4). xdotool is only used to find and focus the window (no window manager).
- **Mouse without edge scroll** *(2026-12-08, #243h)*: the slam parks the pointer on the screen edge, and in the running
  main loop the edge scrolls the map (`DS:0x0E94` / `0x0E98` change, `vy` is clamped), so a pixel computed from the cell
  formula misses its cell. Two cures: (1) `mouse --freeze X Y [left|right|move|down|drag --to X2 Y2]` (needs the
  `tick-gate` patch, `a4patch.py apply tick-gate`) closes the gate first, positions, and lets only `--ticks N` (3)
  ticks run while the button is down and after the release, then keeps the game stopped (it reopens the gate only if it was
  free before); (2) any open tool window (rail, road, tunnel, bridge) or menu runs a modal loop **inside** a tick: the
  counter and the clock stand still, no scroll happens, and the plain `mouse` is exact there (a drag shows its price box;
  the preview line follows). `drag` leaves the button held (read the price box), `up` releases it (positions ignored),
  `--rel X Y` moves relative to the current pointer without homing (use it to confirm a build with a click on the
  same cell after `up`).
- Measured: `start` ≈ 12 s on first start (copying drive_c over `/mnt/c`), `a4` ≈ 1 s until the REST API answers;
  new game in one instance + loading a save in another, snaps and cash reads from both: 36 s in total. **6
  instances in parallel** ran fine (each ≈ 25 % of one core, 1.5 GB RAM for all); `stop` ends DOSBox with SIGTERM
  (clean shutdown) and then Xvfb. Background instances never stall (unlike a minimized Windows DOSBox).
- Test tips (tax test 2026-12-05): the game runs several game hours per wall-clock second, so poke the date (`DS:0x0FAC`) only while a menu or dialog is open (that pauses the clock), start the poll script before the click that resumes; a poked month change shows Focus news covers that stall the clock until a click. Spiel sichern/laden: System menu (320,8), item (320,62)/(320,42), slot 1 at (400,100).
- Pitfalls: WSLg mounts `/tmp/.X11-unix` read-only, so Xvfb only listens on its abstract socket (fine for Xlib and
  the tool); `DISPLAY`/`WAYLAND_DISPLAY`/`PULSE_SERVER` from WSLg are replaced for the child processes (SDL would
  otherwise open a WSLg window and use its PulseAudio). Call WSL with `--exec` (`wsl -d Ubuntu -- cmd` runs a shell
  that expands `$x` and backslashes again). Git Bash rewrites `/mnt/c/...` arguments: `MSYS_NO_PATHCONV=1`.
- Setup (once): WSL Ubuntu with `sudo apt install xvfb xdotool x11-utils libsdl2-2.0-0 libasound2t64 libpulse0`;
  DOSBox: `gh release download v0.83.1 -R dosbox-staging/dosbox-staging -p 'dosbox-staging-linux-x86_64-v0.83.1.tar.xz'`
  into `local/downloads/`, check SHA-256 `3c7c925e28a5c88ae9f9f1a315ad07d91176b135fbe5f6f240eeee148ed176b0`
  (GitHub's asset digest), unpack with `tar -xJf … --strip-components=1` into `local/tools/dosbox-staging-linux/`.

### Isolated: Windows Sandbox (default for key/mouse tests, verified 2026-12-04)

`tools\sandbox\sandbox.ps1` runs everything below on the **sandbox's own desktop**: keystrokes, mouse moves and
focus changes never touch the user's session. The user can watch in the "Windows Sandbox" window; **minimizing it
does not pause the game** (input, screenshots and game time keep working). Needs the Windows feature
`Containers-DisposableClientVM` (Windows 11 Pro; `wsb.exe` is not needed and not present on this PC).

```powershell
$s = '.\original\tools\sandbox\sandbox.ps1'
& $s start                                   # ~10 s until the agent reports ready
& $s a4 dos                                  # or: & $s a4  (full start with flag screen and videos); muted, -Sound for audio
& $s keys 'cd \infogram\a4{ENTER}_{ENTER}'   # tools\dosbox\keys.ps1 inside the sandbox
& $s mouse 320 22                            # Neues Spiel; "right" / "move" as 3rd argument
& $s snap                                    # prints the PNG path on the host (original\capture\)
& $s py tools\a4trainer.py status            # any tool, with the portable Python 3.13 inside
& $s run '<PowerShell>'                      # anything else, cwd C:\a4\original
& $s stop                                    # clean shutdown from inside (~15 s)
```

How it works: `start` writes `local\sandbox\a4.wsb` (no network, no clipboard; shares: `original` read-only,
`drive_c` + `capture` writable, DOSBox Staging and `local\tools\python` read-only, `local\sandbox` as control
folder). The logon command starts `agent.ps1`, which builds `C:\a4\original` (copies + junctions, `output = texture`
because the sandbox has no GPU) and runs command files from `local\sandbox\inbox\` one by one (own process, 5 min
limit), output to `outbox\`. Pitfalls found while building it:

- **Never kill the sandbox window/processes**: the VM (`vmmemWindowsSandbox`) keeps running and every new start
  fails silently until an admin runs `hcsdiag list` / `hcsdiag kill <id>` (or a reboot). `stop` therefore asks the
  agent to shut down from inside (file `local\sandbox\shutdown`, honoured even while a job hangs).
- A started program must not inherit the job's output pipe (`cmd /c A4.cmd` → `start` → DOSBox): the job would
  never end. Start long-running programs with `Start-Process` (`a4` does).
- Right after DOSBox starts nothing has focus; the first keystroke can get lost (`snap.ps1` retries Ctrl+F5 once).
- Screenshots come out at 1920×1440 (3× of 640×480); DOSBox writes them a few seconds after Ctrl+F5.
- The sandbox shares the owner's `drive_c`, so it runs the **patched** `_.EXE` (Install.ps1's `bank-open` +
  `no-tax`); `a4` prints the patch state. Unpatched runs: the headless tool (own copy per instance). **Pre-flight for every
  verification run:** `a4patch.py status`; a tax test on the patched EXE looks like "due cleared, cash unchanged".

### Test configuration and snapshots (M1, verified 2026-12-04)

- `A4.cmd test` / `sandbox.ps1 a4 test`: DOS prompt with `dosbox-test.conf` (interpreter core `normal`, fixed 25000
  cycles, `nosound`, raw screenshots). Three screenshots of the same static screen were byte-identical. Raw captures
  are 640×480 **24-bit RGB PNG** (`imageNNNN-raw.png`), not palette indices: comparisons map colours back through the
  palette (or read VRAM + DAC via the REST API).
- The REST API serves the whole emulated memory: 0-0x10FFEF (incl. upper memory and HMA) and extended memory up to
  16 MB. EMS is active (`EMMXXXX0` device seen at 0xC889A); the page frame is *assumed* at 0xE0000 (not measured).
- `snapshot.py save` inside the sandbox: `sandbox.ps1 py tools\dosbox\snapshot.py save C:\a4capture\<name>` (lands
  in `original\capture\<name>` on the host). The sandbox copies `tools\` at start: restart it after tool changes.

### On the user's desktop (only after asking)

- DOSBox Staging 0.83 **REST API** (`[webserver]`, local only): `GET /api/v1/memory/<phys>/<len>`,
  `PUT /api/v1/memory/<phys>` (raw bytes), `GET /api/v1/cpu/state`. Read the text screen at `0xB8000`.
- Keys: `tools\dosbox\keys.ps1 "cd \infogram\a4{ENTER}_{ENTER}"` (SendInput **scancodes**; SDL ignores plain virtual
  keys; DOSBox uses the US layout). Screenshots: `tools\dosbox\snap.ps1` (Ctrl+F5; capturing the window gives black).
- Mouse: the game reads relative motion, so seamless mode drifts. `tools\dosbox\mouse.ps1 X Y` slams the pointer to
  (0,0) with big relative moves and then moves X,Y mickeys (1 mickey = 1 pixel at 640×480), then clicks.
- Useful screen positions (640×480): System menu `(320,8)`, its items y = 22 (Neues Spiel), 42 (Laden),
  62 (Sichern) …; first list entry `(400,100)` (load/save) or `(380,68)` (new game), drive selector `(272,78)`;
  bottom buttons y = 465: Umsatz 60, Bericht 166, Filialen 267, Wachstum 370, Börse 475, Bank 577; dismiss a
  message `(400,390)`; right-click closes a window. Game time runs fast (hours per second): pin the clock with the
  trainer when timing matters.
- Faster testing: `A4.cmd dos`, then `cd \infogram\a4` and `_` (skips flag screen and videos).
- **DOSBox window must be in the foreground once and never minimized** (verified 2026-12-04): started from a
  background process or minimized, DOSBox stalls ("Not responding"), keys are lost and every REST call returns
  `500 {"error": "Failed to execute command: timeout"}`. `snap.ps1`/`keys.ps1` bring it to the front (Alt-key
  trick, Windows otherwise refuses `SetForegroundWindow`); after that the API answers.
- Flag screen: German flag ≈ `(445,319)`. Identification screen (every start, `ACCRED.EXE`, `accred` in the game folder runs it alone): *Mr* `(43,177)`,
  *Mrs* `(43,244)`, name field `(380,176)`, then Enter four times through the fields; OK appears at `(596,232)` only
  after a Mr/Mrs choice and a pass through the code field (Enter in it). CD installer (`INSTALL.EXE`): `F1` opens the options, **`Tab`** confirms
  (Enter only returns to the menu); not needed any more, `Install.ps1` copies the files.
- Game UI pitfalls: the **report window (*Bericht*) shows cached values** while open (close and reopen after a
  trainer change); an open *System* menu, an open **message (*Nachricht*) and the *Focus* cover all pause game
  time** (verified 2026-12-04: the clock stands until the message is clicked away); messages pop up often and
  swallow the next click (dismiss at `(400,390)`, Focus cover anywhere, e.g. `(320,240)`). Game time: roughly 12 in-game hours per 2 real seconds at default speed.
- While a save is loading, DGROUP is briefly inconsistent: the trainer's locator can fail or match wrongly; retry
  after the game shows the map. DGROUP can also move by one paragraph between starts (`0x65E8` vs `0x65E7`).
- Finding new variables: note a value shown in the game (money / 10), `memscan.py find <value>`; or `memscan.py dump`
  before and after an action and `diff` them. Dumps go to `local/tmp/` (game memory, never commit).

- **Super projects, SP.0 (2026-12-05/06, spec `docs/spec/super-projects.md`; oracle-verified, key points in DOSBox):** window 55 = HGV (the manual's Starlight), window 56 = Schwebebahn (Mag-Lev); records `DS:0x1C02` / `0x1C1A` (12 words each, saved at AV `0x12CA` / `0x12E0`). Build tick: HGV Mon-Fri 16:00 sub-tick 55 (`5051:0dee`), Schwebebahn Mon-Fri 15:00 sub-tick 21 (`5051:0e66`), one step per tick; the reduced map `3df6:0b4c` sits at (25, 70) with 2 px per column and the pick snaps to the 45-degree diagonal. Level rule (`5051:02be` / `0312`): walk from the start cell to the map edge (at most 128 cells); the start cell is tested only when its terrain class is not 1 / 2; any later cell that is blocked or has class 4 refuses the level. Level 3 if `line_free(3)`, else 4 if `line_free(5)`, else refused (message 0x16 / 0x39); the Schwebebahn handler stores the point before the test (quirk). **Terrain class from the land class `DS:0x1C32`:** 0x81 water = 0; 0x00 / 0x80 open ground = 1; 0x82 / 0x84 / 0xFE = 2; 0x85 / 0x86 = 3; 0x8A..0x97, 0xF0..0xF2, 0xFD (buildings, stations, towers) = 4 = never crossed; any other = -1. Survey cost per class `DS:0x587A` = 5 1 6 2 2 (class 0..4); five cost lines x 2,500 (HGV) / 3,750 (Schwebebahn), the total is an i16 sum (can go negative). Dialog draw positions: cost lines at x 264, y 219 + 19 k, total y 315, label boxes y 49 / 331. The cell behind the start (120, 5) was corrected in the spec (start-cell quirk: step 3 always tests the start cell). Open: the level rule refuses Berlin P (121, 0) d = 5 on the map file, while the DOSBox run accepted that pick later in April.
- **MUX videos (spec `docs/spec/formats/mux-video.md`):** the player is `NETMUX.EXE` (Watcom, DOS/4GW, debug names kept: `PlayMux`, `GetNewVec`, `_Display_Frame`); `_.EXE` never plays a video, the launcher `__.EXE` runs `NETMUX @<list>` from the CD root. Before the game: `MUXS1.CFG` (`credi_al`, `logo_EU`), then `ACCRED.EXE` (the identification form, every start, only OK leaves it; spec `docs/spec/formats/accred.md`: regions, the Enter chain, edit rules, proportional serif font inside the EXE, `SWITCH.VSC` sprites, `NAME.DAT` = gender word + code + NUL), then `MUXS2H.CFG` (`host2`, seven `sb?e`, `entering`; German dub `MUXS2HP.CFG`); after the game: lost = `MUXSLOSH.CFG` (`sble`; dub `MUXSLHP.CFG`), won = `MUXSWINH.CFG` (`sbwe`; dub `MUXSWHP.CFG`); the `L` lists (`/LOW`, never given by `A4.BAT`) use 320x200 files. Keys: Esc stops the video **and** the rest of the list (the start sequence needs Esc twice), S skips one video, P pauses. 12 frames/s; all 77 files of the German and US CD decode without leftover bytes.
- **Build over property, P1 (spec `transport.md` 3.8.5g, oracle-verified 2026-12-05):** the original has **no ownership test when placing**: `cell_free` helper `2142:09b2` only maps the `DB` sprite to a class (0..6 -> 1, 0xB3 -> 2, 0xBC -> 3, 0xBD -> 4, 0xFF -> 5, 0x36 -> 6, else not buildable). "Ownership" is only the subsidiary table (same category and exact (x, y)). Remove mode charges the removal price **before** the owner check (the -9 refusal comes after the booking). Occupancy class per sprite `DS:0x1C32` (0x80 ground, 0x81 water, 0x82 soil, 0x83 field, 0x84 / 0x85 houses 0xBC / 0xBD, 0x80 + k single-cell building of tool k, 0xF0 stations, 0xF1 bus stops, 0xFD towers). Open: holding Shift alone does not refresh the price box in the remake.
- **Slopes join track ends, P3 (spec `transport.md` 3.8.3a, oracle-verified):** per-sprite route tables `DS:0x35F8..0x3B30` (rail 0x37D8, road 0x3688, tunnel 0x3638, rail bridge 0x3618, station track 0x35F8, slope 0x3AD8, crossing open / closed 0x3B20 / 0x3B30; a result r with r / 16 == 2 is a junction). A slope joins an end B only if B is open toward the slope at level L, or A at L + 1; otherwise the click shows message 0x14 / 0x48 + class and there is no fallback to the ground. The road junction 0x8E opens all four sides. New piece by drag direction `DS:0x4B2E`, sorted direction sets `DS:0x4B4E` (39 x 3).
- **News (spec `city-and-market.md` 6.7 / 6.8):** the first new game after each program start shows the secretary greeting and the newspaper of news 0x38 (`DS:0x255A` is 1 in the EXE's data until the first new game clears it; DOSBox-verified: first new game shows `NEWS0056`, the second shows nothing). Each news id has a text via the jump table `4d31:09d6` (149 ids; none for some); record 0xA0 is never shown (picture only). News memory (the tables CE / CI / CJ, 149 bytes each) is saved and restored by the load, so the remake option `fix.economy.report_after_load` only matters for a load before the first new game of the run. Animated news (`RE_<n>.256` + FLC at (270, 90), 266 x 196, palette entries 0..223, COPY / DELTA chunks ignored, 35 ids on the German CD): see "News animations" above.
- **Game start screens (2026-12-06, headless, vanilla):** first new game: title fades, `OVER05` over the whole screen (no map, bottom bar or panels) with the secretary's greeting (only with NACHRICHT on; fresh installs have it off), then black, the `NEWS0056` newspaper full screen, then the first map screen. A loaded save shows no picture: fade to black, the map screen builds up (frame, map rows, bottom bar last). Details: spec `ui.md` 3.
- **Tax reload (resolved, #4):** the load clears the due `6a1a:0x64CA` in months 1-3 and 6-12 (kept in April / May; tail `4917:05ca`); a 1 June 08:xx save resumes at 09:00 without running hour 9's sub-tick 0, so no tax is charged. Always run `a4patch.py status` before a verification run (the installed EXE may carry `no-tax`).
- **R6003 on zoom 0 (M9.13):** the original stops with "run-time error R6003 - integer divide by 0" at the first map draw when a map's window zoom (AV `0x0054` / `0x0056`) is 0 (camera code `map_camera_clamp` `1e19:025e`); the blank template now writes zoom 1 and all 27 shared settings (rule `F-AV-ZOOM`). Pixel comparison (2026-12-06, headless with `start --patch tick-gate`, freeze at the gate, poke the camera `DS:0x0E94`/`0x0E98`, key `5` redraws, `run 3`, then capture + `snapshot.py save`): 16 views of the three M9.13 maps and Como identical to `map render --from-snapshot` except pixels no cell draws (the original never clears the view, they keep the previous picture) and the top line at camera row 0 (row −1 drawn from outside the map); details in docs/design/map-editor.md 9. A snapshot taken while the game runs free can hold other EMS pages at `E000` (or a palette fade); `map render` now refuses it, so take comparison snapshots at the tick gate. Owner question: blank template ground brown vs the greener default.
- **Transport guide corrections (2026-12-05):** station expansion buttons exist only for LARGE stations; Super Project work pauses at an obstacle and resumes when it clears (it does not stop for good); all 10 freight models are freight-only (the ED-76 does not carry passengers, the manual is wrong). RE gaps still open: `AT` `+0x2F` read by the vehicle valuation (inside the name field?), bus PB routes and bus stops not covered by the lock-step, Schwebebahn cost estimate vs spec formula in one capture, district score meanings beyond c0..c4.

## Findings round 5 (2026-12-06/07; verified = headless DOSBox or original code in the oracle, else code reading/hypothesis)

**UI / windows**
- Schedule choosers (verified): window 23 FAHRPLAN (36bd:0004 + 36bd:00c2) and window 28 SPEZIAL (36bd:36a2) open at (232, 74). Window 23: 24 hour labels "HH:00" (template DS:0x4722) in 4 rows of 6 at (X+16+58i, Y+31+20j), no boxes; hit grid DS:0x470C kind 10, 6x4 cells 56x18, gaps 2/2, from (8,30), flags 0x0B (inverting hover); event low byte = hour, Esc/right click -> 100. Window 28: A4.FMT buttons 1..12 (no month names), recolour via 1822:1326, mask written on close (bits 12-15 cleared).
- Train outside the map (verified 2026-12-07, COMO, train 1 held behind the east portal at (126, 54) by rewriting its stop countdown AT+0x19; the AT records are at segment DGROUP − 0x1813, offset 0x8A18 + 64 n): ZUG-FAHRPLAN skips it (opens on TRAIN 02, a click on number 1 does nothing, no message, DS:0x109E stays 1); the right panel's number click moves the view to the portal at the edge (camera (90, 56) → (111, 18)). The clock is paused while the schedule window is open. Spec: `ui.md` 16.4 / 10, `transport.md` 4.5.
- 33d2:05e0 prints TCARD picture, model name, type text (DS:0x07C0 + 4m), KAPAZITAET, GRUNDTARIF for m; in VERK mode the chosen slot's model; m outside 1..52 draws nothing.
- BMP-ABZUG 4ccc:0040 (verified): writes A4.BMP 198,198 bytes for the 560x352 page (palette entries 4v+2, rows bottom-up, pixels = screen). BMP button 0x42: 1177:0004 calls 4ccc:0324 (window 29 at (440,232)), writes the whole screen (308,278 bytes, window excluded), redraws window 29; only ABBRECHEN/Esc close it.
- Right panel "x N" with +/- = movement index DS:0x1F0C (+2 per step) = scroll step of pad/digit keys, not a zoom (zoom DS:0x0ECA stays 1). Dual view: right panel 0x9A on / 0x9B off; middle panel 0xCF/0xD0 divider DS:0x0EA6 -/+32 within 320..448. Camera never shows column 0, columns 126/127 or rows below the middle of row 114.
- Game start (verified): new game = title fade, OVER05 full screen with secretary greeting (needs NACHRICHT on; fresh install OFF), black, NEWS0056 full screen, map; loaded save = fade to black, map builds up (frame, rows, bottom bar last).
- Title menu: only A0 Neues Spiel, A1 Spiel laden, A3 Optionen, A5 Spieltakt, A7 Beenden have hit boxes (DS:0x439C); A2/A4/A6 exist only with a game (DS:0x42D2) (code, not re-run).
- Music: no CD music on the title (only after a won/lost game, music 10 = track 11). SPIELINFO plays music 7 (track 8) looping via music_loop_check 4820:0214 (original behaviour). The 4:3 title in a widescreen window is the fixed 640x480 canvas.
- MENUSYS2.256 item 6 "PAUSE PROG.": serifs of P and A touch (9 runs for 10 letters), so letters must be taken per word (word gap >= 4 empty columns). Hit table (DS 0x2B30/0x2DEE): SCHNELLGANG box 0x9C is x 25..40, dual-view boxes 0x9A/0x9B x 26..40. Stage 2 satellite picture only (MENUSAT2.256) carries the COPYRIGHT strip.
- Drag lines (454e:184a, verified): clipped to the whole map view (Classic x 32..479, y 16..448), not to the area right of the tool window; the end cell is picked anywhere; releasing over the window does not end the drag; tunnel line drawn between the extent ends even when the extent fails; refusal flag DS:0xD77A; lines reach 17 px into the tool window (from x 111).
- Tunnel rule (454e:0006 / 184a; verified: oracle on the Göteborg grids + headless DOSBox, Göteborg new game; #202): level = the view's cut level (above ground refused 0x14/0x39); the clicked cell must reach above it (a click in front of the hill is refused 0x14/0x28); from there the first cell each way with all corners <= 4L is the portal, at most 31 steps per side, area 8..120; water, buildings and track are not tested; price 1,350 x rail per step (28 cells at L4 = 91,125,040 DM, 40 cells at L5 = 263,250,080 DM, above the 125 M start cash). Details: docs/spec/transport.md 3.8.2.
- Price box: last cell x 111 in building windows (box top + 3; land tool window 49: box top + 2); station tools x 104. 454e:22f8 with all four position args 0 prints the dash (cells at x 104, digits x 108). Hover price: 2282:17a6 for every cell passing validation, even when the click lacks materials. **Land tool (2026-12-07, headless, Berlin, #188/#189/#190):** hover 12,000 DM on free soil, a field and own land, `-` on roads, town houses and water; two clicks book 7,500 / 7,500 / nothing on soil / field / own land and 1,250 on a road; a dragged rectangle shows its exact booking (60,000 = 60,000) and buys town houses inside it at the plain land price (7,500, the house is replaced by own land). The price is per district (land class + block development), never per content. The Umsatz bar and the bottom bar stay through both clicks.
- ZUGAUSWAHL hover boxes: passenger columns 135/135/134 (x 25..159, 161..295, 297..430), freight rows 123/122; BUSAUSWAHL OK text centred in record width - 4. List windows: row text at window x + 73, y + 3.
- Tool cursor (code + verified, Berlin): 1e54:0818 tool_cursor_draw (alias 1e19:0bc8) snaps the mouse cell: u = x + ys - ys/2, v = ys - u (1e54:063a), rounded to multiples (su, sv) (idiv), back via 1e54:0660, stored in 6a1a:76D4 (x) / 76CE (ys); caller 2142:04c9. Args from 2142:01a8..0487: counts DS:0x3B8E[k] for tools 10..17, pairs DS:0x3B9E (4 bytes per tool/variant); su/sv = 1 for tools 0, 3, 5, 10, 18, 22, 23, tool 11 V3, tool 14 V2..4, tool 15 V0..3. Class-0 buildings always anchor on p = q = 0 and are drawn whole.
- Unidentified grey oval at the top-left (x 4..12) in sandbox captures: never appears in headless vanilla (capture artefact).

**Construction rules (oracle, verified)**
- S-BAHN tool (24) start: only on monorail track or the 5th track (row 7) of a large station (type >= 4) at stage 4, level >= 4 with free air. Open land -> (0x14, 0x4F); other station track -> (0x17, 0x61); below L4/no air -> (0x14, 0x4E).
- Station EXPAND 3c1f:1232 has no water or map-edge test (rows over sea/off map accepted). Size class: type nibble (AS+3 >> 4) < 4 = small (window 85 without VERKL/VERGR); shipped maps: 190 small stations all stage 1.
- Landmarks: towers 0x96 (built = target = 4) and 0x97 (2), bit 7 set; tool 16 writes 0x88 + 0x11 * (storeys DS:0x0EB2[id] - 1) (data; table not re-read).
- Land tool (tool 19, 2282:2f5e / 291a): price = (sum 2 x land_price (2142:0b6c), or 100 if <= 0) x 5/4; cash -= price, land assets DS:0x1180 += price; also counts house sprites 0xBC/0xBD.
- SP line over water: L = 4, pillars 0x37 on levels 2-3. Ships see only level 3 (pillars are no water for 41ce:0e0a/0254); pillars on the tested lane switch to the next of six routes, all closed -> -1 (port still built, no ship). The ship's own path is one cell further out than the tested lane. No SP pillar-free span rule (longest 110 Berlin, 45 Wien, 21 Seattle).
- Ground painting as the editor does (surface on level L, soil 0x36 below, MR bits 14-15 = stage for 0xB8) matches the game's own cells; 0xB8 = forest (tool 15 Wald 4/5).

**Simulation (lock-step with the oracle, verified)**
- Airport planes = segment 4fa9, main-loop step 12 (4fa9:0360): records 5c31:1AAC (AV 0x192C) / 5c31:1A7C (AV 0x195C), 24 words; countdown DS:0xAE40 (BSS, unsaved) 11..1, 1AAC steps at 0, 1A7C at 6. Phases: 1 parked (300), 2 take-off to home+4 x dir 7, 3 climb (+1 level/step, max 15) until x>128 or y<0, 4 away (700/600/500/400/300 by city size DS:0x1674 + 10 x countdown, lane test 4fa9:051a, blocked -> 100), 5 cruise to descent cell (home + (35-2g) x dir 3), 6 descent. Landing: book_income(2, 700). Piece 0xC6 via 1f6e:00aa/037e; no RNG. Quirks: last climb piece never erased (Vancouver plane (101,0) L15); Wien plane 1AAC cruises off with 16-bit wrapping (back after 2^17 steps); airport removal erases both planes every tick. Ghidra merged 42b4 into 4fa9:03ba (use raw bytes). Spec transport.md 4.13.
- Takeover pace (#51): Wien (sc. 5, 4000/4000) first warning 7 Sep y1, no takeover; Moskau (sc. 6, 3000/4000) first warning Aug y1, takeover 14 Dec y1 (first new game after program start, game clock; nominal clock: Wien none, Moskau 30 Nov). A later new game of the same run (no news 0x38; = `openA4-cli sim run --map`) takes another path: Wien Mon 21 Dec, Moskau Mon 16 Nov (game clock) / Moskau 23 Nov (nominal) - all verified in the oracle (#163, spec 4.5 table). Weekly release uses a 16-bit product: 18,500 x k mod 65,536 / 100 = 84/169/269/354/454/639 for k = 4..9 (a 32-bit product makes the raider ~500/week). Buy 518d:0f24 writes only cash, fees 0x1378, held 0x1A76[i], volume 0x1B0A[i], flags, never 5c31:D728.
- News: 4d31:04c8 clears the event flag only for ids 0x0B, 0x0D, 0x20, 0x22, 0x28, 0x33, 0x42-0x44, 0x48, 0x4C, 0x57, 0x59-0x60; portrait flags 0x2556-0x2559, 0x2546, 0x2547 stay until load; it keeps the used mark when the id is in the first 63 raw pool bytes. news_event(7)/(10) call 4d31:045e: day-history train income of age 0 (DS:0x142C) becomes 0. October news 0x63 (1177:1a25) = first Tuesday (weekday DS:0x0FB6 == 1), hour 8. Factory production 1b60:0002/0046 and demolition 5388:18ce verified (120 days, Seattle/Vancouver); all news ids 1..149 except 0x17 match.
- Edge bugs of the original: town growth writes MA at off-map cells without range check (Vancouver: car count of vehicle 50 = 0 -> running cost/caps 0, portal test reads car -1, train never finishes entering); rr(0,7) returns -1 at a 16-bit sum of -32768; random_range with s = -32768 gives lo - (32768 mod (hi - lo)) (only with a term near 32768: BIOS term, never game clock; docs/spec/rng.md).
- 1bba:24ca tower_start: height draw < 0 skips the clearance loop; [BP-8] uninitialised = low word of the dword material_check (1bba:22fa) pushed last -> nothing built, 50 still paid. 2696:0040 stock_prices_daily: trend and volatility tests unsigned (JNC/JBE), mean reversion signed; 2696:058a (no caller) unsigned clamp. 4d31:1408/1472/14da: list byte DS:0x57C8 + rr(1,c); k < 0 reads CE countdowns (DS:0x578C..0x57C7). 1bba:14de business type switch rr(0,4): 0..3 -> E8/EB/F0/F3, default F8.
- Message buffer overflow (#160): own message texts go to 6a1a:5D5A (60 bytes, strcpy 59aa:1a24 / sprintf 59aa:1d06, no length check, also with messages off); bytes 60/61 land in the tool area word 6a1a:5D96, bytes 62.. and the zero in the subsidiary x table 6a1a:5D98. The first new game's greeting (DS:0x52D3, 76 bytes) moves Moskau's factories from x 86/118 to 69/83 before the market list, also in the save (AV 0x0995/0x0997; verified headless); the Börse takeover offer (518d:01c0, 69 + name) always overflows; the other writers (milestones 58e8:0008, takeover warning, bank 58ff, buy refusal, Christmas/New Year 1177:19e9/1abd) stay below 60 in the German EXE.
- Christmas and New Year greetings (#173, verified headless 2026-12-07): sim_hourly 1177:177e checks month/day/hour
  (DS:0x0FAE/0FB0/0FB2) every year. 25 December 8:00: news 0x37 (picture "Frohe Weihnachten", no message of its own),
  then 403b:04d6(0x87, 2, DS:0x3222 "GESTATTEN SIE MIR, IHNEN FROHE WEIHNACHTEN ZU WÜNSCHEN", 54 bytes), then music
  6. 1 January 8:00: news group counters 6a1a:4B46..48 = 0, news 0x73 (picture "Prosit Neujahr"), then
  403b:04d6(0x87, 3, DS:0x3259 "ICH WÜNSCHE IHNEN EIN GUTES NEUES JAHR", 38 bytes). Speaker 0x87 = private secretary
  variant 1 (F301.256), voice 1301002.CD / 1301003.CD; the greeting comes even if the news was cancelled; with
  NACHRICHT off only the newspaper shows, but the text is still copied to the buffer 6a1a:5D5A (seen in memory).
  Remake: EventKind::holiday_greeting; spec `docs/spec/ui.md` 3.3. The US EXE's bank-closed text has 81 bytes (hypothesis: overflows). Remake: `sim::city::write_message_buffer`, fix `fix.ui.message_overflow`; spec `docs/spec/ui.md` 3.
- Filialen growth figure (#161): 28ad:066e maps the suffix '%' to cell code 0x45 = ASC16L glyph 'e' (small per-cent sign); the "---%" text keeps the full-height '%'.
- Subsidiary cell bytes (DS:0x5D98 x / 0x5F9C y) are signed everywhere (5388:1002, 5388:167a, 1177:28da, 5388:18ce, 408a:0120); block index of 1bba:0008 uses signed division (x = -1/-2 -> column 0).
- 5c31:D71C..D79F (MA row 128): D71C MB ptr, D720 MH ptr, D728 outside holder, D738 BIOS tick base u32, D780 DIP.DAT buffer; bit 3 at D723 set -> x=7 reads "protected". 55c5:0000 av_serialize draws rr(0,20)/rr(0,100)/rr(0,2000) into AV words 0x48/0x4A/0x50 (unused); 4178:0105 economy drift rr(1,100) > 90 signed.
- ENTERING.MUX appears only as the last line of MUXS2H/HP/L/LP.CFG; plays after the seven SB/VB videos before the title (static check).

## Findings round 6 (2026-12-07, play-test round #138; verified = headless DOSBox/oracle unless marked)

**Construction and prices**
- Track stack (#159, verified): limit 1,023 (rows 1..1023, row 0 never handed out). At the limit the original ignores the refused stack write: the cell counts as built and the full drag price is booked (518 units in the 3/2/1/0-free-rows test). Removing track charges 1/5 of the step cost plus the full land charge again (118 units on Berlin).
- Airport price word 8,000 = 160,000,000 DM + land; seaport 16,000,000 DM + land (verified).
- Build level (#198, verified): only the EBENE window (right panel) picks it, deepest visible level 0-15 (L-3..L12), works while a tool is open; tools build on the topmost track/ground/piece at or below it (max L08); stations always need existing track (refused on open land at L00 and L09).
- 2x2+ buildings (#195): the click cell snaps to even u/v (6a1a:7B5A/7B58 hold the snapped cell); each cell stores only the building id and the view picks the piece by map position modulo footprint (152e:2b36), so off-grid placement would draw scrambled and earn nothing.
- S-Bahn (#199/#203, verified): platform 5 track is not special. Start check names only platform 5, expansion accepts S-Bahn track only in that row, rebuild stamps platforms 1-4 back to rail; shrinking/removing a station turns platform-5 S-Bahn track into rail; a station on S-Bahn track is refused; only stations of orientation 0 or 3 can start an S-Bahn line.
- Schedule window (#192): only trains whose head car is at x,y 1..124 can be picked (a train waiting outside a portal fails silently); route trace 3a59:0528 returns error 3 for a stopped train not at a station.

**Simulation and economy**
- Tax (verified): due fixed 1 April, paid 1 June 09:00; a save from 1 June 08:00 skips the tax in vanilla (remake `fix.economy.keep_tax_on_load` charges it).
- Takeover defence at >= 9,250 A-IV shares (verified, Moskau). Takeover dates depend on first vs later new game (news 0x38 sets the A-IV price 2000 in the first game) and on game vs nominal clock (#163, `city-and-market.md` 4.5).
- Game speed (#208, verified): `DS:0x0FAA` starts at 80 (static initial value, seen at the title menu). Only the Spieltakt dialog and fast-forward (and its restores at image 0x7728/0x90e2) write it; new game and loading a save do NOT reset it (set 20 -> new game 20; set 34 -> load 34): carry-over within a session, not saved. Remake default 40 -> 80.
- Message buffer 6a1a:5D5A is 60 bytes (#160): bytes 60/61 hit tool_area_h 5D96, bytes 62+ the subsidiary x table 5D98.

**Music (#201, verified headless; replaces the older "music" statements)**
- `music_play` 4820:0196 does nothing for n != 0 while `DS:0x0E08` = 0 (MUSIK OHNE); no trigger turns music on again (stayed 0 over 1 Dec). MUSIK buttons 1..4 write 0x0E08 before music_play (270c:014e); 270c:0138 is the OHNE button; restores (2767:0baf, 4a2b:0308, 4c42:050c) set 0x0E08 = 1 and replay a saved number != 0. The switch is immediate (CD stopped, new track from its start).
- The season change is 1177:1723 (sim_clock_advance, new month, after month news + palette reload) at every speed (verified at 80); 1177:15d7 is NOT the season change but the end of the holiday music at 0:00 of the next day (DS:0x2A86 != 0, speed <= 61). Order at 0:00: holiday end, season, holiday (hour-0 job), Monday weekend end, 26 Dec. A new game runs at speed 80.

**Maps and editions**
- Vancouver ships a finished high-speed Super Project line with its train (#170); the Cayman Islands map has no loan although the manual speaks of huge debts.
- English floppy vs German CD (#169, `texts.md`): the A4.FMT windows differ in size/button records; English texts are usable for windows 5-9, 78-80, 83-84.

## Findings round 7 (2026-12-08; verified = headless DOSBox/oracle unless marked)

**Start, identification form (#145)**
- `ACCRED.EXE` runs at every start and cannot be skipped (only OK leaves it); it runs from the CD drive with the game folder as current directory, reads `ACCRED.LBM` + `SWITCH.VSC`, writes `NAME.DAT` (DOS/4GW 32-bit, 640x480x256, same in all CD editions). Screen = `ACCRED.LBM` (PBM, ByteRun1, DAC `v>>2`). Fields (inclusive rects): Mr 23,160-100,195; Mrs 29,231-105,265; name 221,163-541,188; forename 221,202-541,227; address 221,241-541,266 / 221,272-542,297; code 359,362-541,387; OK 565,225-630,253 (exists only after gender + code field).
- Flow: Enter ends a field and starts the next (name, forename, addr1, addr2, code); arrow keys move the pointer by 10; edit accepts ASCII 0x20..0xA5 (a-z become capitals), refused at text width >= 285 px (code 150), Esc empties. **NAME.DAT** = "masculin " (Mr) or "feminin " (Mrs) + code text + one NUL; name/forename/address are never stored; the game reads the gender word at start (DIALH/DIALF).
- `SWITCH.VSC` (12,264 B): header u32 0x18, u32 0x42, 3-entry offset table, sprites u16 w, u16 h, rows of 4 framing bytes + w pixels + 1 zero: 20x90 Mr at (33,167), 20x90 Mrs, 64x100 OK column at (565,183). Font inside ACCRED.EXE at file 0x33454 (first 0x20, last 0xFF, 10-byte glyph records, 1 px spacing); event loop 0x105a4, field edit 0x10185.

**Construction and map tools**
- Drag direction/end `454e:2120` (#232, verified, 3,524 random drags vs a port): sector from pixel centres, run = x1-x0 (0 -> 1), q = 100*rise/run cut to signed 16 bit; run >= 0: q>150 sector 0, >25 7, >-25 6, >-150 5, else 4; run < 0: >150 4, >25 3, >-25 2, >-150 1, else 0. Axis-only tools (road, road bridge, tunnel): run >= 0 -> q>0 7 else 5; run < 0 -> q>0 3 else 1. End: walk from the start while the distance (`1e54:0684`) shrinks, no bounds. A vertical drag of an axis-only tool ends at the start (road builds the start cell, tunnel refused 0x14/0x28; a tunnel click without a drag too). Rail vertical drag > 40 rows wraps q. Tunnels build only along the two grid axes (no diagonal tunnels).
- Growth view quirk (#233, verified end to end): with the active window on an underground level (0..2) no surface site grows; views 15 and 3 grow alike. Rail over a field (#234): the field stays under the rail; removing the rail leaves sprite 0x01; growth never touches a cell with track at its ground level.
- Train tool refusals (#243b): placing a train on a rail-slope cell is refused (DIALH 0x37; removal on slope 0x39); water/empty cell -> 0x3F "keine Eisenbahnlinie" (remake used 0x39, #275); occupied -> 0x3C. Refusal messages need `DS:0x0EE0` = 1. KIHA-40 2 cars buy 1,398,600 DM, unplaced sale 60 % (839,160); place fee 160 DM, remove fee 330 DM.
- Material cell step `1b60:03aa(x,y,L,n)` (#243a, oracle, 3,500 checks): levels (L, L+1) for L < 3, (ground, 2) for L >= 3; pile step `1b60:0438` returns the units NOT moved and the remainder goes to the second level (remake stopped after the first usable level: #276).
- Station window (#243c): kind nibble < 4 opens window 85 (no VERKL/VERGR), so the 400,000 branch is unreachable; window 86 shows REDUCE 400,000 DM, EXPAND 2,000,750 DM.
- Super Project Berlin Schwebebahn P (121,0), d = 5 is refused on 19 April (message 0x16/0x39); blockers for levels 4/5 are (124,13), (125,14) (ground 0x95/0x93), level 3 (121,7) by rail 0x43. An earlier acceptance was most likely a run whose town had replaced those buildings (hypothesis). Snapshots `sp0-berlin-live1..4` do not hold the map layers in the EMS page frame.
- Right panel during a map tool (#246): every control reacts and the tool stays open except hourglass (lights, no effect) and BMP; zoom/180°/level/codes open their window over the map. Message box: clicks at game y 400..426 inside keep it, y 399 closes. Vehicle follow `1177:2f66`: grid number k -> vehicle record k-1, row term uses window 0's t/b for both windows, camera clamped.

**Simulation and economy**
- Random notes (#247): `2282:000a` increments the random counter `[0x762c]` on every call, including refused clicks and its button events; remake notes one per click command. `DS:0x1084` (train sell flag) is written only by `33d2:0006` buttons 0x3EF/0x3F0: selling a train cuts the vehicle value to 60 % in the monthly balance until buy mode is chosen again (UI close/reopen keeps it: hypothesis); buses/free leave it.
- Börse key `@` sets the market trend `DS:0x16C2` = 8 (`518d:06d2`, verified with key word 0x0340; needs a keyboard with an unshifted `@`). Fast-forward hourglass (`1177:0e0e`) works only with no tool open (`DS:0x0E8E` = -1). `DS:0x0FA6` (AV 0x0034) = per-map constant (CD MAP01..10: 1,3,2,2,1,2,11,1,2,2; floppy 1,2,3,4,2). Report signs: totals of boxes 73/76 signed, 74/75/77 unsigned; rows of 73/76 and 74's last row signed, all others unsigned. Save dialog overwrites an occupied slot with one click.
- Economy: `0x15E0`/`0x15E4` only zeroed (yearly reset 408a:073a); `0x15DC` written by that reset, new game, load and subsidiary sale only: land and share sales book no income. News 0x20 sets 0x253F (cleared on load/reset), news 0x41 sets 0x2547 (cleared by the weekly phase rule 4d31:15d6).
- Share trades `518d:0f24/11ee` (oracle, 5,000): P*Q, fees and 7*P*Q/20 in signed 32 bit, quantity compares low 16 bit, cash compare unsigned; news 8 only when crossing half (held <= out/2 before, > after), bit clear, i != 0; A-IV price +5 %; the remake gave news 8 on every buy above half (#277). Sale of 15,077 shares: cash + P*Q - 1 %, no income. Bank rate clamp(index*7/100, 6, 14), +5 with 0x2547 (verified); loan 1,000,000 x 2 y at 9 % pays out 820,000, due same date +2 y at 11:00; day-24 interest = 0x117C/1000 into 0x15E8. Cash milestone level 0->1 at 100,050,000, hysteresis 90,000,000, win 1.9e9; 1 April loss case -> news 0x74 + reports.
- Arrival income (13 arrivals exact): R = fare x max(1,f/4) x load/100, cash += R/4, stat(6) += load, stat(4) += 2 load, stat(8) += R. Schedule nibble 9 + PM bit gives countdown D-N, nibble 15 = no stop, TURN bit reverses, default countdown 6. Bus price p*25/4 (2150 -> 13,437 units), sale 8,062. News 3 every Monday 8:00 with 2 blocked trains: -500,000 units.
- Town growth: sites every 25.21..25.28 game h; G = clamp(G-1) per visit, -50 per step; G = 0 surface stations change one cell per visit; towers need >= 6 units within 32 rings; scan index `6a1a:A278` wraps to 0 at >= 16,384.
- DIP.DAT (written only when Optionen closes): word 0 music 0 OHNE, 1..4 spring..winter; word 2 NACHRICHT, 3 RASTER 0/4, 4 SYMBOLLEISTE, 6 clock 12/24, 7 TAG/NACHT; words 1, 5 and bytes 16..31 never change. BASE.DAT pointer segment B[1] = DGROUP + 0x1042 (depends on what is loaded below the game). EMS frame: MB at E000:0, MR at E400:0 are readable live. Speed `DS:0x0FAA` 0 ~ 0.15 game h/s, 60 ~ 0.56, 80 ~ 15.

**Editions (#174, #274, static plus headless, `docs/spec/formats/exe-layouts.md`)**
- `_.EXE` DS:0 file offset: DE 0x6A240, US 0x6A270, English floppy 0x68BE0; DGROUP value DE 0x6444, US 0x6447, floppy 0x62FE; cursor image DE 0x26CF7, US 0x26CCF, floppy 0x27175. Tables move in blocks (US 0/-4/-120/-132/-202/-206/-220), values identical except category value/margin and strings.
- Money scale: prices are not scaled in the data; the code divides by D = 4 (DE) / 6 (US) / 10 (floppy) (station price tool_price*1000/D, land, tracks, buildings, trains, bus, fees, fares, running cost, subsidiary turnover, factory income). New-game cash 12,500,000 / 8,333,333 / 5,000,000, Stammkapital divided by D (verified headless, Goteborg); share price band 25/1525 -> 16/1016, 10/610; A IV start price 500 -> 333/200. News cash: US scales most events (1/2 unchanged), floppy fixed values (1: -50,000 ... 0x78 none). Unchanged: cash limits, win cash, milestones, taxes, deposit interest.
- Floppy rules: five-loan limit exists (own text missing), loan interest plain 32-bit without rich-zero/cap, sales counter decays 3 a month like German (#280 correction), bus fare q*load/130, no low-cash warning, extra save-protection test at cash >= 7,000,000. Floppy newspaper: PLTJ.COL, JOURNAL<k>.256 at (0,0), TITRE<n>.256 at (17,111), PHOTO<m>.256 at (17,243).
- Floppy AdLib music (#279): `NW1..NW11.ADD` ("ADLM": header +8 11 x u32 track offsets, +0x34 instrument table, 13-byte instruments, 2-byte events op|yield,param: 0 end, 1 wait, 2 note, 3 instrument, 4 attenuation) driven by resident `ADLIBM.COM` on INT F0h (signature "IFGM ADLIB"; AH 0 tick, 2 init, 4 reset, 6 load, 0x12 port); `music_play 24b5c` loads `NW%i.ADD`, loops all except 5, 6, 7, 10; speed > 61 skips songs 6/8/9/11 without cutting the playing one. Tick 60 Hz (static, hypothesis for audible tempo). Quirk (verified): the driver's reset clears its melodic flag, so voices 6..8 of NW4/7/10 are silent. Oracle `original/tools/adlib_trace.py` (Unicorn) matched the C++ sequencer register-for-register for all 11 files. Player view: NW1..4 = seasons, NW7 info screen, NW10 game end, NW6 Christmas.

## Findings round 8 (2026-12-08; verified = headless DOSBox/oracle unless marked)

**Rails, crossings, stations (#243d)**
- Rail portal (0,80): a poked train enters at tick 221,364 (flags 0x0D, bit 3, countdown byte 147) and leaves at 229,320 = 7,956 ticks = 25 h, reappearing at (1,82) reversed (verified). Level crossing (27,86): MR word 0x0435 -> 0x0481 (closed) while the head is 2 to 3 cells before it, back to 0x0435 after the train (verified). Live MR at E400:0 can show other EMS pages (0x0000 / 0xD3D3).
- Correction: Berlin AS records 0..20 are large kinds (nibble 4..7), 21..59 small. Still open: real EXPAND/REDUCE on a large station, bus at a crossing, drag UI parts, monorail fifth track. Placing a train by poking its record (cars x,y,level at +2+3i, dirs +0x11..0x16, flags +0 = 0x04 unplaced) works anywhere. Blocked trains and news covers stall the clock until clicked.

**Code rules of US CD / English floppy that are not money (#280, full table docs/spec/economy.md 17.1)**
- US `calendar_day_type` (1178:2450) has no New-Year rest: Jan 2/3 and Dec 27 are weekdays (0), Jan 1 / Dec 26 = 2 (verified; German Jan 2 / Dec 27 = 4). US requests holiday track 8 only at speed <= 61. Day type is stored far at DS:[0x61AC] (US [0x60CC]) + 0xDDB4.
- English builds draw dates year first: status clock x year 465 / month 481 / day 520 / weekday 538 (German 570/464/446/402); top bar "YEAR 1 APR 2 (WED) 3 AM"; date printer 28ad:0768 gives "Y 001 APR 01"; the pause window cursor DS:0x0FD0 counts digit cells from the right (US 0..1 day, 5 month, 7..9 year).
- Floppy sales counter DS:0x15FC decays by 3 a month like German (verified 10->7, 5->2, 2->0); learning mode takes one more (10->6). This corrects the #274 "1 a month" claim.
- Floppy win: only news 0x3A (once), game goes on, cash clamped to 2e9 by check_game_end (verified). Scenario word: German 0x0FA4, US 0x0FA0, floppy 0x0FA6, French 0x0FA8.
- Floppy save protection: flag DS:0x2A70 (164 after a new game) + counter 0x2A72; while nonzero and cash >= 7,000,000 each game hour asks the A-IV share value of a month/year via the on-screen keypad; wrong answer is repeated next hour, right answer clears the flag (verified question and repeat). Not copied in OpenA4.
- Floppy learning mode (scenario 1 = Como): the main loop refuses events 0x98/0xCD (message 0x79), 0x106..0x109 (0x78), 0x114/115/118/119/11A (0x7A), speaker 0x23; sales counter 4 a month; tower turnover (Q/6) x 12/10 (code reading, #281).
- End-code routines of US/floppy equal the German digit formula (unicorn, 4,920 inputs each, 0 differences). Floppy lose path has no wait_any_event after the OVER pictures. 4864:03bc/04fe only change MSCDEX IOCTL codes for CD audio.
- Headless pitfalls: an edition instance needs a temporary A4 folder with the German `_.EXE.orig`; the floppy identification form needs a click into Name; floppy keypad dialogs need move + click per key; month pokes trigger news covers.

**Low-cash warning and satellite toggle (#282, #285)**
- Low-cash warning `1177:2f1a` fires when cash - tool price < 100,000 (signed, negative too; the < 50,000 branch is dead). Called from the tool dispatcher `2142:000a` after the tool window is drawn, for every tool except 4 and 9; price = MEAN of the tool's `DS:0x3DC4` words x 1000, not the chosen variant. Identical in German and US CD; the floppy has an empty `retf` (`11c1:3058`).
- VERIFIED in the German CD (Berlin): with NACHRICHT on (set in Optionen), 1,000,000 DM and Fabrik in BAUEN: modal box "NACHRICHT" with the bookkeeper portrait (x about 225..595, y 338..445), "BUCHHALTUNGSCHEF:", text "ACHTUNG, UNSERE MITTEL VERRINGERN SICH"; screen dimmed (night palette), dismissed only by a click. 500,000,000 DM or NACHRICHT off: no box. The earlier "stall" was no stall: an open tool window freezes the game clock and the box is modal.
- Satellite toggle `3df6:13c4`: events 0xDC..0xE4; at stage > 2 it sets `DS:0x0EB8 + 2w` = 0 trains / 1 buses; at stage 1/2 it XORs with 1 for 0xDC/0xDD unless the scenario word equals 1 (Berlin on the German CD, Como on the floppy) (verified: blocked in scenario 1, toggles after poking scenario 2). Remake: Classic only.
- Lock-step round 4 (#219, remake vs oracle, 12 maps x 5 years): 0 differing days on cd01-cd08/cd10 (1826 days each); cd09, Como and Vancouver compare 210/426/302 days with 0 differences, then the oracle runner stops at unemulated EMS / mouse calls (oracle coverage gap, not a remake difference).

## Findings round 9 (2026-12-08; verified = headless DOSBox/oracle unless marked)

**Editions are importable now (#174, #298, #299, #302, #304):** OpenA4 imports the German/US/English CD, the English floppy (folder or disk images), the German floppy v1.06 and the US netplay install. Floppy installers are PAK archives (`docs/spec/formats/pak.md`): u32 0 + u32 entry offsets; entry = 36-byte header (u32 0, packed, unpacked, u16 method 0/1 + flags 0x02 8K window / 0x04 literal tree, u16 0x14, u16 0x1449, name[13], 5 bytes) + PKZIP implode data + 16 trailer bytes; parts split over disks are concatenated in disk order; `PAKINST.BAT` puts `MAP<n>.PAK` into `MAP0<n>` and joins `TOTO00..02.VO` into `FINFO15.VOC` (verified: EN unpack = installed folder, 551/552 files). `DIP.DAT` (32 bytes) is user data: size checked, content imported as is (becomes the first-start defaults; verified with a changed copy).
- Map data across editions (#302 sweep, byte diffs of the 13 `*.DAT`, static): DE CD vs US CD differ only in a few `AS/AT/AV/DB/DC/DR/MB/MR` bytes on MAP01 and MAP07/08 (hundreds of bytes in `AS`/`AT`, tens in the rest; i.e. small rebalancing/city tweaks), MAP02/03/05/06/09 only in `AS`/`AT` or 1..13 `AV` bytes at 0x20..0x2e, MAP04/MAP10 identical; US CD vs French CD identical except 1..13 `AV` header bytes (0x20..0x2d) on MAP04/05/06/08/09. The US CD adds `TV.DAT` (512 B) on MAP01; the German CD has extra `MAP` list files (182 B) on MAP03. English floppy maps equal the matching CD map except `AV` bytes 0xE3E..0xE4A (about 8..21 bytes, a tail block).
- English v1.122 vs build A: 551 of 561 files identical; only `_.EXE` (28 code bytes at file 0x245DF: build A starts a byte-difference sum from constant 0, v1.122 computes it) and `DIP.DAT` differ; v1.122 adds `DEXENP.PAK`, `SVIEW.EXE`, `README.BAT`, A has `CRACK.EXE`, `PAKINST`/`INSTALL.BAT`, `VER`, PIFs, ICOs. Same layout (verified: import 556 ok, Classic new game Como).
- US netplay install vs US CD: all 431 HD game files identical except `_.EXE` + `DIP.DAT`; EXE differs only in data (164 bytes: flag at 0x6C796, 142-byte table zeroed at 0x6C7C6, fixed `C:\RE_001.256` and `C:\NEWS0141.256` instead of the CD's `%c:RE_%03i.256` / `NEWS%04i.256`). No code diff. Install = HD files + `NETPLAY.EXE`/INI + `ACCRED`/`NETMUX` + `MUXS*.CFG` + `RE_001`, `NEWS0141`, `TIME.CD`; no other news pictures, videos or CD audio (import 594 ok, Classic new game Berlin).
- Netplay news picture (#301, verified): the build reads `C:\NEWS0141.256` from the **root of drive C**, not the game folder. With it (+`RE_001`) there a news shows that one newspaper while the day's message is unrelated; with files only in the game folder, only one of them, or none: no picture, no wait, no error (3 runs). The animated `RE_001` variant did not show (hypothesis: flag byte 0x6C796, 1 -> 0, is the video option). The standalone `INSTALL.LOG` lists neither file (CD-root files), so a plain install shows no news pictures. First new game: intro `OVER05` still shown, `NEWS0056` not. OpenA4: `music` stays `opl:<id>` for a CD edition without audio (wart); one "no CD image" warning per import, only if no edition has CD audio. Open: OpenA4 asks `NEWS00nn.256` and shows no picture for this build.
- German floppy v1.06: `_.EXE` 456,779 bytes, sha256 `ca1d35a4...59c50658`; English code + German texts + German money (divisor 4, CD constants). DS:0 0x68DE0, cursor 0x27191, blocks 0/+6/+160/+160/+260/+260/+296/+404/+1404/-1886. Differences: subsidiary u = 11v/5 base 500 growth 150N; asset low32(25V); news 1/2 = -125k/-250k, 0x78 empty, 0x79 -125k; learning tool refusal line 0x79; save protection from 15,000,000; German date order (verified "DO 3 APR JAHR 1 7 AM"); new game cash ~12.5M (verified Goteborg). English floppy: news 0x79 costs 50,000 (0x78 empty). Headless: runs from a copied folder (`drive_c/A4DE`, `A4.BAT`); the identification form needs move+click on Mr, then Name, then Enter through the fields, OK at (596,232).
- Subsidiary unit (#303, static, function `2142:11f4`): US CD, EN floppy v1.122 and build A: `mov al,0x16; mul byte [tbl+bx]` (22v/5); DE CD and DE floppy: shifts/adds (11v/5). Bases 500 (DE), 333 (US), 200 (EN). Not checked in a running English build. OpenA4 `CurrencyRules::subsidiary_unit`.

**Rail/road tool prices and building rules (#243e-h, headless Berlin/Goteborg)**
- Straight rail drag = cost 250 x steps + land (`6a1a:9B66` cost, `6a1a:641C` land; S5 = DS:0x6898 segment), shown x 10 in DM: 5 steps 1,262 -> "12,620", 6 steps 1,512; removal over the same 5 steps 262 ("2,620"). Booking 420 units for a 1,262 drag where part of the cells was skipped (dense Berlin: only 4 of 6 built). The drag shows only the price.
- Large station T5 on 5 diagonal rails at level 3: 2,400,750 DM, booked 240,075 (full). EXPAND 2,000,750 DM = 200,075 booked, P 0x0001 -> 0x0075 -> 0x1D75, then no-op; REDUCE 400,000 DM = 40,000, back to 0x0001. Horizontal rails (0x42) are never station rows.
- Crossings: rail over rail at right angle keeps the old piece and counts as built; road over rail 0x41 -> 0x85 (other axis left alone, booked 1,514 x 6/7); road over road 0x8D -> 0x8E, end 0x8D -> 0x90, road over rail 0x43 -> 0x87 (1,262 x 5/6); rail ending on a straight 0x41 -> switches 0x5A / 0x55 (7,580, booked 758); removal drag 1,580 DM -> 0x55 -> 0x41, 0x5A removed; road junction 0x8E removal of one arm -> 0x8C (580 DM, 58 units).
- Levels: L5 drag 2 steps = 10,300 DM = (2*250*2 + land 30)*10, booked 1,030*2/3 = 686; a drag at L4 costs the same as ground (factor 1). Bridge L4 3 steps = 375,180 DM = (3*50*250 + 18)*10, booked 37,518/4 (1 of 4 built); 4 steps 500,180, booked 50,018/5. Slope remove 2,000 units / build 10,000 (0x73, cursor = first slope cell, low end); a second ramp directly on the first top (0x73 at level 4, 10,000).
- Berlin has level-4 rail/road pieces (0x43 stub at (108,103), viaduct 0x7F (107, 105..111), slopes 0x73/0x72 around (109..111, 98..101)); nothing at level 5.
- Cell -> pixel (zoom 1): X = (x - vx)*32 + (y&1)*16 + 32, centre Y = (y - vy - 1)*8 + 24 - 16 L.
- Menu map: left strip BUSSE & ZUEGE (8,70): Schienenbau (70,35) = window with 5 icons (flat, then slope variants 1..4 top to bottom), Strassenbau (70,130); BAUEN strip (8,400) = PROJEKT list TUNNEL (60,258), BRUECKE (60,278), FLUGHAFEN, HAFEN, S-BAHN (60,342), HGV, SCHWEBE-B; GLEIS/FAHRBAHN window ENTFERNEN/VERLEGEN (70,328 / 70,348). After a drag the first click only ends it; close tool windows with two right clicks. Right click closes the tool window and the clock runs again. Cells: MR far ptr S5:0x9718, DR S5:0x4946, read at the tick gate only.
- Still unconfirmed in the original (oracle is the evidence): tunnel price, rail bridge over water, monorail on a fifth track (needs level >= 4), station removal, bridge start on a level-5 rail end, slopes on Seattle. Remake divergences found: none.
- Pitfall: the headless mouse slam to (0,0) edge-scrolls the map while the clock runs (DS:0x0E94/0x0E98); poked view values revert. Any open tool window / menu runs a modal loop inside a tick (clock stands still). Berlin: a poked train record (cars x,y,level) works anywhere.

**Manual facts checked (#287e/f)**
- Airport footprint 8 x 16 cells = 128 blocks (footprint byte DS:0x3714+0x12 = 0xF8); tower records DS:0x01FE+9*(id-0x96)[0] = 5/3 (landmarks), 6 (0x98-9C), 7 (0x9D-A1), 8 (0xA2-A7): the manual's 24/28/32 storeys = 4 floors per drawn storey.
- Loan: code refuses only amount 0 (text 0x59) and amount > limit; no 10.00 minimum. Bus fares have no 15-block limit. Scenario names Euro Stl, Kyonera, Morlin exist in `BRAND.DAT` (36 names, 8 chars padded). Cayman's brief mentions debts but the map has no loan; Moscow's 3-year loan is 25M due April year 4.
- `DIALH`/`DIALF`: in the English floppy F = "madam", H = "sir" in ~95 messages (data); selector DS:0x2985 from `NAME.DAT` "masculin". CD clips `1PP<idx>.CD`: idx = `DIALH` record 0..209; portrait 30 clips 141..169 = news/year-end records; 5 clips idx 1000..1004 match no record; a second set 2301xxx/228110 duplicates the portrait-30 set (unexplained).
- End code: shown in the CODES window (`4c42:0574`) with telephone buttons speaking I.D. (5 digits) and code (8 digits); no in-game consumer.
- Farms: the land tool prices/buys a field cell (0xB3) like soil (verified); the manual's "farms only with buildings" is not enforced. No diagonal roads (road piece table DS:0x4B4E entries 32..38 holds only axis directions). Left-click menu close: only toggles 0x80/0x82/0x83 clear DS:0x0EF0/F4/F6 (code). First-month profit: no special rule, construction is booked as expense (DS:0x1374).

## Findings round 10 (2026-12-09, internals handoff #404; verified = headless DOSBox/oracle, else code reading = hypothesis)

- S-Bahn / line start (verified): only stations of orientation 0/3 (piece 0x82) can start a line; refusals use message ids (0x14,0x4F), (0x17,0x61), (0x14,0x4E). Removing a station or REDUCE turns row-7 S-Bahn cells into rail 0x43; a station on S-Bahn track gives error -4. Route trace `3a59:0528` returns error 3 for a train waiting at no station; the stop countdown is at AT+0x19.
- Freight stop (verified): spiral search over 18 cells, expense `vehicle_book_expense(0, delta/2)`, revenue `fare*delta*f/150/4`, f table with d=min(24,dist/4). Portal records: flag bit 3, countdown 237 -> 47, ~151 turns per round trip; wait = 128/(size class+1)+127 moves. Airport/seaport price words 8,000 (port a tenth).
- Town/land (verified): demolish-town messages (0x14,0x28), (0x14,0x2E), (0x14,0x39), sprites 0xBC/0xBD/0xB3; price-box hover shows 4x land value; the map stores a building snap only as "part of amusement park" (a remake-only layer is needed for more). Town growth needs 1 material unit within 16 cells; material can split across two levels of one cell.
- Editions (verified): price divisor /4 DM, /6 USD, /10 GBP; stock ranges 25..1525 / 16..1016 / 10..610. News events 1 and 2 cost the full German amounts in the USD edition but a tenth in GBP (floppy); event 0x78 costs nothing on the floppy; floppy newspaper = page + headline + photo. The five-loan limit exists on the English floppy (refused with the general banker line; an earlier note saying otherwise is wrong). Companies 32-35 repeat the majority news; share buying compares cost without sign (negative cash).
- Misc (verified): online end code has one map-dependent digit (most maps 1 or 2, Goeteborg 3, Vancouver 4, Paris 1); selling land/shares adds nothing to report income lines; offered share volumes are not saved (rebuilt weekly); Como learning mode turnover of marina/large office ~1.2 x base; German CD map 1 satellite TRAIN/BUS single button does nothing at small/medium panel (tutorial leftover, hypothesis). Music rules apply at speed <= 61.
- Oracle vs remake: deterministic, day-for-day identical over 10-20 years on maps 1,2,4,5,9,10 and Como; Como bankruptcy day 427, Vancouver day 303, CD09 takeover day 211.
- Quit animation (verified 2026-12-09 headless, #407; bank-0 sampling of the VESA screen, code by disassembly): System menu BEENDEN -> window 13 -> <OK> plays the tile wipe `2767:045e(1)` (16 x 12 tiles of 40 px; every tile's picture shrinks to its centre as nested black outlines; start counter 21 + 3 x ring, centre rows up to 42, one pass per frame, a tile draws once its counter is <= 20, 42 passes, about 0.45 s), then `palette_fade_to_black(0x14)` (~0.5 s), then the program ends (A4.BAT goes to `:end`, no launcher video). No sound. Code and table: `local/tmp/i407/spec.md` (not committed); in-game quit verified identical (same frames, same timing). Remake: `GameApp::step_exit_wipe`. Full-frame capture (X grab ~60 fps, 2026-12-11): the outline colour is black (palette 0), no other new colour appears; window 13 stays on the screen during the whole wipe and is eaten tile by tile together with the picture (it is not closed first). Remake: the quit window closes first (small deviation, the wipe then eats the screen behind it), Classic is not skippable, Modern: key/click skips; closing the OS window (X, no DOS equivalent) quits immediately without the wipe. **Pacing (#425, 70 Hz capture, 2026-12-11):** there is no timer and no per-pass delay; a pass costs what its drawing costs, so the black share grows about linearly (31 % after 0.14 s, 59 % after 0.27 s, 87 % after 0.40 s, all black at 0.47 s from the first pass). Fitted per pass: about 1.29 ms + 1.39 us per black pixel (a tile outline of half-size s adds 8s-4 pixels), rms error 1.1 ms. Remake: the same model per pass; on a canvas larger than 640x480 (more rings, passes up to 21 + 3 x outermost ring distance) the tile grid keeps 40 px and the pass times are scaled down so the whole wipe never takes longer than the 640x480 one and every tile is finished before the fade starts.

## Open points / ideas

State of the reverse engineering (audit 2026-12-07): every main-loop step is identified and modelled, all 12 maps run
identical to the original's code for 5 game years without player input, and all 149 news ids match. The full list of
known gaps is `docs/roadmap/parity-1.0.md` (sections 3, 4, 6); the open work items are:

- Lock-step round 4 on current main with the airport planes (#219) and a lock-step **with player actions** (buses,
  junctions, Super Project trains, two-level stock; #221).
- Small rules read from the code but never run (Börse `@` key, report signedness, fast-forward command, end code
  `DS:0x0FA6`, follow centring, message-box click, save overwrite prompt; #225).
- Meaning of some AV words and AT/AS/SB bytes (`docs/spec/formats/saves.md` "Open questions"); they round-trip
  byte-exact, so no gameplay depends on the names.
- Other editions (US/English CD, floppies, netplay install) import and run since round 9 (#174); open: the US netplay news picture path (OpenA4 shows none).

Done since the first list: record layouts (saves.md, transport.md), the map renderer (M3), loans (`0x13B4` is the sum
of the five slots, economy.md), rule patches (the remake's `fix.*` options).
