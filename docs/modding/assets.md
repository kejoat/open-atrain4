# Replacing assets and adding maps

A mod can replace pictures, sprites, palettes, fonts, sounds and texts of the game and add new maps, without any
code. The game reads your files instead of the originals; the original data on your disk is never changed. Mods are
stacked over the game data in their [load order](packages.md#which-mods-load-and-in-which-order): when two mods
replace the same thing, the one that loads later wins.

Everything here is **your own work**: a mod must never contain files of the original game (see
[packages](packages.md#what-a-package-may-contain)). Draw over a screenshot for reference if you like, but ship only
what you made.

## Where the files go

| Replaces | File in your mod | Example |
|---|---|---|
| a picture (`.256`, `.LBM`) | `pictures/<FILE>.png` | `pictures/OVER05.256.png` |
| one palette of a `.COL` file | `palettes/<FILE>/<number>.png` (from 0) | `palettes/PLT1.COL/3.png` |
| a `.PAL` palette | `palettes/<FILE>.png` | `palettes/NEWS01.PAL.png` |
| a map sprite | `sprites/<SHEET>/<n>.png`, n = 0..63 within the sheet | `sprites/T01.X32/5.png` |
| a font | `fonts/<FILE>.png` | `fonts/ASC16L.M16.png` |
| a sound (`.VOC`) | `sounds/<FILE>.wav` or `sounds/<FILE>.flac` | `sounds/BEEP.VOC.wav` |
| texts | `texts/de.json`, `texts/en.json` | see below |
| — (a new map) | `maps/<folder>/` with the map files and `map.json` | `maps/Neustadt/map.json` |

`<FILE>` is the original file name; upper or lower case does not matter. Sprite numbers: sprite id `s` is number
`s mod 64` in sheet `T0(s div 64 + 1).X32`.

## What the game uses today

| Replacement | In the game | In the asset viewer |
|---|---|---|
| pictures, palettes, map sprites | yes: title, frame pictures, windows, Börse, news and message pictures, the map view (full and half size), day/night and season palettes | yes |
| fonts, sounds, texts | not yet (a later step) | yes |
| maps | yes (new-game list) | — |

Pictures, palettes and sprites are *cosmetic*: they follow your choice in *System > Mods* at once, also in a running
game (the screen is drawn again when the mod manager closes), and saves never depend on them. Without any mod the game
draws exactly the original pictures.

## What the files must look like

The game draws with 256 colours like the original (pixel-exact in the Classic mode), so replacement art follows the
original's size and colours. Pictures and sprites can additionally come at 2×, 3× or 4× and in true colour:
[Larger and true-colour art](hd-art.md).

- **Pictures and sprites:** an *indexed* PNG (palette PNG), **exactly the original's size**, with **the palette the
  original is drawn with** (for most pictures and all sprites `PLT1.COL` number 3; title and menu pictures `PLTI.COL`
  number 3; `STOCK` `PLTJ.COL` number 2; `NEWS*` their own `.PAL`). The colours are compared at the precision of the
  VGA (6 bits per channel), so both common ways of writing VGA colours to 8 bits work. The PNG may have fewer than 256
  colours as long as no pixel uses a missing one. In a sprite, colour index 0 is transparent (the game does not draw
  it); no other index may be transparent.
- **Palettes:** an indexed PNG whose palette has all 256 entries (the picture itself does not matter, e.g. 16 × 16
  pixels). The colours are rounded to the VGA's 6 bits per channel.
- **Fonts:** a 1-bit PNG (black and white) with the glyphs in rows of 16, each glyph 8 pixels wide and as high as the
  original font (8 for `.M08`, 16 for `.M16`), in the original order (the first glyph is the space). White (or
  palette entry 1) is a set pixel. The sheet must have exactly 128 pixels × (rows × glyph height).
- **Sounds:** WAV with uncompressed PCM, 8 or 16 bit, mono or stereo, 4000 to 48000 Hz, at most 10 minutes; or FLAC in
  CD format (16 bit, stereo, 44100 Hz); decoding stops after 10 minutes. If the same mod has both, the WAV is used.
- **PNG files** have exactly one `IHDR` chunk (the first), exactly one `PLTE` chunk (before the image data) and a
  `tRNS` chunk no longer than the palette. The size in the header is checked before the image is unpacked: a file of
  the wrong size is refused without being decoded.

A file that breaks a rule is **not used**: the log names the mod, the file and the values (for example
`sprites/T01.X32/1.png rejected: ...: size 32 x 6, expected 32 x 8`), and the game takes the same file from the
next mod below, or the original.

## Texts

`texts/<language>.json` (`de` or `en`; the game uses the file of its menu language) replaces texts of windows and
messages and holds your mod's own texts:

```json
{
  "fmt":      { "12/3": "NEUER TEXT" },
  "messages": { "DIALH.TXT/5": "DIE BAHN FAEHRT WIEDER." },
  "mod":      { "greeting": "WILLKOMMEN" }
}
```

- `fmt`: window layouts in `A4.FMT`, as `"<window>/<line>"` (both counted from 0, the line without the window's
  header). Only lines that show a text can be changed. The new text may be as long as the original, or for a button
  or title as long as its box is wide (8 pixels per character), whichever is more.
- `messages`: message texts (`DIALH.TXT`, `DIALF.TXT`) and speaker titles (`PNAME.TXT`) as `"<FILE>/<record>"`
  (from 0); a message holds up to 77 characters, a speaker title up to 31.
- `mod`: your own texts for scripts and settings (any key).

Only characters of the game's font can be used (lower-case letters, for example, are not in it); a text with others
is rejected and logged.

## New maps

A folder `maps/<folder>/` with the map files of a map folder of the game (`MB.DAT`, `MR.DAT`, `MH.DAT`, `MA.DAT`,
`DC.DAT`, `DB.DAT`, `DR.DAT`, `AP.DAT`, `PB.DAT`, `AS.DAT`, `SB.DAT`, `AT.DAT`, `AV.DAT`, each with the original's
size) and a `map.json`:

```json
{
  "name": { "de": "NEUSTADT", "en": "NEW TOWN" },
  "description": { "de": "Eine kleine Stadt am Fluss.", "en": "A small town by a river." },
  "scenario": 2
}
```

- `name`: shown in the *Neues Spiel* list (at least one language, at most 24 characters of the game's font).
- `description`: optional.
- `scenario`: 1 to 10 (default 1); the new game uses that original map's start rules (the outside shareholder and the
  number of A-IV shares).
- `remake_only` (optional, written by the map editor): `{"start_cash": 5000000, "start_date": {"year": 3, "month": 1,
  "day": 1}, "dosbox_ignores": true}`: start cash (units of 10 DM, 0 to 2,000,000,000) and start date (year 1 to 999)
  that only the remake uses; DOSBox always starts with 12,500,000 and 1 April year 1.

The map editor writes such a package for you: *Datei > Exportieren > Mod-Paket* or
`openA4-cli map export <map folder> --as package --author <name> --license <id> [--zip]`. Maps made from an original
map (opened from a `MAPnn` folder of the game, or a cleared copy of one) cannot be packaged; start from *Neue leere
Karte*. Files that contain only zero bytes (for example `MA.DAT` of a map without office towers) are not treated as
original files.

The folder must not be called `MAP01` … `MAP99` (those names belong to the original maps), and no file may be a copy of
an original map file. Mod maps appear in the list after the original maps. Maps change the game, so a game started on
a mod map needs that mod (cosmetic replacements such as pictures can be changed at any time).

## Example

A mod that gives the title picture a new look and changes one button text (window and line numbers here are only an
example; look them up in the viewer):

```
my_title/
  mod.json
  pictures/OVER05.256.png      640 x 480, indexed, palette = PLTI.COL number 3
  texts/de.json                { "fmt": { "3/2": " KASSE" } }
```

`mod.json`:

```json
{
  "manifest": 1,
  "id": "my_title",
  "name": "My title picture",
  "version": "1.0.0",
  "authors": ["Your Name"],
  "license": "CC-BY-4.0",
  "game": ">=0.1.0"
}
```

Check it with `openA4-cli mod check my_title`, put it into your `mods` folder and start the game (or enable it in
*System > Mods*); or look at it in the asset viewer:
`openA4-viewer --data <your data folder> --mods-dir <folder that holds my_title>` (the window and record numbers of
`A4.FMT` are shown there too).
