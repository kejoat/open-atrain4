# Zufallskarten: Referenz für Modder

Der Zufallskartengenerator (Bibliothek `mapgen`, CLI `map generate`, Editor-Dialog **Datei > Karte erzeugen ...**) baut
aus Parametern und einem Startwert (Seed) eine vollständige Editor-Karte. Spielerseite: Wiki-Seite "Zufallskarte
erzeugen". Entwurf und Schrittnotizen (englisch): [`../design/random-map-generator.md`](../design/random-map-generator.md).
English: [`random-maps.md`](random-maps.md).

Der Generator erzeugt Editor-Dokumente über Editor-Befehle (Gelände, Wasser, Oberflächen, Bauen, Sim-Befehle für Gleise
und Bahnhöfe), nie rohe Kartenbytes. Das Ergebnis ist eine normale Editor-Karte (13 Spieldateien, `OPENA4.JSON`,
`THUMB.PNG`) mit Herkunft `generated`, ohne Original-Bytes, also paketier- und teilbar. Sie besteht `map validate`
(Strenge game_rules) mit 0 Fehlern; ein Lauf, der Fehler erzeugen würde, schlägt stattdessen fehl.

## Kommandozeile

```
openA4-cli map generate --out <Ordner> [--params <Datei|Inline-JSON>] [--seed N] [--slot 1..10] [--name NAME]
                        [--exe <_.EXE>] [--force]
                        [--drive-c <DOSBox-Laufwerk C> [--replace-slot] [--backup] [--save-slot 1..10]]
```

| Option | Bedeutung |
|---|---|
| `--out <Ordner>` | Ausgabeordner (Pflicht). Existiert er, wird abgelehnt, außer mit `--force`. |
| `--params` | JSON-Datei oder Inline-JSON, wenn der Wert mit `{` beginnt. Fehlende Schlüssel behalten ihren Standard. |
| `--seed N` | Überschreibt `seed`. Ohne Seed wird einer gewürfelt; die erste Ausgabezeile ist `seed N`. |
| `--slot`, `--name` | Überschreiben `slot` und `name`. |
| `--exe <_.EXE>` | Die Tabellen des Spiels. **Für das Verkehrsnetz nötig** (Straßen, Bahnhöfe): ohne sie baut `opt_network` nichts und warnt im Log. Alles andere geht ohne `--exe`. |
| `--drive-c <Ordner>` | Kopiert die Karte zusätzlich auf Laufwerk C: einer DOSBox-Installation in den Slot `--slot` (`MAPnn`). Eine eigene Karte dort wird nur mit `--replace-slot` ersetzt; `--backup` sichert den alten Slot vorher (`INFOGRAM\BACKUP\MAPnn-<Zeit>`); `--save-slot N` schreibt das Szenario zusätzlich als `SAVnn` (Startkapital und Datum). Ein Slot mit Karten des Spiels wird nie ersetzt. |

Exit-Codes: 0 gespeichert, 1 Erzeugen oder Speichern fehlgeschlagen, 2 Aufruf oder ungültige Parameter (das Log nennt
jedes Feld), 3 Datei nicht lesbar. `map dosbox <Ordner> --drive-c ... --slot N` und `map dosbox --list` exportieren,
ohne zu erzeugen.

Gleicher Seed, gleiche Parameter und gleiche Generator-Version ergeben auf jeder Plattform identische Dateien (eigener
Zufallsgenerator, Ganzzahlrechnung, keine ungeordneten Container im Ausgabepfad). Seeds gelten nur innerhalb einer
Version.

## Parameterdatei

Beispiel und Tabelle siehe die [englische Fassung](random-maps.md): die Schlüssel heißen `seed`, `region`
(`island`, `coast`, `inland`, `archipelago`, `river_valley`), `extent` (50..100), `water_share` (0..70), `hills`
(`flat`, `gentle`, `medium`, `steep`), `rivers` (0..6), `forest_share` (0..40), `towns` (2..16), `town_size`
(`small`, `mixed`, `large`), `city_size` (`small`, `medium`, `large`: Fläche der Hauptstadt, fehlt = `medium`), `opt_towns`, `opt_vegetation`, `opt_network`, `difficulty` (`easy`, `normal`, `hard`),
`slot` (1..10), `name` (höchstens 16 Zeichen), `version`. Standardwerte: Küste, 100 %, Wasser 25 %, mittlere Hügel, 2
Flüsse, Wald 10 %, 6 Städte, gemischt, Hauptstadt mittel, Städte und Pflanzen an, Verkehrsnetz aus, normal, Slot 10, Name
`RANDOM <seed>`. Alle drei `opt_*` aus = leere Karte (nur Gelände und Wasser). Unbekannte Schlüssel, falsche Typen und
Werte außerhalb des Bereichs werden mit dem Feldnamen abgelehnt (Exit-Code 2).

## Was gespeichert wird

- `OPENA4.JSON`: `map.generator` enthält alle Parameter (Seed als Dezimalstring) und die Generator-Version, damit die
  Karte neu erzeugt werden kann; `map.remake_only` enthält Startkapital und Datum aus `difficulty` (DOSBox ignoriert sie:
  `SAVnn`-Export nutzen).
- `THUMB.PNG`: Vorschau 256 x 256 (1 Zelle = 2 x 2 Bildpunkte, Höhen und Wasser, keine Spielgrafik).
- Startkamera beider Fenster: beste und zweitbeste Stadt; ohne Städte Land nahe der Mitte (nie Wasser).

## Generator-Version

`kGeneratorVersion` ist 17. Eine Änderung, die die Ausgabe bestehender Parameter ändert, erhöht sie. Verlauf: 2
Höhenfeld, Wasser, Flüsse; 3 sanftere Hügel, mäandernde Flüsse; 4 Pflanzen; 5 Städte; 6 Verkehrsnetz; 7
Szenariofelder; 8 Geländecharakter; 9 Netz über Wald und Wasser; 10 Großstädte; 11 Eisenbahnbrücken und eingeebnete Hänge; 12 Bahnhöfe zuerst; 13 Stadtplateau, Straßenraster, Stadtgröße (#449, #464); 14 keine zwei Brückendecks in einer Zelle, Ersatz-Bahnlinie (#459); 15 glatte Hangrampen, Seen neben dem Talfluss (#435); 16 schmale Tal-Seen, Stadtplateau nur wo die Stadt reicht, Bahnlinien-Prüfungen (#460, #469, #466); 17 Talwasser höchstens 3 Ecken vom Ufer, keine seebreiten Becken mehr (#460). Die Golden-Tests (`tests/mapgen`) halten SHA-256 der erzeugten Dateien fest.

## Grenzen

Siehe Abschnitt "Known limits" im Entwurf: das Netz quert kein Wasser, keine Hügel und keinen Wald (#430), Städte sind
kleiner als die großen Städte des Originals (#429), Gelände und Wald sehen anders aus als in den Originalkarten (#426),
Fahrzeuge, Fabriken und Materialplätze werden nicht
erzeugt.
