# Sound and type (sample mod)

Shows the three kinds of cosmetic content that need no code besides pictures: a font, sounds and texts. All of it is
own work (CC0), made by [`examples/tools/make_sound_and_type_example.py`](../../tools/make_sound_and_type_example.py)
(texts written by hand).

- `fonts/ASC16L.M16.png` + `fonts/ASC16L.M16.json`: ten seven-segment digits for the large 16-pixel font. The metrics
  file lists the characters of the sheet (`"glyphs": "0123456789"`), so every other character keeps the game font's
  glyph. `mod check` warns about the characters (and umlauts) the sheet leaves out; that is intended here.
- `sounds/TURNPAGE.VOC.wav`: the page-turn sound of UMSATZ, BERICHT, FILIALEN and WACHSTUM. The game plays it as loud
  as the sound it replaces.
- `music/TRACK02.ogg`: an 8-second loop for CD track 2, the spring music (music number 1). Mono 22050 Hz Ogg Vorbis:
  the game converts it to CD format and evens out its loudness.
- `texts/en.json`, `texts/de.json`: two of the remake's own texts under `"remake"` (the game speed caption of the
  options window and the message when the bank is closed).

All of it is cosmetic: switch the mod on or off in *System > Mods*, also in a running game; saves never depend on it.
In Classic mode no mod is loaded.

Rules: [Replacing assets](../../../docs/modding/assets.md). Check: `openA4-cli mod check examples/mods/sound_and_type`.
