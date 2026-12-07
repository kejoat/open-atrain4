# 0012: Menu language and where the game keeps player data

- Date: 2026-12-04
- Status: accepted (owner)

## Language

The remake's own menus (extras/options, mod browser, settings, installer, messages) exist in **German and English**.
Default: the language of the imported edition; switchable in the System menu. The original game texts come from the
imported editions (amended 2026-12-07, below).

### Original windows in the menu language (owner decision 2026-12-07, issue #169)

With menus in another language than the imported data, the original windows show the menu language too, each window
in one language (never a mix of both):

1. If an edition in the menu language is imported as well (e.g. the US CD or the English floppy next to the German
   CD), its original texts (`A4.FMT` windows, `DIALH.TXT`, `PNAME.TXT`) are read at run time and used. Nothing is
   shipped. The importer already keeps several editions side by side (`editions/<id>/`, manifest `language`), so no
   extra import option was needed: the first imported edition in that language is the text source.
2. If not, the remake ships its **own** English translations for short window labels only (column heads, field names,
   months, the year letter, button captions) of the windows whose content the remake draws (Spielinfo, Filialen,
   Wachstum, Bank) and the clock: a small project-authored table (`own_english_label_table`). Long or creative texts
   (messages, dialogues, news, advisor lines) are never translated by the project; they stay in the data's language,
   and so does every window without own labels. There are no own German labels.
3. Switching the menus to a language without its game data shows a short note once per switch.
4. Classic keeps the language of the imported data, unchanged and pixel-exact.
5. Text inside pictures (`.256` files) stays as drawn.

Details: [`docs/spec/ui.md` 8.5](../spec/ui.md).

## Player data

Saves, settings, logs, crash reports and mods live in a **per-user folder**: Windows `%APPDATA%\OpenA4`, Linux
`~/.local/share/OpenA4` (XDG). Optional **portable mode** (everything next to the executable, e.g. for USB sticks or
testing), switched on by a marker file next to the executable.
