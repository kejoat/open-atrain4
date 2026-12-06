# HD-Farben (Beispiel-Grafikmod)

Ein synthetisches 2x-Kartensprite in Echtfarben, `hd/2x/sprites/T01.X32/0.png` (64 x 32, RGBA, eigene Grafik, CC0),
erzeugt von [`examples/tools/make_hd_example_art.py`](../../tools/make_hd_example_art.py). Es zeigt Ordnerstruktur und
Alpha-Regeln von HD-Grafik in Echtfarben; die Farben folgen Nacht, Jahreszeiten und Überblendungen über die
Anker-Formel.

Das Sprite ist ein Platzhalter: Seine Größe (64 x 32) ist nicht die von Sprite 0 aus `T01.X32` in deinem Spiel, das
Spiel lehnt es daher beim Laden ab und schreibt die erwartete Größe ins Log (`openA4-cli mod check` kennt diese Größe
nicht). Zum echten Ausprobieren zeichne es neu in der doppelten Größe eines Sprites deines Spiels. Die Palette-Variante
braucht die Palette deines eigenen Spiels, darum liegt keine indizierte Datei bei: erzeuge sie mit
[`examples/tools/hd_art_index.py`](../../tools/hd_art_index.py).

Schritt für Schritt: [HD-Grafik und Palettenfarben](../../../docs/modding/hd-colours.md).
Prüfen: `openA4-cli mod check examples/mods/hd_colours`.
