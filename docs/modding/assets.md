# Replacing assets and adding maps

A mod can replace pictures, sprites, palettes, fonts, sounds, music and texts of the game and add new maps, without
any code. The game reads your files instead of the originals; the original data on your disk is never changed. Mods are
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
| a font | `fonts/<FILE>.png`, optionally with `fonts/<FILE>.json` | `fonts/ASC16L.M16.png` |
| a sound (`.VOC`) or a message voice (`.CD`) | `sounds/<FILE>.wav`, `.ogg` or `.flac` | `sounds/TURNPAGE.VOC.wav` |
| a music track (CD track 02 to 13) | `music/TRACK<NN>.wav`, `.ogg` or `.flac` | `music/TRACK02.ogg` |
| texts | `texts/de.json`, `texts/en.json` | see below |
| — (a new map) | `maps/<folder>/` with the map files and `map.json` | `maps/Neustadt/map.json` |

`<FILE>` is the original file name; upper or lower case does not matter. Sprite numbers: sprite id `s` is number
`s mod 64` in sheet `T0(s div 64 + 1).X32`. The fonts are `ASC16L.M16` and `ASC16S.M16` (16 pixels high: window
texts, buttons, messages) and `ASC08L.M08` and `ASC08S.M08` (8 pixels high: small numbers and labels). Music: CD track
`NN` is the game's music number `NN - 1` (02 to 05 = spring, summer, autumn, winter; the other numbers are in
[ui.md 18.2](../spec/ui.md)); when a mod has a track, the game plays it instead of the imported CD track.

## What the game uses today

| Replacement | In the game | In the asset viewer |
|---|---|---|
| pictures, palettes, map sprites | yes: title, frame pictures, windows, Börse, news and message pictures, the map view (full and half size), day/night and season palettes | yes |
| fonts | yes: every text of windows, buttons and messages | yes |
| sounds, message voices, music | yes | sounds |
| texts | yes: window texts (`A4.FMT`), messages (`DIALH.TXT`), speaker titles (`PNAME.TXT`) and the remake's own texts | `A4.FMT` and message files |
| maps | yes (new-game list) | — |

Pictures, palettes, sprites, fonts, sounds, music and texts are *cosmetic*: they follow your choice in *System > Mods*
at once, also in a running game (the screen is drawn again and the music starts again when the mod manager closes), and
saves never depend on them. Without any mod, and always in the Classic mode, the game draws, plays and writes exactly
the original.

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
  original font (8 for `.M08`, 16 for `.M16`). White (or palette entry 1) is a set pixel. The sheet is 128 pixels wide
  and 1 to 8 rows of glyphs high (`.M16`, 128 characters) or 1 to 5 rows (`.M08`, 68 characters). The pen still moves
  8 pixels per character (9 / 6 for the small fonts), as the window layouts of the game expect.
  - Without a metrics file the glyphs are in the original order (the first one is the space, then `!`, `"` … as in
    ASCII; `f g h i` hold `Ä Ö Ü ß`, see [texts.md](../spec/formats/texts.md)). A cell with no pixel set keeps the game
    font's glyph (except the space).
  - With a **metrics file** `fonts/<FILE>.json` you draw only the characters you want, in any order:

    ```json
    { "cell_height": 16, "glyphs": "0123456789ÄÖÜ" }
    ```

    `glyphs` lists the characters of the sheet's cells from the top left (only characters of the game's font, upper
    case); `cell_height`, if given, must be the font's. Every character you leave out keeps the game font's glyph.
  - `openA4-cli mod check` warns about the characters (and umlauts) your sheet leaves out; that is fine when you meant
    it, as in the sample mod.
- **Sounds and music:** WAV with uncompressed PCM (8 or 16 bit), Ogg Vorbis, or FLAC in CD format (16 bit, stereo,
  44100 Hz); mono or stereo, 4000 to 48000 Hz, at most 10 minutes (decoding stops there). If one mod has more than one
  file for the same sound, the WAV is used, then the Ogg, then the FLAC. **Loudness** is evened out for you: a sound is
  played as loud as the sound it replaces (the same average level, RMS); a music track is brought to the level of a
  typical CD track (-16 dBFS RMS). The game never boosts by more than 12 dB and never past -1 dBFS peak, so nothing
  clips. Music of other sample rates or in mono is converted to the CD format. A music file that cannot be decoded is
  logged and the CD track plays.
- **PNG files** have exactly one `IHDR` chunk (the first), exactly one `PLTE` chunk (before the image data) and a
  `tRNS` chunk no longer than the palette. The size in the header is checked before the image is unpacked: a file of
  the wrong size is refused without being decoded.

A file that breaks a rule is **not used**: the log names the mod, the file and the values (for example
`sprites/T01.X32/1.png rejected: ...: size 32 x 6, expected 32 x 8`), and the game takes the same file from the
next mod below, or the original.

## Texts

`texts/<language>.json` (`de` or `en`) replaces texts of windows and messages, the remake's own texts, and holds your
mod's own texts:

```json
{
  "fmt":      { "12/3": "NEUER TEXT" },
  "messages": { "DIALH.TXT/5": "DIE BAHN FAEHRT WIEDER." },
  "remake":   { "bank_closed": "DIE BANK HAT HEUTE ZU." },
  "mod":      { "greeting": "WILLKOMMEN" }
}
```

- `fmt`: window layouts in `A4.FMT`, as `"<window>/<line>"` (both counted from 0, the line without the window's
  header). Only lines that show a text can be changed. The new text may be as long as the original, or for a button
  or title as long as its box is wide (8 pixels per character), whichever is more.
- `messages`: message texts (`DIALH.TXT`, `DIALF.TXT`) and speaker titles (`PNAME.TXT`) as `"<FILE>/<record>"`
  (from 0); a message holds up to 77 characters and must fit the message box in at most 4 lines of 32 characters, as
  the original's do; a speaker title holds up to 31.
- `remake`: the windows, buttons and messages the remake adds (options, balance sheet, bank, mod messages …), by id
  (the list is below). A caption may be as long as the longer of its German and English built-in texts; a message
  must fit the box in 3 lines of 32 characters (and, where values are filled in, be no longer than the built-in text).
  Placeholders `%1` … `%9` are the values the game fills in: use only those the built-in text has.
- `mod`: your own texts for scripts and settings (any key).

The game texts (`fmt`, `messages`) follow the menu language: `de.json` when the menu is German, `en.json` when it is
English; switching the language in *Optionen* switches them. The `remake` texts of both files are used for their
language. Only characters of the game's font can be used (lower-case letters, for example, are not in it); a text with
others, or one that does not fit, is rejected and logged, and the original text stays.

<details>
<summary>Ids of the remake's texts (English built-in text)</summary>

<!-- ids: src/app/src/texts.cpp kNames -->
| Id | English | Kind |
|---|---|---|
| `options` | OPTIONS | caption |
| `speed` | GAME SPEED | caption |
| `pause` | PAUSE | caption |
| `pause_hint` | PRESS A KEY OR CLICK | caption |
| `info` | GAME INFO | caption |
| `not_implemented` | NOT IMPLEMENTED YET | message |
| `ok` | OK | caption |
| `close` | CLOSE | caption |
| `on` | ON | caption |
| `off` | OFF | caption |
| `messages` | MESSAGES | caption |
| `clock` | CLOCK | caption |
| `clock_24` | 24 HRS | caption |
| `clock_12` | AM / PM | caption |
| `day_night` | DAY AND NIGHT | caption |
| `language` | LANGUAGE | caption |
| `language_name` | ENGLISH | caption |
| `classic_canvas` | CLASSIC 640X480 | caption |
| `smooth_scrolling` | SMOOTH SCROLLING | caption |
| `edge_scrolling` | EDGE SCROLLING | caption |
| `mouse_wheel` | MOUSE WHEEL | caption |
| `wheel_zoom` | ZOOM | caption |
| `wheel_scroll` | SCROLL | caption |
| `drag_scrolling` | DRAG (MIDDLE BUTTON) | caption |
| `mux_videos` | VIDEOS | caption |
| `music_volume` | MUSIC VOLUME | caption |
| `effects_volume` | EFFECTS | caption |
| `slow` | SLOW | caption |
| `fast` | FAST | caption |
| `sales` | SALES | caption |
| `report` | REPORT | caption |
| `subsidiaries` | SUBSIDIARIES | caption |
| `growth` | GROWTH | caption |
| `stocks` | STOCKS | caption |
| `bank` | BANK | caption |
| `trains_buses` | TRAINS & BUSES | caption |
| `build` | BUILD | caption |
| `project` | PROJECT | caption |
| `rate` | RATE | caption |
| `credit_limit` | CREDIT LIMIT | caption |
| `amount` | AMOUNT | caption |
| `term` | TERM | caption |
| `year_one` | 1 YEAR | caption |
| `years` | YEARS | caption |
| `interest` | INTEREST | caption |
| `loans` | LOANS | caption |
| `due` | DUE | caption |
| `balance_sheet` | BALANCE SHEET | caption |
| `cash` | CASH | caption |
| `land` | LAND | caption |
| `buildings` | BUILDINGS | caption |
| `vehicles` | VEHICLES | caption |
| `shares` | SHARES | caption |
| `total_assets` | TOTAL ASSETS | caption |
| `income_tax` | INCOME TAX | caption |
| `wealth_tax` | WEALTH TAX | caption |
| `liabilities` | LIABILITIES | caption |
| `share_capital` | SHARE CAPITAL | caption |
| `retained_profit` | RETAINED PROFIT | caption |
| `equity` | EQUITY | caption |
| `revenue_ytd` | REVENUE (YEAR) | caption |
| `expenses_ytd` | EXPENSES (YEAR) | caption |
| `profit_ytd` | PROFIT (YEAR) | caption |
| `tax_due` | TAX DUE | caption |
| `bank_closed` | THE BANK IS CLOSED TODAY. | message |
| `no_loan_slot` | YOU ALREADY HAVE FIVE LOANS. | message |
| `game_won` | CONGRATULATIONS! YOU HAVE WON THE GAME. | message |
| `game_lost` | THE GAME IS LOST. | message |
| `game_lost_bankrupt` | LOST: THE CASH IS GONE (BANKRUPT). | message |
| `game_lost_year` | LOST: YEAR 999 HAS ENDED. | message |
| `game_lost_takeover` | LOST: HOSTILE TAKEOVER. AN INVESTOR HOLDS %1 OF THE %2 A-IV SHARES. | message |
| `load_failed` | THE GAME COULD NOT BE LOADED. | message |
| `save_failed` | THE GAME COULD NOT BE SAVED. | message |
| `slot_empty` | THIS SLOT IS EMPTY. | message |
| `classic_save_refused` | THIS GAME USES REMAKE RULES OR MODS AND CANNOT BE LOADED IN CLASSIC. | message |
| `bug_fixes` | PATCHES | caption |
| `gameplay_tweaks` | GAMEPLAY TWEAKS | caption |
| `fixes_profile_all` | PROFILE: ALL FIXES | caption |
| `fixes_profile_none` | PROFILE: NO FIXES | caption |
| `fixes_profile_custom` | PROFILE: CUSTOM | caption |
| `rules_hint_new` | APPLIES TO THE NEXT NEW GAME | caption |
| `rules_hint_running` | RUNNING GAME: GREYED RULES ARE LOCKED | caption |
| `all_off` | ALL OFF | caption |
| `modified_rules` | MODIFIED RULES | caption |
| `original_rules` | ORIGINAL RULES | caption |
| `info_map` | MAP | caption |
| `info_date` | DATE | caption |
| `info_rules` | RULES | caption |
| `map_editor` | MAP EDITOR | caption |
| `classic_restart` | CLASSIC | caption |
| `rules_hint_keys` | N / B: CHANGE RULE   I: PIN   + / -: SCROLL | caption |
| `mods` | MODS | caption |
| `mods_later` | MODS WILL COME WITH A LATER VERSION. | message |
| `mods_changed` | MODS OF THIS GAME ARE MISSING OR CHANGED: | message |
| `main_menu` | MAIN MENU | caption |
| `main_menu_unsaved` | UNSAVED! CLICK AGAIN | caption |
| `mod_suspended` | MOD %1 SUSPENDED: %2. DETAILS IN THE LOG. | message |
| `mod_cause_errors` | %1 SCRIPT ERRORS, LAST IN %2 | caption |
| `mod_cause_budget` | INSTRUCTION BUDGET EXCEEDED IN %1 | caption |
| `mod_cause_memory` | MEMORY CAP EXCEEDED IN %1 | caption |
| `mod_cannot_start` | MOD %1 CANNOT START: %2 | message |
| `mod_not_loaded` | MOD %1 NOT LOADED: %2 | message |
| `ghost_preview` | BUILD PREVIEW | caption |
| `ghost_refused` | NOT POSSIBLE HERE. | message |
| `one_click_messages` | ONE CLICK MESSAGES | caption |
| `right_click_menu` | R-CLICK CLOSES MENU | caption |
| `news_animations` | NEWS ANIMATIONS | caption |
| `demolish` | DEMOLISH | caption |
| `demolish_row` | Demolish | caption |
| `monorail_start` | MONORAIL ONLY FROM PLATFORM 5 OF A TWICE EXPANDED ELEVATED STATION OR FROM ITS TRACK. | message |
| `better_menus` | BETTER MENUS | caption |
| `rule_clamped` | VALUE KEPT WITHIN %1 TO %2 | caption |
| `all_on` | ALL ON | caption |
| `rule_new_game_only` | NEW GAME | caption |
| `rules_legend_usage` | POINT AT A RULE TO SEE ITS DESCRIPTION HERE. A CLICK ON A HEADING KEEPS IT (BLUE), A SECOND CLICK RELEASES IT. | caption |
| `rules_badge_note` | ACTS ONLY WHEN A NEW GAME STARTS | caption |
| `rule_locked` | LOCKED IN THE RUNNING GAME: | caption |
| `rule_lock_new_game` | IT ACTS ONLY WHEN A NEW GAME STARTS. | caption |
| `rule_lock_random` | THE RANDOM SOURCE HOLDS FOR THE WHOLE GAME, OR NO REPLAY WOULD MATCH. | caption |
| `rule_lock_saved` | THE CATALOGUE HOLDS MORE THAN 511 STACKS: WITHOUT THIS RULE THE MAP NO LONGER FITS THE ORIGINAL FORMAT. | caption |
| `rule_lock_project` | A SUPER PROJECT IS PICKED BUT NOT ACCEPTED: ITS COSTS FOLLOW THE CURRENT RULE. | caption |
| `rule_lock_prices` | THE SHARE PRICES WOULD JUMP TO THE OTHER BASE PRICES. | caption |
| `picture_format` | PICTURES | caption |
| `picture_saved` | PICTURE SAVED: %1 IN FOLDER %2 | message |
| `picture_failed` | PICTURE NOT SAVED: %1 | message |
| `portal_question` | BUILD A CONNECTION TO THE OUTSIDE? | caption |
| `portal_cost` | COST: %1 | caption |
| `answer_yes` | YES | caption |
| `answer_no` | NO | caption |
| `rule_lock_money` | THE MONEY IS ABOVE THE CAP WITHOUT THIS RULE: SWITCHING IT OFF WOULD CUT IT. | caption |
| `rule_lock_classic` | CLASSIC: AS IN THE ORIGINAL, THE RULES HOLD FOR THE WHOLE GAME. | caption |
| `texts_missing` | ENGLISH GAME DATA IS MISSING, SO NOT ALL TEXTS ARE IN ENGLISH. IMPORT THE ENGLISH EDITION. | caption |
| `mouse_confine` | MOUSE IN WINDOW | caption |
| `graphics` | GRAPHICS | caption |
| `fullscreen` | FULLSCREEN | caption |
| `windowed` | WINDOW | caption |
| `display_format` | ASPECT RATIO | caption |
| `resolution` | RESOLUTION | caption |
| `keep_display` | KEEP? (%1) | caption |
| `train_outside` | TRAIN OUTSIDE THE MAP | caption |
| `bus_outside` | BUS OUTSIDE THE MAP | caption |
| `bridge_start` | A BRIDGE STARTS AT THE END OF AN ELEVATED LINE OR WITH A BUILD LEVEL (SHIFT + WHEEL). | message |
| `monorail_start_any` | MONORAIL ONLY FROM A PLATFORM OF AN ELEVATED STATION ON LEVEL 4 OR UP, OR FROM ITS TRACK. | message |
| `build_level` | BUILD LEVEL | caption |

</details>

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
  that only the remake uses; DOSBox always starts with 12,500,000 and 1 April year 1. A new game on such a map applies
  them in Modern and marks its save as remake-only; Classic ignores them.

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
  "game": ">=1.0.0"
}
```

Check it with `openA4-cli mod check my_title`, put it into your `mods` folder and start the game (or enable it in
*System > Mods*); or look at it in the asset viewer:
`openA4-viewer --data <your data folder> --mods-dir <folder that holds my_title>` (the window and record numbers of
`A4.FMT` are shown there too).
