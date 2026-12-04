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
