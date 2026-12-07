# Klang und Schrift (Beispiel-Mod)

Zeigt die drei Arten kosmetischer Inhalte, die neben Bildern ohne Code auskommen: eine Schrift, Klänge und Texte.
Alles ist eigene Arbeit (CC0), erzeugt von
[`examples/tools/make_sound_and_type_example.py`](../../tools/make_sound_and_type_example.py) (die Texte von Hand).

- `fonts/ASC16L.M16.png` + `fonts/ASC16L.M16.json`: zehn Siebensegment-Ziffern für die große 16-Pixel-Schrift. Die
  Metrik-Datei nennt die Zeichen des Blatts (`"glyphs": "0123456789"`), alle anderen Zeichen behalten die Glyphe der
  Spielschrift. `mod check` warnt vor den fehlenden Zeichen (und Umlauten); das ist hier gewollt.
- `sounds/TURNPAGE.VOC.wav`: das Umblätter-Geräusch von UMSATZ, BERICHT, FILIALEN und WACHSTUM. Das Spiel spielt es so
  laut wie das ersetzte Geräusch.
- `music/TRACK02.ogg`: eine 8-Sekunden-Schleife für CD-Track 2, die Frühlingsmusik (Musiknummer 1). Mono, 22050 Hz,
  Ogg Vorbis: Das Spiel wandelt sie ins CD-Format und gleicht ihre Lautstärke an.
- `texts/en.json`, `texts/de.json`: zwei Texte des Remakes unter `"remake"` (die Spieltakt-Beschriftung im
  Optionen-Fenster und die Meldung, wenn die Bank geschlossen hat).

Alles ist kosmetisch: Mod in *System > Mods* ein- oder ausschalten, auch im laufenden Spiel; Spielstände hängen nie
davon ab. Im Klassisch-Modus wird kein Mod geladen.

Regeln: [Grafiken, Klänge und Texte ersetzen](../../../docs/modding/assets.md). Prüfen:
`openA4-cli mod check examples/mods/sound_and_type`.
