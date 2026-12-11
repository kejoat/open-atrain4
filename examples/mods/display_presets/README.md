# Display presets (sample mod)

Two parameter presets for OpenA4's own screen effects (own work, CC0). A preset names a built-in effect and sets its
strengths; it contains no shader code. Start the game with the preset:

```
openA4 --shader display_presets:soft-crt
openA4 --shader display_presets:night-glass --effect-strength 80
```

Effects need the GPU renderer and are never on unless you ask. Check: `openA4-cli mod check examples/mods/display_presets`.
Guide: [Display presets](../../../docs/modding/display-presets.md).
