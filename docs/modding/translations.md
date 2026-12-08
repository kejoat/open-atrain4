# Translating the remake (language packs)

OpenA4 ships in German and English. A **language pack** adds another language for the texts the remake itself shows:
the Optionen rows, the Patches and Spielregeln pages, the notes and the buttons it adds. A pack is one plain text file;
no code, no game data.

**What a pack covers.** Only the texts of the remake's own text table (`app::Text`, the list in the template). The
original game's menus, messages and windows come from your edition of the game in German or English and are not part
of a pack. A few remake labels are still fixed in the code (the overlay names, the keys window); they follow the German
or English setting.

## Make a pack

1. Write the template: `openA4-cli language template --out fr.txt` (every text with its English wording; it contains
   only the remake's own texts).
2. Edit `pack.language = fr` (the code, also the file name `fr.txt`) and `pack.name = Francais` (shown in Optionen), then
   translate the text after each `=`. Delete a line you do not translate: it stays as built in (English or German).
3. Put the file into the `languages` folder of the user data folder (next to `mods` and `saves`; the game creates it).
4. Choose it in Optionen under **LANGUAGE PACK** (the button steps through the files it finds; AUS = none). It applies
   at once and is stored in `openA4.json` as `"language_pack": "fr"`. It is off in a Classic run.
5. Check it: `openA4-cli language check fr.txt` lists unknown keys, wrong placeholders, texts that do not fit and
   letters the font cannot show. Exit code 1 means an entry was rejected.

## File format

UTF-8 text, one `key = text` per line. `#` starts a comment. `\n` in a text is a line break, `\` a backslash.

| Line | Meaning |
|---|---|
| `pack.language = fr` | the code (1..16 letters, digits, `-`); the file name is used when the line is missing |
| `pack.name = Francais` | the name Optionen shows (24 characters at most) |
| `bank_closed = ...` | the text with that id (the ids are in the template) |

## Rules the check applies

| Check | Result |
|---|---|
| Unknown key | warning, ignored |
| Key twice | warning, the later line counts |
| Placeholder `%1`..`%9` the original text does not have | error, the entry is dropped (keep the `%1` where it is in English) |
| A message-box text longer than 3 lines of 32 characters | error, the entry is dropped |
| A letter without a glyph in the game's font | warning, shown as `?` |
| A caption much longer than the built-in text (more than 1.5 times) | warning: it may not fit its button |

## Letters

The game's fonts have A-Z, the digits, some punctuation and the German umlauts. A pack text is upper-cased and the
accents are dropped: `e`/`e-acute`/`e-grave` become E, `c-cedilla` C, `n-tilde` N, `oe`-ligature OE, a few Polish letters
(a, c, e, l, n, s, z with ogonek, acute or stroke) their base letter; the German umlauts and the sharp s (SS) keep their
usual form. Everything else (Greek, Cyrillic, Japanese, ...) shows as `?`; those languages need a font that comes with
a later version.

## Limits

- A language pack never touches the text of the game's own files.
- Overlay names, the keybindings window and a few labels are not in the text table yet.
- The pack is a process-wide choice; the German or English setting still decides the original game's language.
