---
title: Technische Spezifikationen
description: Links zur ausführlichen Reverse-Engineering-Referenz und zu den Formatspezifikationen im Repository.
sidebar:
  order: 1
---

Diese Seite erklärt; das Repository enthält alle technischen Einzelheiten (Adressen, Offsets, offene Fragen). Alle
Dokumente sind auf Englisch.

## Das Originalspiel

| Dokument | Inhalt |
| --- | --- |
| [Referenz des Originals](https://github.com/kejoat/open-atrain4/blob/main/original/README.md) | alle Befunde: Startkette, Mechanik, Geld, Steuern, Bank, Karten- und Spielstandformat, Speicherkarte, Code-Adressen, Patches, Trainer, Spielstand-Editor, DOSBox-Automatisierung |
| [Hauptschleife und Zeit](https://github.com/kejoat/open-atrain4/blob/main/docs/spec/main-loop.md) | der Takt, seine Arbeitsreihenfolge, stündliche und tägliche Aufgaben, Spielende, Zeitgeber, EMS, der Test-Patch `tick-gate` |
| [Zufallszahlen](https://github.com/kejoat/open-atrain4/blob/main/docs/spec/rng.md) | der Generator, die Würfelroutine, alle Aufrufstellen, Determinismus |
| [Regeln aus den Handbüchern](https://github.com/kejoat/open-atrain4/blob/main/docs/spec/manual-rules.md) | alle Spielregeln aus Handbüchern und Hinweisen in eigenen Worten, mit dem Code verglichen, dazu offene Fragen |
| [Fassungen](https://github.com/kejoat/open-atrain4/blob/main/docs/editions.md) | Vergleich von acht Fassungen: Dateien, Karten, Texte, Programmcode |
| [Namen von Funktionen und Variablen](https://github.com/kejoat/open-atrain4/blob/main/docs/re/labels.csv) | Adresse, Name und Kommentar für alles, was wir benannt haben |

## Dateiformate

| Dokument | Formate |
| --- | --- |
| [Bilder und Klang](https://github.com/kejoat/open-atrain4/blob/main/docs/spec/formats/images-and-sound.md) | `.256`-Bilder, `.PAL`, `.COL`, IFF `.LBM`, Creative Voice `.VOC` und die `.CD`-Sprachdateien |
| [Paletten](https://github.com/kejoat/open-atrain4/blob/main/docs/spec/formats/palettes.md) | welche Palette jeder Bildschirm nutzt, Tag-und-Nacht-Bänke, Überblendungen |
| [Schriften](https://github.com/kejoat/open-atrain4/blob/main/docs/spec/formats/fonts.md) | `.M16`- / `.M08`-Bitmap-Schriften, Zeichensatz, Textausgabe |
| [Kartensprites](https://github.com/kejoat/open-atrain4/blob/main/docs/spec/formats/sprites.md) | Sprite-Blätter `T0n.X32`, `TILE.DAT`, halbe Größe, Masken |
| [Texte](https://github.com/kejoat/open-atrain4/blob/main/docs/spec/formats/texts.md) | `A4.FMT`-Fensterlayouts, Nachrichten `DIALH`/`DIALF`, Sprecher `PNAME`, Kodierung, Texte im Programm |

## Das Remake

| Dokument | Inhalt |
| --- | --- |
| [Plan](https://github.com/kejoat/open-atrain4/blob/main/docs/plan.md) | Architektur, Breitbild, Mods, Prüfung, Fahrplan, Risiken |
| [Entscheidungen](https://github.com/kejoat/open-atrain4/tree/main/docs/decisions) | eine Datei pro Entscheidung (Sprache, Mods, Logging, Installer, Plattformen, Spielstände, Anzeige, Originaltreue, Fassungen, Website, …) |
| [Bauen](https://github.com/kejoat/open-atrain4/blob/main/docs/building.md) | OpenA4 unter Windows und Linux bauen und testen |
| [Installer](https://github.com/kejoat/open-atrain4/blob/main/docs/installer.md) | deine eigene Kopie des Spiels importieren |
