---
title: Das Remake übersetzen
description: Wie man OpenA4 mit einem Sprachpaket um eine Sprache erweitert, einer einfachen Textdatei, die die eigenen Texte des Remakes übersetzt, und wie man sie prüft.
sidebar:
  order: 5.5
  label: "Übersetzungen"
---

OpenA4 gibt es auf Deutsch und Englisch. Ein **Sprachpaket** fügt eine weitere Sprache für alles hinzu, was das Remake
selbst anzeigt: die Optionen-Zeilen, die Seiten Patches und Spielregeln, Hinweise und zusätzliche Schaltflächen. Ein
Paket ist **eine einfache Textdatei**: kein Code und keine Daten des Spiels.

Menüs, Meldungen und Fenster des Originalspiels kommen aus der eigenen Kopie des Spiels, auf Deutsch oder Englisch, und
gehören nicht zu einem Paket. Einige Beschriftungen des Remakes (die Namen der Karten-Ebenen, das Fenster der
Tastenbelegung) stehen noch nicht in der Texttabelle und folgen der Einstellung Deutsch oder Englisch.

## Ein Paket erstellen

1. Die Vorlage schreiben: `openA4-cli language template --out fr.txt`. Sie listet jeden Text des Remakes mit seinem
   englischen Wortlaut auf.
2. `pack.language = fr` setzen (der Code, zugleich der Dateiname) und `pack.name = Francais` (das zeigt Optionen an), dann den Text
   hinter jedem `=` übersetzen. **Zeilen, die man nicht übersetzt, löscht man**: sie bleiben wie eingebaut.
3. Die Datei in den Ordner `languages` des Benutzerdatenordners legen (neben `mods` und `saves`).
4. Im Spiel unter Optionen bei **SPRACHPAKET** wählen. Die Schaltfläche schaltet durch die gefundenen Dateien; AUS
   bedeutet keines. Es gilt sofort und wird gemerkt. Ein Classic-Lauf benutzt nie ein Paket.
5. Mit `openA4-cli language check fr.txt` prüfen: unbekannte Schlüssel, falsche Platzhalter, Texte, die nicht passen,
   und Buchstaben, die die Schrift nicht kann. Exit-Code 1 heißt, ein Eintrag wurde abgelehnt.

## Dateiformat

UTF-8, pro Zeile ein `Schlüssel = Text`, `#` für Kommentare. `\n` im Text ist ein Zeilenumbruch, `\` ein Backslash.

| Zeile | Bedeutung |
|---|---|
| `pack.language = fr` | der Code, 1 bis 16 Buchstaben, Ziffern oder `-`; fehlt die Zeile, gilt der Dateiname |
| `pack.name = Francais` | der Name in Optionen, höchstens 24 Zeichen |
| `bank_closed = ...` | der Text mit dieser Kennung (alle Kennungen stehen in der Vorlage) |

## Was die Prüfung ansieht

| Prüfung | Ergebnis |
|---|---|
| Unbekannter Schlüssel | Warnung, wird ignoriert |
| Schlüssel doppelt | Warnung, die spätere Zeile gilt |
| Ein Platzhalter `%1` bis `%9`, den das Original nicht hat | Fehler, der Eintrag entfällt; jedes `%1` bleibt dort, wo es im Englischen steht |
| Ein Meldungstext länger als 3 Zeilen zu 32 Zeichen | Fehler, der Eintrag entfällt |
| Ein Buchstabe ohne Zeichen in der Schrift des Spiels | Warnung, wird als `?` gezeigt |
| Eine Beschriftung mehr als 1,5-mal so lang wie die eingebaute | Warnung, sie passt vielleicht nicht in ihre Schaltfläche |

## Buchstaben

Die Schriften des Spiels haben A bis Z, Ziffern, etwas Satzzeichen und die deutschen Umlaute. Ein Paket-Text wird in
Großbuchstaben gesetzt und übliche Akzente fallen weg (e mit Akzent wird E, c mit Cedille C, n mit Tilde N, einige
polnische Buchstaben ihr Grundbuchstabe); die deutschen Umlaute und das ß (SS) bleiben, wie sie sind. Alles andere, etwa
Griechisch, Kyrillisch oder Japanisch, erscheint vorerst als `?`. Solche Sprachen brauchen eine Schrift, die eine
spätere Version mitbringt.

Dieselbe Seite für Übersetzer mit den technischen Einzelheiten steht im
[Repository](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/translations.md) (englisch).
