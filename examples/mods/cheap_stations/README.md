# Cheap stations (sample data mod)

Cuts the daily upkeep of stations and bus stops from 3 / 5 / 3 to 1 / 2 / 1 (small station, large station, per
extension). No code: the numbers are rule keys ([rules.md](../../../docs/modding/rules.md)) set in
`rules/upkeep.json`; see [rule-patches.md](../../../docs/modding/rule-patches.md) for how patches merge.

- `mod.json`: manifest; `contents.rules` lists the patch file.
- `rules/upkeep.json`: `{"set": {key: integer}}`. A file is applied all or nothing, so one typo skips the whole file
  (and is logged); `openA4-cli mod rules` lists the valid keys and ranges.
- `texts/en.json`, `texts/de.json`: the mod's own texts under `"mod"` (capitals, digits, punctuation and umlauts only:
  the game's font has no lower case). Data mods without a script can ship them for the mod manager and for other
  mods; a Lua mod would show them with `oa4.messages.show`.

The patch changes the game rules, so it applies to the next new game and changes the rules hash. Every mod that sets
the same key conflicts: the later one in the load order wins.

Check: `openA4-cli mod validate examples/mods/cheap_stations`.