---
title: Translating the remake
description: How to add a language to OpenA4 with a language pack, a plain text file that translates the remake's own texts, and how to check it.
sidebar:
  order: 5.5
  label: "Translations"
---

OpenA4 comes in German and English. A **language pack** adds another language for everything the remake itself shows:
the Optionen rows, the Patches and Spielregeln pages, notes and added buttons. A pack is **one plain text file**: no
code, and none of the game's own data.

The original game's menus, messages and windows come from your copy of the game, in German or English, and are not part
of a pack. A few remake labels (the overlay names, the keybindings window) are not in the text table yet and follow the
German or English setting.

## Make a pack

1. Write the template: `openA4-cli language template --out fr.txt`. It lists every text of the remake with its English
   wording.
2. Set `pack.language = fr` (the code, also the file name) and `pack.name = Francais` (what Optionen shows), then translate the
   text after each `=`. **Delete a line you do not translate**: it stays as built in.
3. Put the file into the `languages` folder of the user data folder (next to `mods` and `saves`).
4. In the game choose it in Optionen under **LANGUAGE PACK**. The button steps through the files it finds; OFF means
   none. It applies at once and is remembered. A Classic run never uses a pack.
5. Check it with `openA4-cli language check fr.txt`: unknown keys, wrong placeholders, texts that do not fit and letters
   the font cannot show. Exit code 1 means an entry was rejected.

## File format

UTF-8, one `key = text` per line, `#` for comments. `\n` in a text is a line break, `\` a backslash.

| Line | Meaning |
|---|---|
| `pack.language = fr` | the code, 1 to 16 letters, digits or `-`; the file name is used when the line is missing |
| `pack.name = Francais` | the name in Optionen, at most 24 characters |
| `bank_closed = ...` | the text with that id (all ids are in the template) |

## What the check looks at

| Check | Result |
|---|---|
| Unknown key | warning, ignored |
| Key twice | warning, the later line counts |
| A placeholder `%1` to `%9` the original does not have | error, the entry is dropped; keep each `%1` where it stands in English |
| A message text longer than 3 lines of 32 characters | error, the entry is dropped |
| A letter without a glyph in the game's font | warning, shown as `?` |
| A caption more than 1.5 times as long as the built-in one | warning, it may not fit its button |

## Letters

The game's fonts have A to Z, digits, some punctuation and the German umlauts. A pack text is upper-cased and common
accents are dropped (e with an accent becomes E, c-cedilla C, n-tilde N, some Polish letters their base letter); the
German umlauts and the sharp s (SS) stay as they are. Anything else, such as Greek, Cyrillic or Japanese, shows as `?`
for now. Such languages need a font that a later version brings.

The same page for translators, with the technical details, is in the
[repository](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/translations.md).
