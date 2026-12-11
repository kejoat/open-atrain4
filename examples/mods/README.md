# Sample mods

Five small mods to copy and change. All are CC0: use them as the start of your own mod. They contain only their own
content, no files of the original game. German version: [README.de.md](README.de.md).

| Mod | Kind | Shows |
|---|---|---|
| [`cheap_stations`](cheap_stations/README.md) | data mod | a rule patch and own texts (de + en) |
| [`loyalty_bonus`](loyalty_bonus/README.md) | Lua mod | an event handler with an effect, a setting, saved data, a message and `migrate` |
| [`hd_colours`](hd_colours/README.md) | art mod | the layout and alpha rules of true-colour HD sprites ([guide](../../docs/modding/hd-colours.md)) |
| [`display_presets`](display_presets/README.md) | display mod | two parameter presets for the screen effects ([guide](../../docs/modding/display-presets.md)) |
| [`sound_and_type`](sound_and_type/README.md) | asset mod | a partial font with metrics, a sound, a music track (Ogg Vorbis) and the remake's texts ([rules](../../docs/modding/assets.md)) |

Try one: `openA4-cli mod check examples/mods/cheap_stations` ([mod-check.md](../../docs/modding/mod-check.md)); the
[getting started guide](../../docs/modding/getting-started.md) builds both mods step by step. To install it, copy the folder (or a zip of its
contents) into your `mods` folder ([packages](../../docs/modding/packages.md)). The automated test
`tests/scripting/example_mods_test.cpp` loads both headless, as folder and as zip, and checks their effect.