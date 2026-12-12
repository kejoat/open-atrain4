# Anzeige-Voreinstellungen (Beispielmod)

Zwei Parameter-Voreinstellungen für die eigenen Bildschirmeffekte von OpenA4 (eigenes Werk, CC0). Eine Voreinstellung
nennt einen eingebauten Effekt und setzt dessen Stärken; Shader-Code enthält sie nicht. Spiel mit der Voreinstellung
starten:

```
openA4 --shader display_presets:soft-crt
openA4 --shader display_presets:night-glass --effect-strength 80
```

Effekte brauchen den GPU-Renderer und sind nie an, solange man sie nicht verlangt. Prüfen:
`openA4-cli mod check examples/mods/display_presets`. Anleitung:
[Anzeige-Voreinstellungen](../../../docs/modding/display-presets.de.md).
