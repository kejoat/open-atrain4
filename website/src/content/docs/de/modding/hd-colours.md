---
title: HD-Grafik und Palettenfarben
description: Wie größere Grafik und Echtfarben-Grafik in OpenA4 Nacht, Jahreszeiten und abgedunkelte Bereiche mitmacht, mit Schritt-für-Schritt-Beispielen für Echtfarben-PNGs und palettenindizierte Grafik und den Befehlen zum Prüfen.
sidebar:
  order: 5.4
  label: "HD-Grafik und Farben"
---

Das Originalspiel hat 256 Farben und ändert das Aussehen des ganzen Bildschirms, indem es die **Palette tauscht**: eine
andere Palette für jede Stunde des Tages, für jede Jahreszeit, für die Börse und beim Ein- und Ausblenden. Die Bilder
selbst ändern sich nie. Diese Seite erklärt, wie Grafik für den Nachbau in der 2-, 3- oder 4-fachen Originalgröße dabei
mitmacht, und zeigt beide Wege, sie herzustellen. Die Dateiregeln (Größen, Alpha, Ladereihenfolge) stehen in
[HD art](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/hd-art.md) (englisch); diese Seite ist die
praktische Anleitung.

## Die zwei Wege im Überblick

| | Echtfarben-PNG | Palettenindiziertes PNG |
|---|---|---|
| Was du zeichnest | beliebige Farben (RGB oder RGBA) | nur die Farben der Spielpalette |
| Tageslicht | genau deine Farben | genau die Palettenfarben |
| Nacht, Jahreszeiten, Überblendungen, abgedunkelte Bereiche | folgt der Palette **näherungsweise** (Ankerformel unten) | folgt **exakt**, wie die Originalgrafik |
| Aufwand | zeichnen, exportieren, fertig | ein Zusatzschritt: auf die Spielpalette indizieren |
| Wähle es für | die meiste Grafik: Gebäude, Fahrzeuge, farbreiche Bilder | Grafik, die zu jeder Stunde und Jahreszeit stimmen muss oder zum Originalaussehen passen soll |

Du kannst beide in einem Mod mischen, Datei für Datei.

## Wie Echtfarben-Grafik der Palette folgt (die Ankerformel)

Ein Echtfarben-Pixel hat keinen Paletten-Index, also gibt ihm das Spiel einen. Beim Laden deines PNG **merkt sich jedes
Pixel die Farbe der Tageslicht-Palette des Spiels, die ihm am nächsten liegt**: seinen *Anker*. (Für Kartensprites ist
das `PLT1.COL` Nummer 3, für Bilder die Palette des Bildes; Sprites nutzen nie Index 0, den transparenten.) Das Pixel
behält außerdem sein **Detail**: wie weit deine Farbe von der Farbe des Ankers entfernt ist.

Auf dem Bildschirm erscheint dann:

- **Tageslicht:** Farbe des Ankers plus Detail, also genau die Farbe, die du gezeichnet hast.
- **Palettenwechsel:** Der Anker nimmt die Farbe an, die die aktuelle Palette diesem Index gibt (Nachtblau,
  Herbstbraun, Winterweiß, die Börsenpalette, eine Überblendung nach Schwarz). Das Pixel **wandert mit seinem Anker**.
- **Dunklerer Anker** (Nacht, Überblendung, die abgedunkelte Karte um die Börse): Das Detail wird im gleichen
  Verhältnis abgedunkelt, deine feinen Details bleiben sichtbar, leuchten aber nie im Dunkeln, und ein schwarzer
  Bildschirm bleibt schwarz.
- **Hellerer oder anders gefärbter Anker** (Schnee im Winter, Morgenlicht): Das Detail wird unverändert addiert.

<details>
<summary>Die genaue Formel</summary>

Für ein Pixel mit Farbe *c* und Anker *a*, mit *P* der jetzt angezeigten Palette, *Pref* der Tageslicht-Bezugspalette
und *Y* der Helligkeit (0,299 R + 0,587 G + 0,114 B):

`gezeigt = P[a] + (c - Pref[a]) * min(1, Y(P[a]) / Y(Pref[a]))`

Mit *P* = *Pref* ergibt das wieder *c*.
</details>

**Die Einschränkung in einfachen Worten:** Das Detail behält seinen **Farbton**. Ist dein Dach ein rötliches Detail auf
einem grünen Anker, bleibt es rötlich, wenn der Winter den Anker weiß färbt; es wird nachts nicht blau, wie ein
indiziertes Rot es würde. Eine Farbe weit von allen Paletteneinträgen weicht stärker vom Originalaussehen ab als eine
nahe. Tipps:

- Nimm für die Hauptflächen Farben **nahe an den Spielfarben** (ein Dach in der Farbe des Originaldachs) und halte
  starke Abweichungen für kleine Details.
- Teste nachts und im Winter (siehe [Prüfen](#das-ergebnis-prüfen)).
- Muss eine Datei zu jeder Zeit exakt stimmen, mache sie palettenindiziert (Weg 2).

## Weg 1: Echtfarben-PNG, Schritt für Schritt

Beispiel: ein 2×-Ersatz für Kartensprite 0 des Blatts `T01.X32` (nimm die Größe des Sprites deines Spiels, die der
[Asset-Viewer](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md) zeigt; das Beispiel nimmt 32 × 16 an).

1. **Ordner und Name.** In deinem Mod-Ordner:

   ```
   my_art/
     mod.json
     hd/2x/sprites/T01.X32/0.png      <- Sprite 0 des Blatts T01.X32 in 2x
     hd/2x/pictures/OVER05.256.png    <- ein Bild in 2x (1280 x 960)
   ```

   `hd/<k>x/` mit *k* = 2, 3 oder 4. Sprite-Id `s` ist Nummer `s mod 64` im Blatt `T0(s div 64 + 1).X32`. Bilder heißen
   wie die Originaldatei plus `.png`. In `mod.json` ist nichts Besonderes nötig; setze das Tag `"graphics"`.
2. **Größe = Original × k.** Ein Sprite, das im Original 32 × 16 groß ist, ist bei 2× 64 × 32, bei 3× 96 × 48. Ein
   Bild (z. B. 640 × 480) ist bei 2× 1280 × 960. Eine falsche Größe lehnt das Spiel beim Laden ab.
3. **Zeichne in einem beliebigen Programm** in eigenen Farben. Kopiere keine Originalgrafik in deinen Mod: mache eigene.
4. **Exportiere als PNG, 8 Bit pro Kanal, RGB oder RGBA, nicht verzahnt.**
   - **Sprites:** RGBA. Transparente Teile haben Alpha **0**, feste Teile Alpha **255**, nichts dazwischen: Glättung
     gegen Transparenz ausschalten oder "Alpha-Schwellwert" setzen. (GIMP: *Ebene > Transparenz > Alpha-Schwellwert*.
     Aseprite: ohne halbtransparente Farben zeichnen.)
   - **Bilder:** voll deckend (RGB, oder RGBA mit Alpha 255 überall).
5. **Prüfen** wie [unten](#das-ergebnis-prüfen).

Ein kleiner Beispiel-Mod mit einem synthetischen Sprite liegt im Repository:
[`examples/mods/hd_colours`](https://github.com/kejoat/open-atrain4/tree/main/examples/mods/hd_colours) (das Sprite
erzeugt `examples/tools/make_hd_example_art.py`).

## Weg 2: palettenindizierte Grafik, Schritt für Schritt

Ein indiziertes PNG speichert pro Pixel eine Nummer und eine Palette mit 256 Farben. Ist diese Palette **die des
Spiels**, nutzt deine Grafik die Farbnummern des Spiels, und die Palettenwechsel des Spiels verändern sie genau wie die
Originalgrafik.

1. **Spielpalette exportieren** aus deinem eigenen Spielordner mit dem Hilfsskript des Projekts (nur Python 3):

   ```
   py -3 examples/tools/hd_art_index.py --col "<Spielordner>/PLT1.COL" --bank 3 --export-palette palette.png
   ```

   `palette.png` ist ein 16 × 16 Pixel großes Bild der 256 Farben von `PLT1.COL` Nummer 3 (Bank 3 ist Tageslicht).
   Welche Palette eine Datei nutzt: Kartensprites und die meisten Bilder `PLT1.COL` Nummer 3; Titel- und Menübilder
   `PLTI.COL` Nummer 3; die Börse `PLTJ.COL` Nummer 2; die `NEWS*`-Bilder ihre eigene `NEWS*.PAL`. Behalte
   `palette.png` für dich; sie stammt aus deinem Spiel, veröffentliche sie nicht.
2. **Zeichne oder konvertiere deine Grafik** in der Endgröße (Original × k), in beliebigen Farben.
3. **Auf die Spielpalette indizieren.** Entweder macht das Skript es (nächste Farbe, alles in einem Schritt):

   ```
   py -3 examples/tools/hd_art_index.py art.png hd/2x/sprites/T01.X32/0.png --col "<Spielordner>/PLT1.COL" --bank 3 --kind sprite
   ```

   `--kind sprite` macht Pixel mit Alpha unter 128 transparent (Index 0) und nutzt Index 0 nie für feste Pixel;
   `--kind picture` (Standard) nutzt alle Farben. Oder in deinem Programm, zum Beispiel mit Dithering:
   - **GIMP:** *Fenster > Andockbare Dialoge > Paletten*, dort *Palette importieren* aus dem Bild `palette.png`; dann
     *Bild > Modus > Indiziert* mit *Eigene Palette verwenden*, Dithering aus (oder Floyd-Steinberg für Fotos).
   - **Aseprite:** `palette.png` als Palette laden (*Palette-Optionen > Palette laden*), dann *Sprite > Farbmodus >
     Indiziert*. Farbe 0 für Transparenz in Sprites freihalten.
   - **ImageMagick:** `magick art.png -dither FloydSteinberg -remap palette.png PNG8:art_indexed.png`, danach das
     Skript über das Ergebnis laufen lassen, damit die Farbnummern die des Spiels sind.
4. **Ablegen** in denselben Ordnern wie Echtfarben-Grafik (`hd/2x/sprites/...`, `hd/2x/pictures/...`).
5. **Prüfen** wie unten.

Was das Spiel bei indizierten PNGs prüft: Die Paletteneinträge müssen zur Spielpalette passen (verglichen mit den 6 Bit
pro Kanal der VGA); das PNG darf weniger Einträge haben, wenn kein Pixel einen fehlenden nutzt; in Sprites ist nur
Index 0 transparent.

**Doppelte Farben:** Haben zwei Paletteneinträge bei Tageslicht dieselbe Farbe, nimmt das Skript den ersten. In anderen
Bänken können sie verschieden aussehen (ein Fenster, das nachts leuchten soll); setze diesen Teil dann in deinem
Programm von Hand auf den richtigen Index.

### Was noch nicht geht: eine Datei pro Palette

Der Entwurf erwog auch, je Stunde oder Jahreszeit ein eigenes PNG zu liefern (etwa eine Nachtversion), das Spiel tut das
aber **nicht**: Es gibt keinen `night/`-Ordner und keine Variante einer Datei je Bank. Heute stehen dir drei Mittel zur
Verfügung, das Aussehen in anderen Paletten zu steuern:

- die Grafik **indiziert** liefern (exakt zu jeder Stunde und Jahreszeit),
- sie in Echtfarben liefern (Ankerformel, näherungsweise), oder
- ändern, wie ein Index **aussieht**, mit einem **Palettenersatz** (`palettes/PLT1.COL/<Nummer>.png`, siehe
  [Replacing assets](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md), englisch); das ändert
  jedes Pixel mit diesem Index in dieser Bank, in Grafik des Spiels und deines Mods.

## Welcher Maßstab benutzt wird

Das Spiel nimmt den größten Maßstab deiner Grafik, der den Zoom des Bildschirms teilt: Mit 2×- und 4×-Grafik zeigt ein
1080p-Bildschirm (Zoom 2) 2×; einmal weiter hineingezoomt (4×) 4×; 3×-Grafik braucht Zoom 3 oder 6. Die halbe
Kartenansicht nutzt immer die Originalsprites. Grafik wird nie um ungerade Faktoren skaliert.

## Das Ergebnis prüfen

1. **Formatprüfung** (braucht keine Spieldaten):

   ```
   openA4-cli mod check my_art
   ```

   Die Stufe `art` nennt jede Datei unter `hd/` mit falschem Pfad, einem PNG, das das Spiel nicht nutzen kann (nicht
   RGB, RGBA oder indiziert, verzahnt, Teiltransparenz in Echtfarben) oder einer Größe, die kein Vielfaches des
   Maßstabs ist. Die genaue Größe und die Palette prüft das Spiel beim Laden gegen deine Spieldaten; das Log nennt dann
   Datei und erwartete Werte, und es wird die Originalgrafik gezeigt. `mod validate` macht dieselbe Kurzprüfung.
2. **Auf einer Karte ansehen** in 2× bei Tageslicht (Standard ist `PLT1.COL` Nummer 3), nachts und im Winter:

   ```
   openA4-cli map render <Kartenordner> --exe <Spielordner>/_.EXE --game <Spielordner> \
       --out day.png --scale 2 --mods-dir <Ordner mit my_art>
   openA4-cli map render ... --out night.png   --scale 2 --mods-dir ... --bank 0
   openA4-cli map render ... --out winter.png  --scale 2 --mods-dir ... --palette <Spielordner>/PLT3.COL --bank 3
   openA4-cli map render ... --out winter_night.png --scale 2 --mods-dir ... --palette <Spielordner>/PLT3.COL --bank 7
   ```

   `--scale 2..4` zeichnet in dieser Größe (nimm den Maßstab deiner Grafik), `--mods-dir` wendet die Sprite-Grafik der
   Mods in diesem Ordner an (`--enable <id>` beschränkt auf genannte Mods), `--bank 0..7` wählt die Palettenbank (3
   Tageslicht; 0 und 7 Nacht; 1, 2 Morgen; 4, 5, 6 Abend) und `--palette` eine Palettendatei: `PLT1.COL` Frühling und
   Sommer, `PLT2.COL` Herbst, `PLT3.COL` Winter. Vergleiche die vier Bilder: Indizierte Grafik ändert sich wie die
   Originalsprites, Echtfarben-Grafik folgt ihrem Anker. `map render` zeigt nur Kartensprites; Bilder prüfst du im
   Spiel.
3. **Im Spiel:** HD-Grafik erscheint, wenn der Bildschirm mindestens 2× vergrößert ist (siehe
   [HD art](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/hd-art.md#in-the-game)); im Spiel siehst du auch
   die abgedunkelte Karte um die Börse und die Überblendungen.

## Siehe auch

- [HD art (Dateiregeln, Ladereihenfolge)](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/hd-art.md) und
  [Replacing assets](https://github.com/kejoat/open-atrain4/blob/main/docs/modding/assets.md) (englisch)
- [Einen Mod prüfen und packen](/open-atrain4/de/modding/mod-check/) und [Mod-Grenzen](/open-atrain4/de/modding/mod-limits/)
- [Erste Schritte mit Mods](/open-atrain4/de/modding/getting-started/)
