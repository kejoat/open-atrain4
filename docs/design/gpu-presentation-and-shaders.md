# GPU presentation and optional display shaders (#25, #406)

Status 2026-12-11: **first steps built (section 13), owner decisions in section 12.** Written by Claude for issues #25 (GPU presentation: palette
lookup, HD art recolouring, optional filters, CPU fallback) and #406 (optional retro display shaders). The owner's
decisions are in section 12. Binding: ADR [0007](../decisions/0007-display-and-input.md) (scaling,
Classic 640 × 480 reference mode), ADR [0009](../decisions/0009-fidelity-and-clean-room.md) (vanilla bit-exact), ADR
[0015](../decisions/0015-presentation-sdl-renderer.md) (SDL_Renderer, software fallback), ADR
[0017](../decisions/0017-license-agpl-dual.md) (AGPL-3.0 + commercial licence), [`hd-art.md`](hd-art.md) (HD canvas,
anchor formula).

## 1. Summary

- **Stay on SDL_Renderer**, do not switch to raw SDL_GPU or OpenGL. SDL 3.4 (we build 3.4.x) added exactly what we
  need to the renderer: custom fragment shaders on the `gpu` render driver (`SDL_CreateGPURenderState`,
  `SDL_SetGPURenderState`, `SDL_SetGPURenderStateFragmentUniforms`), render-target textures for more passes, and
  `SDL_SCALEMODE_PIXELART` (sharp pixel scaling). The `gpu` driver runs on Direct3D 12 / Vulkan / Metal. Every other
  driver (Direct3D 11, OpenGL, software) keeps working as today: that is the CPU fallback, with no change in code
  paths above `platform`.
- **Post-processing first (#406), GPU palette lookup later (#25).** The effect chain works on the RGBA picture the
  CPU already produces, so it is small, low-risk and changes nothing when it is off. Moving the palette lookup and
  the HD anchor recolouring to the GPU is a separate, larger step that only pays off at 4K/8K with HD art; it starts
  after a benchmark shows the CPU conversion matters.
- **Own shaders, inspired by public-domain/MIT work.** No GPL shader code (crt-geom, crt-royale, zfast, guest,
  easymode, crt-pi) is copied: GPL code cannot go into the commercially licensed build. A small own pass library
  (scanlines, mask, curvature, vignette, glow, sharp scaling) covers #406; crt-lottes (public domain) and crt-hyllian
  (MIT) are allowed references after a header check.
- **Classic stays pixel-exact by default.** Effects are off by default everywhere and are chosen only by start
  parameters and the config file, never in the options menu (owner decision 1, section 12).
- **Screenshots and golden tests are unaffected by construction:** `--shot` and `--window-shot` are written from the
  CPU picture, never read back from the GPU after the effect chain. A new, separate GPU read-back is used only to test
  the GPU path itself.

## 2. The current presentation path (as built, 2026-12-09)

| Step | Where | What |
|---|---|---|
| 1. draw | `render/*`, `ui/*`, `app/game_app*.cpp` | everything (map, split views, windows, dialogs, cursor) into one 8-bit `Framebuffer8` canvas; HD art into a parallel `HdCanvas` (`render/hd_canvas.hpp`) |
| 2. convert | `render::to_rgba32` (`render/framebuffer.hpp`) | index → RGBA through the palette shown now; `PaletteRegion`s give a screen its own palette (Börse `PLTJ.COL`), `dimmed_palette` dims the map around it |
| 3. HD compose | `app/hd_layers.*` (`composer_.flatten`) | with HD art: one opaque window-sized picture (canvas over the HD layers, anchor formula per pixel), uploaded only where it changed |
| 4. CPU extras | `render/dialog_zoom`, `render/focus_view`, `render/edge_fill` | larger dialog text (#286), full-screen screens alone with whole-number prescale + linear rest, title edge fill backdrop |
| 5. present | `platform/src/window.cpp` `Window::present` | one streaming RGBA32 texture (partial `SDL_UpdateTexture`), one `SDL_RenderTexture` to `Presentation::dest` (nearest, or linear in fit mode), backdrop texture in the bars, pointer texture, Dear ImGui (`imgui_impl_sdlrenderer3`), `SDL_RenderPresent` |
| 6. shots | `app/main.cpp` `write_canvas_png` / `write_window_png` | from the CPU RGBA (`compose_window` rebuilds the window picture on the CPU); `Window::grab_next_frame` reads back the rendered frame (viewer) |

Facts that shape the design:

- **Split views** (two or three map views, `GameApp::split()`), all windows, the Börse and the editor's map are parts
  of the same canvas. A post-pass over the canvas covers all of them at once; nothing is per view.
- **Scaling math is ours** (`render::compute_presentation`, `render/scaling.hpp`: native, ratio, fixed, fit); SDL only
  gets the destination rectangle. Mouse mapping (`window_to_canvas`) uses the same `Presentation`.
- **Editor and viewer** present through the same `Window::present` (`editor_ui/src/run.cpp`, `viewer/*`), so they get
  the chain for free and need only their own setting.
- **Headless** (`--headless`) uses SDL's dummy video driver and the software renderer: no GPU ever.
- `--bench-frames` already reports `convert` and `present` per frame: the yardstick for section 8.

## 3. Research summary

### 3.1 API choice

| Option | For | Against |
|---|---|---|
| **SDL_Renderer + `gpu` driver + GPU render state (SDL 3.4)** | keeps ADR 0015, the ImGui backend, the software/D3D11/GL fallback and all existing code; custom fragment shaders and render targets are enough for every pass we want; one place (`window.cpp`) changes | fragment shaders only (no compute; not needed); the `gpu` driver is not SDL's first default choice, so we request it; still needs shader blobs per backend |
| raw SDL_GPU | full control (compute, own pipelines) | no software fallback, so a second full presentation path for VMs/RDP/old PCs; ImGui would move to `imgui_impl_sdlgpu3`; more code to keep in sync for a one-quad renderer |
| OpenGL 3.3 / GLES | shaders as plain GLSL at runtime, libretro GLSL shaders run as-is | deprecated on macOS, poorer drivers on Windows than D3D, a third API next to SDL; libretro GLSL shaders are mostly GPL anyway |
| SDL_Renderer without shaders | nothing to do | no effects; only nearest / linear / `PIXELART` scaling |

**Recommendation: SDL_Renderer with the `gpu` driver when available** (ADR 0015 already foresaw this; its amendment is
step A). Shader binaries: SPIR-V (Vulkan), DXIL (D3D12), MSL (Metal), generated from one own HLSL source with
**SDL_shadercross** (zlib licence) at development time and committed as generated files, so normal builds and CI need no
shader compiler (DXC is large). A CI job regenerates them and fails if they differ.

### 3.2 Open shader sets and licences

| Shader | Author | Licence (per file header; **verify before use**) | Use for us |
|---|---|---|---|
| crt-lottes | Timothy Lottes | public domain | allowed reference for scanlines + shadow mask + curvature |
| crt-hyllian | Hyllian | MIT | allowed reference (keep notice in `THIRD_PARTY_NOTICES.md`) |
| sharp-bilinear | Themaister | public domain | allowed reference for sharp scaling (it is a few lines anyway) |
| crt-geom | cgwg and others | GPL-2.0-or-later | ideas only, no code |
| crt-royale | TroggleMonkey | GPL-2.0-or-later | ideas only, no code |
| zfast-crt, crt-easymode, crt-guest-advanced, crt-pi | various | GPL (v2+ in the headers we know of) | ideas only, no code |
| librashader (runtime for libretro `.slangp` presets) | — | MPL-2.0 or GPL-3.0 | possible later "load your own RetroArch preset" feature; not for 1.x (section 7) |

The libretro `slang-shaders` collection mixes GPL v1+/v2+/v3+, MIT and public-domain files, so licence is decided
**per file**. Rule for implementing agents: before reading any shader as a reference, check its header; only public
domain, MIT, BSD or zlib sources may be adapted, and adapted code keeps its notice. GPL-2.0-or-later would be
compatible with AGPL-3.0 alone, but not with the commercial licence of the dual-licensed project, so it is excluded.
The techniques themselves (scanline profile, phosphor masks, barrel distortion, bloom) are common knowledge and are
written fresh.

### 3.3 Integer vs sharp-bilinear scaling

- **Integer + nearest** (today's default): every source pixel is exactly *k* × *k* window pixels. Perfect pixels,
  bars when the window is not a multiple.
- **Sharp bilinear**: enlarge by the largest whole factor with nearest, then the remaining non-whole factor with
  linear filtering. The picture fills the window (keeping its aspect ratio), edges get at most one blended pixel
  column/row, no uneven pixels. Our focus view already does this on the CPU (`render/focus_view`); SDL 3.4's
  `SDL_SCALEMODE_PIXELART` does it in every renderer. Best compromise for "fill the screen".
- **Smooth (linear)**: today's fit mode; soft, for players who want it.
- CRT effects need **≥ 3 window pixels per source pixel** to show a scanline structure without beating (moiré); at
  lower densities the presets reduce themselves to a mild mask/vignette (section 5.3).

## 4. Architecture

### 4.1 Layers

```
CPU (unchanged)                     platform (window.cpp)                     GPU (gpu driver only)
draw -> Framebuffer8 / HdCanvas  -> [A] RGBA canvas (today)              -> effect chain: pass 1 .. n -> window
         to_rgba32 / compose        [B] index canvas + palette rows (#25) -> palette pass -> effect chain -> window
                                     then pointer, ImGui (never through the effects), present
```

- `render/` (pure C++, no SDL, unit-tested) gets `render/display_effects.hpp`: the preset model (pass list and
  parameters), validation and clamping, the density rules (section 5.3), and the **curvature warp function** used both
  for the shader's uniforms and for mouse mapping (section 4.4).
- `platform/` gets `Window::set_display_effect(const render::DisplayEffect*)` and keeps `present(rgba, where,
  changed)` unchanged. Inside, `Impl` owns the shader objects, the GPU render states and up to two intermediate
  render-target textures. No SDL or GPU type leaves `platform` (ADR 0015 rule).
- `Window::RendererInfo` gains `gpu_effects` (bool) and the backend name (`direct3d12`, `vulkan`, `metal`) so the
  settings page and the log can say what is available.

### 4.2 Post-processing chain (#406)

- Input: the canvas texture as today (logical size, or the HD window picture at scale 1, or the focus image).
- Every pass is one fragment shader drawn with `SDL_RenderTexture` while its `SDL_GPURenderState` is active; between
  passes an intermediate `SDL_TEXTUREACCESS_TARGET` texture. Last pass draws to `Presentation::dest` in the window.
  Most presets are **one pass**; glow/bloom is a second (downsampled blur) pass; at most 4 passes.
- Uniforms per pass (one small struct, same for all passes): **source grid** = the logical canvas size in original
  pixels (not the texture size: with the HD picture or the focus prescale the texture is larger than the grid the
  scanlines must follow), texture size, destination size in window pixels, the pass parameters (8 floats), a frame
  counter only for passes that ask for it (none of the built-ins).
- **Off means off:** with no effect the code path is today's single `SDL_RenderTexture` with nearest sampling, not a
  "pass-through shader", so the picture is byte-identical to the current build on every driver.
- Bars and backdrop (title edge fill) are drawn without the effect; the vignette and curvature stop at the canvas
  edge. The game pointer and Dear ImGui overlays are drawn after the chain, undistorted.
- Re-created on window size, density or preset change only; nothing is allocated per frame.

### 4.3 GPU palette lookup and HD recolouring (#25)

Second stage, behind a benchmark gate (owner question 5):

- **Index texture** `R8_UINT` at canvas size, uploaded with the same changed-rectangle logic as today (a quarter of
  the bytes of RGBA).
- **Palette texture** 256 × *N* `RGBA8`: row 0 the palette shown now, further rows for `PaletteRegion`s (Börse) and
  their dimmed versions (`dimmed_palette` stays on the CPU; a palette change is a 1 KB row upload). Region rectangles
  as a small uniform array (≤ 8).
- The palette pass reads the index with an integer texel fetch (no filtering, no sRGB conversion) and writes RGBA8
  into a target texture; that texture is the input of the effect chain (or is drawn directly when no effect is on).
  Result is **byte-identical** to `to_rgba32`, which the tests check (section 9).
- **HD art:** the `HdCanvas` index plane as a second index texture at HD size, its true-colour plane as `RGBA8`
  (alpha 0 = no true colour), and a second palette row set for the reference palette. The shader evaluates the
  anchor formula `P[a] + (c − Pref[a]) · min(1, Y(P[a]) / Y(Pref[a]))` in **integer arithmetic exactly as
  `render::TrueColourLookup` does** (integer luma, the same rounding), so CPU and GPU agree byte for byte. Layer order of the HD
  composer becomes draw order with alpha.
- Map/sprite drawing, picking, the 8-bit framebuffer as the authority and the simulation stay on the CPU (issue
  #25's fixed conditions). Dialog zoom, focus view and edge fill stay CPU steps; while one of them is active the frame
  goes through path [A] (RGBA upload), so the GPU palette path only needs the common case.

### 4.4 Mouse mapping with curvature

Barrel distortion moves picture pixels away from where `window_to_canvas` expects them. The warp is one pure function
in `render/display_effects` (`warp(uv, k)`, and its numeric inverse with 3 Newton steps); `Presentation`-based mouse
mapping applies the inverse first when a curved preset is active, and the pointer sprite is drawn at the warped
position. The shader uses the same formula and constant. Curvature is mild by default (k ≤ 0.04) and off in the
"scanlines" presets. Unit test: warp ∘ inverse = identity within 0.25 source pixel over the whole canvas.

### 4.5 Backends per OS and fallback

| OS | Preferred (effects available) | Fallback (no effects, today's look) |
|---|---|---|
| Windows 10/11 | `gpu` → Direct3D 12 (or Vulkan) | `direct3d11`, `opengl`, `software` (SDL's normal order) |
| Linux (X11, Wayland) | `gpu` → Vulkan | `opengl` / `opengles2`, `software` |
| macOS | `gpu` → Metal | `metal` (SDL_Renderer), `software` |
| headless / CI | — | `software` with the dummy video driver (always) |

- Start-up: if the player has not forced a driver, `SDL_CreateRenderer(window, "gpu")`; on failure log the SDL error
  and call `SDL_CreateRenderer(window, nullptr)` as today. Creating the shaders can fail too (old driver): then the
  chain is disabled for the session with one warning, the game runs on.
- New setting `renderer`: `auto` (default; as above), `compatible` (SDL's default order, never `gpu`), `software`.
  Command line `--renderer <auto|compatible|software>`. The existing `SDL_RENDER_DRIVER` environment variable still
  wins for debugging.
- VMs, remote desktop and old GPUs land in the fallback automatically: no PC is excluded (issue #25 condition). The
  only loss there is the effects; sharp-bilinear scaling still works through `SDL_SCALEMODE_PIXELART` or the CPU
  prescale already used by the focus view.

## 5. Effects and presets

### 5.1 Built-in pass library (own code)

| Pass | Parameters | Notes |
|---|---|---|
| `scale` | `mode` integer / sharp / smooth | sharp = integer prescale + linear rest; replaces the plain draw when chosen |
| `scanlines` | strength, width, brightness boost | Gaussian-like beam profile per source row; boost keeps the average brightness |
| `mask` | type aperture / slot / shadow, strength | phosphor pattern in window pixels; needs ≥ 3 px per source pixel |
| `curvature` | amount, corner radius | barrel warp; mouse mapping follows (4.4) |
| `vignette` | strength | darker edges, cheap |
| `glow` | strength | bright-pass + box downsample into a target of window size / 8 (1080p; /16 at 4K), added back with additive blending and linear upscale (phosphor bloom); built in #439, the radius follows the window height, cheap variant = coarser target and 2 taps per axis |
| `soft_edge` | width | fade to black at the picture edges (up to 6 % of the height), part of the first pass; built in #439 |

### 5.2 Presets shipped

`off` (default), `sharp` (sharp-bilinear fill), `smooth`, `scanlines-light`, `scanlines`, `crt` (scanlines + aperture
mask + vignette), `crt-curved` (+ curvature + glow). Each is a JSON file in the same format mods use (5.4), so the
built-ins are also the examples.

### 5.3 Rules that keep it usable at every size

- Density *d* = window pixels per source pixel (whole or not). The mask needs *d* ≥ 3 and goes below that. Scanlines keep full strength
  from *d* ≥ 2 (#447): exactly 2 = one dark row per source row, otherwise a sine beam per source row, filtered over the
  pixel footprint (amplitude times sin(πw)/(πw), w = source rows per window pixel) so non-integer zooms stay even. Below 2
  only `vignette`, `curvature` and `glow` remain (logged once). The
  settings line says so ("reduced at this size").
- Scanlines follow the **source grid**, so magnified map views (2×/3× magnifier) do not get thicker lines: the canvas
  grid is the CRT's grid, as on the original monitor.
- Every aspect ratio and the split views work unchanged (one canvas, section 2). The editor has its own setting,
  default off.

### 5.4 Moddable presets

Fits the modding concept as **display-only content**: no influence on rules, saves, lock-step or determinism, the
same class as HD art.

- A preset is JSON: `id`, `name` (per language), `passes` (names from the built-in library) with parameters. Unknown
  pass names and out-of-range parameters are errors with the usual one-line message (file, JSON pointer, value);
  `mod-check` validates them. No mod-supplied shader code in 1.x (owner question 3).
- Location: `assets/display/presets/<id>.json` inside a mod (follows the HD art rule of no new manifest keys; tag
  `graphics`), plus `<user dir>/display_presets/` for the player's own. Mod presets appear in the preset list with
  the mod's name; turning the mod off removes them and falls back to `off`.
- Player docs: a new `docs/modding/display-presets.md` page (EN + DE) when step G is built.

## 6. Settings UI (superseded by owner decision 1 in section 12: start parameters and config file only)

- **Modern Optionen, page GRAFIK / GRAPHICS** ([`spec/ui.md`](../spec/ui.md) section 17) gets three rows in the
  original's style:
  - `SKALIERUNG / SCALING`: GANZZAHL / INTEGER (default) | SCHARF / SHARP | WEICH / SMOOTH;
  - `EFFEKT / EFFECT`: AUS / OFF (default) | the presets (built-in, then mods), cycled like the other rows;
  - `STÄRKE / STRENGTH`: 0..100 % in 10 % steps, one master value that scales the preset's strengths.
- Changes apply **at once without the keep/undo countdown** (they cannot make the screen unusable; the countdown stays
  for resolution and format). The game picture behind the options page shows the effect live.
- Not available (fallback renderer): the EFFEKT row shows `NICHT VERFÜGBAR / NOT AVAILABLE` and a one-line reason
  (`renderer direct3d11`); SKALIERUNG stays.
- Fine parameters of a preset are edited in a preset file, not in the game UI (keeps the original-style page short);
  the developer overlay (Ctrl+F1) may get sliders for preset authors later.
- `openA4.json`: `display_scaling`, `display_effect` (preset id), `display_effect_strength`,
  `display_effect_classic` (bool, default false), `editor_display_effect`, `renderer`.
- **Classic:** the Classic Optionen is the original's window and stays without graphics rows. The effect applies in a
  Classic run only when `display_effect_classic` is true; the Modern GRAFIK page shows it as a row
  `AUCH IN CLASSIC / ALSO IN CLASSIC`. Scaling in Classic stays integer (ADR 0007).

## 7. What is not planned (and why)

- **Running libretro `.slangp` presets directly** (via librashader): attractive for enthusiasts, but it needs the
  native Vulkan/D3D/Metal handles behind SDL's renderer, a Rust dependency, and the presets are mostly GPL (fine to load
  at runtime from the player's disk, never to ship). Possible later issue if players ask.
- **Shader code from mods**: needs a runtime shader compiler (DXC/SPIRV-Cross, tens of MB) and opens a GPU-driver
  crash surface for untrusted content ([`mod-security.md`](mod-security.md)). Parameter presets cover the use case.
- **CPU emulation of CRT effects** in the fallback: a full-window CPU pass costs several ms per frame at 4K; the
  machines that need the fallback are the ones that cannot afford it.

## 8. Performance budget

- Measure with `--bench-frames` (columns `convert`, `present`) on the owner's PC and an integrated-GPU laptop, at 1080p,
  1440p and 4K, Modern map screen with split views and HD art.
- **Effect chain:** ≤ 0.5 ms GPU time for one-pass presets and ≤ 1.5 ms for `crt-curved` at 4K on an integrated GPU;
  **zero** extra CPU time (no read-back, no per-frame allocation, uniforms only on change). With `off`, frame times
  must equal today's within noise.
- **GPU palette lookup (#25):** worth building only when `convert` + `present` exceed ~3 ms per frame in a realistic
  4K HD-art scene; then the target is to remove most of `convert` and cut the upload to a quarter.
- Owner PC load rules (CLAUDE.md rule 11) apply to the benchmark agents like to builds.

## 9. Testing

- **Golden images stay exact:** `--shot` / `--window-shot` and all existing golden tests keep using the CPU picture
  (section 2, step 6), and headless runs use the software renderer, so no effect can ever enter them. A test asserts
  that `--headless` reports `gpu_effects = false` and that the shots are byte-identical with any `display_effect`
  value set.
- **GPU path tests** (new label, run where a GPU or a software GPU exists): Linux CI with Mesa **lavapipe**
  (software Vulkan), Windows with **WARP** (software D3D12; that SDL's D3D12 backend can be pointed at WARP is a
  *hypothesis* to verify in step A). A new `--gpu-shot <png>` reads the rendered window back (`SDL_RenderReadPixels`,
  as `grab_next_frame` does) **before** ImGui:
  - effect `off`: GPU read-back == CPU `--window-shot`, byte for byte (catches sRGB/filtering mistakes);
  - GPU palette path: read-back == CPU `to_rgba32` for Classic scenes (title, map, Börse with regions, fades), byte for
    byte (issue #25's "Classic output identical on both paths");
  - HD recolouring: byte-equal to `render::TrueColourLookup` on a test palette sweep (night, winter, fade to black);
  - effects: compared against a reference image with a small tolerance (drivers may differ in the last bit of float
    maths), only on lavapipe to keep it stable.
- Unit tests in `render/`: preset parsing/validation, density reduction rules, warp/inverse, uniform packing.
- Feature test agent (CLAUDE.md rule 13): 640 × 480 and widescreen, split views, editor, title edge fill, focus view
  (Börse, news), magnifier, mouse hits at the curved edges, renderer fallback (`--renderer compatible`), save/load (no
  effect state in saves), Classic unchanged with the default settings.

## 10. Risks

| Risk | Mitigation |
|---|---|
| `gpu` driver behaves differently (vsync, partial texture updates, read-back) and regresses normal play | effect `off` path byte-checked against CPU; `--renderer compatible` and auto fallback; staged roll-out in owner builds before release |
| driver/shader failure on some PCs | shader creation errors disable effects for the session with one warning; never fatal |
| sRGB swapchain or HDR output shifts colours | non-sRGB swapchain, integer texel fetch, byte-exact test with effect off |
| GPL code slips in through "inspiration" | licence rule in 3.2, references limited to PD/MIT, `THIRD_PARTY_NOTICES.md` entry per adapted source, review in the test agent's checklist |
| curvature breaks clicking at the edges | shared warp function, inverse in mouse mapping, unit test, mild default |
| moiré at low densities, ugly at 1080p | density rules (5.3), presets reduce themselves |
| committed shader blobs drift from sources | CI regeneration check |
| macOS untested by the team | Metal blobs generated from the same source; macOS CI runner builds and runs the lavapipe-free unit tests; effects marked experimental on macOS until a player confirms |

## 11. Step plan (issues)

All under milestone 1.1 like #25 and #406. Steps A–G close #406, H–I close #25.

| Step | Issue title (proposal) | Depends on | Size |
|---|---|---|---|
| A | Renderer selection: prefer SDL `gpu` driver with automatic fallback, `renderer` setting and `--renderer`, `RendererInfo.gpu_effects`; ADR 0015 amendment | — | S |
| B | Shader toolchain: own HLSL sources, SDL_shadercross generation script, committed SPIR-V/DXIL/MSL, CI freshness check | A | S |
| C | Effect chain in `platform` (render states, targets, uniforms) + `render/display_effects` model + `--gpu-shot` and the byte-exact "off" test on lavapipe | A, B | M |
| D | Scaling presets integer / sharp / smooth (GPU + CPU prescale fallback), mouse mapping, settings row | A (C for the GPU version) | S |
| E | Built-in passes and presets (scanlines, mask, vignette, glow, curvature with inverse mouse mapping, soft edge) | C | M |
| F | Settings UI rows (Modern GRAFIK), `openA4.json` keys, Classic switch, editor setting, DE/EN texts, `spec/ui.md` | C, D | S |
| G | Moddable display presets: JSON schema, loader, `mod-check`, user preset folder, `docs/modding/display-presets.md` (EN/DE) | E, F | S |
| T1 | Feature test agent for A–G (rule 13) + wiki player notes | G | — |
| H | Benchmark gate, then GPU palette lookup (index texture, palette rows, regions, dim) with byte-exact Classic test | C, owner question 5 | M |
| I | HD anchor recolouring on the GPU (integer-exact), HD layers as draw order | H | M |
| T2 | Feature test agent for H–I | I | — |

## 12. Owner decisions (2026-12-11)

1. **Configuration only by start parameters and the config file.** Effects (`--crt`, `--shader <preset>`,
   `--scanlines`, `--crt-mask`, `--curvature`, `--vignette`, `--effect-strength`, `--effect-budget-ms`; keys
   `display_effect`, `display_effect_strength`, `display_scanlines`, `display_mask`, `display_curvature`,
   `display_vignette`, `display_effect_budget_ms` in `openA4.json`) have **no entries in the in-game options menu, in
   either mode** ("like the original"). This replaces the rows of section 6. Classic stays pixel-exact unless a start
   parameter explicitly enables an effect; a Classic run ignores the config file's effect keys.
2. **`auto` tries the `gpu` driver first**, with a silent fallback, once the byte-exact test (effect off, GPU read-back ==
   CPU picture) passes on Windows, Linux and macOS. **Done (#438):** `tests/platform/gpu_byte_exact_test.cpp` presents a
   pattern through the `gpu` renderer at scale 1 and 2 and compares the read-back with the source pixel by pixel (no game
   data needed; skips with a log line where no GPU or Vulkan driver exists); `kAutoPrefersGpu` is `true`. `auto` still
   keeps SDL's default order in automated runs (hidden window, `--headless`, offscreen/dummy video, `SDL_RENDER_DRIVER`
   set); only `--renderer gpu`, `--gpu-shot` or a requested effect ask for `gpu` there. A failed `gpu` start under `auto`
   is logged at INFO, not WARN.
3. **Mods and shader code: still open with the owner.** For now no: mods may only ship parameter presets over our own
   passes (section 5.4).
4. **"Fill the screen" scaling: check, do not build now.** Checked against `render/scaling.cpp`: Modern (`native` and
   `ratio`) already adapts the canvas to the window (whole-number zoom, the canvas gets as many source pixels as fit), so
   it fills the window except for at most `zoom - 1` source pixels at the edges. Only the fixed Classic 640 x 480 canvas
   (and `fit` with its smooth filtering) leaves borders on screens that are not a whole multiple. **Open item:** sharp
   bilinear fill for Classic on non-integer screens; it needs the owner's decision because it changes Classic's
   pixel-exactness. Not built.
5. **#25 (GPU palette lookup, HD recolouring) only if a benchmark shows it is needed**, measured against **weak hardware**
   (integrated Intel/AMD graphics), not the owner's high-end GPU. Every effect has a cheap preset, effects are off by
   default, and if the frame time exceeds the budget the effect switches itself off and logs it (the watchdog,
   `render::EffectWatchdog`: after the warm-up, a window of 90 frames averaging above `budget_ms`, default 40 ms, drops to
   the cheap preset, then off).

## 13. Built so far (issue #406, branch `feat-406-shader-chain`)

Steps A, C and E in a first, deliberately small form; the rest is split into issues of milestone 1.1 ("Part of #406").

| Piece | Where |
|---|---|
| Renderer choice (`--renderer auto\|gpu\|compatible\|software`), GPU driver with fallback, `RendererInfo.gpu_effects` | `platform/src/window.cpp` |
| Effect model, presets, density rules, warp + inverse, watchdog (pure, unit-tested) | `render/display_effects.*`, `tests/render/display_effects_test.cpp` |
| Chain: pass 1 geometry + scanlines + vignette (own HLSL), pass 2 aperture-grille mask via a window-sized target | `platform/shaders/*.frag.hlsl`, `Window::draw_effect` |
| DXIL, SPIR-V and MSL blobs from one HLSL source (#437): dxc v1.10.2611 for DXIL and SPIR-V, SPIRV-Cross vulkan-sdk-1.4.363.0 for MSL; committed as `.inc`, regenerated and compared by a CI job (`shaders`). Chosen over build-time compilation: no compiler in normal builds, no new dependency, reviewable diffs. `Window::init_chain` picks the blob for the backend's `SDL_GetGPUShaderFormats` (MSL entry `main0`). Verified: D3D12 (byte-exact off, effect on) and Vulkan via lavapipe under WSL (byte-exact off, effect on, scanlines match D3D12 visually; 5% of pixels differ by float rounding). Linux needs SDL's Vulkan driver: `vcpkg.json` enables the `vulkan` feature of sdl3 on Linux (without it SDL has no GPU driver and the renderer falls back). Metal is **unverified** (no Mac; CI macOS only compiles) | `scripts/gen-shaders.py`, `scripts/setup-shader-tools.sh`, `platform/src/shader_blobs/`, `platform/src/display_shader_blobs.hpp` |
| Mouse mapping through the curve | `Presentation::curvature`, `window_to_logical`, `logical_to_window` |
| `--gpu-shot <png>`: hidden window, GPU read-back of the last frame (effect screenshots, byte-exact "off" check) | `app/main.cpp` |
| Settings keys, start parameters | `app/src/user_data.cpp`, `app/main.cpp` |

Off means off: with no effect `Window::present` makes the same single `SDL_RenderTexture` call as before. Headless runs use
the software renderer, so golden tests cannot see an effect. Shaders are own code; the techniques (beam profile, barrel
warp, grille mask) are common knowledge, no third-party shader code was read or used.

### 13.1 Every presenter view (#442)

Each view that calls `Window::present` copies `Window::effect_status().curvature` into its `Presentation`, because only a
presentation with `curvature > 0` gets the warp (the mouse mapping and the picture must agree): the map (flat and plain
path), the focus view (`focus_presentation(output, view, curvature)` sets it on the picture and on the mouse mapping, so
title and intro pictures, Börse and news are covered), the editor (`editor_ui/run.cpp`; selection and brush overlays use
`logical_to_window` via `to_points`), and the viewer (`openA4-viewer --crt --curvature`, browser, map view, UI demo,
test pattern). The Modern title cursor sprite follows the curve (`pointer_window_pos`). `--gpu-shot` also works with
`--editor` and with the viewer's browser. Scaling presets: none added; Modern already fills the window and the focus view
is sharp-bilinear, Classic stays integer (owner decision, #443 rejected).

## 14. GPU palette lookup, first step (issue #25, branch `feat-25-gpu-palette`)

Benchmark gate met (#440: convert + upload at Modern 4K = 9.4 ms on a fast PC, gate 3 ms). Built for plain frames only:

| Piece | Where |
|---|---|
| `Window::present_indexed(IndexedFrame, Presentation)`, `gpu_palette_ready()`, `RendererInfo::gpu_palette` | `platform/include/oa4/platform/window.hpp`, `window.cpp` |
| Shader: INDEX8 texel fetch, palette row 0 = base, rows 1..8 = `PaletteRegion`s (later region wins), integer packed colours | `platform/shaders/display_palette.frag.hlsl` (DXIL committed; SPIR-V/MSL come with #437) |
| Result goes into a canvas-sized RGBA target that feeds the plain draw or the effect chain unchanged | `Window::Impl::run_palette` |
| Game loop: a frame without HD layers, dialog zoom or focus view is only described (base palette, window palette + areas, exit fade, video palette) and not converted | `app/main.cpp` `convert_plain` |
| Start parameter `--gpu-palette on\|off` (default on, only matters on the `gpu` renderer) | `app/main.cpp` |

The first step kept the palettes in a **uniform array** (9 x 256 packed colours) instead of the palette texture of
section 4.3; #463 replaced it by the texture (see below), which removed the limit of 8 regions. Anything the first step
did not cover (HD layers; focus view, dialog zoom, editor and viewer were
moved by #461, HD layers by #454 and #463, sections below) and every GPU failure falls back to the CPU conversion, per frame or for the session
(`fail_palette`, logged once). `kAutoPrefersGpu` stays false until the owner's three-OS byte-exact condition
(section 12, point 2) holds. Check: `openA4 --renderer gpu --gpu-shot a.png --window-shot b.png ...` (GPU read-back
against the CPU picture) and `--gpu-palette off` for the old path. HD recolouring: #454 (section below).

Measured (release build, Direct3D 12, `--bench-frames 300 --gpu-shot`, hidden window, Modern map screen, canvas 960x540 at
zoom 4 on a 3840x2160 window, fast PC): convert + upload CPU path about 1.4 ms (convert 0.2 ms, present 1.2 ms), GPU
palette path about 0.95 ms (convert 0.01 ms, present 0.9 ms). Both are well under the 3 ms gate, because the Modern
canvas is small even at 4K (the window is the canvas times the whole-number zoom). The 9.4 ms of #440 belongs to scenes
that stay on the CPU in this step (newspaper and other focus views, HD art): they are the target of the follow-ups
(#454 and moving focus view / zoom to the GPU). Byte-exact check: `scripts/check-gpu-palette.py` (title, map, Börse with
regions, split view, bank, options, Classic map and Börse: identical with `--gpu-palette on` and `off`).

### Palette shader pipeline and checks (#25)

`display_palette.frag.hlsl` is built like the effect shaders: `scripts/gen-shaders.py` writes DXIL, SPIR-V and MSL into `src/platform/src/shader_blobs/`, the CI drift check covers it, and `Window` picks the blob by `SDL_GetGPUShaderFormats`. Checks: `scripts/check-gpu-palette.py` (GPU = CPU byte for byte on nine screens; `--gpu-shot` runs on a fixed 1/60 s step, so the pairs are reproducible) on Direct3D 12 and on Vulkan (lavapipe under Xvfb), and the Catch2 case `the GPU palette lookup equals the CPU conversion at every fade step` (exit-fade steps 100 to 0 percent; skipped where no GPU renderer is available). Follow-up for the remaining CPU scenes: #461.

### Focus view, dialog zoom, editor and viewer on the GPU (#461)

- **Focus view** (newspaper, Börse alone, videos): `IndexedFrame` has a `crop` rectangle and a whole-number `prescale`.
  The palette pass draws that part of the index texture into a target of crop x prescale pixels (the shader reads the
  texel `floor(uv * size)`, so the enlargement is nearest neighbour, the same pixels as `render::crop_scaled`), and the
  normal draw then stretches it linearly exactly like the CPU picture. The CPU fallback converts and crops with
  `crop_scaled`.
- **Dialog zoom** (larger text): done on the indices, no shader change: `apply_dialog_zoom(Framebuffer8&)` enlarges a
  copy of the canvas, and `zoomed_regions` appends the regions that make the converted copy equal to "convert, then
  zoom" (base palette over the destination, then each region's part at its enlarged place). A zoomed frame therefore
  needs 2n + 1 palette regions for n window regions; more than 8 falls back to the CPU.
- **Editor and viewer** call `present_indexed` instead of `to_rgba32` + `present`.
- **More than 8 regions** were left to the CPU here; #463 lifted the limit (palette texture, section below).
- Measured (release, Direct3D 12, 3840x2160 window, 960x540 canvas, hidden, avg ms per frame): newspaper convert 4.1 ->
  0.01, upload 0 -> 0.40, draw 3.25 -> 0.64, whole frame 7.9 -> 1.5. `--press` with `--bench-frames` now presses at
  frame 5 (before, two frames before the end), so the bench measures the screen it names.

### HD map recolouring and layers on the GPU (#454)

- **What moved:** the HD *map* layer. `HdCanvas` planes (indices as INDEX8, true colours as RGBA32 with bytes b, g, r and
  the flag in alpha) are uploaded, only the changed HD rectangles when the history says so (`HdComposer::gpu_map()`:
  version, base version, rectangles; a scroll or a new canvas uploads everything), and `display_hd.frag.hlsl` applies
  the palette shown now and the reference palette with the integer anchor formula of `render::TrueColourLookup`
  (integer luma, division truncating towards zero). Palette changes (night, seasons, fades) cost one 2 KB uniform
  upload and one recolour pass, no re-upload and no CPU conversion.
- **Layers as draw order:** `Window::present_hd` draws into a window-picture render target: black, the recoloured map
  in its view (clipped), the CPU picture layer (partial uploads from `HdComposer::picture_change()`), and the canvas
  RGBA (alpha 0 where a layer shows) on top, all nearest neighbour at whole-number scale: the same picture
  `HdComposer::flatten` makes. The effect chain takes that target like any picture.
- **CPU stays:** the alpha mask of the canvas, and every fallback: focus view, dialog zoom, video, smooth scaling,
  `--gpu-hd off`, a failing GPU call (the window asks `HdGpuFrame::fallback`, which converts the map and the picture
  layer on the CPU via `ensure_map_cpu()` / `ensure_pictures_cpu()` and flattens). The picture layer moved with #463.
- **Check:** `scripts/check-gpu-palette.py --hd-mod <dir>` (mod made by `scripts/make-hd-test-mod.py`, synthetic
  gradients) compares `--gpu-hd on` and `off` on the map, Börse (dimmed palette) and dual view: byte-identical on
  Direct3D 12. Catch2 `the GPU HD recolouring equals render::to_rgba32 of the HD canvas` (random indices and true
  colours, fade/tint/reference palette sweep without re-upload, partial update; skipped without a GPU).
- **Measured** (release, D3D12, 3840x2160 window, 960x540 canvas, 2x test art, avg ms, 2 runs): a static map is
  neutral to slightly slower on the GPU (frame 5.4 -> 6.2: the CPU path converts only changed tiles; the GPU path
  uploads the canvas each frame and redraws the whole 4K picture); Börse and other focus views are unchanged (they use
  the CPU picture). The gain is where the CPU converted the whole map: palette changes and scrolling. Not measured
  in a scripted run (no bench mode for scripts), a follow-up if wanted.

### Palette texture, partial canvas upload, picture layer on the GPU, benchmark scenarios (#463, #461 remainder)

- **Palette texture (no more 8-region limit):** the palettes of the palette pass are rows of a 256 x 65 RGBA8 texture
  (`display_palette.frag.hlsl`, second sampler): row 0 base, row i + 1 region i. Only the region rectangles stay in the
  uniform block (up to 64, 1 KB). A frame uploads just the rows that differ from what the texture holds
  (`PaletteTable::upload`), so a static palette costs nothing and a fade one row. More than 64 regions (a zoomed frame
  needs 2n + 1) still falls back to the CPU. Catch2 `the GPU palette lookup handles many regions and changing palettes`
  (20 / 64 / 3 / 65 regions, one palette changing between frames) is byte-equal to `render::to_rgba32`.
- **Partial canvas upload (HD path):** the canvas RGBA over the layers is compared with the copy the window holds, in
  32 x 32 tiles, and only changed tiles are uploaded (neighbouring tiles in one call; more than 96 runs = one whole
  upload). No API change: the window keeps its own copy, the caller does not have to track what changed.
- **Picture layer on the GPU:** `HdComposer::set_gpu_pictures()` makes `compose()` build the layer as palette-independent
  planes (`HdGpuPictures`: index plane, plane with the true colour in the low 24 bits and a selector byte on top:
  0 transparent, 0x80 art, 0x40 window palette, 0x20 true colour, low 5 bits = reference palette id). Shader
  `display_pictures.frag.hlsl` recolours them with the same integer formula as the map shader from a small palette table
  (row 0 base, row 1 window, rows 2.. the references, up to 32). A palette change (fade, night) therefore rebuilds
  nothing on the CPU (before: the whole layer, about 30 ms at 4K and art scale 2); the planes are rebuilt only where
  tags change, or when the window palette areas change. The RGBA layer is built on the CPU only on demand
  (`ensure_pictures_cpu()`, the fallback and the CPU path). More than 32 references = CPU layer for that frame.
- **Viewer:** `openA4-viewer` asks for the `gpu` renderer by default (`--renderer auto|gpu|compatible|software`), so its
  map, browser and UI-demo frames go through `present_indexed`; it falls back like the game.
- **Benchmark scenarios:** `--bench-frames n --bench-scenario static|scroll|palette|both` (works with `--load`, `--press`
  and `--bench-json`): scroll pans the map view back and forth (30 frames each way), palette fades the screen palette
  between 100 and 60 percent every frame. The printed report names scenario and paths.
- **Measured** (release, D3D12, 3840x2160 window, 960x540 canvas, 2x synthetic art, 1 run of 200 frames, avg ms per
  frame, `--gpu-hd off` / `on`; the machine was also building, so absolute numbers are noisy): static 6.3 / 7.4, scroll
  7.3 / 7.8, palette 57.8 / 13.9, scroll + palette 49.7 / 14.4. The GPU path costs about 1 ms more per frame when
  nothing moves (it redraws the 4K window picture with four layers; the CPU path converts only changed tiles) and
  3 to 4 times less when the palette changes. A second run (2 x 300 frames, other programs busy, so everything is
  slower): static 15.5 / 17.7, scroll 15.2 / 17.1, palette 73.0 / 22.3, scroll + palette 69.2 / 19.2.
- **Decision:** `--gpu-hd` defaults to on. The worst frames (palette changes at day/night, season and fades) drop from
  about 58 ms to 14 ms; the price is about 1 ms in the common static case, which is far below any frame budget. Every
  fallback is unchanged and `--gpu-hd off` restores the CPU path.
