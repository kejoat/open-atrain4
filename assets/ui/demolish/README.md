# Demolish tool icon (Modern)

© OpenA4 project owner, made for OpenA4, licence as the repo.

| File | Use |
|---|---|
| `owner-demolish-template.png` | the owner's pixel art (1024 × 1024, 48 × 48 logical pixels, excavator with a wrecking ball) |
| `make_demolish_icon.py` | samples the template to logical pixels and prints the hand-tuned 12 × 12 grid as the C++ array in `src/ui/src/map_frame.cpp` (`kDemolishIcon`) |

The icon is one ink colour (the game's panel ink) on the button's own grey; the grid is compiled in, nothing is loaded at runtime.
