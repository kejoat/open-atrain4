# OpenA4 app icon

App icon © the OpenA4 project owner, created for OpenA4, licence as the repo.

| File | Use |
|---|---|
| `source/openA4-source.jpg` | source of 1024 to 128: the owner's base artwork (2048 × 2048) |
| `source/openA4-pixel-source.jpg` | source of 64 and 48: the owner's pixel-look version of the same scene (2048 × 2048, AI-made by the owner; its painted checkerboard outside the frame is cut away) |
| `pixel_grids.py` | source of 32 and 16: hand-placed pixel art as character grids (16 = the owner's pick "variant C") |
| `openA4-1024.png` | master with transparent corners |
| `openA4-512.png` … `openA4-128.png` | downscales of the base artwork (Linux hicolor icons, the window icon, store sizes) |
| `openA4-64.png`, `openA4-48.png` | downscales of the pixel-look artwork (its chunky pixels read better at these sizes) |
| `openA4-32.png`, `openA4-16.png` | the pixel art from `pixel_grids.py` (a downscale is unreadable there) |
| `openA4-24.png` | the 32 px pixel art scaled down smoothly |
| `openA4.ico` | Windows: 256 as PNG, 128 / 64 / 48 / 32 / 24 / 16 as 32-bit BMP |
| `make_icons.py` | rebuilds all of the above from the sources (`py -3 -I assets/icon/make_icons.py`, needs Pillow) |

Where the icon is used: [docs/building.md](../../docs/building.md#release-packages).
