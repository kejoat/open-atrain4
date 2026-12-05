# Example: the "monthly subsidy" Lua mod

A complete small script mod: on the 1st of every month, while the company's cash is below a threshold, the state pays
a subsidy and a message box says so. The player sets the amount and the threshold. It shows an event handler with an
effect, settings, own texts, a message, saved data (`oa4.storage`) and a migration of old saves.

The files are in the repository under `tests/scripting/mods/monthly_subsidy/` (CC0, copy them freely); a test runs the
mod in a simulated game and checks every step described here. Function reference: [lua-api.md](lua-api.md), rules of
the sandbox: [scripting.md](scripting.md), the manifest: [manifest.md](manifest.md).

## Files

```text
monthly_subsidy/
  mod.json           manifest: id, version, API, script, settings
  scripts/main.lua   the script (sim context)
  texts/en.json      the message text in English
  texts/de.json      ... and in German
```

### `mod.json`

`"api": "1.0"` is the Lua API the mod was written for; `contents.scripts.sim` names the script. Settings are
integers in units of 10 DM, like the game's cash.

```json
{
  "manifest": 1,
  "id": "monthly_subsidy",
  "name": { "en": "Monthly subsidy", "de": "Monatlicher Zuschuss" },
  "description": {
    "en": "Pays a subsidy on the 1st of every month while the company's cash is low.",
    "de": "Zahlt am Monatsersten einen Zuschuss, solange die Firma wenig Geld hat."
  },
  "version": "1.1.0",
  "authors": ["OpenA4 contributors"],
  "license": "CC0-1.0",
  "game": "*",
  "api": "1.0",
  "contents": {
    "scripts": { "sim": "scripts/main.lua" }
  },
  "settings": [
    {
      "id": "amount",
      "type": "int",
      "default": 100000,
      "min": 1000,
      "max": 10000000,
      "name": { "en": "Subsidy (x 10 DM)", "de": "Zuschuss (x 10 DM)" }
    },
    {
      "id": "threshold",
      "type": "int",
      "default": 1000000,
      "min": 0,
      "max": 100000000,
      "name": { "en": "Paid below cash of (x 10 DM)", "de": "Gezahlt unter einem Kassenstand von (x 10 DM)" }
    }
  ],
  "tags": ["scripts", "cheats"]
}
```

### `scripts/main.lua`

```lua
-- Monthly subsidy (sample Lua mod, docs/modding/example-monthly-subsidy.md): on the 1st of every month, if the
-- company's cash is below the "threshold" setting, the state pays the "amount" setting and a message box says so.
local settings = oa4.mod.settings

-- New game: start counting. oa4.storage is saved with the game.
oa4.on("game.init", function(ctx)
  oa4.storage.payments = 0
  oa4.storage.paid = 0
end)

-- Saves of version 1.0.0 counted only the payments; 1.1.0 also keeps the total paid.
oa4.on("game.migrate", function(ctx, from_version, storage)
  if from_version == "1.0.0" then
    storage.paid = (storage.payments or 0) * settings.amount
  end
  return storage
end)

-- time.month runs on the 1st of a month at 0:00; the cash is in units of 10 DM.
oa4.on("time.month", function(ev)
  if oa4.cash() >= settings.threshold then
    return
  end
  oa4.economy.book("subsidiaries", "income", settings.amount)
  oa4.storage.payments = oa4.storage.payments + 1
  oa4.storage.paid = oa4.storage.paid + settings.amount
  oa4.messages.show("paid", settings.amount * 10)
  oa4.log.info("subsidy", oa4.storage.payments, "paid on", ev.year, ev.month)
end)
```

- `time.month` is an event: it runs at the end of the tick in which the new month began, before the game checks for
  bankruptcy, so a subsidy on 1 June can still save a company that the tax payment would ruin.
- `oa4.economy.book` and `oa4.messages.show` are effects: they are checked and applied together after the handler
  returns. If the handler raised an error, neither would happen.
- `oa4.storage` is saved with the game. The counter `paid` was added in version 1.1.0; `game.migrate` fills it for
  saves of 1.0.0, so the mod's data stays consistent.

### `texts/en.json` and `texts/de.json`

Texts may use only characters of the game's font (capitals, digits, punctuation, umlauts); `%1` is replaced by the
first value given to `oa4.messages.show`.

```json
{
  "mod": {
    "paid": "THE STATE PAYS YOU A SUBSIDY OF %1 DM.",
    "total": "SUBSIDIES SO FAR: %1"
  }
}
```

```json
{
  "mod": {
    "paid": "DER STAAT ZAHLT IHNEN EINEN ZUSCHUSS VON %1 DM.",
    "total": "ZUSCHÜSSE BISHER: %1"
  }
}
```

## Trying it

`openA4-cli mod check tests/scripting/mods/monthly_subsidy` checks the package, loads the script and plays it on a
test game ([mod-check.md](mod-check.md)). To play it, copy the folder into your mods folder and start a new game
([getting-started.md](getting-started.md)). The test `oa4_tests "[sample]"` runs the mod headless: with the threshold
above the cash it pays on 1 May, 1 June and 1 July, shows *THE STATE PAYS YOU A SUBSIDY OF ... DM.* each time and
ends with `{"s:paid":600000,"s:payments":3}` in its saved data (amount 200,000).

More templates: the [sample mods](../../examples/mods/README.md) (a data mod with a rule patch and own texts, and a Lua mod with a month counter) in examples/mods/.
