# Beispiel-Mods

Fünf kleine Mods zum Kopieren und Ändern (CC0): Ausgangspunkt für eigene Mods. Sie enthalten nur eigene Inhalte,
keine Dateien des Originalspiels. English: [README.md](README.md).

| Mod | Art | Zeigt |
|---|---|---|
| [`cheap_stations`](cheap_stations/README.de.md) | Datenmod | einen Regel-Patch und eigene Texte (de + en) |
| [`loyalty_bonus`](loyalty_bonus/README.de.md) | Lua-Mod | Ereignis-Handler mit Wirkung, Einstellung, gespeicherte Daten, Meldung und `migrate` |
| [`hd_colours`](hd_colours/README.de.md) | Grafikmod | Ordnerstruktur und Alpha-Regeln von HD-Sprites in Echtfarben ([Anleitung](../../docs/modding/hd-colours.md)) |
| [`display_presets`](display_presets/README.de.md) | Anzeige-Mod | zwei Parameter-Voreinstellungen für die Bildschirmeffekte ([Anleitung](../../docs/modding/display-presets.de.md)) |
| [`sound_and_type`](sound_and_type/README.de.md) | Asset-Mod | eine Teilschrift mit Metrik, einen Klang, ein Musikstück (Ogg Vorbis) und Texte des Remakes ([Regeln](../../docs/modding/assets.md)) |

Ausprobieren: `openA4-cli mod check examples/mods/cheap_stations` ([mod-check.md](../../docs/modding/mod-check.md));
die [Erste-Schritte-Anleitung](../../docs/modding/getting-started.de.md) baut beide Mods Schritt für Schritt. Zum Installieren den Ordner (oder eine Zip-Datei
mit seinem Inhalt) in den `mods`-Ordner kopieren ([Pakete](../../docs/modding/packages.md)).