# Saves and maps: the file set of a MAPnn / SAVnn folder (German CD build)

Work package M5 RE ([`../../roadmap/dependencies.md`](../../roadmap/dependencies.md), ADR 0006). Behaviour description in
our own words (clean-room rule, ADR 0009). Source: static analysis of `_.EXE.orig` (Ghidra text export, capstone),
the 10 CD maps and the 2 floppy maps, the memory snapshot `m3-berlin-start` (new game *Berlin*, 1 April year 1,
10:00), and runs of the original serializer/deserializer in the Unicorn emulator on that snapshot, 2026-12-04.
The map layers `MB/MR/MH/DB/DR` are specified in [`maps.md`](maps.md); this file covers everything else and the
load/save procedure.

Markers: *(code)* read from the code; *(data)* checked against the 12 map files; *(oracle)* the original routine was
run in Unicorn on the snapshot and its memory accesses were recorded; *(snapshot)* checked in the memory snapshot;
*(guess)* interpretation. Nothing here was checked by saving in DOSBox yet (see *Requested in-game checks*).

Conventions as in [`../economy.md`](../economy.md): Ghidra addresses `SSSS:OOOO`; `DS:X` = DGROUP (Ghidra
`7448:X−0x40`); `5c31:X` and `6a1a:X` are the two far data segments reached through the segment table (snapshot:
`0x4DD4`, `0x5BBD`). All multi-byte values little-endian. Money i32 in units of 10 DM.

## 1. Folders and files *(code, data)*

- A **map** is the folder `MAPnn` (01…10 on the CD), a **save slot** the folder `SAVnn` (01…10). Paths are built from
  the template `!:SAV00\XX.DAT`: drive letter `A + DS:0x0FC8`, two digits = slot + 1, `SAV` or `MAP`. Saving and
  loading a save use drive C (`0x0FC8` = 2) unless the player switches the drive in the dialog (`4917:0fe0` cycles
  through the drives marked present in `DS:0x0E3E + 2·n`); maps are loaded from the drive in `DS:0x255C` (*guess*: the CD drive).
  The path has no directory part, so it is relative to the current directory of that drive.
- The game **never creates** the folder: the installer ships `SAV01…SAV10` each with an empty marker file `SAV`. Some
  CD maps carry a file `MAP` (182 bytes = the 13 file names, each padded to 12 characters + CR LF) or an empty one,
  and every CD map folder (German CD, MAP01…MAP10) also holds an 8-byte `SAV` file of ASCII text (four different
  contents). Neither marker is referenced by `_.EXE` *(code: no string)*; they are installer/copy artefacts. The
  editor's Save as writes the 13 map files byte-identically (with at most one marker file and `OPENA4.JSON`); it does
  not copy a CD map's `SAV` artefact.
- Files, sizes and their memory buffers. Order = the order in which the game reads **and** writes them:

| # | File | Bytes | Buffer | Content | Section |
|---|---|---|---|---|---|
| 1 | `MB.DAT` | 16,384 | far ptr `5c31:D71C` (EMS) | cell type low byte | maps.md |
| 2 | `MR.DAT` | 32,768 | far ptr `5c31:9718` (EMS) | track/road entry + type bits | maps.md |
| 3 | `MH.DAT` | 16,384 | far ptr `5c31:D720` (EMS) | heights (`y×128+x`) | maps.md |
| 4 | `MA.DAT` | 16,384 | `5c31:971C` | per-cell building growth state | 9 |
| 5 | `DC.DAT` | 3,072 | `5c31:3D46` | reference counts of the catalogue | 8 |
| 6 | `DB.DAT` | 8,192 | `5c31:1D46` | cell-type catalogue | maps.md |
| 7 | `DR.DAT` | 12,288 | `5c31:4946` | track-entry catalogue | maps.md |
| 8 | `AP.DAT` | 700 | `5c31:794C` | 100 × 7: train route choices at rail junctions | 7 |
| 9 | `PB.DAT` | 3,450 | `5c31:0CE4` | 150 × 23: bus route choices at road junctions | 7 |
| 10 | `AS.DAT` | 3,600 | `5c31:7C08` | 60 × 60: railway stations | 6 |
| 11 | `SB.DAT` | 2,080 | `5c31:04C4` | 40 × 52: bus stops | 6 |
| 12 | `AT.DAT` | 3,328 | `5c31:8A18` | 52 × 64: vehicles | 5 |
| 13 | `AV.DAT` | 7,168 | work buffer, far ptr `DS:0E7E` | serialized game variables | 4 |
| 14 | `CI.DAT` | 149 | `DS:569C` | event countdown table (saves only) | 10 |
| 15 | `CE.DAT` | 149 | `DS:5732` | event countdown table (saves only) | 10 |
| 16 | `CJ.DAT` | 149 | `DS:5606` | event flag table (saves only) | 10 |

Files 1–12 and 14–16 are **raw memory images** of fixed-size buffers: no header, no version, no checksum, no
compression *(code; snapshot: at the Berlin start the in-memory `AP PB SB DB DR` equal the map files byte for byte,
`AS AT DC MA` differ only where 10 game hours changed them)*. Only `AV.DAT` is assembled field by field (section 4).
The far data segment `5c31` holds the buffers back to back: `SB 04C4 → PB 0CE4 → … DB 1D46 → DC 3D46 → DR 4946 → AP
794C → AS 7C08 → AT 8A18 → MR pointer 9718 → MA 971C → MB/MH pointers D71C/D720`.

## 2. Load and save procedure *(code)*

### 2.1 File I/O helpers

- `file_read_far` `2e4e:0128` (name, far buffer, size): opens the file in binary mode, reads **min(file length,
  size)** bytes in 16-byte units plus the remainder, closes it. A shorter file leaves the rest of the buffer
  untouched (stale memory); a longer file is truncated. Error code in `DS:0x4416` (Ghidra `7448:43D6`): reset to 0 at
  the start of every call; 3 = open failed, 6 = close failed, 2 = set by another handler (*guess*: DOS critical
  error).
- `file_write_far` `2e4e:026a`: creates/truncates the file and writes exactly `size` bytes; codes 3 (open), 4 (short
  write), 6 (close).

### 2.2 Reading a set: `4917:069e(slot, is_map)`

Fills the 16 path strings, then reads files 1–13 into their buffers; for a save (`is_map` = 0) also files 14–16. All
reads are attempted even if one fails, and the error code is reset by every read, so the caller only sees the result
of the **last** file (AV for a map, CJ for a save). A missing `MB.DAT` therefore goes unnoticed and the old buffer
content stays *(code, quirk)*.

### 2.3 Writing a set: `4917:0a60(slot, is_map)`

Same table; writes files 1–13 and stops at the first error; for a save then CI, CE, CJ without intermediate checks.
Only the save dialog calls it, always with `is_map` = 0 (the game cannot write maps).

### 2.4 Save dialog `4917:0890`

Stops CD music, shows the slot list, lets the player change the drive (event 1000) or pick slot 1…10 (events
1001…1010, slot = event − 1001 in `DS:0x0FCC`). Then: `av_serialize` `55c5:0000` fills the work buffer, the set is
written, and on success the slot is marked used (`DS:0x0E16 + 2·slot` = 1) and its list line redrawn; on error the
dialog stays open. Music is restored afterwards. Overwriting an existing slot needs no confirmation **(verified:
DOSBox, #225: slot 1 saved at 10:32, saved again at 11:15 with one click and no question; the list then showed
11:15)**.

### 2.5 Slot list `4917:0cf8(…, is_map)`

For n = 1…10 it reads only the **head of `AV.DAT`**: 56 bytes of `SAVnn\AV.DAT` (saves) or 18 bytes of
`MAPnn\AV.DAT` (maps) into `6a1a:74DC`. A slot counts as used when the read succeeded and **AV byte 0 ≠ 0**. A used
save line shows year (AV `0x06`), month (`0x08`), hour (`0x0C`), minute = AV `0x0E` / 5 (shown as 0 when > 59) and the
name (AV `0x20`).

### 2.6 Load / new game `4917:000c(…, is_map)`

1. The player picks a slot; then **events are reset** (`4d31:00aa`, section 10) for saves and maps alike; an unused
   slot is refused.
2. `4917:069e` reads the set. On error: `DS:0x0FA4` = 0 and back to the dialog.
   A save folder must contain all 16 files: a set without CE/CI/CJ (13 map files in a `SAVnn` slot) does not load and fails silently,
   because the last file's (CJ) error is the one reported. A remake `newgame` set (17 files incl. CE/CI/CJ + OPENA4.JSON) loads,
   the original tolerates the extra OPENA4.JSON (verified in DOSBox 2026-12-05: remake newgame set loads; a set without CE/CI/CJ
   does not load, silently). The remake therefore always writes CE/CI/CJ and the `SAV` marker for a save folder
   (`SaveSet::write` with `WriteKind::save_folder`; from a map the reset state of section 10, CJ bits 0..6 not known to the set).
   `openA4-cli save to-save <MAPnn> --out <SAVnn>` does this without a new game (the map's date and cash stay as stored; the
   loader treats a map and a save alike except steps 4 and 6, section 11).
3. `av_deserialize` `55c5:1604` (section 4.4), then `DS:0x9F88` = 0 and `1bba:0182` (rebuild the 256 city-block
   statistics from the map: derived data, not stored).
4. **Save:** if `DS:0x0EE4` ≠ 0 (DIP.DAT option SYMBOLLEISTE EIN: no sub-menus, ui.md 9) the window/menu state `DS:0x0EEE…0x0EF6`,
   `5c31:DE68/DE66/DDBA/DDB8` is zeroed.
   **New game from a map:** see section 11.
5. Both: `418d:00f6`; music track = season + 1; `DS:0x1B0A + 2·i` (36 u16, not stored in any file) is divided by a
   scenario divisor (scenario 2 or 3: 2; 4: 3; 5: 7; else 5); season palette; `DS:0x255A` = 0; leave the main loop
   (event 0xFE) so it restarts with the loaded state.
6. Tax due `6a1a:64CA`: if the month is not April or May it is set to 0; in April/May it is kept for a save and
   recomputed as liabilities − loans for a new game (see [`../economy.md`](../economy.md) section 8).

## 3. Memory and EMS *(code, snapshot)*

`MB`, `MR`, `MH` live in EMS (the far pointers point into the page frame; Berlin start: `E000`, `E400`, `EC00`, see
maps.md). All other buffers are conventional memory. `AV.DAT` passes through a shared work buffer (far pointer
`DS:0x0E7E`, in the snapshot `78E8:0000`) that many routines use as scratch; this matters for the unused AV bytes
(4.3).

## 4. AV.DAT: the serialized game variables

### 4.1 Serialization rules *(code, oracle)*

`av_serialize` `55c5:0000` writes the variables one by one (mostly u16, i32 as low word then high word) into the
7,168-byte work buffer; `av_deserialize` `55c5:1604` reads them back in the same order. Both routines were run in
Unicorn on the Berlin snapshot (serializer on the live state, deserializer on Berlin's `AV.DAT`) and every buffer
offset was attributed to its variable; save and load agree everywhere except where noted. Special encodings:

- **byte → u16:** some byte variables are stored as a sign-extended word; load takes the low byte.
- **byte pair → u16:** two byte arrays/variables share one word: low byte = first source (sign-extended, so a value
  ≥ 0x80 would borrow 1 from the high byte), high byte = second source. Load splits it back.
- **Unused bytes** (4.3) are skipped by both routines.

### 4.2 Offset table

`w` = u16/i16, `l` = i32, `[n]` = array. Meanings from [`../economy.md`](../economy.md),
[`../main-loop.md`](../main-loop.md), [`maps.md`](maps.md), `docs/re/labels.csv` or this work; "open" = variable
found, meaning not yet.

#### Header and clock

| AV | Type | Variable | Meaning |
|---|---|---|---|
| `0x0000` | w | `DS:0FA4` | scenario number 1…10 (set from the map slot at new game); **≠ 0 marks a used slot** |
| `0x0002` | w | `DS:0FA8` | vehicle round-robin index 0…51 |
| `0x0004` | w | `DS:28D1` (lo), `DS:28D4` (hi) | open; **load writes it to `6a1a:A128` instead**, which nothing reads (4.4) |
| `0x0006`–`0x0010` | w ×6 | `DS:0FAC/AE/B0/B2/B4/B6` | year, month, day, hour, sub-hour tick 0…311, weekday (0 = Monday) |
| `0x0012` | w (byte) | `5c31:DE84` | economy phase 0…5 |
| `0x0014` | w | `6a1a:61BE` | bit 0 = year-overflow flag; bits 1…15 = majority-holding flags of companies 0…15 (news 8); high byte enters the check value |
| `0x0016` | w | `5c31:D728` | outside holder of A-IV shares (takeover loss when above half, [`../city-and-market.md`](../city-and-market.md) 4.5); new game sets 0/2000/3000/2000/4000 for scenario 1/2/3/4/≥5 |
| `0x0018` | w | `6a1a:61BC` | majority-holding flags of companies 16…31; high byte enters the check value |
| `0x001A` | w | `6a1a:4814` | open |
| `0x001C`, `0x001E` | w | `DS:28D5`/`28D2`, `DS:28D3`/`28D0` (lo/hi) | open; load writes `6a1a:A12A`, `A12C` (unread) |
| `0x0020`–`0x0033` | 20 bytes | `DS:1648…165B` | map/company name, 16 characters space- or NUL-padded + 4 bytes (0 in all maps) |
| `0x0034` | w | `DS:0FA6` | per-map constant, never changed by the game; enters the check value and the CODES end code (economy.md 15) |
| `0x0036` | w | `DS:0FBC` | cash milestone level 0…5 |
| `0x0038` | w | `DS:0FBE` | second milestone level |
| `0x003A` | w | `DS:0FC0` | current palette bank 0…7 |
| `0x003C` | w | `DS:0FC2` | season 0…3 (load restarts the CD music when music is on) |
| `0x003E`–`0x0044` | w ×4 | `DS:0E94/96/98/9A` | map windows 0/1: top-left cell x, x, y, y |
| `0x0046` | w | — | **check value** (4.5); not read on load |
| `0x0048` | w | — | random 0…19 written on save; not read |
| `0x004A` | w | — | random 0…99; not read |
| `0x0050` | w | — | random 0…1999; not read |
| `0x0054`–`0x005A` | w ×4 | `DS:0ECA/CC/CE/D0` | zoom of windows 0/1 (1 or 2; **0 stops the game** with "R6003 integer divide by 0" at the first map draw: `map_camera_clamp` `1e19:025e` divides 32 by it; *verified in DOSBox 2026-12-05*, M9.13), then two open per-window words |
| `0x005C`, `0x005E` | w | `DS:0ED4/D6` | deepest visible level of windows 0/1 |
| `0x0060` | w | `6a1a:A278` | round-robin cell index of the hourly map scan |
| `0x0062` | w | `5c31:0326` | open |
| `0x0064`–`0x0072` | w ×8 | `DS:0EA4…0EB2` | window/view geometry (Berlin: 640, 352, 1, 0, 3, 1, 3, 1), open |
| `0x0074`–`0x007A` | w ×4 | `DS:0EB8…0EBE` | open |
| `0x007C`, `0x007E` | w | `DS:0EB4/B6` | open |
| `0x0082`–`0x008A` | w ×5 | `DS:0EEE…0EF6` | UI/menu state (zeroed on load when `0x0EE4` ≠ 0) |
| `0x008E`–`0x0096` | w ×5 | `DS:0EF8…0F00` | open (often 0xFFFF in maps) |
| `0x0098`–`0x009E` | w ×4 | `5c31:DE68/DE66/DDBA/DDB8` | UI state (zeroed with the above) |
| `0x00A0`–`0x00B2` | w ×10 | `5c31:1B1C/1B1E`, `6a1a:4B26/4B28`, `5c31:1B18`, `6a1a:4B24`, `5c31:1A6C/1A6A`, `6a1a:5F98`, `6a1a:A27A` | open |
| `0x00B4`–`0x00BE` | w ×6 | `DS:0FD0…0FDA` | `0FD2` = scheduled-date flag, `0FD4/D6/D8` = its year/month/day ("pause set"); `0FD0`, `0FDA` open |
| `0x00C8` | w | `DS:0FDC` | office tool group 0 MITTEL / 1 HOCH / 2 GROSS (ui.md 16.3) *(verified: COMO 0)* |
| `0x00CE`–`0x0105` | w (byte) ×28 | `DS:1002…101D` | 28 byte variables, open |
| `0x0106`–`0x0119` | w ×10 | `DS:1050…1063` | the variant each building tool 10…19 starts on (`DS:0x103C + 2k`, ui.md 16.3) *(verified: COMO 0, 0, 6, 2, 0, 0, 0, 2, 3, 0 – HOTEL on MOTEL 1, BÜROHAUS on row 4 in the original)*; the remake loads and saves them |
| `0x011A`–`0x0121` | w ×4 | `DS:107A…1081` | open |
| `0x0126` | w | `DS:1078` | open |
| `0x012E`–`0x0137` | w ×5 | `DS:1082…108B` | `1084` = vehicle-value flag (×0.6), rest open |
| `0x013C`–`0x0143` | w ×4 | `DS:108C…1093` | vehicle purchase dialog state (`108C` slot, `108E` list, `1090` model) |
| `0x0148`–`0x015F` | w ×12 | `DS:1094…10AB` | open |
| `0x0168`, `0x016A` | w | `DS:10AE/B0` | open |
| `0x0170`, `0x0172` | w | `DS:1144/46` | open |
| `0x0174` | w | `DS:15EC` | land valuation running flag |
| `0x0176` | l | `DS:15EE` | land valuation running sum |
| `0x017C`–`0x0184` | w ×5 | `DS:15F4…15FD` | Filialen window (ui.md 13): `15F4` category, `15F6` chosen row, `15F8` list (0 owned / 1 market), `15FA` site view; `15FC` subsidiary sales counter (sales limit, −3 monthly; city-and-market.md 3.5) *(code)* |
| `0x018C`–`0x0193` | w ×4 | `DS:1628…162F` | open |

#### Subsidiaries (512 objects) and a 64-entry table

| AV | Type | Variable | Meaning |
|---|---|---|---|
| `0x0194`–`0x0593` | w[512] | `6a1a:9364` | subsidiary i: counter of the running year (0 = free slot) |
| `0x0594`–`0x0993` | w[512] | `6a1a:9764` | subsidiary i: last year's counter |
| `0x0994`–`0x0D93` | 512 × (lo, hi) | `6a1a:5F9C` (lo), `6a1a:5D98` (hi) | subsidiary i: cell **y** (lo byte), cell **x** (hi byte); x of the first entries can hold message text bytes (ui.md 3, issue #160) |
| `0x0D94`–`0x0E13` | 64 × (lo, hi) | `6a1a:7AD6` (lo), `6a1a:7B16` (hi) | open (64 entries of two bytes) |

#### Statistics, stock market, bank

| AV | Type | Variable | Meaning |
|---|---|---|---|
| `0x0E14`–`0x0E3D` | w[21] | `DS:15FE` | number of subsidiaries per category (21 categories) |
| `0x0E3E`–`0x0E51` | w[10] | `DS:165E` | open |
| `0x0E52`–`0x0E75` | w[18] | `DS:1678` | city statistics: the population, then the 17 years before (shifted every 1 April, economy.md 7) |
| `0x0E7A`, `0x0E7C` | w | `DS:1674/76` | city statistics |
| `0x0E7E`–`0x0E99` | w[14] | `DS:169C` | open (`16A8` drives the second milestone level) |
| `0x0E9E`–`0x0EA3` | w[3] | `DS:16BA` | open |
| `0x0EA4`, `0x0EA6` | w | `DS:16C2/C4` | stock market trend state; `16C4` = reference economy index (load only; verified, see city-and-market.md) |
| `0x0EA8`–`0x124F` | 36 × 26 bytes | `DS:16CE + 0x1A·i` | stock record of company i (price at `+0`, second price at `+2`, rest open) |
| `0x1250`–`0x1297` | w[36] | `DS:1A76` | shares held of company i |
| `0x1298`, `0x129A` | w | `DS:1B54/56` | bank dialog: open, loan term |
| `0x129C`, `0x129E` | w | `DS:1B5C/5E` | bank: open, offered loan rate |
| `0x12A0`, `0x12A2` | w | `5c31:DDB4/B6` | day type (recomputed on load anyway), open |
| `0x12A4` | w | `6a1a:619C` | office-hours flag (recomputed on load) |
| `0x12A6` | w | `DS:1C00` | economy index 5…220 |
| `0x12AA`–`0x12C9` | w[16] | `DS:1BE0` | loan interest rate per loan slot (5 used) + open |
| `0x12CA`–`0x12D7` | w[7] | `DS:1C02…1C0E` | **HGV Super Project**: state, direction flag, level, picked point x/y, head cell x/y ([`../super-projects.md`](../super-projects.md) 2) |
| `0x12D8`–`0x12DF` | w[4] | `DS:1C12…1C18` | HGV cost lines 2–5 |
| `0x12E0`–`0x12ED` | w[7] | `DS:1C1A…1C26` | **Schwebebahn Super Project**: same seven words |
| `0x12EE`–`0x12F5` | w[4] | `DS:1C2A…1C30` | Schwebebahn cost lines 2–5 |
| `0x12F6`, `0x12F8` | w | `DS:1C10`, `DS:1C28` | cost line 1 (right of way) of HGV / Schwebebahn *(code; verified: DOSBox, Berlin map file vs. memory after a new game)* |
| `0x1314`–`0x1318` | w ×3 | `DS:1EAC/AE/B0` | open |
| `0x131A`, `0x131C` | w | `DS:1EA4`, `DS:0E0C` | open |
| `0x131E` | w | `6a1a:A28E` | Spielinfo diagram vehicle: the slot chosen in window 8 (0–29 trains, 30–49 buses; [`../ui.md`](../ui.md) 17.3) |

#### Accounts (all i32; see [`../economy.md`](../economy.md) section 3)

| AV | Variable | Meaning |
|---|---|---|
| `0x1324`–`0x13B3` | `DS:10B2`[36] | cash at the start of the period (3 periods × 12 ages) |
| `0x13B4` | `DS:1178` | **cash** |
| `0x13B8` | `DS:117C` | lowest cash since the last interest payment |
| `0x13BC`–`0x13CC` | `DS:1180…1190` | land, buildings, vehicles, subsidiaries, shares |
| `0x13D0`–`0x14BF` | 12 × 5 interleaved | for col = 0…11 at `0x13D0 + 0x14·col`: AKTIVA `1148+4·col`, expenses `1194+4·col`, VERBINDLICH `1384+4·col`, KAPITAL `13C4+4·col`, revenue `13FC+4·col` (col 11 = April: `0x14AC…0x14BC`) |
| `0x14C0`–`0x181F` | 36 × 6 interleaved | for k = 0…35 at `0x14C0 + 0x18·k`: expenses cat 0/1/2 (`11C4/1254/12E4 + 4k`), income cat 0/1/2 (`142C/14BC/154C + 4k`) |
| `0x1820`–`0x1828` | `DS:1374/78/7C` | fiscal-year expenses: construction, fees, loan interest |
| `0x182C` | `DS:13B4` | loans |
| `0x1830`, `0x1834` | `DS:13B8/BC` | income tax, wealth tax (running estimate) |
| `0x1838` | `6a1a:64CA` | tax due |
| `0x183C`, `0x1840` | `DS:13F4/F8` | Stammkapital, profit |
| `0x1844`–`0x1850` | `DS:15DC/E0/E4/E8` | sales gains, two unused sums, interest and dividends |
| `0x1854` | `DS:1ABE` | total shares held |
| `0x1858`–`0x18D7` | 16 × (`1B60+4k`, `1BA0+4k`) | loan slot k: amount, due date (year<<16 \| month<<8 \| day); slots 0…4 used |
| `0x18D8` | `DS:1380` | fiscal-year-to-date profit |

Remake: with `tweak.cash_64bit` the cash values (cash, lowest cash, the cash history, AKTIVA, KAPITAL, profit) can
exceed the i32 range; these fields then hold the clamp and the full values are in the sidecar (section 14).

#### Tail tables (u16 arrays)

| AV | Variable | | AV | Variable |
|---|---|---|---|---|
| `0x18DC`–`0x192B` | `6a1a:A0CE`[40] | | `0x198C`–`0x19B3` | `6a1a:6420`[20]: the port ship under way (transport.md 4.12) |
| `0x192C`–`0x195B` | `5c31:1AAC`[24]: airport plane 0 (transport.md 4.13) | | `0x19B4`–`0x1A17` | `6a1a:6466`[50]: the five ship records (transport.md 4.12) |
| `0x195C`–`0x198B` | `5c31:1A7C`[24]: airport plane 1 (transport.md 4.13) | | `0x1A18`–`0x1ADF` | `6a1a:7542`[100] |

### 4.3 Unused bytes *(code, data)*

Never written or read: `0x004C–004F, 0052–0053, 0080–0081, 008C–008D, 00C0–00C7, 00CA–00CD, 0122–0125, 0128–012D,
0138–013B, 0144–0147, 0160–0167, 016C–016F, 017A–017B, 0186–018B, 0E76–0E79, 0E9A–0E9D, 12A8–12A9, 12FA–1313,
1320–1323, 1AE0–1BFF` (288 bytes at the end). They keep whatever the shared work buffer held before; in the map files
they contain leftovers of other data (bitmap fragments, map bytes). A remake should write zeros and must ignore them
on load; byte comparisons against original saves must mask them.

### 4.4 What load does differently *(code, oracle)*

- AV `0x0004`, `0x001C`, `0x001E` are read into `6a1a:A128/A12A/A12C`, not back into `DS:28D0…28D5`; no code reads
  `A128…A12D`, so those six bytes are **not restored** by a load *(code, quirk; meaning of `28D0…28D5` open)*.
- `0x0046…0x0053` (check value and random words) are skipped.
- After the last field: window defaults (`DS:0E8A`, `0E8C` = 640; `0E9C…0EA2`, `0E8E`, `6a1a:61B0…61CE` = −1),
  counters/UI cleared (`DS:0E86/88, 0FC4, 0E02/04, 10AC, 1142, 15F2, 1646, 16B8, 1B52, 1B58, 1B5A, 1E84/86`).
- **Clock:** the sub-hour tick is set to 10,000 and `sim_clock_advance` is called once, so a loaded game starts at
  **the next full hour, tick 0** (day/month/year roll over as usual); the hourly jobs of that hour are not run, the
  office-hours flag is recomputed, then the day type `5c31:DDB4` *(oracle: Berlin's 05:247 became 06:00; **verified
  in DOSBox 2026-12-06** with the tick gate: 1 June 08:00 → 09:00 and 15 June 20:06 → 21:00, sub-tick 0, the hour's jobs
  not run; code `55c5:29d7…29de`)*.
- If music is on (`DS:0E08` ≠ 0) the music track is set to season + 1 right after the season field.

### 4.5 Check value *(code, data)*

On save, AV `0x0046` = (cash mod 10,000, C remainder) + signed high byte of `6a1a:61BC` + signed high byte of
`6a1a:61BE` + (year mod 10) + `DS:0FA6` + day, as i16. It matches 11 of the 12 shipped maps and the oracle save (Paris
is off by 10, probably edited after saving). No routine checks it; a remake writes it for compatibility and ignores it.

## 5. AT.DAT: vehicles (52 × 64 bytes) *(code, data)*

Slot n at `5c31:8A18 + 0x40·n`. **Slot use** *(code)*: 0…29 trains, 30…49 buses (`BUS 01…20`, bus dialog `3465:000e`),
50…51 monorails (*hypothesis*); route choices use AP for slots 0…29 and 50…51 and PB for 30…49 (section 7). Model ids:
0 = empty slot, 1…30 passenger trains, 31…32 monorails, 33…42 freight trains, 43…52 buses.

The full, corrected layout (flags, car positions with level/slope byte, direction history, load, schedule state) is
in [`../transport.md`](../transport.md) section 4.1; summary:

| Off | Type | Meaning |
|---|---|---|
| `0x00` | byte | flags: bit 0 on the map, bit 3 waiting outside the map, bit 4 toggled by every reversal, bit 5 freight portal mode |
| `0x01` | byte | model id (0 = empty) |
| `0x02`–`0x10` | 5 × 3 bytes | car 0…4: x, y, level byte (bits 0–3 level, bits 4–7 slope sub-step); car 0 = head |
| `0x11`–`0x16` | 6 bytes | direction history (d[0] = head's travel direction) |
| `0x17` | byte | number of cars (1…5; also the `vehicle_book_value` parameter) |
| `0x18` | byte | load (passengers / 10; material units for freight) |
| `0x19` | byte | stop countdown in turns |
| `0x1A`, `0x1B` | byte | x, y of the last stopping place (fare distance base) |
| `0x1C` | byte | state: 1 placed, 2 running, 3/4 stopping, 6 blocked |
| `0x1D`, `0x1E` | bytes | speed delay (from `DS:0x007A[model]`) and speed countdown |
| `0x1F`–`0x22` | 2 × u16 | today's income and cost counters (cleared at 0:00) |
| `0x23`, `0x24` | u16 | month mask: the vehicle does not run in month m when bit m−1 is set |
| `0x25`, `0x26` | bytes | open (`0x26` = 0xFF in Berlin) |
| `0x27`–`0x2B` | bytes | car sprite codes (sprite 0x140 + code) |
| `0x2C` | byte | current station index (AS for trains, SB for buses) |
| `0x2D` | byte | running-cost counter 0…9 (cost booked every 10 moves) |
| `0x2E`–`0x3F` | text | vehicle name, NUL-terminated (`TRAIN 1`, `BUS 01`) |

## 6. AS.DAT stations (60 × 60) and SB.DAT bus stops (40 × 52) *(code, data)*

Record i at `5c31:7C08 + 0x3C·i` (AS) / `5c31:04C4 + 0x34·i` (SB). A record is in use when byte 0 ≠ 0; deleting a
record shifts the following ones down (the table stays dense). Berlin has 33 stations and no bus stops.

| Off | AS | SB | Meaning |
|---|---|---|---|
| `0x00`, `0x01` | ✓ | ✓ | cell x, y |
| `0x02` | ✓ | ✓ | open (1 or 2 in maps) |
| `0x03` | ✓ | ✓ | kind: bits 4–6 size class (≥ 4 = large), low bits orientation (*guess*) |
| `0x04`–`0x0B` | ✓ | ✓ | byte counters rolled in `sim_daily` (passengers/freight per period, *guess*) |
| `0x10`–`0x1F` | ✓ | ✓ (*guess*) | name, 16 characters space- or NUL-padded |
| `0x21` | ✓ | ✓ | hour of the last arrival (written by vehicle_step) |
| `0x22` | ✓ | ✓ | open |
| `0x26`–`0x29` | ✓ | ✓ | schedule: 1 bit per vehicle = AM/PM half of the departure time |
| `0x2A`–`0x39` | ✓ (32 vehicles) | `0x2A`–`0x33` (20 buses) | schedule: 4 bits per vehicle (2 per byte, even index = low nibble): departure hour 0…11; 14 and 15 = special (no fixed time); `0xEE` = default in all maps |
| `0x3A`, `0x3B` | ✓ | — | u16 extension flags (bits 4–5 / 2–3 of the bytes add upkeep; bits 6/12 raise the building value) |

Departure time in 10-minute steps = (AM/PM bit × 12 + hour nibble) × 6, compared with hour × 6 + tick / 52
(`1f6e:11eb`, *code*; schedule semantics belong to M6).

## 7. AP.DAT (100 × 7) and PB.DAT (150 × 23): route choices at junctions *(code, data)*

Sorted-on-insert lists keyed by a 3-byte cell key (x, y, third byte; all map entries have 3, *guess*: level), ended by
the first record whose byte 0 is 0; search `1f6e:0c26` (AP) / `1f6e:0c92` (PB), insert appends, delete shifts down.

- **AP** record: key (3) + 4 bytes = 32 bits, **bit n = choice of vehicle slot n** at that junction (vehicle_step
  `4390:1630` reads bit `slot` for slots 0…29 and 50…51 when the car enters such a cell).
- **PB** record: key (3) + 20 bytes, **one byte per vehicle slot 30…49** (byte `3 + slot − 30`), of which a 2-bit field
  is selected by the direction of travel.
- Berlin: 2 AP and 45 PB entries, all choices 0. *(guess)*: AP = rail switches, PB = road crossings (buses).
- The PB setter `1f6e:0e74` reads the PB record but writes the packed byte into the **AP** table (record × 7) and
  packs four 2-bit fields per byte, unlike the reader: an original bug if it is reached (no direct caller found; the
  AP setters have none either, so the callers are probably indirect) *(code)*.

## 8. DC.DAT: reference counts of the catalogue *(code, data)*

3,072 bytes = **u16[512]** (one per cell type of `DB.DAT`) + **u16[1024]** (one per track entry of `DR.DAT`): how many
of the 16,384 cells use that entry. The catalogue is dynamic: changing a cell (`1f6e:00aa`, tracks `1f6e:037e`)
looks for an existing entry with the same sprite list, else takes a free one (count 0, entry 0 is never freed),
increments/decrements the counts and resets an entry to `0xFF` (first 12 levels) when its count drops to 0.
*(data: recomputed counts equal DC exactly in 8 of 12 maps; Göteborg, Como and Vancouver differ by a few counts in up
to 3 entries.)* A remake can recompute DC from MB/MR but must write the stored values to stay byte-compatible.
The 512 rows (511 usable, row 0 is the void row) are a hard limit of the format: a cell type has 9 bits (MB + MR bit
12); MR bit 13 would index past `DB` into `DC` (buffers back to back, section 1). The remake's optional way past it
is section 13.

## 9. MA.DAT: building growth per cell *(code, data)*

128 × 128 bytes, index **y × 128 + x** (same as `MB`). 0 = nothing. Otherwise bit 7 = growing/grown town building,
bits 4–6 = its target number of levels, bits 0–2 = levels built so far (raised by `152e:1c4a` up to 7), bit 3 =
protected (set when a subsidiary or player building occupies the cell, `5388:167a`, `152e:1cce`; cleared by
`152e:1ce6`, `1177:28da`). Town growth (`1bba:24ca`) starts a building with value (h + 8) × 16; `1bba:25a0` removes an
unprotected one. Typical map values `0x91`, `0xA2`, `0xB3` (complete buildings of 1…3 levels) *(data)*.

## 10. CE.DAT, CI.DAT, CJ.DAT: news/event tables (saves only) *(code)*

149 bytes each, one byte per event 1…149 of the event module `4d31`:

- `CI` (`DS:569C`) and `CE` (`DS:5732`): countdowns. `4d31:1318` (called from `sim_clock_advance`) decrements every
  non-zero entry; when a CI entry reaches 0 the event fires (`4d31:0852`); a CE entry calls `4d31:045e` while counting
  and `4d31:04c8` at 0.
- `CJ` (`DS:5606`): attribute byte per event; bits 0–6 are constant data from the EXE, **bit 7 = event active/used**
  (cleared at new game, cleared by the countdown table below).
- `events_reset` `4d31:00aa` runs at the start of **every** load (save or map), before the files are read: CE and CI
  = 0, bit 7 of every CJ entry = 0, then the state listed below. For a save the three files then overwrite CE/CI/CJ;
  a map has no such files, so they stay reset. CJ's bits 0–6 come from the EXE's initial data; a save stores a full
  copy of them.
- **Not saved, reset on every load** *(code: neither the serializer nor the file table covers them)*: the 63 × 3-byte
  table at `DS:5421` (low 6 bits = countdown, cleared; top 2 bits kept), the counters `6a1a:4B46…4B48` = 0, and the
  event flags `DS:253D…2540`, `DS:2542` (u16), `DS:2544…2559` = 0 (e.g. bank closed `253F`, loan surcharge `2547`).
  So a bank closure or surcharge from a news event **ends when the game is saved and loaded** *(code, quirk; this
  corrects the remark "saved with the game" in economy.md 13.2)*. The same routine sets `5c31:DE84` = 1 and
  `DS:16CE` = 500, which the AV of a save then overwrites.
- The remake (2026-12-05) does the same: a load clears the news memory and copies the three files byte for byte into
  CI/CE/CJ (byte k = event k + 1, CJ with its bits 0–6), the transport model's mirror of news 3 follows CJ[3] bit 7 and
  CE[3]; a save writes the three tables from the running game. *Verified:* a remake save round-trips the three files
  byte-identically, and the original's loader (oracle) puts the files' bytes unchanged into `DS:569C`/`5732`/`5606` while
  clearing the pool cooldowns, the group counters and the flags.

## 11. Map at its start vs. a save *(code, data)*

A map folder is a save made by the designers (no CE/CI/CJ). Starting a new game from `MAPnn` (`4917:000c`, map branch)
after the normal load and `1bba:0182` (the full step list with the RNG consumers is [`../economy.md`](../economy.md)
12; *verified 2026-12-05 by replaying the branch in the oracle*):

- events reset as for every load (section 10), **before** the files are read, so the map's AV overwrites what it
  sets: the economy phase `5c31:DE84` and the first stock price `DS:16CE` keep the **map's values** (Como 1 and
  2,000, Berlin 1 and 493), not 1 and 500; for a map only CE/CI/CJ stay reset (it has no such files);
- money: cash = 12,500,000 units; Stammkapital, profit, loans and the 5 loan amounts ÷ 4; sales gains = 0;
- the subsidiary market list `5388:1002` (random draws only, city-and-market.md 3.5);
- date = 1 April, year 1, 0:00 (hour, tick, `DS:15FC` = 0); **the weekday is not reset** — it stays the map's AV
  value (offset `0x0010`; Como Friday, Berlin Tuesday); stock prices `2696:0040`; asset valuation `408a:0b64`; one
  `sim_daily` with `DS:255A` = 1; then `6a1a:61BE`, `6a1a:61BC`, `DS:0FBC`, tick = 0;
- scenario number `DS:0FA4` = nn (1…10); per scenario `5c31:D728` (see 4.2) and the A-IV share count `DS:1A76`
  (6,000 / 5,500 / 5,000 / 4,500 / 4,000 / 3,000 / 2,500 / 2,500 / 1,000 / 500 for scenarios 1…10) — set **after**
  the valuation and the daily run, which therefore still see the map's holding;
- one weekly volume step (`518d:00f6`, may already move `D728`) and the volumes ÷ the scenario divisor (as in 2.6);
- tax due = liabilities − loans (April), replacing the amount the daily run fixed from the stored column.

So the stored date (not the weekday), cash, AV byte 0, `D728` and the A-IV share count of a map are overwritten,
while everything else (layers, catalogue, stations, vehicles, junctions, stock records incl. the A-IV price, economy
phase, statistics, window positions) starts as stored. A
save of the same game additionally contains the then-current values of all AV fields and the CE/CI/CJ tables; the
loader treats both identically except for steps 4 and 6 of section 2.6.

## 12. Notes for the remake (ADR 0006)

- Writing byte-compatible saves needs: the raw buffers 1–12 and 14–16 as kept in memory; AV assembled per 4.2 with the
  byte/pair encodings; the check value (4.5); any values for the three random words; zeros in the unused ranges.
- Loading original saves: apply 4.4 (six bytes not restored, clock to the next full hour, UI resets) only in vanilla
  mode if bit-exact behaviour after a load is wanted; derived data (city blocks, DC if desired) is recomputed.
- The state the original does not save (section 10, `DS:1B0A`, the RNG state `DS:60B8`) belongs in the sidecar
  (`rng.state`, `rng.actions` and the nominal clock's game ticks `rng.ticks`, [`../rng.md`](../rng.md)).

## 13. Remake-only catalogue extension (M9.16, unlimited catalogue)

*Remake format, not the original's; layout decided by Claude 2026-12-05, pending owner review (map-editor.md E7 notes).* With the rule option `tweak.unlimited_catalogue` (off by default; map-editor.md
E7) the cell catalogue may grow beyond 511 stacks. A map or save that **needs** more is written as follows
(`src/save/catalogue_ext.hpp`); a map whose stacks fit 511 rows is compacted into them first and written as plain
original files, so the option alone never changes a byte:

- **MB, MR, DB, DC, AV keep their sizes.** MB + MR bit 12 hold bits 0–8 of the cell type, MR bit 13 stays clear,
  `DB.DAT` holds rows 0–511, `DC.DAT` the recount of those rows and of DR (the counts of an extended map are derived
  data: recounted on load and on save; E7's "keep matching stored counts" does not apply).
- **OPENA4.JSON** gets `"remake_only": true` and the object `"catalogue"`: `format` (1), `rows` (DB rows incl. the
  512 of DB.DAT), `scenario` (the real AV word 0), `db` (the rows 512…rows−1 as 32 hex digits each, level 0 first)
  and `mx` (128 strings of 256 hex digits: per cell of row y, x = 0…127, the cell type >> 9). Cell type = MB + (MR
  bit 12 << 8) + (mx << 9); every type must be below `rows`.
- **AV.DAT word 0 (scenario number) is written as 0.** The original's slot list (2.5) then shows the slot as empty and
  refuses to load it, instead of reading the cells' low 9 bits as wrong stacks. The remake restores the number from
  the sidecar when it reads the set (and shows the slot as used in its own lists).
- **Refusals:** the remake in vanilla mode refuses such a set with a message naming the option (a save carries the
  option in its `options`, so it loads with it); the editor's MAPnn and scenario-save exports, mod packages and the
  DOSBox copy refuse it; the validator reports `R-UNLIMITED-CATALOGUE` (info in the editor, an error for a folder).
  `openA4-cli sim run` reads only the original's format and refuses it too.
- The 2142:135e "catalogue nearly full" refusals of the building and station tools are off while the option is on.
  DR (track entries, 1,023) keeps its limit.

## 14. Remake 64-bit money (issue #152, `tweak.cash_64bit`)

*Remake format, not the original's; layout decided by Claude 2026-12-07.* With the rule option `tweak.cash_64bit`
([`../economy.md`](../economy.md) 11) cash and the values that hold it are 64-bit. AV.DAT keeps its size and layout:

- **AV.DAT** holds each of these values **clamped to the i32 range**: at most `0x7FFFFFFF` (2,147,483,647 units,
  bytes `FF FF FF 7F`), never `FF FF FF FF` (that would read as −1 in the signed field), at least `0x80000000`. The
  original and every AV reader see the highest representable amount and a valid file.
- **OPENA4.JSON** gets the top-level object `"money64"` whenever at least one of the values leaves the i32 range (it
  is removed again when all fit): `cash`, `min_cash` (numbers), `cash_hist` (3 arrays of 12: day, month, fiscal year
  periods, age 0 first), `aktiva` and `capital` (12 numbers each, fiscal column 0 = March … 11 = April) and `profit`
  (number), all in units of 10 DM, plain JSON integers.
- **Reading:** after AV.DAT is decoded, each sidecar value is taken only where AV.DAT holds exactly its clamp. A field
  the original game (or a tool) changed since keeps the AV value, so a stale sidecar never overrides newer data. Values
  are bounded (cash and `min_cash` to ±999,999,999,999,999 units, the others to twice that); entries of the wrong kind
  or shape are skipped with a message.
- The save also carries `tweak.cash_64bit` in its `options`, so the remake in Classic refuses it like every save with
  remake rules (#87). Loaded by the original, the clamped cash (above the win threshold) ends the game as won at its
  next check.

## 14a. Remake per-stop freight settings (issue #200, `tweak.freight_stop_control`)

*Remake format; layout decided by Claude 2026-12-07.* The per-stop freight settings of [`../transport.md`](../transport.md)
4.6a have no place in AT/AS. OPENA4.JSON gets the top-level object `"freight_stops"` while any train has a setting
or a pick-up place (removed again when none has):

```json
"freight_stops": {"stops": [[0, 3, 2], [4, 1, 3]], "origins": [[0, 51, 40]]}
```

- `stops`: `[train slot 0…29, AS record 0…59, bits]` for every non-default setting; bit 0 = no loading, bit 1 = no
  unloading.
- `origins`: `[train slot, x, y]` (map cell 0…127) where the train's present load was picked up.
- Reading replaces the settings; entries out of range or of the wrong shape are skipped with a message. The object is
  kept (and still read) while the switch is off; the switch itself is in `options`.

## 14b. Remake message log (issue #262, Modern only)

*Remake format; layout decided by Claude 2026-12-08.* AV.DAT and the other 12 files have no place for the messages of
the game. OPENA4.JSON gets the top-level array `"message_log"` while the log holds entries (removed again when empty;
Classic never writes it): the last 500 entries, oldest first.

```json
"message_log": [{"date": "001-04-12 08", "kind": "bank", "speaker": "BANKIER:", "text": "WIR DRUECKEN DEN ZINS ...",
                 "at": [40, 52, 3]}]
```

- `date`: `YYY-MM-DD HH` (year 0…999, month, day, hour), the game clock when the message came.
- `kind`: `news`, `advisor`, `bank`, `stock` or `construction` (the log window's filters, `ui.md` 17.8).
- `speaker`, `text`: the box's title and its lines joined by one space, in the game's encoding at the time of the message
  (German or English as the menu language was then); at most 240 bytes of text.
- `news` (optional, #313): the news event id 1…149 behind a news entry (the detail; picture-only events are named by `news_title`). Entries from before #313 with the text "ZEITUNGSBILD n" / "NEWSPAPER PICTURE n" get that name and id on load.
- `at` (optional): `[x, y, level]`, the map cell and level of a construction refusal (the jump target; x 0…127).
- Reading replaces the log; an entry with a missing field, an unknown kind or a bad date is skipped with a warning, a
  bad `at` only loses the place. A save without the key (older release, Classic, original game) loads with an empty log.
  The log is not part of the game state: it does not mark the save remake-only and does not enter any hash.

## 14c. Remake vehicle ledgers and monthly history (issue #264, Modern only)

*Remake format; layout decided by Claude 2026-12-08.* The original keeps no profit per vehicle and only short histories,
so the vehicle list and the history graphs ([`../ui.md`](../ui.md) 17.9) have their own books. OPENA4.JSON gets the
top-level object `"history"` once the Modern run has recorded anything (a Classic game never writes it):

```json
"history": {"version": 1,
            "samples": [[1, 4, 12500000, 0, 4210, 500], ...],
            "vehicles": [[3, 18, 1, 6, 8500, 1200, 0, 0, 91000, 200], ...]}
```

- `samples`: one `[game year 1..999, month 1..12, cash, retained profit (GameState::profit), population
  (population_history[0]), own share price (share_price[0])]` per game month, taken on the first tick of the month (money
  in units of 10 DM, 64-bit like the state). At most 12,000 samples.
- `vehicles`: one `[slot 0..51, model 1..54, born year, born month, income this fiscal year, running cost this fiscal
  year, income last year, cost last year, load sum, load samples]` per vehicle in use. The money columns come from the
  vehicle's day counters `income_today` / `cost_today` (AT +0x1F / +0x21, reset at midnight): every tick the growth since
  the last look is added, a new day starts from zero, and on 1 April "this year" becomes "last year". The load columns
  accumulate the per-mille load factor (`load` against capacity x cars x 2 / 10, transport.md 4.6) over every tick the
  vehicle is on the map and under way; freight vehicles and capacity-less models are not counted. A slot whose model
  changes or becomes empty loses its record.
- **Never changes the game:** `Insights::observe` takes the state and the network by const reference, draws no random
  number and writes nothing back; the original-format files of a Modern and a Classic run are identical
  (`tests/app/insights_test.cpp`). Without the record (a save from the original or an older release) the books start empty
  at the next tick; a vehicle bought before then shows its age from that moment.
- Reading keeps what is valid and skips malformed rows with a warning; a value that is not an object is ignored. The
  object is read in every mode but kept up to date only in a Modern run.

## 14d. Remake ports, airports and buses beyond the original's count (issues #363, #377: `tweak.more_ports` / `more_airports` / `more_buses`)

*Remake format; layout decided by Claude 2026-12-08.* The original has five ship records (AV `0x19B4`) and two plane
records (AV `0x192C`), its port count `DS:0x16A2` (AV `0x0E84`) and its airport flag `DS:0x16A0` (AV `0x0E82`)
([`../transport.md`](../transport.md) 3.8.5j, 4.12, 4.13). With the two rules on, a game may hold more; AV.DAT then keeps
what the original understands and OPENA4.JSON the rest in the top-level object `"count_limits"` (written only while a
table is larger than the original's or the ship under way is a later record):

```json
"count_limits": {"ships": [[1, 70, 64, 5, 71, 63, 3, -1, 2, 1], ...],
                 "ship_current": 6,
                 "planes": [[1, 7, 4, 0, 40, 50, 6, 40, 50, 6, 40, 50, 3, 20, 143, 15, 5, 42, 46, 30, 64, 0, 0, 0], ...]}
```

- `ships`: records 5, 6, … as `[in use, dock x, dock y, shore direction, entry x, entry y, course, edge x, edge y,
  cargo flag]` (the AV order of a record, i16 each). AV `0x0E84` holds the real port count (a u16: the original refuses
  a new port while it is 5 or more).
- `ship_current`: the record of the ship under way when it is 5 or more; AV `0x19AC` then holds 4.
- `planes`: records 2, 3, … (two per airport after the first) with the 24 words of a plane record in AV order. AV
  `0x0E82` stays 1; the load counts the airports as 1 + the further pairs.
- **Stale parts** (the original played the save since): the ship records are taken only while AV.DAT counts more than
  five ports, `ship_current` only while AV.DAT says 4, the planes only while the airport flag is set. Malformed records
  are skipped with a warning; at most 1,000 ship and 512 plane records.
- Such a game is remake-only (`"remake_extras": ["more_ports"]` / `["more_airports"]`); the replay state hash includes
  the object. Tests: `tests/save/count_limits_test.cpp`.

**Buses 21..30** (issue #377, `tweak.more_buses`; layout decided by Claude 2026-12-08). AT.DAT keeps the original's 52
records (slots 0..51: buses 1..20 in 30..49); buses 21..30 use the remake-only slots 52..61 and their per-bus fields,
for which SB (TURN / PM bits, departure nibbles: room for 20 buses) and PB (one field byte per bus) have no place, live
in the transport model's `ExtraBuses` ([`../transport.md`](../transport.md) 3.8.5j). OPENA4.JSON keeps them in the
top-level object `"extra_buses"`, written by `SaveSet::write_network` only while a bus 21..30 is bought or one of their
fields differs from a fresh record:

```json
"extra_buses": {"vehicles": [[52, [0, 45, 33, 20, 3, ...64 bytes of the AT record]], ...],
                "stops": [[3, 52, 1, 0, 9], ...],
                "junctions": [[0, 61, 8], ...],
                "diagram_vehicle": 57}
```

- `vehicles`: `[slot 52..61, [64 bytes]]`, the record in AT layout; only bus models (43..52) are taken.
- `stops`: `[SB record, slot, TURN 0/1, PM 0/1, nibble 0..15]` for the fields that differ from a fresh stop (TURN 0, PM
  0, nibble 14 = one hour, like the `0xEE` bytes of `1f6e:1802`).
- `junctions`: `[PB record, slot, field byte]` for the non-zero field bytes (the 2-bit fields of 3.5).
- `diagram_vehicle` (optional): the bus 21..30 (slot 52..61) picked in the Spielinfo timetable (#383); the original's
  AV word `0x131E` cannot name it and keeps the last original vehicle. Absent = none; a value outside 52..61 is skipped
  with a warning.
- **Stale parts**: a stop entry is taken only for an SB record in use, a junction entry only for a PB record in use
  (the original may have removed stops or junctions since; it moves the later records down, which the remake cannot
  follow, so a save the original changed may show buses 21..30 with shifted timetables). Malformed entries are skipped
  with a warning.
- The original sees 20 buses and a consistent AT / SB / PB (vehicles are AT records, not map pieces). Such a game is
  remake-only (`"remake_extras": ["more_buses"]`); the replay state hash includes the object. **Do not edit such a
  save with the original**: when it builds or deletes stops or junctions it moves the later SB / PB records down and
  cannot move the timetables and junction choices of buses 21..30 along, so after that they can point to the wrong
  stops (they are matched by record number only). The map editor's scenario save export (`SAVnn`) with buses 21..30
  writes `"options": {"tweak.more_buses": true}` and the remake-only marker itself, and a load turns the rule on when
  the sidecar holds extra bus records but the options lack it (issue #390), so a re-save keeps the buses. Tests:
  `tests/save/extra_buses_test.cpp`.

## 15. Remake piece layer of freely placed buildings (issue #195, `tweak.free_building_placement`)

*Remake format, not the original's; layout decided by Claude 2026-12-07.* With the Modern rule option
`tweak.free_building_placement` ([`../transport.md`](../transport.md) 3.8.5a′) a class-0 building may stand off the
original's grid; the piece each of its cells shows is then kept in a per-cell layer the original's files have no place
for (`src/save/catalogue_ext.hpp`, `oa4/core/piece_layer.hpp`):

- **The layer files are unchanged:** every cell of such a building holds the building's id as always (MB, MR, DB, DC,
  MA).
- **AV.DAT word 0 (scenario number) is written as 0**, as for the catalogue extension (13): the original lists the slot
  as empty and never loads a save whose buildings it would draw with shifted pieces. The real number goes into
  `"piece_layer"` as `scenario`; the remake restores it when it reads the set and lists the slot as used
  (`save::hidden_scenario`). Without an off-grid building the key is absent and AV.DAT keeps its number.
- **OPENA4.JSON** gets the top-level object `"piece_layer"`: `format` (1), `scenario` (see above) and `cells`, one
  array `[x, y, level, su, sv]` per cell with an entry, in row order (x, y map cell 0…127, level 0…15 the building's level, su / sv 0…15 the
  anchor's shift along u / v, not both 0). It is written whenever at least one entry exists and removed when none is
  left. The same write adds `"free_building_placement"` to `"remake_extras"` (kept afterwards, like the other extras)
  and sets `"remake_only": true`, so the remake in Classic refuses the save (#87).
- **Reading:** after the layer files and the catalogue extension (13). A newer `format` or none refuses the load with
  the reason; a cell that is malformed, out of range or whose map cell does not hold a multi-cell building id
  (0xA8…0xBF) on its level is skipped with a message (a stale entry never moves the pieces of another building). A set
  without the key has an empty layer: the original's rule.
- The map editor's undo image carries the layer as an extra slot (16,384 little-endian words, empty without entries).
- The remake loads such a save in Modern (its `options` carry the switch); in Classic it refuses it (#87). Should the
  scenario word be restored by hand, the original would show the buildings with shifted pieces and pay their
  subsidiaries nothing (its position rule).

## 16. Remake save places: more slots, autosave, quick save, names and thumbnails (issues #260, #263)

*Remake layout, not the original's; decided by Claude 2026-12-08. Modern only: Classic writes `SAV01`..`SAV10` in place
like the original and nothing else.* Everything lives in the saves folder next to the original's slots; the original
(or a DOSBox install) only ever reads `SAV01`..`SAV10`, so the other folders are invisible to it and the first ten stay
fully compatible:

| Folder | Content | Written by |
|---|---|---|
| `SAV01`..`SAV10` | the original's slots (complete save folder + `OPENA4.JSON`) | the player |
| `SAV11`..`SAV40` | more player slots, same format (`kModernSaveSlots`), shown by the Modern lists only; the save list shows 10 at first and 5 more whenever fewer than 5 shown slots are free (a used slot is never hidden, #367) | the player |
| `AUTO01`..`AUTO03` | the autosave rotation (`kAutosaveSlots`) | the autosave |
| `QUICK` | the quick save | F5 |

Autosaves and the quick save have **their own folders**, so they can never overwrite a player's slot. Two files that
the original never reads are added to every save a Modern game writes:

- **`SLOT.JSON`**: `version` (1), `label` (the player's name, game encoding, at most 17 characters, "" = none),
  `map_name` (`AV.DAT` name field), `company_value` (equity of the fiscal column, units of 10 DM, as Spielinfo shows it),
  `saved_at` (UTC, ISO 8601), `sequence` (autosave counter). A save without the file (the original's, or an older one)
  lists with the map name and the equity read from `AV.DAT`.
- **`THUMB.PNG`**: 64 x 60 true-colour PNG of the map: every second cell of every second row from row 6 on, coloured
  like the satellite map (`SatelliteMap::cell_colour`) in the screen's palette at the time. Cosmetic: a save without it
  is complete; a failed thumbnail is only logged.

**Load list** (#334): Spiel laden shows only used slots, one kind at a time: the drive box switches C: (player slots), A: (autosaves,
newest `sequence` first) and Q: / S: (QUICK) (#372); rows are `name  YYYY-MM-DD hh:mm:ss` (`saved_at` in local time, no
company value), Spiel sichern uses the same rows and the 10-then-grow list of #367 and never shows the autosaves or QUICK. Classic lists the original's ten slots only. Details: ui.md 5.4.

**Autosave** (Optionen AUTOSAVE, `"autosave"` in openA4.json): AUS (default), MONATLICH (when a new game month starts)
or QUARTAL (when January, April, July or October starts), checked after each simulation tick that changes the month.
The target is the first empty `AUTOnn`, else the one with the lowest `sequence`; the new one gets the highest + 1. It does
not mark the running game as saved (the quit question stays). **Quick save / quick load** F5 / F9 (actions `quick_save`
/ `quick_load` of the key table, rebindable): F5 writes `QUICK` (and counts as a save); F9 loads it, after a question
when the running game changed since its last save (the answer loads at the start of the next frame), or says so when
there is no quick save.

**Atomic write** (every Modern save): the files go to `<folder>.new`, `SLOT.JSON` and `THUMB.PNG` are added, then the
old folder is renamed to `<folder>.old`, `.new` to `<folder>` and `.old` removed (`write_slot_atomic`). A failure before
the swap removes `.new` and keeps the old save; one between the two renames is repaired by `recover_slot` (puts `.old`
back), which runs before every write and load of that slot. Everything is logged (module `app`: path, reason). Save
files of a failed write are never half there: either the old or the new folder is complete.

## Open questions

All items below are still open (2026-12-07 cleanup, #229); the save-overwrite question is in #225, the rest in #243.

- Meaning of the many "open" AV variables (most belong to M6/M7), of `DS:28D0…28D5`, and of the AT/AS/SB bytes
  marked open; the vehicle slot classes (30…49 = buses, 50…51 = monorails is a guess from the code).
- Third byte of the AP/PB key and of the vehicle car positions (level?).
- Closed 2026-12-08 (#225): the save dialog never asks before overwriting (section on saving above).
- `DS:1B0A[36]` (not saved, divided on every load) and the AV byte 0 = 0 case for maps with a stale scenario number.

## Requested in-game checks (DOSBox)

Checks 3 and 5 verified and 2 in part on 2026-12-08 (headless DOSBox, Berlin, vanilla EXE, #243); 1 only in its clock part;
details after the list. Related and done: a save from 1 June 08:00 skips the tax on load, and a load starts at the next full hour without its jobs (economy.md 8, verified 2026-12-06).

1. Save at e.g. 05:30, load: the clock should show 06:00 and that hour's jobs (e.g. 10:00 market event) should not
   run. **Clock part verified (DOSBox, #243):** a save of 19 April 11:15 loaded at 12:00 (hour word 12, clock
   0 PM); whether that hour's jobs run was not checked.
2. Save twice with one change each (buy one bus; build one bus stop; set one switch for one train) and diff the files:
   confirms AT slot range, SB layout, AP/PB bits.
3. Trigger a news event that closes the bank (`DS:253F`), save, load: the bank should be open again (flag reset).
4. Edit cash in a save with the save editor: the game should load it without complaint (check value unused).
   **Verified (DOSBox, #243):** `a4save.py cash SAV01 --set 777777770` and Spiel laden: no message, cash
   `DS:0x1178` = 77,777,777 units.
5. Delete `MB.DAT` from a save slot and load: the old map layer should stay (error only reported for the last file).

**Results 2026-12-08** (headless DOSBox, Berlin, vanilla EXE):

- *Check 2, partial.* Two saves of the same, paused state (menu open, nothing changed in between) differ in exactly four
  bytes of `AV.DAT`: the random words `0x0048`, `0x004A` and `0x0050` (low/high), all other 15 files byte-identical. So a
  diff between saves with one player action shows only that action plus those random words **(verified)**. The
  per-action diffs (bus, bus stop, switch) were not made.
- *Check 3 verified.* With `DS:0x253F` poked to 1 the flag stayed 1 for 6+ seconds of free running; after loading a save it
  read 0 **(verified)**. It also read 0 once after only a save and the opening of the load dialog (no load yet); the cause
  of that early clear was not isolated, so "load resets it" is confirmed but not "only load".
- *Check 5 verified.* A slot without `MB.DAT` (deleted from a copy) loads with no message, the clock continues and the map
  looks unchanged **(verified)**; the layer content itself was not compared byte by byte.
- The load dialog lists slots by `AV.DAT` (`PL 1 17 APR J 001 20:00`), rows 18-19 px apart; the save dialog opens lower than
  the load dialog (first row y 115 vs 100).
