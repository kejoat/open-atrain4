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
- **UI is never stretched:** top bar left-anchored, **bottom button bar centred** (owner OK; adjustable later), windows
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

## Owner decision 2026-12-05: first-start default

- The first start uses the current monitor's best fit: its aspect ratio (widescreen where the screen is widescreen)
  and a whole-number zoom chosen so that the UI stays at about the original's size (the formula above).
- Users can switch to the original sizes, Classic 640×480, in the options.
- Implemented (`app::best_fit_zoom`, `openA4.json` keys `fullscreen` and `zoom`): zoom = height / 540 rounded to the nearest whole number, so 1080p → 2 and 1440p → 3 (a canvas of exactly 480 lines), 2160p → 4; reduced while the canvas would fall below 640×480. This replaces the floor rule above for the first start.

## Consequences (M3.6, 2026-12-04)

How the map screen applies this (`ui::compute_map_screen_layout`, `render/camera.hpp`, `ui/map_scroll.hpp`):

- The map view takes all space between the left panels, the right-anchored satellite/train panels, the top bar and
  the bottom bar; more cells are drawn with the same projection. Frame pictures are never scaled: the date bar, the
  lower left panel, the train panel and the gaps beside the centred bottom bar are lengthened by repeating one plain
  column or row of the picture. At 640×480 every position equals the original's.
- The message box keeps the original's rule x = screen width − 416 and sits directly above the bottom bar (layout
  value `message_box`; `ui::MessageBox` still uses y = 336 until the game screen uses the layout); other windows use
  the centred 640×480 area.
- Vanilla scrolling is only Right Shift + arrows, one step per key event. Smooth pixel scrolling, middle-button drag,
  edge scrolling, the wheel and the (approximated) satellite map are extras, all off by default.
