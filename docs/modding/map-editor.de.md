# Karteneditor: Anleitung

Eigene Karte bauen, prüfen und im OpenA4 oder im Original (DOSBox) spielen. English version:
[`map-editor.md`](map-editor.md) (mit Hintergrund zum Dateiformat: [`map-format.md`](map-format.md), englisch). Alle
Prüfregeln: [`map-rules.md`](map-rules.md) (englisch, Regel-IDs wie `F-AV-ZOOM`).

Du brauchst OpenA4 (der Editor ist ein Modus davon) und, für die echte Grafik, deine eigene Kopie des Spiels
(`--data <Ordner>`). Ohne Spieldaten zeigt der Editor einfache Vorschaugrafik; alles funktioniert trotzdem.

## 1. Schnellstart: erste Karte in 10 Minuten

1. Editor starten: `openA4 --editor` (neue leere Karte) oder im Spiel Titelbild, Menü System, **Karteneditor**.
   Mit `--data <Spieleordner>` siehst du die echte Grafik.
2. **H** (Gelände) drücken, linke Maustaste halten und ziehen: ein Hügel entsteht.
3. **R** (Gleise): auf eine Zelle drücken, auf einer weit entfernten loslassen: Gleis gebaut. **A** (Bahnhöfe): am
   Gleisende klicken, Bahnhof gebaut; am anderen Ende ebenso.
4. **V** (Fahrzeuge): Zug wählen, kaufen, neben einem Bahnhof auf das Gleis klicken: der Zug steht.
5. **Datei > Speichern unter ...**, Kartenname (höchstens 16 Zeichen).
6. **Datei > Exportieren > In DOSBox kopieren ...** (Abschnitt 5).

Rückgängig: Strg+Z, Wiederholen: Strg+Y. Nichts ist endgültig, bis du speicherst.

## 2. Öffnen, neu, speichern

| Menü | Wirkung |
|---|---|
| Datei > Neue leere Karte (Strg+N) | Flaches Land, nichts gebaut. Enthält keine Spieldaten, das Ergebnis darf geteilt werden (Abschnitt 6). |
| Datei > Neu: geleerte Kopie dieser Karte | Die offene Karte ohne alles Gebaute. |
| Datei > Öffnen ... (Strg+O) | Ordner `MAPnn` oder `SAVnn`, oder eine "bekannte Karte" aus der Liste. |
| Datei > Speichern (Strg+S), Speichern unter ... (Strg+Umschalt+S) | Schreibt nach `<Benutzerdaten>/editor/maps/<Name>/`. |

- **Originalkarten sind schreibgeschützt.** Du kannst sie öffnen und am Bildschirm ändern, geschrieben wird nur mit
  *Speichern unter*; der Originalordner bleibt unberührt.
- Eine aus einer Originalkarte entstandene Karte ist **abgeleitet** und bleibt auf deinem PC: Daraus gibt es kein
  Mod-Paket (es enthielte Spieldaten). Karten aus **Neue leere Karte** haben diese Grenze nicht.
- Autospeichern alle 3 Minuten nach `<Benutzerdaten>/editor/autosave/`.
- `<Benutzerdaten>` ist unter Windows `%APPDATA%\OpenA4`, unter Linux `~/.local/share/OpenA4`, bei portabler
  Installation `userdata` neben dem Programm.

## 3. Der Bildschirm

| Bereich | Zweck |
|---|---|
| Links: **Werkzeuge** | Werkzeuge, darunter Bilder und Einstellungen des gewählten Werkzeugs (Pinselgröße und Arbeitsebene nur, wo das Werkzeug sie nutzt). |
| Rechts: **Was ist hier?** | Die Zelle unter dem Mauszeiger in Worten: „Feld, Ebene 3, eben. Gehört: niemandem. Gleis / Straße: keins.“ |
| Unten: **Prüfung** | Meldungen der Regelprüfung (Fehler, Warnungen, Info). |
| Unten: **Verlauf** | Die Rückgängig-Schritte; Klick springt dorthin. |

Das Feld **Werkzeuge** beginnt mit einer Leiste **Rückgängig / Wiederholen** (der Tooltip nennt den Schritt und die
Taste, die Zeile darunter zählt die Schritte). Der Reiter **Prüfung** zeigt die Zahlen als `(Fehler|Warnungen|Info)`;
das Feld gruppiert die Meldungen nach Schwere (Fehler zuerst), **Nächster Befund** springt zur nächsten Meldung mit
Zelle, und während eines Strichs wartet die Liste und wird beim Loslassen aktualisiert.

Die Feldgrößen folgen dem Text: Sie werden beim Ändern der Oberflächengröße (Ansicht > Oberflächengröße, Strg+Plus/Minus)
oder der Fenstergröße neu aufgebaut, sodass die Beschriftungen bei 100 bis 250 % passen. In einem sehr kleinen Fenster
behält die Karte 40 % der Breite, lange Meldungen scrollen seitwärts.

Der Editor startet im **einfachen Modus** für Spieler: Bilder mit Namen, die Regeln des Spiels, Klartext.
**Ansicht > Expertenmodus** (Strg+E) zeigt zusätzlich die technische Seite (Abschnitt 4a); der Editor merkt sich die
Wahl.

| Taste | Wirkung | Taste | Wirkung |
|---|---|---|---|
| S, H, G, B, T | Auswählen, Gelände, Boden, Gebäude, Stadt | R, W, A, D, V | Gleise, Straßen, Bahnhöfe, Abriss, Fahrzeuge |
| Strg+Z / Strg+Y | Rückgängig / Wiederholen | Strg+S, Strg+Umschalt+S, Strg+O, Strg+N | Speichern, Speichern unter, Öffnen, Neu |
| Strg+E | Expertenmodus an/aus | | |
| E / Q oder Alt + Mausrad | Arbeitsebene höher / tiefer (wie im Spiel) | `[` `]` | Pinsel kleiner / größer |
| Mausrad | Zoom (normal / halbe Größe) | F1 | Tastenhilfe |
| Pfeiltasten, mittlere Maustaste ziehen | Verschieben | Esc | Strich oder Ziehen abbrechen |
| F2 | Hilfslinien an/aus | Strg+G | Zellraster |
| F5 | Halbe Größe | F6 | 180°-Ansicht |
| F7 | Gitter des Spiels | F8 / F9 | Tiefste Ebene (unter die Erde schauen) |
| F11 | Vollbild | Strg+Plus / Minus / 0 | Oberflächengröße (0 = automatisch) |

**Die Maus folgt dem Spiel** (#242). **Strg** gedrückt halten und klicken *entfernt* statt zu bauen (abreißen, Land
senken, Fahrzeug aufnehmen, Stadthaus löschen; im Boden-Werkzeug ist Strg + Klick die Pipette, die die Bodenart
aufnimmt). **Umschalt + Klick** baut über das, was dort steht (das Gebäude-Werkzeug entfernt das Gebäude auf der Zelle
zuerst, im selben Rückgängig-Schritt). **Alt + Mausrad** ändert die Arbeitsebene, das normale **Mausrad zoomt**; in den
Werkzeugen Bahnhof und Gleise/Straßen dreht das Mausrad die Auswahl (Bahnhofsart, Rampe), dort ist Alt + Mausrad die
Ebene und F5 der Zoom. Wer mit der Maus über ein Werkzeug, den Ebenen- oder den Pinselregler geht, sieht, was es tut,
und seine Taste.

**F1** (oder Hilfe > Tastenhilfe) öffnet die Tastenhilfe: alle Tasten und Mausbelegungen des Editors, erzeugt aus der
zentralen Tastentabelle des Spiels, sie kann also nicht von den echten Tasten abweichen. Die Zeilen des Editors stehen
dort unter dem Kontext *Karteneditor* (und *Karteneditor (Bahnhof)*); das Tastenfenster des Spiels (Optionen >
Tastenbelegung) listet und **belegt sie um**; der Editor liest die eigenen Tasten beim Start. H ist im Editor das
Gelände-Werkzeug, deshalb öffnet dort nur F1 die Hilfe.

Unterschiede zum Spiel, mit Absicht: Strg + Klick gilt für alles auf der Karte (das Spiel reißt nur eigene Gebäude ab),
Umschalt + Klick ersetzt ein Gebäude ohne Rückfrage und ohne Option, die linke Taste malt weiter, solange sie gehalten
wird, und der Editor kennt den „Reservieren“-Klick (Alt + Klick) nicht.

**Alte Tasten für eine weitere Version:** die rechte Taste entfernt noch (und ist im Boden-Werkzeug noch die Pipette),
Bild auf / Bild ab ändern noch die Ebene, ebenso Strg + Mausrad. Sie schreiben beim Benutzen eine Zeile ins Log (Stufe
debug) und fallen nach der nächsten Version weg; bitte Strg + Klick, E / Q und Alt + Mausrad benutzen.

Gesperrte Bedienelemente (Werkzeuge, die später kommen, Knöpfe ohne Wirkung) sind wie im Spiel zu 30 % sichtbar.

Die **Arbeitsebene** ist die Höhe, auf der Gleise, Brücken und Fahrzeuge gesetzt werden. Normales Land ist Ebene 3.
Gleise nutzen Ebenen 0 bis 11; Brücken und Einschienenbahn brauchen Ebene 4 oder höher, Tunnel eine Ebene im Gelände.
Die Ebenentasten laufen ohne Umbruch durch „Oberfläche“, 0, 1 ... 15: E von der Oberfläche führt zu Ebene 0, Q von Ebene 0 zurück zur Oberfläche.
Sprache: Ansicht > Sprache.

## 4. Die Werkzeuge

Ein Mausstrich oder Zug ist **ein** Rückgängig-Schritt. Eine abgelehnte Aktion ändert nichts: Der Grund steht schon vor
dem Klick am Mauszeiger (zum Beispiel „Nur auf ebenem Land.“ oder „Hier liegt ein Gleis oder eine Straße. Erst
abreißen.“) und in der Statuszeile.

| Werkzeug | Bedienung | Wissenswert |
|---|---|---|
| **Gelände** (H) | Heben, Senken, Einebnen, Glätten, Höhe setzen, Wasser; runder Pinsel (`[` `]`); rechte Taste tauscht Heben/Senken. Stärke *sanft / mittel / stark*, die Höhe als Ebene mit Namen (*Meeresgrund*, *Ufer*, *Normales Land* = Ebene 3, *Hügel 1* bis *12*), Wasser *flach / tief / sehr tief* (Expertenmodus: Viertelebenen). Der Schalter **Hügel glätten** (Heben und Senken, standardmäßig aus) baut statt einer steilen Stufe eine Kuppe mit gleichmäßigen Hängen von ein bis zwei Viertelebenen je Zelle rund um den Pinsel, damit Hügel nicht mehr abgestuft aussehen; je größer der Pinsel, desto flacher der Hügel | Höhe 0 bis 63 Viertelebenen; Nachbarecken folgen, damit keine Zelle steiler als eine Ebene wird. Zellen mit Gleis, Gebäude oder Hochhaus behalten ihre Höhe: erst räumen. Wasser setzt das Wasserbild und senkt die Ecken. |
| **Boden** (G) | Bodenart im Werkzeugfeld wählen: *Freies Land*, *Feld*, *Wald* (Wachstumsstufe wählbar; neuer Wald ist hoher Wald), *Gekauftes Land* (Land der Spielerfirma, nötig für Baumaterial). Mit dem Pinsel malen; die rechte Taste übernimmt die Bodenart unter dem Zeiger | Der Editor baut die Zelle genau wie die Karten des Spiels, aus Bodenart und Höhe der Zelle. Felder, Wälder, gekauftes Land und Häuser liegen nur auf **ebenen** Zellen; Hänge zeichnet das Spiel aus den Höhen. Macht das Geländewerkzeug eine Zelle schräg, verliert sie Feld, Wald, gekauftes Land oder Freies Land (den Hang zeichnet das Spiel); wird ein Hang wieder eben, bekommt er Freies Land, und eine ebene Zelle, die steigt oder sinkt, behält ihre Bodenart auf der neuen Ebene. Boden unter Gleis oder Straße nur im Expertenmodus. Ab 90 % Füllung zeigt ein Balken den Kartenspeicher. |
| **Gebäude** (B) | Bilderlisten im Werkzeugfeld: die Gebäude der Bauwerkzeuge des Spiels (mit Wahrzeichen) und Baumaterial; Rechtsklick reißt ab | Mehrzellige Gebäude werden immer ganz gesetzt, auf den Boden (Pinselgröße und Arbeitsebene gelten nicht und sind ausgeblendet). Ein Geist zeigt das Gebäude vorher. Baumaterial nur auf gekauftem Land oder einem Fabrikhof. Aquarium, Jachthafen und Hafen brauchen Wasser mit einer Landseite (am Ufer eines Sees klicken), die zwei Skistationen einen Hang, der je Zelle eine Ebene fällt; ihre Bilder zeigen so einen Platz. |
| **Stadt** (T) | Was die Stadt selbst baut: *Kleine Häuser* und *Wohnblöcke* mit dem Pinsel malen (rechte Taste: wieder freies Land) und die Hochhäuser der Stadt: Linksklick setzt eines auf ebenes Land, Rechtsklick entfernt es. *Stockwerke jetzt* und *wächst bis*, *wächst weiter*, *gehört der Spielerfirma* | Gebaut nie über Ziel; das Dach muss unter Ebene 15 bleiben („Hochhaus zu hoch für diese Stelle“). Die Wahrzeichen stehen im Gebäude-Werkzeug, mit ihrer festen Höhe. |
| **Gleise** (R), **Straßen** (W) | Auf Startzelle drücken, auf Endzelle loslassen. Arten: Gleis, Tunnel, Brücke, Einschienenbahn (nur Schiene), Rampe; das Mausrad (beim Gleis auch R) dreht die Rampe. In der Rampenliste zeigt ein Pfeil, wohin sie ansteigt (*links oben*, *links unten*, *rechts unten*, *rechts oben*). Rechte Taste entfernt | Es sind die Werkzeuge des Spiels ohne Kosten, sie bauen genau das, was das Spiel baut. Straßen, Straßenbrücken und Tunnel nur entlang der Zellachsen. |
| **Bahnhöfe** (A) | Bahnhof oder Haltestelle in der Bilderliste wählen; R, Umschalt+R oder das Mausrad dreht; auf die geraden Schienen (die Straße) zeigen, dann dreht er sich selbst dazu. Ein Geist zeigt ihn vor dem Klick, rot mit Grund, wenn er nicht passt. Bahnhof am Ende von fünf geraden Gleisen; Bushaltestelle an einer Straße; Erweitern/Verkleinern; Umbenennen in der Liste (16 Zeichen) | Höchstens 60 Bahnhöfe und 40 Haltestellen. Nur ein großer Bahnhof (Typ 4 bis 7, Stadtbahnhof) lässt sich erweitern; ein kleiner (Typ 0 bis 3, Landbahnhof) behält wie im Spiel seine Größe. |
| **Abriss** (D) | Ein Klick entfernt Bahnhof, eine Gleisverbindung, einen Tunnel, eine Rampe oder ein Gebäude | Für den Rest einer Weiche nochmals klicken. |
| **Fahrzeuge** (V) | Platz wählen (Züge 0 bis 29, Busse 30 bis 49, die Busse 21 bis 30 als Plätze 52 bis 61, #382), Modell kaufen, auf Gleis klicken = setzen; Rechtsklick nimmt es von der Karte; *Umkehren* dreht es. Fahrplanteil: Monate, Haltefolge, Abfahrtszeiten | Züge haben 2 bis 5 Wagen. Auf freies, gerades Gleis setzen, nie auf Weiche oder Kreuzung. Plätze 50 und 51 (Super-Projekt) sind schreibgeschützt. Eine Karte mit Bus 21 bis 30 braucht im Spiel die Modern-Regel *Bis zu 30 Busse* und läuft nicht im Original; die Prüfung warnt (`R-EXTRA-BUSES`), weil der MAPnn-Export diese Busse weglässt. |
| **Super-Projekt** | Zwei Bilder (*Hochgeschwindigkeitsbahn*, *Schwebebahn*), die Linienrichtung als Pfeil (*links unten* / *rechts unten*), der Fortschritt *geplant / im Bau / fertig*. Linksklick setzt die Linie durch die Zelle, Rechtsklick entfernt sie | Die Strecke entsteht mit dem Bauschritt des Spiels. Expertenmodus: Richtung `d = 3` / `d = 5`, Stufe 0 bis 2 und die Rohwerte des Eintrags. |
| **Szenario** (C) | Kartenname, *Spielt sich wie Karte* (Berlin, Göteborg, Seattle ... mit einer Zeile, was das für die Aktionäre und Nachrichten heißt), Startansicht (*Aktuelle Ansicht übernehmen*), Kredite als Betrag in DM, Zins in Prozent pro Jahr und Fälligkeitsdatum; Startgeld und Startdatum gelten nur im Remake | Mit *Übernehmen* ein Rückgängig-Schritt. Expertenmodus: Zielplatz als Zahl, Zoom und tiefste Ebene der Startansicht, Stammkapital, Konjunktur-Index, Kredite in 10-DM-Einheiten und Zinsen als Rohwert. |

## 4a. Expertenmodus

**Ansicht > Expertenmodus** (Strg+E; ein Zeichen „Experte“ in der Menüleiste) zeigt mehr; solange die Strenge auf
*Spielregeln* steht, schaltet er nichts Gefährliches frei:

| Wo | Was der Expertenmodus dazugibt |
|---|---|
| Boden | Das Feld **Katalog**: rohe Zellstapel mit Hexwerten und Zählern (DC), „Zellen mit diesem Eintrag finden“, Stapel einer anderen eigenen Karte, eigener Stapel Sprite für Sprite, der unbegrenzte Katalog (Abschnitt 8). Ein dort gewählter Stapel wird roh gemalt; eine gewählte Bodenart malt wieder die Bodenart. Rechtsklick übernimmt dann den rohen Stapel. Boden unter Gleisen und Straßen. |
| Gebäude, Stadt | Stadt-Hochhäuser, rohe Fabriken (Sprite 0x38 / 0x3B) und Filialeinträge im Gebäude-Werkzeug; die Sonder-Hochhäuser 0xA0, 0xA1, 0xA7 und das MA-Byte mit der Stockwerk-Vorschau im Stadt-Werkzeug; Hochhäuser auch auf schrägen Zellen (das Format erlaubt es). |
| Gleise, Straßen, Bahnhöfe | Die Wahl der **Strenge**, Portale am Kartenrand, rohe Gleisstücke (hex), „AP/PB-Einträge reparieren“. |
| Bilder | Die rohen Nummern auf den Kacheln (Typ, Sprite). |
| Was ist hier? | Wird zum **Inspektor**: Zelltyp, Gleiseintrag, Höhe, Ecken, Gebäudezustand (MA), Landklasse, die Sprites jeder Ebene. |
| Ablehnungen | Die technische Meldung hinter dem Satz (Befehl, Zelle, Ebene, Regel). |

**Strenge** (Expertenmodus, im Werkzeugfeld von Gleisen, Straßen, Bahnhöfen): *Spielregeln* (Standard) erlaubt nur, was
ein Spieler bauen kann. *Nur Format* erlaubt auch Portale am Kartenrand und rohe Gleisstücke, die es auf den
Originalkarten gibt. In beiden Fällen kann der Editor nichts schreiben, was das Original nicht laden kann. Beim
Verlassen des Expertenmodus gelten wieder die *Spielregeln*.

## 5. Export ins Original

Zuerst prüfen: Das Feld **Prüfung** darf keine Fehler zeigen. Mit Fehlern wird der Export abgelehnt; Warnungen sind ok.

| Datei > Exportieren | Ergebnis |
|---|---|
| **In DOSBox kopieren ...** | Schreibt die Karte nach `INFOGRAM\A4\MAPnn` deines DOSBox-Laufwerks C. Laufwerk-C-Ordner wählen, dann einen Platz in der Liste anklicken: Sie zeigt, welche der Plätze `MAP01` bis `MAP10` frei sind, welche eigene Karten enthalten und welche zum Spiel gehören (werden nie überschrieben). Eine eigene Karte wird nur mit dem Knopf **Ersetzen** überschrieben (CLI: `--force`); „Ersetzten Ordner vorher sichern“ kopiert ihn vorher nach `INFOGRAM\BACKUP`. „Auch als Spielstand SAVnn schreiben“ legt den Szenario-Spielstand für Startgeld und -datum dazu. |
| **Kartenordner MAPnn ...** | Ordner mit den 13 Kartendateien zum Selberkopieren. |
| **Szenario als Spielstand SAVnn ...** | Spielstand von Tag 1 mit Startgeld und -datum der Karte (eine reine Karte kann sie nicht tragen: das Original startet immer mit eigenen Werten). |
| **Mod-Paket ...** | Teilbarer Ordner oder `.zip` (Abschnitt 6). |

Kommandozeile, gleiches Ergebnis:

```
openA4-cli map export <Ordner> --as map --out MAP03
openA4-cli map dosbox <Kartenordner> --drive-c <DOSBox-Laufwerk-C-Ordner> --slot 3 [--force] [--backup] [--save-slot 1]
openA4-cli map dosbox --list --drive-c <DOSBox-Laufwerk-C-Ordner>      # Plätze, Zustand, Profil
openA4-cli map generate --seed 7 --slot 4 --out <Ordner> --drive-c <DOSBox-Laufwerk-C-Ordner> [--replace-slot] [--backup] [--save-slot 1]
```

**Plätze.** Das Original lädt Karten aus `MAP01` bis `MAP10`, mehr gibt es nicht. Die Platznummer ist zugleich das
**Szenarioprofil**: Sie bestimmt, wer die äußeren A-IV-Aktien hält, wie viele es gibt, den Mengenteiler und einige
Nachrichten (Platz 5 schaltet zwei Nachrichten ab). Der Editor nimmt die Nummer aus der Karte; wer in einen anderen
Platz kopiert, bekommt das Profil *dieses* Platzes, und der Export gibt einen Hinweis aus. Kopieren in einen Platz
**ersetzt** dessen `MAPnn`: vorher den Originalordner sichern.

**Was das Original braucht.** Alle 13 Dateien in exakter Größe, Zellecken höchstens eine Ebene auseinander, höchstens
511 verschiedene Zellstapel, Zoomwerte 1 oder 2 und eine vernünftige Kamera. Der Editor hält das ein, die Prüfung
kontrolliert es vor jedem Export nochmals.

**Der Absturz der leeren Vorlage (`F-AV-ZOOM`).** Eine Karte mit Zoomfeldern von 0 stoppt das Original beim ersten
Zeichnen der Karte mit *"run-time error R6003 - integer divide by 0"* (das Spiel teilt durch den Zoom); Kameragrenzen
von 0 lassen die obere Leiste ungezeichnet. Die leere Vorlage des Editors füllt diese Felder mit den Werten, die alle
12 mitgelieferten Karten teilen, und die Regel `F-AV-ZOOM` lehnt einen Export mit Zoom außer 1 oder 2 ab. Den Fehler
siehst du nur bei Karten anderer Werkzeuge.

**Karte in DOSBox starten:** Spiel starten, **Neues Spiel**, im Kartendialog das Laufwerk auf **C:** stellen, Platz
wählen, Vorspann abbrechen. Das Spiel beginnt am 1. April Jahr 1 mit dem Startgeld des Originals.

## 6. Karte teilen

Nur eine Karte aus **Neue leere Karte** darf geteilt werden. **Exportieren > Mod-Paket** schreibt einen Ordner oder
eine `.zip` mit `mod.json` und `maps/<Ordner>/` (13 Dateien und `map.json` mit Name, Beschreibung, Szenario). Autor und
Lizenz eintragen. Das Paket wird geprüft und abgelehnt, wenn die Karte von einer Originalkarte abstammt oder eine Datei
einer Originalausgabe gleicht. Es kommt wie jeder Mod in den Ordner `mods` ([Pakete](packages.md)). Startgeld und
-datum nimmt es nicht nach DOSBox mit. Spieler des Originals kopieren einen exportierten `MAPnn`-Ordner wie in
Abschnitt 5 und brauchen keinen Mod.

## 7. Skripte: Karte ohne Oberfläche bauen

```
openA4-cli map edit --blank --profile 3 --name "MEINE KARTE" --script meine.jsonl --out out/MEINE-KARTE --exe <_.EXE>
openA4-cli map validate out/MEINE-KARTE --exe <_.EXE>
openA4-cli map export out/MEINE-KARTE --as map --out MAP03
```

Ein JSON-Objekt je Zeile, jede Zeile ein Rückgängig-Schritt, `#` beginnt eine Kommentarzeile. Beispiel:

```
{"cmd": "set_map_name", "name": "MEINE KARTE"}
{"cmd": "set_start_camera", "window": 0, "x": 36, "y": 12, "zoom": 1, "level": 15}
{"cmd": "terrain", "tool": "raise", "x": 95, "y": 95, "radius": 7, "strength": 8, "height": 12}
{"tool": "rail", "from": [40, 29], "to": [60, 69], "level": 3}
{"tool": "station", "bus": false, "type": 1, "at": [40, 30], "level": 3}
{"tool": "place", "slot": 0, "at": [42, 33], "level": 3}
```

Weitere Befehle: `set_scenario_profile` (`slot` 1 bis 10), `set_loan` (`slot`, `amount`, `rate`, `year`, `month`,
`day`), `set_stammkapital` (`amount`), `set_economy_index` (`value` 5 bis 220). `--exe <_.EXE>` lässt die Bauwerkzeuge
die Tabellen des Spiels benutzen. Wird eine Zeile abgelehnt, wird nichts gespeichert (außer mit `--keep-going`). Es gelten die Werkzeugregeln des Editors (`--strictness game_rules`, Standard: keine Portale oder rohen Gleisstücke, kein Erweitern oder Verkleinern eines kleinen Bahnhofs; `--strictness format_only` erlaubt, was die mitgelieferten Karten enthalten).
Vollständiges Beispiel: `tests/acceptance/m913/neustadt.jsonl` im Quellbaum.

### Das Editorfenster per Skript steuern (Spieltests, Screenshots)

`openA4 --editor [Ordner] --headless --editor-script schritte.jsonl` führt den echten Editor (Panels, Werkzeuge,
Auswahllisten) ohne Maus aus, z. B. für Screenshot-Serien bei verschiedenen Skalierungen. Das ist ein zweites
Skriptformat neben dem obigen: ein JSON-Objekt je Zeile, `#` für Kommentare; der Lauf endet mit dem Skript (`--frames N`
bleibt eine Obergrenze). Eine Zeile mit `"cmd"` ist ein Editorbefehl im Format des Journals (ein Rückgängig-Schritt),
eine Zeile mit `"do"` ein Schritt: `tool` (`name`), `brush` (`size`), `level`, `mode` (`expert`), `lang`, `scale`
(`percent`, 0 = automatisch), `pick` (`list` und `index` einer Kachel; Listen: ground, stage, building mit `group`,
town, station, stop, slope, piece, project, direction), `click` (`x`, `y`, `ctrl` = entfernen, `shift` = überbauen, `button`: `right` = die alte Entfernen-Taste), `drag` (`x`,
`y`, `x2`, `y2`), `key` (`key`: Buchstabe, Ziffer, F1 bis F9, PageUp, PageDown, Escape, `[`, `]`; dazu `ctrl`, `shift`,
`alt`), `wheel` (`delta`, `alt`, `ctrl`),
`panel` (tools, inspector, catalogue, validation, history), `frames` (`n`), `shot` (`file`, `window`: ganzes Fenster),
`expect` (`tool`, `brush`, `dirty`, `status`, `zoom`, `level`, `help`, `tooltip` mit `contains`), `undo`, `redo`, `save_as` (`folder`). Eine abgelehnte Aktion lässt den
Schritt scheitern (`"allow_refusal": true` macht weiter); der erste Fehler beendet den Lauf mit Exitcode 1 und einer
Logzeile `Datei:Zeile: Schritt -> Grund`. Das Seitenverhältnis ist die Fenstergröße des Laufs (`--window 2560x1080`), die
Panel-Skalierung ein `scale`-Schritt oder `--ui-scale`. Vor dem letzten `shot` ein `frames` einfügen.

## 8. Katalog und Grenzen

| Grenze | Wert |
|---|---|
| Kartengröße | 128 x 128 Zellen, fest |
| Verschiedene Zellstapel / Gleisstapel | 511 / 1.023 |
| Bahnhöfe / Haltestellen | 60 / 40 |
| Fahrzeuge | 30 Züge, 20 Busse |
| Weichen- / Kreuzungseinträge | 100 / 150 |
| Filialen | 512 |
| Kartenname | 16 Zeichen |
| Bilder | nur die 512 Sprites des Originals; neue Bilder nur über Mods (nur OpenA4) |

Gleiche Stapel werden geteilt, Bodenvarianten kosten also wenig. Das Boden-Werkzeug zeigt ab 90 % einen Balken
„Kartenspeicher“, das Katalogfeld (Expertenmodus) immer `belegt / 512`; ist er voll, lehnt der Editor das Malen ab
(„Kartenspeicher voll.“; der Expertenmodus nennt dazu „511 of 511 stacks in use“).

**Unbegrenzter Katalog (nur OpenA4, Roadmap M9.16).** Das Kästchen *Unbegrenzter Katalog (nur Remake)* im Katalogfeld
(im Spiel: Spielregeln → `tweak.unlimited_catalogue`; standardmäßig aus) hebt die 511-Grenze auf bis zu 32.768 Stapel
an; die Zähler werden dann bei jedem Speichern neu gezählt. Eine Karte, die wirklich mehr als 511 Stapel braucht, wird
mit den Dateien des Originals für alles, was passt, gespeichert und der Rest im Objekt `"catalogue"` von
`OPENA4.JSON` (Format: [`spec/formats/saves.md`](../spec/formats/saves.md) 13); sie ist als remake-only markiert, und
die Szenarionummer in `AV.DAT` wird als 0 geschrieben, damit das Original den Platz als leer zeigt, statt die Karte
falsch zu lesen. Solange 511 Stapel reichen, wird die Karte verdichtet und als normale Originaldateien gespeichert; die
Option allein ändert also kein Byte. Die Prüfung meldet eine solche Karte als `R-UNLIMITED-CATALOGUE`; der MAPnn- und
der Spielstand-Export, Mod-Pakete und die Kopie nach DOSBox lehnen sie ab, und OpenA4 lädt sie nur mit eingeschalteter
Option (ein Spielstand trägt die Option mit). Ausschalten lässt sich die Option wieder, sobald die Karte höchstens 511
Stapel nutzt.

## 9. Testen in DOSBox

- Einmal `openA4-cli map validate <Ordner> --exe <_.EXE>` laufen lassen: das prüft zusätzlich mit den Tabellen des
  Spiels.
- Klein anfangen: eine Strecke, zwei Bahnhöfe, ein Zug. Einen Spielmonat laufen lassen, bevor mehr dazukommt.
- Zwei Züge auf einem Gleis blockieren sich (Nachricht "blockiert", wöchentlich 5 Mio. DM Strafe). Zweigleisig bauen.
- Einen Zug nicht direkt auf eine Weiche oder ein Portal setzen; wenige Zellen Abstand genügen.
- Vom Platz des Kartenprofils aus testen: ein anderer Platz wendet *dessen* Profil an.
- Im Editor gesetztes Startgeld und -datum ignoriert eine reine Karte; zum Testen den SAV-Export benutzen.

## 10. Fehlersuche

| Problem | Ursache und Abhilfe |
|---|---|
| Export abgelehnt, "blockiert durch Fehler" | Feld Prüfung lesen; jede Meldung nennt die Regel ([`map-rules.md`](map-rules.md)), die Zelle und was falsch ist. |
| "run-time error R6003" beim ersten Kartenzeichnen | Zoomfeld 0 (`F-AV-ZOOM`). Eine Karte mit dem aktuellen Editor exportieren. |
| Geländeänderung abgelehnt | Eine Pinselzelle hat Gleis, Gebäude oder Hochhaus: erst abreißen. |
| Malen abgelehnt, „Kartenspeicher voll.“ | 511 verschiedene Zellstapel belegt: Bodenarten und Gebäude wiederverwenden, die schon auf der Karte sind. |
| Boden nicht gemalt, „Nur auf ebenem Land.“ | Felder, Wälder, gekauftes Land und Häuser brauchen eine ebene Zelle; mit dem Gelände-Werkzeug einebnen. |
| Bahnhof lässt sich nicht bauen | Er braucht fünf gerade Gleise und den Cursor an einem Ende der Gebäudereihe. |
| Fahrzeug lässt sich nicht setzen | Falsche Gleisart für das Modell, Weiche, Kreuzung oder belegte Zelle; die Statuszeile nennt es. |
| Mod-Paket abgelehnt: abgeleitet | Die Karte stammt von einer Originalkarte. Auf einer leeren Karte neu bauen. |
| Mod-Paket abgelehnt: gleicht einer Originaldatei | Eine Datei ist mit der des Spiels identisch. Karte ändern. |
| Seltsame Startwerte in DOSBox | Das Profil des Platzes galt; in den Platz des Profils kopieren. |
| Nur graue Rauten auf dem Bild | Kein `--data`: Vorschaugrafik. `--data <Spieleordner>` angeben. |
| Arbeit verloren | In `<Benutzerdaten>/editor/autosave/` nachsehen. |

Für einen Fehlerbericht Log und, nach einem Absturz, den Absturzbericht beilegen (er nennt das aktuelle Werkzeug und
die letzten Journaleinträge).
