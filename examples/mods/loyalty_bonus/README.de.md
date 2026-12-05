# Treuebonus (Beispiel-Lua-Mod)

Alle N Monate (Einstellung `interval`, Standard 3) schreibt der Staat `bonus` (Standard 100.000 Einheiten zu 10 DM =
1 Mio. DM) gut und eine Meldung sagt es. Anders aufgebaut als das
[Beispiel Monatlicher Zuschuss](../../../docs/modding/example-monthly-subsidy.md): keine Kassenbedingung, dafür ein
Monatszähler.

| Teil | Wo |
|---|---|
| Ereignis-Handler mit Wirkung | `scripts/main.lua`, `time.month`: `oa4.economy.book` |
| Einstellungen | `mod.json` `settings`, gelesen als `oa4.mod.settings` |
| gespeicherte Daten | `oa4.storage` (`months`, `paid`), gesetzt in `game.init` |
| Meldung | `oa4.messages.show("bonus", ...)`, Text in `texts/en.json` / `texts/de.json` |
| `migrate` | `game.migrate`: Spielstände von 1.0.0 speicherten `count`; 1.1.0 macht daraus `months` und `paid` |

Wirkungen (Buchung, Meldung) gelten gemeinsam nach dem Handler; bei einem Fehler passiert keine von beiden.
Funktionsreferenz: [lua-api.md](../../../docs/modding/lua-api.md). Skript-Mods lädt das Spiel noch nicht (kommt mit
dem Mod-Manager); der Test führt diesen Mod ohne Oberfläche aus.

Prüfen: `openA4-cli mod validate examples/mods/loyalty_bonus`.