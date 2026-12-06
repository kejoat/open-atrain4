# Palettes (German CD build)

How the original builds the 256-colour VGA palette for each screen. Own description from reverse engineering
(ADR 0009). Addresses: `seg:off` in the Ghidra load (image segment 0x1000), DGROUP offsets as `DS:0x....`.
Marks: *(verified)* = checked against the running game (memory or capture); *(code)* = read from the code, not yet
checked against a capture (milestone M2.9 does that).

## Files

| File | Size | Content |
|---|---|---|
| `PLT1.COL`, `PLT2.COL`, `PLT3.COL` | 6144 | map palettes: 8 banks × 256 × RGB, 6-bit VGA values (0..63). PLT1 = spring/summer, PLT2 = autumn, PLT3 = winter |
| `PLTI.COL` | 6144 | title / start screen palette (same layout) |
| `PLTJ.COL` | 6144 | palette for full-screen pictures (stock exchange, picture shows) |
| `NEWS*.PAL` (CD) | 768 | one palette, 256 × RGB, **8-bit** values |

Banks inside a `.COL` file: bank *n* starts at byte `n × 768`. Some banks are duplicates (PLTJ: 0 = 1, 4 = 5 = 6 = 7;
PLTI: 0 = 4 = 5 = 6).

## Palette state in memory *(code)*

| Address | Size | Meaning |
|---|---|---|
| `6a1a:7b64` | 0x1800 | the 8 banks of the `.COL` file loaded last (one buffer for all `.COL` files) |
| `DS:0x1F2A` | 768 | current palette (6-bit), the working copy that fades change |
| `DS:0xAA10` | 768 | upload buffer, written to the DAC as a whole |
| `DS:0x222A` | 768 | all zero: the black palette, target of fade-outs *(verified: all zero in a snapshot)* |
| `DS:0x0FC0` | u16 | current bank 0..7 |
| `DS:0x0FC2` | u16 | season 0..3 (see `main-loop.md`: Mar–Jun 0, Jul–Sep 1, Oct–Nov 2, Dec–Feb 3) |
| `DS:0x0EEC` | u16 | day/night colours on/off, from the settings file (1 when no settings file exists) |

The DAC is written in one go (`2f8a:0430`): wait for vertical retrace (port `0x3DA` bit 3), then 256 × 3 values
through ports `0x3C8/0x3C9`, values used as they are (6-bit). A second writer (`2962:000a`) takes **8-bit** RGB and
shifts each value right by 2; only the picture show uses it (for `.PAL` files).

## Map screen: palette by season and hour

1. On a season change (and when a map is loaded) the game loads a `.COL` file into the bank buffer (`1177:259a`):
   `PLT1.COL`, with the digit replaced by `2` in season 2 and by `3` in season 3. *(code)*
2. At every full hour (`1177:1f9a`, called from the clock) it picks a bank from the hour `DS:0x0FB2` and the season,
   copies the bank to the current palette and the upload buffer and writes the DAC (no fade). *(code)*
3. With day/night colours off (`DS:0x0EEC` = 0) the bank stays 3 (daylight) and the hourly call changes nothing.
   *(verified: April 10:00, setting off, current palette = `PLT1.COL` bank 3 in all 256 entries; raw captures of the
   Berlin map at 10:00 and at 23:00 use only colours of `PLT1.COL` bank 3)*

On the map screen the UI pictures `MENUTTL1` (0,0), `MENUSYS1` (248,0), `MENUC1A` (0,16), `MENUC3A` (0,232),
`MENURPT` (0,448) and the portrait in the message box (226,342) are pixel-identical to a raw capture *(verified)*.

Bank by hour (hour 0..23; "keep" = no change):

| Hour | Season 0, 1 | Season 2 | Season 3 |
|---|---|---|---|
| 0 | 7 | 7 | 7 |
| 1–5 | 0 | 0 | 0 |
| 6 | 1 | 1 | 0 |
| 7 | 1 | 1 | 1 |
| 8 | 2 | 2 | 1 |
| 9 | 2 | 2 | 2 |
| 10 | 3 | 3 | 2 |
| 11–15 | 3 | 3 | 3 |
| 16–17 | 3 | 3 | 4 |
| 18 | 3 | 3 | 5 |
| 19 | 4 | 4 | 5 |
| 20 | 4 | 4 | 6 |
| 21 | 5 | 4 | 6 |
| 22 | 6 | 5 | 7 |
| 23 | 6 | 6 | 7 |

So bank 3 is daylight; 0 and 7 are night; 1, 2 morning; 4, 5, 6 evening.

Indices that are identical in all 24 map banks (PLT1/2/3 × 8): 0, 2–15, 144–225, 240–241, 244–245, 247–255. The
UI pictures (`MENU*`, `OK`, `CONFIRM*`, `SELECT`, `TCARD*`, `SYARYO*`, `FOND*`) use almost only these indices, so menus
look the same at any hour. Index 1 changes between banks (blinking/highlight colour, *hypothesis*).

## Fades *(code)*

- `2965:1ea0(palette far ptr, speed)`: fade the current palette to the given one. Each step moves every R, G and B
  value of the current palette toward the target by 1, or by 2 when they are 8 or more apart; the step is written to
  the DAC; then a wait of `speed × 50` units (`2965:1d08`, which also checks two keys and can end the wait early). The
  fade ends when no value changed. A negative speed sets a flag (`DS:0x252A` = 0) instead of 1 and uses |speed|.
- `2965:1ef7(speed)`: the same with the black palette `DS:0x222A` as target (fade-out).
- Speed `0x14` (20) is the usual value; the picture show uses 1 for a fast fade.

## Full-screen pictures and other palettes *(code, rendered for a visual check)*

| Screen | Palette | Where |
|---|---|---|
| start/title (`OVER0n.256`, the cardboard logo) | `PLTI.COL` bank 3, set directly at start (`113c:00ae`); later shown with a fade to it (`1177:1b0e`) | *verified* (`original/tools/capcompare.py`): the title screen is `OVER05.256` at 0,0 with `MENUSYS2.256` at 248,0 on top, both pixel-identical to a raw DOSBox capture with this bank (only the 11×16 mouse pointer differs) |
| stock exchange (`STOCK.256`) | `PLTJ.COL` bank 2, fade-in at speed 20 (`518d:0278`) | *verified*: outside the stock dialog and the mouse pointer the capture is pixel-identical to `STOCK.256` with this bank; other PLTJ banks give noise |
| picture show (`2767:08ae`, `RE_*`/`NEWS*` pictures, FLC animations) | loads `PLTJ.COL` (unless `DS:0x16B8` ≠ 0), fades to bank 3 (speed 1), shows the picture; for a `.256` picture the `.PAL` file of the same name is written to the DAC (8-bit, via `2962:000a`); afterwards: black, then the season palette (`1177:259a`) and the hourly bank again (`1177:1f9a`) | *verified* for the newspaper cover after "Neues Spiel": `NEWS0056.256` with `NEWS0056.PAL` written as `v >> 2` is pixel-identical to the capture; the remake reads a `.PAL` through `formats::dac_view` (v >> 2, then widened like a 6-bit bank) |
| advisor portraits `F*.256`, menus | the palette that is current on screen | *verified*: the secretary portrait `F301.256` in a message box over the title screen is pixel-identical with `PLTI.COL` bank 3 (at 226,342); on the map it renders correctly with `PLT1.COL` bank 3 |

## Open

- Palettes of the remaining screens (`AN1000`, `ONLINE`, the `F*` portraits at night) and palette cycling, if any.
- Index 1 and 254: probably blink colour and transparent colour of the UI pictures.
- Check the remaining rows against raw DOSBox captures (M2.9). DOSBox Staging widens the 6-bit DAC values to 8 bit
  as `round(v × 255 / 63)`; comparisons must use the same conversion.
