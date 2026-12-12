# OpenA4 modden

OpenA4 lässt sich mit **Mods** verändern: Ordner oder Zip-Dateien im Ordner `mods`. Ein Mod kann die Zahlen der
Spielregeln ändern, Bilder, Klänge und Texte ersetzen, neue Karten hinzufügen und kleine **Lua**-Skripte ausführen,
die auf Ereignisse im Spiel reagieren. English version: [README.md](README.md).

Neu hier? Am besten mit **[Erste Schritte](getting-started.de.md)** anfangen: Dort entstehen beide Beispiel-Mods
Schritt für Schritt.

## Arten von Mods

| Art | Was sie ändert | Code nötig? | Seiten (englisch) |
|---|---|---|---|
| Regel-Patch | Preise, Fahrpreise, Unterhalt, Steuern, Kreditgrenzen, Börse, News-Zeiten ... | nein | [rule-patches.md](rule-patches.md), [rules.md](rules.md) |
| Grafik und Texte | Bilder, Sprites, Paletten, Klänge, die Texte des Spiels, eigene Texte | nein | [assets.md](assets.md) |
| Karten | neue Karten in der Liste für ein neues Spiel | nein (der Karteneditor erstellt sie) | [assets.md](assets.md#new-maps), [map-rules.md](map-rules.md) |
| Lua-Skript (sim) | reagiert auf Ereignisse (ein Monat beginnt, Steuern werden bezahlt ...) und ändert Geld, Bank, News, Stadtwachstum | Lua | [scripting.md](scripting.md), [lua-api.md](lua-api.md), [determinism.md](determinism.md) |
| Lua-Skript (ui) | Meldungen, Einträge im Extras-Menü, einfache Dialoge, Spielerbefehle | Lua | [scripting.md](scripting.md), [lua-api.md](lua-api.md) |

Ein Mod darf alles davon kombinieren. Regel-Patches, Karten und sim-Skripte ändern das Spiel selbst; ein Spielstand
behält deshalb die, mit denen er begonnen wurde (sie werden mitgespeichert). Bilder, Klänge, Texte und ui-Skripte
richten sich nach den Mods, die gerade installiert sind.

Die Referenzseiten (mod.json, Regelschlüssel, Lua-API, Determinismus, `mod check`) gibt es nur auf Englisch; die
Übersicht aller Seiten steht in [README.md](README.md#all-pages). Die Beispiel-Mods liegen in
[`examples/mods`](../../examples/mods/README.de.md): `cheap_stations` (Regel-Patch und Texte), `loyalty_bonus`
(Lua), `hd_colours` (HD-Grafik) und `display_presets` (Bildschirmeffekte, [Anleitung](display-presets.de.md)) und `sound_and_type` (Schrift, Klänge, Musik, Texte). Alle sind CC0: Kopieren und als Grundlage für einen eigenen Mod nehmen.

## Was nicht in einen Mod gehört

Ein Mod enthält **nur eigene Arbeit**. Er darf niemals Dateien des Originalspiels enthalten oder etwas, das daraus
stammt: keine Bilder, Sprites, Paletten, Schriften, Klänge, Musik, Karten, Spielstände, Texte, EXE-Dateien oder Teile
davon, auch nicht in ein anderes Format umgewandelt. OpenA4 lädt die eigene Kopie des Spiels des Spielers; ein Mod
ergänzt sie nur.

OpenA4 prüft einen Teil davon selbst: Ein Paket mit einer Datei, die einer bekannten Originaldatei gleicht (gleiche
Größe und SHA-256, aus den Editionslisten in `data/editions`), wird abgelehnt, ebenso eine Kartendatei, die einer
Original-Karte gleicht. Ersatzbilder müssen selbst gezeichnet sein, in Größe und Palette des Originals
([assets.md](assets.md)).

Regel-Patches sind in Ordnung: Sie enthalten nur die Namen der Schlüssel und eigene Zahlen, nie die Originalwerte.

## Lizenz eines Mods

Die Lua-API und die Dateiformate der Mods sind eine **Schnittstelle** zu OpenA4. Selbst geschriebene Mods (Skripte und
Daten) sind eigene Werke und **dürfen jede beliebige Lizenz haben**, offen oder geschlossen; sie müssen nicht unter
der Lizenz von OpenA4 (AGPL-3.0) stehen (Entscheidung D8 des Eigentümers im [Mod-Design](../design/mod-api.md)). Die
Lizenz gehört in `mod.json` (`"license"`, ein SPDX-Ausdruck wie `"MIT"` oder `"CC-BY-4.0"`), auf Wunsch zusätzlich
eine Lizenzdatei ins Paket.

Die Beispiel-Mods in `examples/mods` sind CC0 (gemeinfrei): ohne Bedingungen verwendbar. Änderungen an OpenA4 selbst
(Programm, diese Dokumentation) folgen [CONTRIBUTING.md](../../CONTRIBUTING.md).
