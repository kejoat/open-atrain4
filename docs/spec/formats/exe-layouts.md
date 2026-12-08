# `_.EXE` layouts of the editions (issue #174)

The specs give every table, text and pointer of the game program as a DGROUP (DS) offset of the **German CD** build,
the reference (ADR 0011). OpenA4 reads those tables from the player's own `_.EXE` at run time; for the other builds
it maps each reference offset to the build at hand. Code: `src/formats/include/oa4/formats/exe_layout.hpp`
(`formats::known_exes()`, `ExeLayout`, `ExeDgroup`), used by `world::read_exe_tables`, `ui::read_cursor_from_exe`,
`ui::read_clock_names_from_exe` and `app::read_vehicle_texts_from_exe`. Only offsets and hashes are listed here, no
game data (ADR 0009).

Tags: *(data)* found by comparing the files, *(code)* confirmed at the instructions that address the offset,
*(hypothesis)* not checked further. Nothing here was checked in the running game yet.

## Builds

| Edition ids | Layout | `_.EXE` size | DS:0 at file | Header | Cursor at file |
|---|---|---|---|---|---|
| `de-cd` | `de-cd` (reference) | 463,185 | 0x6A240 | 0x5E00 | 0x26CF7 |
| `us-cd-ceo`, `us-ceo-netplay` | `us-cd` | 463,009 | 0x6A270 | 0x5E00 | 0x26CCF |
| `en-floppy-a`, `en-floppy-v1122` | `en-floppy` | 455,937 | 0x68BE0 | 0x5C00 | 0x27175 |
| `de-floppy-v106` | `de-floppy` | 456,779 | 0x68DE0 | 0x5C00 | 0x27191 |

A build is recognised by size and SHA-256 (the hashes are in [`../../editions.md`](../../editions.md) and
`data/editions/*.tsv`; `formats::known_exes()` must agree with them, a test checks that). The two US builds differ
only in data ranges OpenA4 does not read (file offsets 0x6C796, 0x6C7C6..0x6C853, 0x6E120 and 0x6E14D..0x6E161, i.e.
DS:0x2526, 0x2556..0x25E3, 0x3EB0 and 0x3EDD..0x3EF1 of the US CD layout: a flag byte, a 142-byte table zeroed in the
NETPLAY install and the two news picture path strings; no read window of the US blocks touches them, #299); the two
floppy builds differ only in one 28-byte code range at file 0x245DF, outside DGROUP (#298). Each pair therefore shares one layout *(data)*. The German floppy
(issue #302) has the English floppy's code and table order with German strings, so its blocks are the English
floppy's with other shifts. DS:0 is where the
runtime's copyright string starts 8 bytes later in every build *(data)*.

## Method

1. **Content alignment** *(data)*: every 8-byte run of the reference DGROUP that occurs once within ±0x600 bytes in
   the other build votes for a shift. Runs of the same shift form blocks; the tables move in blocks because whole
   object files' data moved (the strings between them have other lengths in English).
2. **Code check** *(code)*: for the tables whose position matters for indexing (slope signs, distance factors, drag
   pieces, direction sets, satellite colours, station templates) the instruction that addresses the table base was
   found in the other build by the bytes around it; its displacement gives the same shift. Example: the slope-sign
   reads at reference DS:0x494E / 0x495E index far past their start (the used bytes are 0x4B1E..0x4B2D); the floppy
   code addresses the same bytes with the shift of the distance-factor block (+206), so the block boundary sits at
   0x4B04 and the slope-sign reads stay correct.
3. **Texts and pointer tables** *(code)*: each own text is pushed by the same `push ds; push offset` sequence in all
   builds; the offset pushed by the matching routine is the build's text. The vehicle-text pointer tables were found
   as runs of far pointers into DGROUP and matched by count and order.

## DGROUP blocks

Reference range → shift (this build's DS = reference DS + shift). The blocks cover every range a reader uses (the
windows in `src/world/src/exe_tables.cpp`, the clock and name-template pointers).

| Reference DS | What (reference names) | `us-cd` | `en-floppy` | `de-floppy` |
|---|---|---|---|---|
| 0x0000..0x030F | car colours, model tables, towers, picture cells, name-template pointers | 0 | 0 | 0 |
| 0x0EE0..0x1F07 | season shift, tool prices, storeys, turnover weights, shares, land class, track kind, clock pointers | −4 | +2 | +6 |
| 0x32F0..0x33F3 | roofs, kind-continues, terrain ids | −120 | +16 | +160 |
| 0x3410..0x3EDF | water rows, 180° remap, building pieces/modes/footprints, route and block tables, tool cursors, price counts, category values, picture boxes | −132 | +4 | +160 |
| 0x4410..0x46DF | slope shapes and colours, walls, recolouring | −202 | +44 | +260 |
| 0x47B0..0x488D | station geometry, templates, removal masks, stages | −206 | +40 | +260 |
| 0x488E..0x4B03 | satellite stage bytes and colours | −206 | +88 | +296 |
| 0x4B04..0x4B2D | distance factors, used slope signs | −206 | +206 | +404 |
| 0x4B2E..0x4C0F | drag pieces, direction sets | −206 | +1206 | +1404 |
| 0x5420..0x57C7 | news tables (pool, A, CE init, CJ, CI, CE) | −220 | −2084 | −1886 |

The floppy's 0x4AB8..0x4B03 holds strings in this build (the reference has file names there); no reader uses it.
`de-floppy` shifts were found by content alignment of every 8-byte run against both the reference and the English
floppy (each block has one shift, also in 32-byte windows) and checked at the operands of the instructions matched
between the two floppy builds *(code)*.

**The values in these tables are the same in all three builds** *(data)*, with three exceptions: the name templates
and their pointers (language), the per-category value and margin bytes DS:0x3E02..0x3E2B (US: 12 bytes differ,
floppy and German floppy: the margins of the last three categories, each with other values), and the strings after the kind-continues table. In particular the
vehicle prices (DS:0x00EA), fares and tool prices (DS:0x0F02) are **not** scaled per currency; see "Currency" below.

## Own texts

| Reference DS | Text (role) | `us-cd` | `en-floppy` | `de-floppy` |
|---|---|---|---|---|
| 0x3222 | Christmas greeting | 0x31C6 | 0x320C | 0x327E |
| 0x3259 | New Year greeting | 0x31ED | 0x3233 | 0x32B5 |
| 0x52D3 | secretary's greeting after the first new game | 0x5205 | 0x543E | 0x5576 |
| 0x5884 | takeover warning | 0x57B2 | 0x511A | 0x51E0 |
| 0x58BB | broker's takeover offer (`%s`) | 0x57EE | 0x5156 | 0x5217 |
| 0x5922 | volume refusal (`%ld`) | 0x5831 | 0x5199 | 0x527E |
| 0x5B86 | cash milestone (`%ld`) | 0x5A98 | 0x570C | 0x5852 |
| 0x5BBC | track milestone (`%ld`) | 0x5ACF | 0x5743 | 0x5888 |
| 0x5C26 | bank closed by a news event | 0x5B36 | 0x51C8 | 0x52AC |
| 0x5C69 | sixth loan refused | 0x5B95 | none | none |

The US build words the bank-closed message differently (a legal reason instead of "cannot receive you"). The floppy
build has no sixth-loan text *(data)*, neither has the German floppy; that the floppy has no five-loan limit at all is a *hypothesis* (see
[`../../editions.md`](../../editions.md) finding 5). OpenA4 shows no message where a build has no text.

## Pointers

| Reference DS | What | `us-cd` | `en-floppy` | `de-floppy` |
|---|---|---|---|---|
| 0x034E | vehicle states (8 far pointers) | 0x034E | 0x034E | 0x034E |
| 0x038C | speed names (3) | 0x038C | 0x038C | 0x038C |
| 0x07C0 | type names (53) | 0x07BA | 0x07BA | 0x07C0 |
| 0x0A3C | model names (53) | 0x0A36 | 0x0A36 | 0x0A3C |
| 0x0BB8 | grid and load-box titles (7 of a 19-entry table) | 0x0BB4 | 0x0BB4 | 0x0BB8 |
| 0x0BD4 | info labels (entries 7.. of the same table) | 0x0BD0 | 0x0BD0 | 0x0BD4 |
| 0x0DB2 | stop column titles (2) | 0x0DAE | 0x0DAE | 0x0DB2 |
| 0x1ED4, 0x1F04 | weekday and month name pointers (near) | via block (−4) | via block (+2) | via block (+6) |
| 0x02FE, 0x0302, 0x0306 | station, stop and train name templates (far) | via block (0) | via block (0) | via block (0) |

Far pointers are resolved with the build's own header size (0x5C00 on the floppy).

## Currency (issue #274)

The builds scale money **in the code**, not in the tables above *(code)*: where the German code divides by 4, the US
code divides by 6 and the English floppy code by 10; the German floppy divides by 4 like the German CD. Example: the station and bus-stop price (`3c1f:0ab8` in the reference)
is `tool_price × 1000 / 4` in the German build, `/ 6` in the US build and `/ 10` in the floppy build. Every scaled
site and constant, the few that were changed otherwise and the floppy's other rule differences are listed in
[`../economy.md`](../economy.md) 17. OpenA4 takes the money scale from the imported build (`world::GameTables::layout_id`
→ `sim::currency_of_layout`, rule key `economy.currency`; the German floppy is profile 3, German money with the floppy
rules). The top bar's date order follows `ExeLayout::english_date` (the US and English floppy builds).
