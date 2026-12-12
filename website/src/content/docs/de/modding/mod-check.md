---
title: Einen Mod prüfen und packen
description: "openA4-cli mod check - was der Befehl prüft, wie man seine Ausgabe liest, der Determinismus-Lauf, die Lint-Regeln, das Packen als Zip und eine Checkliste vor dem Veröffentlichen."
sidebar:
  order: 5.3
  label: "Mod prüfen"
---

`mod check` ist der eine Befehl, den man vor dem Installieren, Weitergeben oder Veröffentlichen eines Mods ausführt. Er
prüft alles, was sich ohne die Originaldaten des Spiels prüfen lässt, vom Manifest bis zu einem kurzen Testspiel mit dem
eigenen Skript. Er ändert nie Dateien. English version: [English](/open-atrain4/modding/mod-check/). Die
Referenzseiten, auf die verwiesen wird, sind englisch.

```
openA4-cli mod check <folder or .zip> [--days N] [--strict] [--migrate-from <version>] [--editions <dir>]
```

| Option | Bedeutung |
|---|---|
| `--days N` | Länge des Determinismus-Laufs in Spieltagen (Standard 120, 0 bis 3650; 0 überspringt ihn) |
| `--strict` | Warnungen lassen die Prüfung ebenfalls scheitern (für ein Release oder einen CI-Job) |
| `--migrate-from <version>` | testet zusätzlich `game.migrate`: Ein Spielstand, der von dieser Version des Mods „geschrieben" wurde, wird im Testspiel geladen und der Handler läuft (siehe [unten](#gamemigrate-testen)) |
| `--editions <dir>` | weitere Editionslisten für die Prüfung auf Originaldateien (die eingebauten werden immer benutzt) |

**Exit-Code:** 0 = keine Fehler (Warnungen sind erlaubt, außer mit `--strict`), 1 = die Prüfung hat Fehler gefunden (oder
mit `--strict` Warnungen), 2 = falsche Kommandozeile oder der Pfad existiert nicht. Die `mod`-Befehle geben nur ihr
Ergebnis, Warnungen und Fehler aus; mehr Details auf der Konsole gibt `--log-level` vor `mod` (`openA4-cli --log-level debug mod check my_mod`,
oder die Umgebungsvariable `OPENA4_LOG` setzen).

`openA4-cli mod validate <folder|zip>` ist die schnelle Prüfung von Manifest und Paketregeln allein (die erste Stufe
unten); das Spiel selbst prüft dasselbe, wenn es den Mod findet.

## Die Ausgabe lesen

```
mod check 'lost_state' 1.0.0 (my_mods/lost_state)
  info    package: 2 file(s), mod.json valid, package hash a20c3d1df31650cc
  info    compat: loads in OpenA4 1.0.0 (Lua API 1.0)
  info    scripts: scripts/main.lua loads in the sim sandbox
  info    lint: 1 Lua file(s)
warning lint         scripts/main.lua:9: top-level local `days` is changed here and lost on save/load [state-outside-storage]
error   determinism  scripts/main.lua: the run saved and loaded at 001-04-21 12:00 differs from the first run at 001-04-22 00:00: oa4.storage differs: {"s:days":21} vs {"s:days":1}
                     the script keeps game state outside oa4.storage (locals, globals, upvalues), ...
my_mods/lost_state: FAILED, 1 error(s), 1 warning(s)
```

- `info`-Zeilen sagen, was jede Stufe geprüft hat.
- Jeder Befund ist eine Zeile: `error` oder `warning`, die Stufe, die Stelle (`Datei:Zeile`, oder die Datei und ein
  JSON-Pointer wie `rules/bad.json /set/economy.no_such_key`), was falsch ist und bei Lint-Befunden die Regel-ID in
  Klammern. Eingerückte Zeilen darunter ergänzen Details (ein Lua-Traceback, ein Hinweis).
- Die letzte Zeile ist das Urteil.

## Was geprüft wird

| Stufe | Prüft | Fehler | Warnungen |
|---|---|---|---|
| `package` | die [Paketregeln](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/packages.md#what-a-package-may-contain) (Dateitypen, Pfade, Zip-Grenzen, keine Originaldateien) und `mod.json` gegen die [Manifest-Regeln](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/manifest.md) | jedes Problem; die späteren Stufen brauchen ein gültiges Paket | — |
| `compat` | der `game`-Bereich und `api` des Mods gegen dieses OpenA4 | falsche OpenA4-Version oder Lua-API | fehlende oder nicht passende Abhängigkeiten (der Mod wird allein geprüft) |
| `art` | die Dateien unter `hd/` ([HD-Grafik und Palettenfarben](/open-atrain4/de/modding/hd-colours/)): Pfad, PNG-Format, Alpha, Größe ein Vielfaches des Maßstabs (die genaue Größe und die Palette prüft das Spiel beim Laden) | jede fehlerhafte Datei | — |
| `assets` | Schriften, Klänge und Musik ([assets.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md#what-the-files-must-look-like)): Schriftnamen, Größe des Zeichenblatts und Metrik, Klangformate (WAV, Ogg Vorbis, FLAC im CD-Format), Abtastrate, Länge, Namen der Musikstücke | jede fehlerhafte Datei | Zeichen und Umlaute, die eine Schrift auslässt (dafür zeichnet das Spiel die Glyphen der Spielschrift) |
| `presets` | `assets/display/presets/<id>.json` ([Anzeige-Voreinstellungen](/open-atrain4/de/modding/display-presets/)): Dateiname, JSON, Name eines eingebauten Effekts, Werte 0..100, keine unbekannten Schlüssel | jede fehlerhafte Datei mit JSON-Pointer | — |
| `rules` | jede Datei aus `contents.rules`: bekannte Schlüssel, ganze Zahlen, im Bereich des Schlüssels ([rule-patches.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/rule-patches.md)) | jede abgelehnte Datei mit Schlüssel und Wert | ein Schlüssel, den zwei eigene Dateien setzen |
| `texts` | `texts/en.json` und `texts/de.json`: Format, Schlüssel, Zeichen der Spielschrift, Kennungen und Länge der `remake`-Texte und ob `messages` ins Meldungsfenster passen ([assets.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md#texts)) | jeder abgelehnte Text | — |
| `maps` | jede `maps/<folder>/map.json` und die Prüfung auf Original-Karten ([assets.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md#new-maps)) | jede abgelehnte Karte | — |
| `scripts` | die sim- und ui-Skripte laden in der Sandbox des Spiels: Syntax, `require` eigener Dateien, Anmeldung der Hooks, das Hauptskript im Budget | der Lua-Fehler mit Traceback | — |
| `lint` | jede `.lua`-Datei gegen die Regeln unten; die Textschlüssel im Quelltext gegen `texts/en.json` | siehe Tabelle | siehe Tabelle |
| `determinism` | das sim-Skript spielt ein Testspiel ([unten](#der-determinismus-lauf)) | der erste Unterschied, Skriptfehler während des Laufs | abgelehnte Effekte |

Was ohne die Spieldaten nicht geprüft werden kann und deshalb das Spiel beim Laden des Mods prüft (und jedes Problem
loggt): Regelwerte gegen die eigene `_.EXE` (die Prüfung benutzt nur die Bereiche), ob ein ersetztes Bild
Größe und Palette des Originals hat, ob ein ersetzter Spieltext (`fmt`) in sein Fenster passt, und die
Kartendateien selbst (den Validator des Karteneditors, [map-rules.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/map-rules.md), auf den Kartenordner anwenden).

## Der Determinismus-Lauf

Hat der Mod ein sim-Skript, spielt `mod check` es auf einer **synthetischen Wirtschaft**: ein neues Spiel ab dem
1. April des Jahres 1 mit dem Startkapital des Originals und ohne Karte, Fahrzeuge und Stadt; es braucht also keine
Spieldaten. Die Regel-Patches und die Standardwerte der Einstellungen des Mods gelten. Drei Spiele laufen nebeneinander
`--days` Tage lang:

1. das Spiel,
2. dasselbe Spiel noch einmal,
3. dasselbe Spiel, am Mittag des mittleren Tages gespeichert und geladen: `game.save` läuft, der Lua-Zustand wird
   verworfen, ein neuer führt das Hauptskript aus, `game.migrate` (hier nicht: gleiche Version) und `game.load`
   stellen ihn aus den gespeicherten Datensätzen wieder her, genau wie wenn ein Spieler einen Spielstand lädt.

Zu Beginn jeder Spielstunde vergleicht die Prüfung die Spiele: das Ergebnis, `oa4.storage`, die bisherigen Meldungen,
das Barvermögen und den gesamten Spielzustand, wie er gespeichert würde (`AV.DAT`). Der erste Unterschied lässt die
Prüfung mit Zeitpunkt und Abweichung scheitern; die üblichen Ursachen erklärt [determinism.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/determinism.md).
Auch Skriptfehler während des Laufs lassen sie scheitern (das Log hat jeden mit Traceback).

Das synthetische Spiel hat keine Bahnhöfe, Züge oder Stadt; Hooks wie `vehicle.arrived` oder `city.grew` feuern darin
nicht. Diese in einem echten Spiel testen. Ein längerer Lauf (`--days 400`) deckt ein ganzes Geschäftsjahr mit seinen
Steuern ab.

## Lint-Regeln

Der Lint liest die Lua-Dateien, ohne sie auszuführen. Fehler sind Aufrufe, die beim Ausführen scheitern; Warnungen sind
Muster, die funktionieren, aber dazu führen können, dass ein Spiel auf einem anderen PC oder nach dem Speichern und
Laden anders verläuft. Das ui-Hauptskript (und jede Datei eines Mods, der nur ein ui-Skript hat) wird mit den
ui-Regeln geprüft, alle anderen Dateien mit den sim-Regeln.

| Regel | Schwere | Kontext | Was sie findet |
|---|---|---|---|
| `no-library` | error | sim, ui | `os`, `io`, `debug` und `package` gibt es in der Sandbox nicht: der Aufruf scheitert beim Ausführen. |
| `no-function` | error | sim, ui | `load`, `loadfile`, `dofile`, `collectgarbage`, `warn` und `string.dump` gibt es in der Sandbox nicht. |
| `sim-math` | error | sim | `math.random`, `math.randomseed` und `sin cos tan asin acos atan exp log` gibt es im sim-Kontext nicht (ihre Ergebnisse unterscheiden sich zwischen PCs); Zahlen mit `oa4.random(lo, hi)` ziehen. |
| `sim-pack` | error | sim | `string.pack`, `string.unpack` oder `string.packsize` mit der Option `l`, `L`, `T` oder `!` ohne Größe: ihre Größen unterscheiden sich zwischen PCs, der sim-Kontext lehnt sie daher ab; Optionen mit Größe wie `i8` benutzen. |
| `unknown-api` | error | sim, ui | Ein `oa4.*`-Name, den die Lua-API in diesem Kontext nicht hat: ein Tippfehler, oder eine ui-Funktion in einem sim-Skript (oder umgekehrt). Die Referenz ist lua-api.md. |
| `unknown-command` | error | ui | `oa4.commands.<name>` mit einem Namen, der kein Spielerbefehl ist (Liste in lua-api.md). |
| `rule-key` | error | sim, ui | `oa4.rules.get` mit einem Schlüssel im Quelltext, der nicht im Regelkatalog steht (rules.md). |
| `float-division` | warning | sim | `/` ergibt immer eine Fließkommazahl. Diese lassen sich nicht in `oa4.storage` speichern und Effekte nehmen ganze Zahlen: `//` (Ganzzahldivision) benutzen. |
| `float-literal` | warning | sim | Eine Zahl mit Dezimalpunkt oder Exponent ist eine Fließkommazahl (siehe `float-division`); ganze Zahlen benutzen, z. B. Promille. |
| `pairs-storage` | warning | sim | `pairs(oa4.storage...)`: Ein Laden baut die Tabelle in sortierter Schlüsselreihenfolge aus dem Spielstand neu auf, die Besuchsreihenfolge kann also von der des nicht gespeicherten Spiels abweichen; Schlüssel sortieren, wenn die Reihenfolge zählt. |
| `state-outside-storage` | warning | sim | Ein `local` auf oberster Ebene, das eine Funktion ändert (Zuweisung, Feldzuweisung, `table.insert` / `table.remove`): Es geht beim Speichern und Laden verloren, das geladene Spiel nimmt also einen anderen Verlauf. Spielzustand in `oa4.storage` halten; Caches, die in einem `game.init`- oder `game.load`-Handler neu aufgebaut werden, sind in Ordnung und werden nicht gemeldet. |
| `text-key` | warning | sim, ui | `oa4.text`, `oa4.messages.show`, `oa4.ui.message` oder `oa4.ui.extras_entry` mit einem Schlüssel im Quelltext, den `texts/en.json` (Mitglied "mod") nicht hat: Englischsprachige Spieler (und ohne deutschen Text alle) sehen `[key]`. |
| `unterminated` | error | sim, ui | Ein String oder langer Kommentar, der nie endet; die Prüfung hört dort auf zu lesen (das Laden meldet den Syntaxfehler). |
| `check-limit` | warning | sim, ui | Die Prüfung liest höchstens 1 MiB je Datei und listet höchstens 500 Befunde je Datei; der Rest wird nicht geprüft. |

`openA4-cli mod lint-rules` gibt dieselbe Liste aus; der Test `cli.lint-rules-doc` hält die Tabelle im Gleichschritt mit
dem Code. Der Lint ist ein Hilfsmittel, kein Beweis: Er kann einen Fall übersehen (der Determinismus-Lauf fängt, was
zählt) und vor Code warnen, der in Ordnung ist (eine Warnung hindert einen Mod nie am Laden).

## game.migrate testen

`mod check` lädt normalerweise den Spielstand derselben Version, `game.migrate` läuft also nie. Mit
`--migrate-from 1.0.0` spielt die Prüfung 5 Tage des Testspiels, speichert, schreibt die alte Version in den Spielstand,
lädt ihn (jetzt läuft `game.migrate(ctx, "1.0.0", storage)` mit dem Storage, wie er gespeichert wurde) und spielt 5
weitere Tage. Die Zeile `info migrate:` zeigt das Storage davor und danach; ein Fehler im Handler lässt die Prüfung
scheitern. Das Testspiel hat das Storage, das das eigene Skript in diesen Tagen erzeugt hat, also die *neue* Form; die
alte Form (das `count` der Version 1.0.0) fehlt, die Zeile lautet daher oft „unchanged". Mit dem Lauf prüft man, dass
der Handler startet und nicht scheitert; echte alte Daten wandelt er nur um, wenn man einen Spielstand der alten Version
im Spiel lädt.

## Packen

Ein Mod wird als **Zip-Datei** weitergegeben:

1. Nur das in den Ordner legen, was der Mod braucht: `mod.json`, die Dateien, die `contents` nennt, `texts/` und auf
   Wunsch eine `README.md` und eine `LICENSE`. Dateitypen und Pfadregeln:
   [packages.md](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/packages.md#what-a-package-may-contain).
2. Den **Inhalt** des Ordners packen, nicht den Ordner: `mod.json` muss auf oberster Ebene der Zip liegen. Die normale
   Kompression „deflate" oder „store" benutzen (der Standard jedes Zip-Werkzeugs); keine Verschlüsselung.
   - Windows, **PowerShell 7** (`pwsh`): `Compress-Archive -Path .\my_mod\* -DestinationPath .\my_mod.zip`. Oder die
     Dateien im Ordner markieren, Rechtsklick → *Senden an* → *ZIP-komprimierter Ordner*.
     **Nicht** mit der älteren Windows PowerShell 5.1 (das blaue `powershell.exe`): Ihr `Compress-Archive` schreibt
     Pfade mit Backslashes und `mod check` lehnt die Zip ab („backslash in the path"; Zip-Pfade benutzen `/`). Auch nicht
     `tar -a -cf my_mod.zip *` (abgelehnt als „not a valid zip file"). Mit PowerShell 5.1 das Explorer-Menü oder 7-Zip
     (`7z a my_mod.zip .\my_mod\*`) benutzen.
   - Linux / macOS: `cd my_mod && zip -r ../my_mod.zip .`
3. Die Zip nach Mod-ID und Version benennen, z. B. `loyalty_bonus-1.1.0.zip` (das Spiel braucht den Namen nicht; es
   liest die ID aus `mod.json`).
4. Die Zip selbst prüfen: `openA4-cli mod check loyalty_bonus-1.1.0.zip`. Ein Ordner und eine Zip mit denselben
   Dateien haben denselben Paket-Hash; die Prüfung sagt also auch, ob die Zip genau den Ordner enthält.

Spieler legen die Zip so, wie sie ist, in ihren Mods-Ordner; das Spiel liest sie ohne Entpacken.

## Checkliste vor dem Veröffentlichen

- `openA4-cli mod check <your zip> --strict` besteht, oder man weiß, warum jede Warnung in Ordnung ist.
- `version` bei jeder veröffentlichten Änderung erhöhen; ändert `oa4.storage` seine Form, einen `game.migrate`-Handler
  ergänzen ([Erste Schritte](/open-atrain4/de/modding/getting-started/#6-später-ändern-migrate)) und mit
  `openA4-cli mod check <mod> --migrate-from <old version>` testen (oder mit einem Spielstand der alten Version).
- `game` und `api` nennen die Versionen, mit denen getestet wurde.
- Der Mod enthält nur eigene Arbeit und nennt seine Lizenz ([Modding-Übersicht](/open-atrain4/de/modding/mods-overview/#was-nicht-in-einen-mod-gehört)).
- Texte gibt es auf Englisch (die Rückfallsprache für jede Sprache) und, wenn möglich, auf Deutsch.
- Einmal in einem echten Spiel gespielt: Bahnhöfe, Züge und Städte gibt es im Testspiel der Prüfung nicht.
