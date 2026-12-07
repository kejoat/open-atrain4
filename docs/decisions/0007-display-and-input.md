# 0007: Display, scaling and input

- Date: 2026-12-04
- Status: accepted (owner)

## Display

- **First start:** the game uses the monitor's current resolution and aspect ratio (borderless fullscreen) and picks a
  UI size that is comfortably readable, like the original in DOSBox: whole-number zoom `k = max(1, floor(screen
  height / 540))` (1080p → 2, 1440p → 2, 2160p → 4), logical canvas = screen / k. On 16:9 or wider monitors this is
  widescreen and the map view shows more in both directions; on 4:3 it equals the original layout.
- **Settings:** aspect ratio (auto, 4:3 classic with side bars, any other ratio), window or fullscreen, any resolution,
  UI zoom (whole-number steps; optional smooth scaling like a DOSBox window).
- **UI is never stretched:** top bar with the title left, the System button centred and the date at the right
  (owner decision 2026-12-05), **bottom button bar centred** (owner OK; adjustable later), windows
  and dialogs in a centred 640×480 area, gaps filled with the original bar background. Classic 640×480 is the
  reference mode for comparison tests.

## Input

- Mouse: **no acceleration and no smoothing by default**, the same speed on X and Y, raw input where available (SDL3
  relative mode with system scaling off), a sensitivity setting. The cursor is drawn by the game in logical pixels.
- Comfort extras are options: mouse-wheel zoom/scroll, edge scrolling, faster game speeds, key rebinding. The
  "Classic" preset turns them off; vanilla rules are never affected by them.
- Owner decision 2026-12-05: the mouse wheel on the map **zooms** by default (full size / the original's half size,
  around the pointer; Optionen: wheel = zoom or scroll); the Classic canvas keeps the original's view. In windows
  the wheel scrolls lists like their arrows. The OS cursor is hidden over the canvas only (the game draws its own),
  shown outside it, without focus and over ImGui overlays (`app/cursor_policy.hpp`).
- Owner request 2026-12-05: beyond full size the wheel continues to **2× and 3× magnification** of the map view
  (half → 1 → 2× → 3×). The map is drawn at native size into a source picture of view / factor and scaled up with
  nearest neighbour into the map view (`render/magnify.hpp`); frame, panels, bars and windows keep their size.
  Whole factors only (1.5× would give uneven pixels; not offered). Camera limits follow the smaller source, smooth
  scrolling and dragging keep their speed on the screen, picking and tool cursors convert through
  `GameApp::magnifier()` / `map_viewport()`. Off in the Classic canvas and in scroll mode, never saved; the highest
  level is `openA4.json` `extras.magnify` (1..3, default 3).
- The windows that sit on the bottom bar (Bericht 73–77, Wachstum 80, Bank 83/84) keep the original's place relative
  to the centred bottom bar (`ui::bottom_bar_origin`), so in widescreen they are centred horizontally; at 640×480
  they are exactly where the original draws them.

## Owner decision 2026-12-05: first-start default

- The first start uses the current monitor's best fit: its aspect ratio (widescreen where the screen is widescreen)
  and a whole-number zoom chosen so that the UI stays at about the original's size (the formula above).
- Users can switch to the original sizes, Classic 640×480, in the options.
- Implemented (`app::best_fit_zoom`, `openA4.json` keys `fullscreen` and `zoom`): zoom = height / 540 rounded to the nearest whole number, so 1080p → 2 and 1440p → 3 (a canvas of exactly 480 lines), 2160p → 4; reduced while the canvas would fall below 640×480. This replaces the floor rule above for the first start.

## Owner decision 2026-12-06: title screen bars

- The bars around the 640×480 title screen (and the System menu over it) are filled with the title picture's own
  edges, approach "A2 edge stretch": the logo-free outer strip (179 columns, 96 rows) is mirrored at the picture edge
  and stretched more toward the window edge. The canvas stays integer-scaled and byte-identical in the centre; hit
  areas and mouse mapping do not change. Remake title edge fill (always on in Modern since #102, black bars in Classic);
  black bars as before when it is off. Algorithm and rules: `render/edge_fill.hpp`, [`spec/ui.md`](../spec/ui.md)
  section 5.

## Amendment 2026-12-07: graphics settings in Optionen (issue #180)

The "Settings" line above is implemented for aspect ratio, window / fullscreen and resolution (code
`app/display_settings.hpp`, `app::canvas_scaling`, `Game::sync_display` in `main.cpp`; Optionen layout in
[`spec/ui.md`](../spec/ui.md) section 17; decided by Claude for the owner's request):

- **FORMAT** (`openA4.json` `display_format`: AUTO, 4:3, 16:9, 16:10, 21:9, 32:9) is the shape of the map screen's
  canvas. AUTO = the native mode (the window's shape, as before). A ratio uses the ratio mode of `render/scaling.hpp`:
  at the player's whole-number zoom the canvas is as large as the window allows in that shape (full height, else full
  width), centred; the zoom is lowered while the canvas would fall below 640 × 480, and a shape that still does not
  fit (32:9 in a 1280 × 720 window) is clamped to 480 rows (the picture is then larger than its shape, never smaller
  than the UI needs). Examples at the best-fit zoom: 1920 × 1080 → 4:3 720 × 540 ×2, 16:10 864 × 540 ×2, 21:9
  1920 × 822 ×1; 3440 × 1440 → 16:9 853 × 480 ×3, 21:9 1120 × 480 ×3, 32:9 1720 × 483 ×2. The rest of the window is
  bars: on the title screen and around the first game's intro picture the existing title edge fill (unchanged, it is
  computed for any bar), on the map screen black (no picture of its own to mirror; the map screen's frame is never
  stretched). The title screen stays the fixed 640 × 480 canvas at the map screen's factor.
- **AUFLÖSUNG / RESOLUTION** (`resolution`: `auto` or `<w>x<h>` pixels) is the window size in a window (AUTO = the
  size the player gives the window) and the display mode in fullscreen (the mode of the window's display closest to it;
  AUTO = the desktop's own mode, borderless as before). The list offers the sizes that fit the chosen format: in
  fullscreen the display's modes, in a window the usual sizes (4:3, 16:10, 16:9, 21:9, 32:9 from 640 × 480 up) that fit
  the display's usable area. A ratio within 3.5 % counts as the format (21:9 covers 2560 × 1080, 3440 × 1440,
  3840 × 1600; no size matches two formats). A size the new mode or format does not offer becomes AUTO.
- **GRAFIK / GRAPHICS** shows the existing `fullscreen` setting as VOLLBILD | FENSTER; F11 toggles it too and is now
  stored (before #180 only the first start wrote it).
- **Apply and confirm:** every change applies at once through the window-size path (the canvas changes, open settings
  pages are laid out again, #158), then BEHALTEN? (10) / KEEP? (10) counts down; JA (J / Y, Enter) keeps it, NEIN
  (N, Esc, right click) or ten seconds without an answer go back to the settings before the first unconfirmed change.
  `openA4.json` gets the change only when it is kept, so a picture the screen cannot show never returns at the next
  start. F11 needs no confirmation (F11 again undoes it).
- **Classic** (ADR 0007's reference mode, #87): the Classic Optionen is the original's window and has no graphics rows.
  A Classic run still applies the stored `fullscreen` and `resolution` (they only choose the window), but the canvas
  stays the fixed 640 × 480 at the largest whole-number factor; `display_format` is ignored.
- `--window <w>x<h>` and `--headless` keep their window size for the run until the player picks a resolution;
  `--fullscreen` and `--zoom` override the stored values for the run as before.

## Consequences (M3.6, 2026-12-04)

How the map screen applies this (`ui::compute_map_screen_layout`, `render/camera.hpp`, `ui/map_scroll.hpp`):

- The map view takes all space between the left panels, the right-anchored satellite/train panels, the top bar and
  the bottom bar; more cells are drawn with the same projection. Frame pictures are never scaled: the date bar, the
  lower left panel, the train panel and the gaps beside the centred bottom bar are lengthened by repeating one plain
  column or row of the picture. At 640×480 every position equals the original's.
- Top bar (owner decision 2026-12-05): the System button (and the System menu under it) is centred; the date bar sits
  so that the clock text ends as far from the right edge (65 px) as the white title lettering starts from the left
  edge; the title is lengthened up to the button, the gap before the date bar repeats a plain date-bar column.
- Windows above the bottom bar (Bericht, Filialen, Wachstum, Bank) move with the centred bar; full-screen windows of
  the original (the Börse) are drawn into the centred 640×480 area. A window with its own palette (Börse:
  `PLTJ.COL`) gets it only inside that area and its message box; the map screen around it keeps the game's palette,
  dimmed to 50 % (the presentation converts the indexed canvas per region). No background art is invented.
  *Update 2026-12-07 (owner, issues #131, #110, #95):* Modern presents such full-screen screens (the Börse, news
  pictures and clips, the intro picture, the MUX videos) **alone**, scaled to the window height with black bars
  (`render/focus_view.hpp`: whole-number nearest enlargement, the rest linear), so the dimmed map is no longer seen;
  the canvas and its regions stay as described, Classic is unchanged.
- The pointer's hotspot can reach every canvas pixel (range 0..w−1, 0..h−1; the original's driver range stopped at
  y 462); the cursor picture is clipped at the canvas edge.
- The message box keeps the original's rule x = screen width − 416 and sits directly above the bottom bar (layout
  value `message_box`; `ui::MessageBox` still uses y = 336 until the game screen uses the layout); other windows use
  the centred 640×480 area.
- Vanilla scrolling is only Right Shift + arrows, one step per key event. Smooth pixel scrolling, middle-button drag,
  edge scrolling, the wheel and the (approximated) satellite map are extras, all off by default.
