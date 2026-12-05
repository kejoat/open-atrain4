# Billige Bahnhöfe (Beispiel-Datenmod)

Senkt die täglichen Unterhaltskosten von Bahnhöfen und Bushaltestellen von 3 / 5 / 3 auf 1 / 2 / 1 (kleiner Bahnhof,
großer Bahnhof, je Erweiterung). Kein Code: Die Zahlen sind Regel-Schlüssel ([rules.md](../../../docs/modding/rules.md)),
gesetzt in `rules/upkeep.json`; wie Patches zusammengeführt werden, steht in
[rule-patches.md](../../../docs/modding/rule-patches.md).

- `mod.json`: Manifest; `contents.rules` nennt die Patch-Datei.
- `rules/upkeep.json`: `{"set": {Schlüssel: Ganzzahl}}`. Eine Datei gilt ganz oder gar nicht: Ein Tippfehler lässt
  die ganze Datei weg (und wird protokolliert); `openA4-cli mod rules` listet gültige Schlüssel und Bereiche.
- `texts/en.json`, `texts/de.json`: eigene Texte unter `"mod"` (nur Großbuchstaben, Ziffern, Satzzeichen und
  Umlaute: die Schrift des Spiels hat keine Kleinbuchstaben).

Der Patch ändert die Spielregeln: Er gilt für das nächste neue Spiel und ändert den Regel-Hash. Setzen zwei Mods
denselben Schlüssel, gewinnt der spätere in der Ladereihenfolge.

Prüfen: `openA4-cli mod validate examples/mods/cheap_stations`.