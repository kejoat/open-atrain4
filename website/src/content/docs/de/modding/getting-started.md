---
title: Erste Schritte mit Mods
description: "Die ersten beiden OpenA4-Mods Schritt für Schritt: ein Datenmod, der Bahnhöfe billiger macht, und ein Lua-Mod, der einen Bonus zahlt; dann prüfen, installieren und weitergeben."
sidebar:
  order: 5.2
  label: "Erste Schritte mit Mods"
---

Diese Seite baut die beiden Beispiel-Mods aus [`examples/mods`](https://github.com/kejoat/open-atrain4/blob/main/examples/mods/README.de.md) von Grund auf:
zuerst einen **Datenmod**, der den Unterhalt von Bahnhöfen senkt, dann einen **Lua-Mod**, der alle paar Monate einen
Bonus zahlt. Nötig sind ein Texteditor und OpenA4; für den ersten Teil braucht es keine Programmierkenntnisse.
English version: [English](/open-atrain4/modding/getting-started/).

Die Dateien sind dieselben wie in der englischen Fassung; Texte und Namen in `mod.json` stehen dort zweisprachig.
Die Referenzseiten, auf die verwiesen wird, sind englisch.

## Was man braucht

- **OpenA4**, eingerichtet mit der eigenen Kopie des Spiels (siehe [README](https://github.com/kejoat/open-atrain4/blob/main/README.md)).
- **`openA4-cli`**, das Kommandozeilenwerkzeug neben dem Spiel: `openA4-cli.exe` im Programmordner unter Windows,
  `./OpenA4-<version>-x86_64.AppImage --cli` unter Linux, `local/build/<preset>/src/cli/openA4-cli` beim Selbstbauen.
  Unten steht kurz `openA4-cli`.
- Einen **Arbeitsordner** für den Mod, z. B. `my_mods/`.
- Den **Mods-Ordner**, in dem das Spiel nach Mods sucht ([packages.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/packages.md)):

  | System | Ordner |
  |---|---|
  | Windows | `%APPDATA%\OpenA4\mods` |
  | Linux | `~/.local/share/OpenA4/mods` (oder `$XDG_DATA_HOME/OpenA4/mods`) |
  | Portable Installation | `userdata/mods` neben dem Programm |

Alle Dateien als **UTF-8** speichern (das tun moderne Editoren von selbst). JSON erlaubt keine Kommentare und kein
Komma nach dem letzten Eintrag.

## Teil 1: ein Datenmod (billigere Bahnhöfe)

Ein Datenmod ändert das Spiel ohne Code. Dieser senkt den täglichen Unterhalt der Bahnhöfe von 3 / 5 / 3 auf
1 / 2 / 1 (kleiner Bahnhof, großer Bahnhof, je Erweiterung; in Einheiten von 10 DM).

### 1. Ordner und `mod.json`

Den Ordner `my_mods/cheap_stations/` anlegen und darin die Datei `mod.json`:

```json
{
  "manifest": 1,
  "id": "cheap_stations",
  "name": { "en": "Cheap stations", "de": "Billige Bahnhöfe" },
  "description": {
    "en": "Sample data mod: cuts the daily upkeep of stations and bus stops to about a third.",
    "de": "Beispiel-Datenmod: senkt die täglichen Unterhaltskosten von Bahnhöfen und Bushaltestellen auf etwa ein Drittel."
  },
  "version": "1.0.0",
  "authors": ["OpenA4 contributors"],
  "license": "CC0-1.0",
  "game": "*",
  "contents": {
    "rules": ["rules/upkeep.json"]
  },
  "tags": ["rules", "texts"]
}
```

- `manifest` ist immer `1`. `id` ist der eindeutige Name des Mods: Kleinbuchstaben, Ziffern und `_`, am Anfang ein
  Buchstabe. Der Ordner heißt am besten genauso.
- `name` und `description` zeigt die Mod-Verwaltung im Spiel an, je Sprache.
- `version` hat die Form *Haupt.Neben.Korrektur*; bei jeder veröffentlichten Änderung erhöhen.
- `authors` und `license` sind frei wählbar ([Lizenz eines Mods](/open-atrain4/de/modding/mods-overview/#lizenz-eines-mods)).
- `game` sagt, mit welchen OpenA4-Versionen der Mod läuft; `"*"` heißt mit allen.
- `contents.rules` nennt die Regeldateien aus dem nächsten Schritt.

Alle Felder erklärt [manifest.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/manifest.md).

### 2. Der Regel-Patch

`my_mods/cheap_stations/rules/upkeep.json` anlegen:

```json
{
  "set": {
    "economy.upkeep.station.small": 1,
    "economy.upkeep.station.large": 2,
    "economy.upkeep.station.extra": 1
  }
}
```

Jede Zeile setzt einen **Regelschlüssel** auf eine ganze Zahl. Alle Schlüssel mit ihrem erlaubten Bereich stehen in
[rules.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/rules.md) (oder `openA4-cli mod rules` aufrufen). Eine Datei gilt ganz oder gar nicht: ein falscher
Schlüssel oder ein Wert außerhalb des Bereichs, und die ganze Datei entfällt. Darum prüfen (Schritt 4).

### 3. Eigene Texte (freiwillig)

Ein Mod kann eigene Texte mitbringen, deutsch und englisch. `my_mods/cheap_stations/texts/en.json`:

```json
{
  "mod": {
    "about": "STATION UPKEEP IS CUT TO ABOUT A THIRD."
  }
}
```

und `my_mods/cheap_stations/texts/de.json`:

```json
{
  "mod": {
    "about": "DIE UNTERHALTSKOSTEN DER BAHNHÖFE SINKEN AUF CA. EIN DRITTEL."
  }
}
```

Die Schrift des Spiels kennt **nur Großbuchstaben** (dazu Ziffern, Satzzeichen und Umlaute); Texte also in
Großbuchstaben schreiben. Ein Zeichen, das die Schrift nicht hat, wird gemeldet. Mit `texts/<sprache>.json` lassen
sich auch die Texte des Spiels ersetzen ([assets.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md#texts)).

### 4. Prüfen

```
openA4-cli mod check my_mods/cheap_stations
```

Die letzte Zeile sagt `OK` oder `FAILED`; jedes Problem ist eine Zeile mit Datei, Stelle in der Datei und Grund. Für
diesen Mod sieht das so aus:

```
mod check 'cheap_stations' 1.0.0 (my_mods/cheap_stations)
  info    package: 4 file(s), mod.json valid, package hash ...
  info    compat: loads in OpenA4 ...
  info    rules: 1 of 1 file(s) applied, 3 key(s) set, 3 key(s) differ from vanilla
  info    texts: texts/en.json, 1 text(s)
  info    texts: texts/de.json, 1 text(s)
my_mods/cheap_stations: OK, 0 error(s), 0 warning(s)
```

Was `mod check` alles prüft, steht in [Mod prüfen](/open-atrain4/de/modding/mod-check/).

### 5. Installieren und spielen

Den Ordner `cheap_stations` in den Mods-Ordner kopieren (so dass `mods/cheap_stations/mod.json` existiert) und OpenA4
starten. Unter **System → Mods** steht der Mod auf **ON**. Regel-Patches ändern das Spiel selbst und gelten deshalb ab
dem **nächsten neuen Spiel**: eins starten und einen Bahnhof bauen; der tägliche Unterhalt ist jetzt niedriger. Der
Spielstand merkt sich den Mod: Ein Spiel, das mit ihm begann, behält ihn, eines ohne ihn bleibt ohne.

Ohne das Spiel zu starten, zeigt `openA4-cli mod list --mods-dir my_mods`, was es mit dem Mods-Ordner tun wird: jeder Mod
steht als `on` (mit Ladereihenfolge) oder mit dem Grund, warum er nicht geladen wird.

## Teil 2: ein Lua-Mod (Treuebonus)

Ein Lua-Mod führt ein kleines Skript im Spiel aus. Dieses zahlt alle paar Monate einen Bonus und zeigt eine Meldung.
Wer noch nie Lua geschrieben hat: Die ersten Kapitel des [Lua-5.5-Handbuchs](https://www.lua.org/manual/5.5/) reichen;
das Skript unten braucht nur `local`, Funktionen, `if` und Rechnen.

:::note[Von Lua 5.4 umsteigen?]
OpenA4 nutzt **Lua 5.5**. Was auffallen kann: Die Variable einer `for`-Schleife ist schreibgeschützt (zum Ändern
erst mit `local i = i` kopieren); `global` ist ein reserviertes Wort (keine Variable und kein Feld darf so heißen, und
die neuen `global`-Deklarationen machen nicht deklarierte Namen zum Fehler); Kommazahlen werden mit allen Stellen
ausgegeben, die zum Zurücklesen nötig sind (`tostring(1/3)` ist `0.33333333333333331`); `error()` ohne Wert liefert
die Meldung `<no error object>`; neu ist `table.create`. Die ganze Liste steht (englisch) in
[scripting.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/scripting.md#lua-55-what-changed-from-54);
`mod check` meldet beide Sprachänderungen mit der Zeile.
:::

### 1. `mod.json`

`my_mods/loyalty_bonus/mod.json`:

```json
{
  "manifest": 1,
  "id": "loyalty_bonus",
  "name": { "en": "Loyalty bonus", "de": "Treuebonus" },
  "description": {
    "en": "Sample Lua mod: every few months the state adds a bonus to your cash and says so.",
    "de": "Beispiel-Lua-Mod: alle paar Monate schreibt der Staat einen Bonus gut und meldet es."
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
      "id": "bonus",
      "type": "int",
      "default": 100000,
      "min": 1000,
      "max": 10000000,
      "name": { "en": "Bonus (x 10 DM)", "de": "Bonus (x 10 DM)" }
    },
    {
      "id": "interval",
      "type": "int",
      "default": 3,
      "min": 1,
      "max": 12,
      "name": { "en": "Paid every N months", "de": "Ausgezahlt alle N Monate" }
    }
  ],
  "tags": ["scripts", "cheats"]
}
```

Neu gegenüber Teil 1:

- `api` ist die Version der Lua-API, für die das Skript geschrieben ist ([lua-api.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/lua-api.md)); Pflicht, sobald
  ein Mod Skripte hat.
- `contents.scripts.sim` ist das Skript, das in der Simulation des Spiels läuft („sim-Kontext").
- `settings` sind Optionen, die der Spieler vor einem neuen Spiel in der Mod-Verwaltung ändern kann; das Skript liest
  sie.

### 2. Das Skript

`my_mods/loyalty_bonus/scripts/main.lua`:

```lua
-- Loyalty bonus: every "interval" months the state pays the "bonus" setting and a message box says so.
-- Cash and the setting are in units of 10 DM.
local settings = oa4.mod.settings

-- oa4.storage is the only state that survives a save; plain Lua variables are lost on load.
oa4.on("game.init", function(ctx)
  oa4.storage.months = 0 -- months seen so far
  oa4.storage.paid = 0 -- total paid, in units of 10 DM
end)

-- time.month runs on the 1st of a month. The effects below are applied together after the handler returns, so an
-- error in this function books and shows nothing.
oa4.on("time.month", function(ev)
  oa4.storage.months = oa4.storage.months + 1
  if oa4.storage.months % settings.interval ~= 0 then
    return
  end
  oa4.economy.book("subsidiaries", "income", settings.bonus)
  oa4.storage.paid = oa4.storage.paid + settings.bonus
  -- Message arguments are integers; the texts show them in DM, so multiply the unit of 10 DM back.
  oa4.messages.show("bonus", settings.bonus * 10, oa4.storage.paid * 10)
  oa4.log.info("bonus paid", ev.year, ev.month, oa4.storage.paid)
end)
```

Was passiert:

- Das Skript läuft einmal, wenn ein Spiel beginnt. Es **meldet nur Handler an**, mit `oa4.on(hook, function)`; das
  Spiel ruft sie später auf. Alle Hooks stehen in [lua-api.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/lua-api.md#hooks).
- `game.init` läuft bei einem neuen Spiel und füllt `oa4.storage`, die Tabelle, die **mit dem Spielstand gespeichert**
  wird. Alles andere (die Variable `settings`, andere lokale Variablen) wird beim Laden neu aufgebaut. Alles, was für
  den Spielverlauf zählt, gehört deshalb in `oa4.storage` ([determinism.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/determinism.md)).
- `time.month` läuft am 1. jedes Monats. `oa4.economy.book` bucht eine Einnahme, `oa4.messages.show` zeigt den eigenen
  Text `bonus` in einer Meldung (mit `%1` und `%2` ersetzt), `oa4.log.info` schreibt eine Zeile ins Log.

### 3. Die Texte

`my_mods/loyalty_bonus/texts/en.json`:

```json
{
  "mod": {
    "bonus": "LOYALTY BONUS OF %1 DM PAID. TOTAL SO FAR: %2 DM."
  }
}
```

`my_mods/loyalty_bonus/texts/de.json`:

```json
{
  "mod": {
    "bonus": "TREUEBONUS VON %1 DM AUSGEZAHLT. BISHER INSGESAMT: %2 DM."
  }
}
```

### 4. Prüfen

```
openA4-cli mod check my_mods/loyalty_bonus
```

Zusätzlich zu Teil 1 lädt die Prüfung das Skript in der Lua-Sandbox des Spiels, sucht darin nach typischen Fehlern und
**spielt es**: etwa vier Monate eines Testspiels ohne Karte, dreimal, davon einmal in der Mitte gespeichert und neu
geladen, und vergleicht die Ergebnisse zu jeder Spielstunde. Am Ende steht:

```
  info    scripts: scripts/main.lua loads in the sim sandbox
  info    lint: 1 Lua file(s)
  info    determinism: 120 day(s) to 001-07-30 00:00 on a synthetic economy, twice and with a save/load at ...: identical (1 message(s), ...)
my_mods/loyalty_bonus: OK, 0 error(s), 0 warning(s)
```

Zum Ausprobieren einen Fehler einbauen: im `time.month`-Handler `oa4.storage.months` durch eine lokale Variable
ersetzen (`local months = 0` oben, `months = months + 1` im Handler). `mod check` warnt dann vor der Zeile
(`state-outside-storage`) und der Determinismus-Lauf schlägt fehl: Nach dem Speichern und Laden beginnt die Zählung
von vorn.

### 5. Installieren, testen, Log lesen

`loyalty_bonus` in den Mods-Ordner kopieren, ein neues Spiel starten und bis zum 1. Juli warten:
Eine Meldung sagt, dass der Bonus gezahlt wurde. (`time.month` läuft, wenn ein neuer Monat beginnt, also am 1. Mai, Juni,
Juli, ...; der 1. April am Start eines neuen Spiels ist kein Monatswechsel, daher steht der Zähler am 1. Juli auf 3.) Die Einstellungen lassen sich vor einem neuen Spiel unter
**System → Mods → Settings** ändern.

Geht in einem Skript etwas schief, läuft das Spiel weiter: Der Fehler steht im Log mit Mod, Hook, Spieldatum und
Lua-Traceback, und nach drei Fehlern wird der Mod mit einer Meldung angehalten
([scripting.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/scripting.md#errors-and-the-log)). Zeilen aus `print` und `oa4.log.*` landen ebenfalls im Log; mit
`--log-level info,mods.loyalty_bonus=trace` beim Start zeigt das Log alles, was der Mod tut.

### 6. Später ändern: `migrate`

Speichert eine neue Version des Mods ihre Daten anders, haben alte Spielstände noch das alte `oa4.storage`. Der
Handler `game.migrate` wandelt es beim Laden um (nur wenn die Version des Mods von der abweicht, die den Spielstand
geschrieben hat). Version 1.0.0 des Beispiels speicherte nur `count` (die Zahl der
Zahlungen); Version 1.1.0 rechnet es um:

```lua
oa4.on("game.migrate", function(ctx, from_version, storage)
  if from_version == "1.0.0" then
    local count = storage.count or 0
    return { months = count * settings.interval, paid = count * settings.bonus }
  end
  return storage
end)
```

Der Handler gehört in die `scripts/main.lua` desselben Mods, hinter die anderen `oa4.on(...)`-Handler (die Reihenfolge
ist egal; er muss nur in der Datei stehen, die beim Start läuft). `mod check` führt ihn von selbst nicht aus, weil sein
Testspiel immer die aktuelle Version hat. Ohne Spiel testet man ihn so:

```
openA4-cli mod check my_mods/loyalty_bonus --migrate-from 1.0.0
```

Die Prüfung speichert das Testspiel, markiert den Spielstand als von 1.0.0 geschrieben, lädt ihn (der Handler läuft) und
spielt weiter; die Zeile `info    migrate: ...` zeigt das Storage davor und danach, ein Fehler im Handler lässt die
Prüfung scheitern.

Das vollständige Beispiel (mit diesem Handler) ist [`examples/mods/loyalty_bonus`](https://github.com/kejoat/open-atrain4/blob/main/examples/mods/loyalty_bonus/README.de.md).

## Weitergeben

Den **Inhalt** des Mod-Ordners in eine Zip-Datei packen (so dass `mod.json` oben in der Zip liegt, nicht in einem
Unterordner), sie nach dem Mod benennen (`loyalty_bonus.zip`) und die Zip noch einmal prüfen. In `my_mods`:

```
# Windows, PowerShell 7 (pwsh)
Compress-Archive -Path .\loyalty_bonus\* -DestinationPath .\loyalty_bonus.zip

# Linux / macOS
(cd loyalty_bonus && zip -r ../loyalty_bonus.zip .)

openA4-cli mod check loyalty_bonus.zip
```

Die alte Windows PowerShell 5.1 (`powershell.exe`) schreibt Backslashes in die Zip, die `mod check` ablehnt; `pwsh`
oder im Explorer *Senden an > ZIP-komprimierter Ordner* auf die Dateien im Ordner verwenden.

Spieler legen die Zip so, wie sie ist, in ihren Mods-Ordner. Packen, die Regeln für Zips und eine Checkliste vor dem
Veröffentlichen stehen in [Mod prüfen](/open-atrain4/de/modding/mod-check/).

## Wie es weitergeht

- Andere Zahlen ändern: [rules.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/rules.md) und [rule-patches.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/rule-patches.md).
- Bilder, Klänge, Texte ersetzen, Karten hinzufügen: [assets.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md).
- Größere Grafik und Echtfarben-Grafik, die Nacht und Jahreszeiten folgt: [HD-Grafik und Palettenfarben](/open-atrain4/de/modding/hd-colours/).
- Mehr Hooks und Funktionen: [lua-api.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/lua-api.md); die Regeln der Sandbox: [scripting.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/scripting.md); ein
  zweites kommentiertes Beispiel: [example-monthly-subsidy.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/example-monthly-subsidy.md).
- Vor dem Veröffentlichen: [determinism.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/determinism.md) und [Mod prüfen](/open-atrain4/de/modding/mod-check/).
