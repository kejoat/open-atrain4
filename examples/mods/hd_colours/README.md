# HD colours (sample art mod)

One synthetic true-colour 2x map sprite, `hd/2x/sprites/T01.X32/0.png` (64 x 32, RGBA, own art, CC0), made by
[`examples/tools/make_hd_example_art.py`](../../tools/make_hd_example_art.py). It shows the file layout and the alpha
rules of true-colour HD art; the colours follow night, seasons and fades through the anchor formula.

The sprite is a stand-in: its size (64 x 32) is not the size of sprite 0 of `T01.X32` in your game, so the game
rejects it when it loads the art and logs the size it expected (`openA4-cli mod check` cannot know that size). To
try it for real, redraw it at 2 x the size of a sprite of your game. The palette-indexed way needs the palette of your
own game, so no indexed file is shipped: make one with
[`examples/tools/hd_art_index.py`](../../tools/hd_art_index.py).

Step by step: [HD art and palette colours](../../../docs/modding/hd-colours.md).
Check: `openA4-cli mod check examples/mods/hd_colours`.
