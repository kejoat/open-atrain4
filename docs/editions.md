# Edition comparison (M1.7)

Static comparison of eight editions of the game, done 2026-12-04 (file lists, maps, texts, EXE headers, function-level
comparison of the game EXE). Facts only: no game content, no decompiler output (ADR 0009). Reference edition is the
German CD (ADR 0011). Nothing here was verified in the running game: everything about *meaning* is a hypothesis
unless stated.

## Edition ids

| Id | Edition | Game EXE `_.EXE` | Size | sha256 |
|---|---|---|---|---|
| `de-cd` | German CD *A IV Network$* (reference) | `HD\_.EXE` | 463,185 | `1348329386524602ac2cec1674147d779dcaccf302ac3d82326a8b3b3f8f1ccd` |
| `us-cd-ceo` | US CD *C.E.O.* | `HD\_.EXE` | 463,009 | `3e4e4940a8de484980ac1d9563ebf0eef4d5e1752065ae32735a4f6d896aacdb` |
| `us-ceo-netplay` | US *C.E.O.* installed, with `NETPLAY.EXE` | `_.EXE` | 463,009 | `b23029eafa9af1f88a773871a10ddf67b59d4f09c5a80d23f420f796a70b3a62` |
| `fr-cd` | French CD *L'art supreme c'est le business* | `HD\_.EXE` | 462,023 | `a90877239e821864256cd589e2f6e99130ee4d47ef705c870753e23296fbca25` |
| `en-floppy-a` | English floppy release, build A (no version text) | `_.exe` | 455,937 | `2847dbfca9167ff27339bf242008693651e92b28ee30d578a18c47caff314ea4` |
| `en-floppy-v1122` | English floppy v1.122 (`VER` "ENG/1.122") | `_.EXE` | 455,937 | `ea9e941b34c337b1090dfc01a46c5a60370501ca2a36b99940ca1b5caceb7e14` |
| `de-floppy-v106` | German floppy v1.06 (`VER` "ALL/1.06") | `_.EXE` (in `DEXENP.PAK`) | 456,779 | `ca1d35a41695c19cf2da834bd3782a390dda1da128397f08d5692f4659c50658` |
| `ko-a4` | Korean *A-Train IV* (1994) | `A4K.EXE` | 564,374 | `a9f69d3221a0fae8d5119d959801b4f8acbaddd2ac55871a80692bea5148a7ce` |

`ko-a4` is a different engine lineage (research aid only, ADR 0011). On the CDs the game files are in `HD\` (the
folder the installer copies), the maps in `MAP01..MAP10\` at the CD root, plus videos (`*.MUX`, `*.AVI`), the
installer and demos. On the floppies the game folder is flat with `map01..map05`.

All six `_.EXE` builds of the DOS game are MS C 16-bit real-mode MZ executables with the same structure
(header 23,552 or 24,064 bytes, max-alloc 0xFFFF, no overlay, no tail). The relocation count grows with the code size
(5,770 floppy, 5,856 FR, 5,883 DE, 5,891 US). Entry points and initial stacks differ only by the shifted segment layout.

### German floppy v1.06 (issue #302)

The floppy disks (English v1.122 and German v1.06) hold the game in `*.PAK` archives, PKZIP "implode" streams in an
own container ([spec/formats/pak.md](spec/formats/pak.md)); OpenA4 unpacks them itself. Unpacked, `de-floppy-v106`
is the English floppy's file set (552 files, the same names) in German:

- 365 files are byte-identical to `en-floppy-v1122` (graphics, sounds, fonts, tables, music); 187 differ: `_.EXE`,
  `A4.FMT`, `DIALF/DIALH.TXT`, `PNAME.TXT`, `BRAND.DAT`, `PLTJ.COL`, `CLEARDRV.EXE`, `FINFO15.VOC`, `PHRASE1..4.VOC`,
  the menu pictures, `JOURNAL0/1`, `PAGE*`, about 140 `TITRE*.256` headlines (the `PHOTO*.256` pictures are equal) and
  31 map files.
- Against `de-cd` 195 files are equal, among them the German menu pictures; the dialogue files differ in 2 of 211
  lines only. `A4.FMT` and `PLTJ.COL` differ, the floppy-only files (AdLib music, news pictures, `JOURNAL`, `PAGE`,
  `TITRE`, `PHOTO`) are added, the CD's speech, videos and launcher are missing.
- `VER`: "ALL/1.06, LAST MODIF: DEXENP". The installer is the same as v1.122 (`DINSTALL.EXE`, `UNPAK.EXE`,
  `WINSTALL.EXE` byte-identical), with German texts in its batch files.

## Files

Counted over the game set (CD: `HD\` + `MAP*\`; floppy/netplay: the game folder + maps), save slots excluded.

| Edition | Files total | Game files | Voice `*.CD` | `*.256` pictures |
|---|---|---|---|---|
| `de-cd` | 1,027 | 563 | 208 | 156 |
| `us-cd-ceo` | 1,016 | 566 | 214 | 156 |
| `us-ceo-netplay` | 594 | 594 | 215 | 158 |
| `fr-cd` | 1,274 | 787 | 432 | 156 |
| `en-floppy-a` | 561 | 561 | 0 | 422 |
| `en-floppy-v1122` | 556 | 556 | 0 | 422 |
| `de-floppy-v106` | 564 (552 unpacked + 12 installer files) | 552 | 0 | 422 |

Overlap (identical sha256): `us-cd-ceo` and `us-ceo-netplay` share 564 files; the floppies share 551 of ~560;
CD vs CD share about 290..330 files (mostly graphics, sound effects, fonts, `.DAT` tables, map files); CD vs floppy
about 183..187.

Differences by group:

- **Voice:** the CDs carry speech as Creative Voice files `1%02i%i.CD`, language specific (all three CD languages have
  different files). `fr-cd` has two sets (name prefixes 1/2 and 3/4: 159 + 57 files each), matching the
  female/male dialogue variants below; `de-cd` and `us-cd-ceo` have one set. The floppies have no speech but
  `PHRASE1..4.VOC`, `FINFO15.VOC`, the AdLib music (`NW1..11.ADD`, `ADLIBM.COM`) and about 250 news pictures
  (`TITRE*.256`, `PHOTO*.256`, `PAGE*`, `JOURNAL*`) that the CDs replace with `NEWS*.256` + videos.
- **Videos (CD root):** `de-cd` has English and German variants of every host video (`..E.MUX`/`..G.MUX`) and the
  Windows videos; `us-cd-ceo` has English only plus extra scene videos (`SCNN*`, `SSTEVE`, `SGEN`); `fr-cd` has English
  and French variants plus those scenes.
- **Language-specific graphics:** menu pictures `MENU*.256` (a few differ per language), `NEWS.VOC`, `ENTRBANK.VOC`,
  `STOCK.VOC`, `TURNPAGE.VOC` differ in `de-cd` only (German speech), `PRE_INTR.LBM` per language.
- **Executables other than `_.EXE`:** `__.EXE` (launcher, 42,320 bytes in DE/FR, 41,997 in US), `___.EXE` (286,289
  bytes, DE and FR only), `ACCRED.EXE` (231,037, identical), `NETMUX.EXE` (345,556, identical), `NETPLAY.EXE` (76,960,
  only `us-ceo-netplay`). The floppy has `CLEARDRV.EXE`, `SVIEW.EXE` (v1.122), `CRACK.EXE` (build A).
- **Settings file `DIP.DAT`** (32 bytes) differs in every edition; it is a settings file written by the game, not
  content. The importer treats it as user data (any content of the right size is accepted and imported as it is,
  #304; `docs/installer.md`).
- `en-floppy-a` vs `en-floppy-v1122`: only the installer files, `DIP.DAT`, `VER` and `_.EXE` differ (see code).
- `us-ceo-netplay` vs `us-cd-ceo`: the same game files; adds network files (`NETPLAY.*`, `MUXS*.CFG`, `RE_001.*`,
  `NEWS0141.*`, `CURRENT.RST`) and `_.EXE` differs by 164 bytes (see code).

## Maps

Map name = 16 bytes at `AV.DAT+0x20`. A map folder is the same file set as a save (see `original/README.md`).

| Map | `de-cd` | `us-cd-ceo`, `us-ceo-netplay` | `fr-cd` | floppies (`en-floppy-*`) | Relation |
|---|---|---|---|---|---|
| Berlin | MAP01 | MAP01 | MAP01 | none | `us` = `fr`; `de` differs (start state, map layer, see below) |
| Goeteborg | MAP02 | MAP02 | MAP02 | map03 | same content, only name charset / company names differ; floppy differs in 8 bytes (company name) |
| Seattle | MAP03 | MAP03 | MAP03 | map02 (named *Cleveland*) | `us` = `fr` byte-identical; `de` has 70 bytes different (`AS`/`AT`) and an extra `MAP` file list; floppy Cleveland differs from `us` Seattle only in the name and company name |
| Barcelona | MAP04 | MAP04 | MAP04 | none | identical (French name differs) |
| Vienna | MAP05 | MAP05 | MAP05 | none | identical except name |
| Moscow | MAP06 | MAP06 | MAP06 | none | identical except name |
| Paris | MAP07 | MAP07 | MAP07 | none | `us` = `fr`; `de` differs (start state, map layer) |
| London | MAP08 | MAP08 | MAP08 | none | `de` differs from `us`; `fr` = `us` except name |
| Cayman Islands | MAP09 | MAP09 | MAP09 | map05 | identical except name / company name |
| Washington D.C. | MAP10 | MAP10 | MAP10 | none | byte-identical in all four CD editions |
| **Como** | none | none | none | **map01** | floppy only |
| **Vancouver** | none | none | none | **map04** | floppy only |

- Maps that exist in only one family: Como, Vancouver (floppy builds, identical in A and v1.122); Berlin, Barcelona,
  Vienna, Moscow, Paris, London, Washington (CD editions only).
- `de-floppy-v106` has the same five maps as the English floppy. Its Goteborg, Cleveland and Cayman Islands equal the
  German CD's Goteborg, Seattle and Cayman Islands except a few bytes of names in `AV.DAT` (8, 16, 14 bytes); against
  the English floppy they differ in the German station and company names (`AS`/`AT`). Its Como and Vancouver are other
  snapshots than the English ones: other date and cash in `AV.DAT` (Como 6 June / 52,888,805, Vancouver 31 May /
  50,005,977 against 7 June / 50,000,003 and 1 June / 56,025,710), Vancouver also 50 `MB` and 37 `MR` bytes.
- `de-cd` Berlin, Paris and London are **different scenarios** from the US/FR ones: other start date and money
  (Berlin: 2 April, raw cash field 50.8 million vs 1 April, 4.9 million, in units of 10 DM; Paris: 17 June vs 1 April;
  London: 3 April vs 1 April), plus changed station/company data (`AS/AT/AV/DB/DC/DR`) and a few dozen to ~180 tile
  bytes in `MB/MR` (e.g. rail/road tiles in a small area of Berlin: 56 `MB` + 50 `MR` bytes; Paris 125/128; London
  182/146), 1-2 `MA` bytes. Looks like the US/FR CD received a revised set of the three maps (hypothesis).
- The `MAP` file (182 bytes, a file list) exists in `de-cd` MAP03 only; every CD map has a `SAV` marker (8 bytes);
  `us` Berlin additionally carries a copy of `TV.DAT`. These are installer artefacts, not game content.

## Texts

| File | Structure | Findings |
|---|---|---|
| `DIALF.TXT`, `DIALH.TXT` | 211 fixed-width lines (CRLF) with a 2-digit prefix, 17,221 bytes in all editions | the prefixes are identical in all editions, only the text differs (164 of 211 lines differ DE vs each of the others). F = female, H = male address (*Madam*/*Sir*): `de-cd` and `us-*` have F = H; `fr-cd` (85 lines) and both floppies (97 lines) differ between F and H. The German file still contains untranslated French sentences |
| `PNAME.TXT` | 38 lines, job titles per company type, 1,333 bytes | same structure; `us` differs from floppy in 1 line |
| `A4.FMT` | 96 screens (`@nnn,x,y,` blocks), UI layout with label text | same 96 screens everywhere; sizes 34,418 (DE), 35,125 (US), 35,344 (FR), 34,886 (floppy). Eight screens differ in line count. Screens 3 and 4 (a "format and copy" dialog for floppy savegames) are **empty in `de-cd`** but present in US/FR/floppy; the floppy also differs in screens 12 and 57..60. A few dozen coordinates differ (about 5 % of lines) |
| Readme | `README.TXT` (floppy 3,517 bytes, last-minute notes; CEO 98,177 bytes), `LIESMICH.TXT` (DE, 127,909), `LISEZMOI.TXT` (FR, 14,928), `WARNINGE.TXT` (US netplay) | per language, not comparable; `README.TXT` of the CEO CD documents last-minute changes not in the manual |

## Recorded file lists of the two installed builds (#298, #299)

Compared file by file (names case-insensitive, sizes, SHA-256) against their reference edition. The manifests
`data/editions/en-floppy-v1122.tsv` and `us-ceo-netplay.tsv` come from `openA4-cli make-manifest` (the same command
reproduces `en-floppy-a.tsv` exactly); both import with 0 missing / 0 different, and a headless Classic new game
starts from the imported data.

- **`en-floppy-v1122`** (556 files) vs `en-floppy-a` (561): 551 identical; 2 differ (`DIP.DAT`, a settings file, and
  `_.EXE`: one 28-byte code range at file 0x245DF, see Code 8; no data differs); 3 only in v1.122 (`DEXENP.PAK`, the
  installer's packed program, `SVIEW.EXE`, `README.BAT`); 8 only in build A (`CRACK.EXE`, `PAKINST.BAT`, `INSTALL.BAT`,
  `VER`, `NW.PIF`, `DECOMP.PIF`, `A4.ICO`, `DECOMP2.ICO`). All maps, pictures, texts, music files and tables are
  byte-identical, so the importer treats every map as a duplicate. Same layout `en-floppy`.
- **`us-ceo-netplay`** (594 files, medium `cd`, no install prefix) vs `us-cd-ceo`: of the CD's `HD\` folder every
  game file is present and identical except `DIP.DAT` and `_.EXE` (the ten empty `SAVnn\SAV` markers are not in the
  install); the 145 map files are identical. Added: `NETPLAY.EXE` (76,960 bytes), `NETPLAY.INI`, `WARNINGE.TXT`,
  `CURRENT.RST`, `END.DAT`, `EXEMPLE.VOC`, `PRE_INTR.LBM`, `A4.ICO` and four `.PIF` launcher files. From the CD root it
  carries only what the network game needs: `ACCRED.EXE`, `NETMUX.EXE`, the `MUXS*.CFG` files, `RE_001.FLC/.256`,
  `NEWS0141.256/.PAL`, `TIME.CD`, the readmes and `INSTALL.LOG` (the install's log, kind `extra`). It has no
  `NEWS0001..` pictures, no videos and no CD audio. Same layout `us-cd`. **Standalone assets (#301):** the original
  program there reads the fixed `C:\NEWS0141.256` for every news (headless-verified: with the file at the root of C: the
  newspaper "Investor's Business Daily" showed for a news whose message was about something else; with the files only
  in the game folder, or missing, the news showed no picture and the game went on without error or wait; its installer
  does not copy `NEWS0141`/`RE_001` at all). OpenA4 (Classic and Modern alike) does what that normal install does: a news whose numbered picture is not in the
  data folder shows its message only, without picture, animation, error or wait (one info log line; a lone `NEWS0141`
  is deliberately not used as a stand-in, it would show a newspaper unrelated to the message). Classic uses only the
  edition's own data. Importing a CD edition together with it brings the numbered pictures, the videos and the CD music:
  lookups take each file from the preferred edition that has it (`us-cd-ceo` has priority 20, the standalone install
  25) and the music from the first edition with CD tracks, so Modern players get the real pictures automatically.
  Music cannot come from the standalone install: an import without a CD image warns once that there is no CD music.

## Code (game EXE)

Method: every `_.EXE` imported into its own Ghidra project (16-bit real mode, default analysis), per function the
instruction skeleton (mnemonics and registers; immediates and addresses masked) compared against `de-cd`
(order-preserving alignment, then best-ratio pairing of the rest, threshold 0.75). Because the builds have different
segment layouts, address-like immediates were separated from real constants by their shift delta. This is a heuristic:
function-boundary differences of the analysis show up as "changed" functions.

| Build | Functions | Identical skeleton | of those: with changed constants | Changed skeleton | Unmatched DE / other |
|---|---|---|---|---|---|
| `de-cd` | 1,013 | n/a | n/a | n/a | n/a |
| `us-cd-ceo` | 1,005 | 889 | 55 | 54 | 70 / 62 |
| `fr-cd` | 1,017 | 873 | 42 | 65 | 75 / 79 |
| `en-floppy-v1122` | 962 | 667 | 56 | 46 | 300 / 249 |

Findings:

1. **Same engine, three revisions.** The four builds share ~88 % (US, FR) and ~66 % (floppy) of the functions
   unchanged. Core routines are unchanged in the CD builds: `random_range`, `stock_weekly_volume`, `sim_daily`,
   `map_tiles_hourly_scan`, the balance/tax routine at `1177:2a52`, `main_loop` (same skeleton in `us` and `fr`).
   The floppy main loop is different (see 4), `sim_daily`/`map_tiles_hourly_scan` have no counterpart in the floppy
   build (different module layout, 962 functions).
2. **Currency scaling (strongest finding).** Money constants are scaled per edition; the code shape is the same.
   Reference `de-cd` values (units as in the game's money variables) versus the other builds:
   - `us-cd-ceo`/`us-ceo-netplay`: **x 2/3** (e.g. 2500 -> 1666, 3750 -> 2500, 500 -> 333, 700 -> 466; the vehicle
     income divisor 600 -> 900; stock price range 25..1525 -> 16..1016).
   - `fr-cd`: **x 4** (2500 -> 10000, 3750 -> 15000, 500 -> 2000, 700 -> 2800, 240000 -> 960000; stock price range
     25 -> 100).
   - `en-floppy-*`: **x 0.4** (2500 -> 1000, 3750 -> 1500; stock price range 25 -> 10, 1525 -> 610).
   Consistent with a conversion to dollars (about 0.67 per DM), French francs (about 4) and pounds (about 0.4):
   the economy is *rebalanced by currency*, not only relabelled. The price tables in DGROUP (vehicle prices, fares,
   tool prices) hold the **same values** in the German, US and floppy builds; the scaling is in the code, as a
   divisor 4 (DE) / 6 (US) / 10 (floppy) where the German code divides by 4 (e.g. the station price
   `tool_price × 1000 / D` at `3c1f:0ab8`; issue #174, [spec/formats/exe-layouts.md](spec/formats/exe-layouts.md)).
   Every scaled site and constant of the US and floppy builds (and the few changed otherwise, e.g. news events 1 and
   2 unscaled in the US build) is listed in [spec/economy.md](spec/economy.md) 17 (issue #274); the start cash and
   the new game's division of the map's figures were verified in the running original of both editions.
3. **Calendar.** `calendar_day_type` (`1177:244c`) differs in `us-cd-ceo` and `fr-cd`: the US build has no New Year
   rest (type 4 for 1–3 January and 26–31 December), so 2–3 January and 27–31 December are working days there
   (verified in the running original, issue #280); it is identical in `en-floppy-*`. Both English builds draw the
   date year first (`YEAR 1 APR 2 (WED)`). Details: [spec/economy.md](spec/economy.md) 17.1.
4. **Floppy builds** add a learning mode on map 1 = Como (the main loop refuses event codes 152, 205, 262..265, 276..282
   while the scenario is 1; Classic follows, issue #281), a save-game protection (a question about the manual once cash reaches
   7,000,000), no game end at the win cash (news 0x3A only), and a different module layout (the routines are the same
   apart from these and the money sites; [spec/economy.md](spec/economy.md) 17.1). The CD builds instead have
   CD-ROM/MSCDEX detection strings and "Digital Copy prohibited".
5. **Loan limit.** `de-cd`, `us-cd-ceo`, `fr-cd` contain a "cannot raise more than 5 loans" message; the floppy builds
   do not, but keep the limit: their `loan_take` refuses a sixth loan with the banker's dialogue line 0x5A (code,
   [spec/economy.md](spec/economy.md) 17).
6. **US CD** has two extra messages ("legal situation forces us to temporarily suspend relations", "thank you for
   playing"); the German equivalents were not located (string search only), so this may be a text difference.
7. **Voice file naming:** `de-cd`/`us-cd-ceo` use `1%02i%i.CD`, `fr-cd` uses `%i%02i%i.CD` (language/gender prefix
   selected at run time).
8. **`en-floppy-a` vs `en-floppy-v1122`:** 28 bytes differ in the code, in one 465-byte routine at `2e24:0608`
   (v1.122 layout; image offset 0x1e9df): a byte-difference computation is rewritten (build A starts from a constant 0
   where v1.122 computes the difference). Looks like a bug fix; effect unknown. Strings and data are identical.
9. **`us-cd-ceo` vs `us-ceo-netplay`:** 164 bytes of data in `_.EXE`, in four runs: a flag byte (file 0x6C796, 1 -> 0),
   a 142-byte table zeroed in the netplay build (0x6C7C6; it starts like a table of `FILE-00:` debug labels, purpose
   unknown) and the two news picture path strings: `%c:RE_%03i.256` (0x6E120) becomes the fixed `C:\RE_001.256` and
   `%c:\NEWS%04i.256` (0x6E14D) the fixed `C:\NEWS0141.256`. So the standalone program reads one fixed picture of each
   kind from the root of drive C instead of the CD's numbered ones (verified headless for the news picture, see the
   standalone-assets note above; the install carries exactly `RE_001.*` and `NEWS0141.*`; the animated variant did not
   show with `RE_001` present, so the flag byte probably switches the video option off: hypothesis). No code differs.
10. **`de-floppy-v106` (issue #302)** is the English floppy's code (same 5,770 relocations, same module layout; an
    instruction-by-instruction alignment matches all but about 900 of 151,000 instructions, the rest are jump tables
    and one added drive-detection helper) with German texts and **German money**: every site that divides by 10 in
    the English floppy divides by 4, and the constants are the German CD's (start cash 12,500,000, share price
    25..1525, super projects 2,500 / 3,750, plane 700, station values 120,000 / 240,000 / 575 / 2,575, end code bands
    2,500,000 / 3,750,000, bus fare divisor 100). The floppy rules stay: learning mode on Como, win without end, no
    low-cash warning, the floppy's loan order and interest, the save-game protection (here from 15,000,000 cash).
    Its own differences: the subsidiary growth term keeps the floppy's 150 N (with the German unit 11 v / 5 and base
    500), the subsidiary asset term is the low 32 bits of 25 V, news events 1 and 2 cost 125,000 / 250,000 (a quarter
    of the CD's), event 0x78 is empty and 0x79 costs 125,000 (the English floppy has the same 0x78 / 0x79 shift with
    50,000), and the learning mode refuses the tunnel / bridge / S-Bahn / HGV / Maglev tools with line 0x79 instead of
    0x7A. The date is drawn in the German order (`DO 3 APR JAHR 1`, verified headless) and the pause window's date
    cursor uses the German digit layout. Details: [spec/economy.md](spec/economy.md) 17.2.
11. Small "changed" functions with a 1-4 line difference (about half of the changed list) are mostly function
    boundary artefacts of the analysis, not behavioural changes.

## What OpenA4 supports per edition (issues #164, #174)

OpenA4 reads the game's tables (map view, buildings, transport, city, satellite map), the cursor, the clock names,
the own message texts and the vehicle texts from the player's `_.EXE`. The offsets are known for four layouts
([spec/formats/exe-layouts.md](spec/formats/exe-layouts.md)): `de-cd`, `us-cd-ceo` / `us-ceo-netplay`,
`en-floppy-a` / `en-floppy-v1122` and `de-floppy-v106`. Each of these editions can drive the game alone (the floppies
also from their disk images, issues #297 and #302); with several imported, the
preferred one (manifest `priority`, German CD first) drives it and the others add their maps (floppy: Como,
Vancouver; US CD: its own Berlin, Paris and London scenarios). `fr-cd` is recognised but not mapped: imported alone it
does not start, and the game shows a message naming the edition (see [installer.md](installer.md)).

What follows the imported edition: the DGROUP tables (their values are the same in all three builds except the
per-category value and margin bytes), the own texts and vehicle names (English in the English builds), the cursor,
the windows, messages and pictures of its files, and (issue #274) its money scale and the rule differences listed in
[spec/economy.md](spec/economy.md) 17: Classic plays by the rules of the imported edition (rule key
`economy.currency`), the floppy's newspaper pages are composed from its JOURNAL / TITRE / PHOTO pictures. Issue #280 added the
code rules that are not money (the US calendar without New Year rest, the English date order, the floppy's win without
ending; [spec/economy.md](spec/economy.md) 17.1). Issue #281 added the floppy's learning mode on its map 1 (Como) and #282 the low-cash warning (not in the floppy).
Issue #302 added the German floppy: German money with the floppy rules (`economy.currency` 3).
What does not follow it: the floppies' save-game protection is dropped
(ADR 0011). See "Candidate options".

## Candidate options (ADR 0011: differences become options, vanilla stays German CD)

1. **Economy scale / currency profile** (DM, USD x2/3, GBP x0.4, FRF x4; the German floppy: DM in the floppy code). Decided in #274: the scale comes with the
   imported edition (rule key `economy.currency`, a mod may change it); the French CD is not mapped yet.
2. **Public-holiday calendar** (German, US, French rules in `calendar_day_type`): decided in #280, the calendar comes
   with the imported edition (US: no New Year rest); French not mapped.
3. **Loan limit of 5**: in every build (the floppy only lacks the own text).
4. **Scenario start states** for Berlin, Paris, London (German CD vs US/FR CD).
5. **Gender-neutral vs F/H dialogue** (FR and English floppy have two variants).
6. **Protection/UI items to drop**, not options: save-game protection and code questions, the "format and copy" dialog
   (empty in `de-cd`), CD check.
7. Presentation: speech language (needs the CD voice files), music (CD audio vs AdLib: the floppy's `NW<n>.ADD` songs play since #279, [formats/adlib-music.md](spec/formats/adlib-music.md)), news pictures vs video.

## Recommended merge rules for the importer (several sources can be imported)

- Identify by `_.EXE` sha256 (table above), fall back to size.
- **Maps:** key a map by *content*, not by folder/name. Import Como and Vancouver from the floppies; Cleveland is
  Seattle with a different name/company (keep one, record both names); for Berlin/Paris/London keep two variants
  (`de` and `us/fr`) as separate scenarios; for equal maps take the most localised name of the edition the player
  prefers.
- **Per-file rule:** same sha256 -> store once; same path but different content -> keep per edition (language, build);
  files only in one edition -> add (voice sets, MUX videos, floppy pictures/music).
- **Texts:** `DIALF/DIALH/PNAME/A4.FMT` are per language; the line prefixes and screen structure are identical, so the
  menu language (ADR 0012) can mix them; F/H variants only matter for `fr` and the English floppy.
- **Code differences are rules, not data:** model them as engine options (list above), selected by profile or by the
  detected build, never by file merge.

## Open

- Confirm currency scaling in the running game (loans, wages, prices in `*.DAT`), find where the sign is drawn and
  list every scaled constant per build (the simulation still uses the German ones).
- Characterise the remaining changed functions (about 150 pairs per build) and the large unmatched blocks of the
  floppy build; compare `HENKOU.DAT`, `BASE.DAT`, `BRAND.DAT`, `TILE.DAT`, `TV.DAT` structure.
- `ko-a4` was only compared by file list (ADR 0011), not by code.
