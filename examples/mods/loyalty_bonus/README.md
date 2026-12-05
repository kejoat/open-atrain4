# Loyalty bonus (sample Lua mod)

Every N months (setting `interval`, default 3) the state adds `bonus` (default 100,000 units of 10 DM = 1 Mio DM) to
your cash and a message box says so. A different shape than the [monthly subsidy example](../../../docs/modding/example-monthly-subsidy.md):
no cash condition, a month counter instead.

| Part | Where |
|---|---|
| event handler with effect | `scripts/main.lua`, `time.month`: `oa4.economy.book` |
| settings | `mod.json` `settings`, read as `oa4.mod.settings` |
| saved data | `oa4.storage` (`months`, `paid`), set in `game.init` |
| message | `oa4.messages.show("bonus", ...)`, text in `texts/en.json` / `texts/de.json` |
| `migrate` | `game.migrate`: saves of 1.0.0 stored `count`; 1.1.0 turns it into `months` and `paid` |

Effects (booking, message) are applied together after the handler returns; if it raises an error neither happens.
Function reference: [lua-api.md](../../../docs/modding/lua-api.md), sandbox rules: [scripting.md](../../../docs/modding/scripting.md).
Script mods are not loaded by the game yet (they come with the mod manager); the test runs this mod headless.

Check: `openA4-cli mod validate examples/mods/loyalty_bonus`.