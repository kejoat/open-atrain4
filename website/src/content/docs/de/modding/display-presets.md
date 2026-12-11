---
title: Anzeige-Voreinstellungen
description: "Wie ein Mod Parameter-Voreinstellungen für die Bildschirmeffekte von OpenA4 mitbringt: Dateiformat, Start mit --shader, Prüfung mit mod check."
sidebar:
  order: 5.5
  label: "Anzeige-Voreinstellungen"
---

Ein Mod kann **Anzeige-Voreinstellungen** mitbringen: kleine JSON-Dateien, die Werte für die Bildschirmeffekte wählen, die
OpenA4 schon hat (Scanlines, Farbstreifen-Maske, Wölbung, Vignette). Eine Voreinstellung enthält keinen Shader-Code, kann
also weder Regeln, Spielstände noch die Simulation ändern; sie ändert nur, wie das Bild gezeigt wird. Englische Version:
the English wiki page. Beispielmod: [`examples/mods/display_presets`](https://github.com/kejoat/open-atrain4/tree/main/examples/mods/display_presets) (CC0).

## Die Datei

`assets/display/presets/<id>.json` im Mod. Die ID hat 1 bis 32 Zeichen `a-z`, `0-9`, `_` und `-`.

```json
{
  "name": { "en": "Soft CRT", "de": "Weiches CRT" },
  "effect": "crt",
  "strength": 80,
  "scanlines": 35,
  "vignette": 20
}
```

| Schlüssel | Bedeutung |
|---|---|
| `effect` (Pflicht) | ein eingebauter Effekt als Ausgangspunkt: `off`, `scanlines-light`, `scanlines`, `crt-cheap`, `crt`, `crt-curved` |
| `name` | optionaler Anzeigename je Sprache (`en`, `de`) |
| `strength` | Gesamtstärke 0..100 (Standard 100), skaliert die Teile des Effekts |
| `scanlines`, `mask`, `curvature`, `vignette` | setzt einen Teil auf 0..100 und ersetzt den Wert des Effekts (0 schaltet ihn ab) |

Alle Zahlen sind ganze Zahlen. **Unbekannte Schlüssel sind Fehler**, ebenso unbekannte Effektnamen und Werte außerhalb 0..100.

Eine Voreinstellung, die `scanlines`, `mask` oder `vignette` ausdrücklich setzt (z. B. `soft-crt`), wird von `--effect-strength` nicht verändert; stattdessen die einzelnen Parameter verwenden.

## Eine Voreinstellung benutzen

Voreinstellungen werden nur per Startparameter oder Konfiguration gewählt, es gibt keinen Menüeintrag:

```
openA4 --shader <mod>:<voreinstellung>     z. B.  openA4 --shader display_presets:soft-crt
```

oder in `openA4.json`: `"display_effect": "display_presets:soft-crt"`. Der Mod muss installiert und aktiviert sein; sind Mod,
Voreinstellung oder Datei falsch, schreibt das Spiel eine Logzeile mit dem Grund und läuft ohne Effekt. Teile, die man auf
der Kommandozeile angibt (`--scanlines 50` ...), gehen vor die Werte der Voreinstellung. Wie jeder Effekt braucht sie den
GPU-Renderer und ist aus, solange man sie nicht verlangt.

**Klassisch** (der pixelgenaue Originallook) ignoriert `display_effect` aus `openA4.json`; eine Voreinstellung aus der
Konfiguration gilt dort also nie. `--shader <mod>:<voreinstellung>` auf der Kommandozeile gilt, weil man es ausdrücklich verlangt.

## Prüfen

`openA4-cli mod check <mod>` hat eine Stufe `presets`: jede Datei unter `assets/display/presets/` muss `<id>.json` heißen und
gültig sein. Fehler nennen Datei und JSON-Pointer, z. B. `assets/display/presets/soft.json /gloss: is an unknown property (...)`.
Siehe [mod-check.md](/open-atrain4/de/modding/mod-check/).
